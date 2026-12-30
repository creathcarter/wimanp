// Windows implementation of the platform layer.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <knownfolders.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "core/util.h"
#include "platform/platform.h"

namespace platform {

namespace {

const wchar_t* kIpcClass = L"WimAnpIpcWindow";
const wchar_t* kMutexName = L"Local\\WimAnp.SingleInstance";
const wchar_t* kProgId = L"WimAnp.AudioFile";
const wchar_t* kPlaylistProgId = L"WimAnp.Playlist";
const wchar_t* kCapabilitiesKey = L"Software\\WimAnp\\Capabilities";
const wchar_t* kBackupValue = L"WimAnp.Backup";
const ULONG_PTR kCopyDataMagic = 0x0A3B0001;
const UINT kTrayMsg = WM_APP + 1;
const UINT kTrayId = 1;

enum MenuId { kMenuPlayPause = 100, kMenuStop, kMenuPrev, kMenuNext, kMenuRestore, kMenuExit };

std::wstring widen(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w((size_t)n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
  return w;
}

std::string narrow(const std::wstring& w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s((size_t)n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
  return s;
}

struct HotkeyDef {
  int id;
  UINT mods;
  UINT vk;
  Command cmd;
  bool media;
  std::string name;
};

// The hardware media keys; the configurable hotkeys follow them with ids kFirstCustomId + action.
const HotkeyDef kMediaKeys[] = {
    {1, 0, VK_MEDIA_PLAY_PAUSE, Command::PlayPause, true, "Media Play/Pause"},
    {2, 0, VK_MEDIA_STOP, Command::Stop, true, "Media Stop"},
    {3, 0, VK_MEDIA_NEXT_TRACK, Command::Next, true, "Media Next"},
    {4, 0, VK_MEDIA_PREV_TRACK, Command::Previous, true, "Media Previous"},
};
const int kFirstCustomId = 10;
const Command kCustomCommands[wimanp::kHotkeyCount] = {Command::Play, Command::Pause, Command::Next,
                                                       Command::Previous};

// Virtual-key code for a canonical key name (core/hotkey.h); 0 if unknown.
UINT vkForKey(const std::string& k) {
  if (k.size() == 1) return (UINT)(unsigned char)k[0];  // 'A'..'Z' and '0'..'9' are their own codes
  if (k[0] == 'F' && k.size() <= 3 && k[1] >= '0' && k[1] <= '9') return VK_F1 + (UINT)std::atoi(k.c_str() + 1) - 1;
  static const std::pair<const char*, UINT> names[] = {
      {"Space", VK_SPACE}, {"Left", VK_LEFT},   {"Right", VK_RIGHT},  {"Up", VK_UP},
      {"Down", VK_DOWN},   {"Home", VK_HOME},   {"End", VK_END},      {"PageUp", VK_PRIOR},
      {"PageDown", VK_NEXT}, {"Insert", VK_INSERT}, {"Delete", VK_DELETE}};
  for (auto& n : names)
    if (k == n.first) return n.second;
  return 0;
}

// --------------------------------------------------------------- registry helpers

bool setString(HKEY root, const std::wstring& path, const wchar_t* name, const std::wstring& value) {
  HKEY k;
  if (RegCreateKeyExW(root, path.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
    return false;
  LONG r = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
  RegCloseKey(k);
  return r == ERROR_SUCCESS;
}

bool setEmptyNone(HKEY root, const std::wstring& path, const wchar_t* name) {
  HKEY k;
  if (RegCreateKeyExW(root, path.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
    return false;
  LONG r = RegSetValueExW(k, name, 0, REG_NONE, nullptr, 0);
  RegCloseKey(k);
  return r == ERROR_SUCCESS;
}

bool getString(HKEY root, const std::wstring& path, const wchar_t* name, std::wstring& out) {
  wchar_t buf[1024];
  DWORD size = sizeof(buf);
  DWORD type = 0;
  if (RegGetValueW(root, path.c_str(), name, RRF_RT_REG_SZ, &type, buf, &size) != ERROR_SUCCESS) return false;
  out = buf;
  return true;
}

void deleteValue(HKEY root, const std::wstring& path, const wchar_t* name) {
  HKEY k;
  if (RegOpenKeyExW(root, path.c_str(), 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) {
    RegDeleteValueW(k, name);
    RegCloseKey(k);
  }
}

void deleteTree(HKEY root, const std::wstring& path) { RegDeleteTreeW(root, path.c_str()); RegDeleteKeyW(root, path.c_str()); }

// Removes a key if it has no values and no subkeys left.
void deleteIfEmpty(HKEY root, const std::wstring& path) {
  HKEY k;
  if (RegOpenKeyExW(root, path.c_str(), 0, KEY_READ, &k) != ERROR_SUCCESS) return;
  DWORD subkeys = 0, values = 0;
  RegQueryInfoKeyW(k, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, &values, nullptr, nullptr, nullptr, nullptr);
  RegCloseKey(k);
  if (subkeys == 0 && values == 0) RegDeleteKeyW(root, path.c_str());
}

struct ShellType {
  std::wstring ext;     // ".mp3"
  const wchar_t* progId;
};

std::vector<ShellType> shellTypes() {
  // Audio formats (containers that are mostly video are left alone) and playlists.
  std::vector<ShellType> out;
  for (auto& e : wimanp::audioExtensions()) {
    if (e == "mp4" || e == "webm" || e == "3gp" || e == "asf") continue;
    out.push_back({L"." + widen(e), kProgId});
  }
  for (const wchar_t* e : {L".m3u", L".m3u8", L".pls"}) out.push_back({e, kPlaylistProgId});
  return out;
}

// --------------------------------------------------------------- platform

class WinPlatform : public Platform {
 public:
  ~WinPlatform() override {
    hideTray();
    unregisterHotkeys();
    if (ipcWnd_) DestroyWindow(ipcWnd_);
    if (mutex_) CloseHandle(mutex_);
  }

  bool acquireSingleInstance() override {
    // A run with its own settings folder (WIMANP_CONFIG_DIR, used for tests) is its own
    // instance, so it neither blocks nor forwards to the user's running player.
    const bool isolated = SDL_getenv("WIMANP_CONFIG_DIR") != nullptr;
    mutex_ = CreateMutexW(nullptr, FALSE, isolated ? L"Local\\WimAnp.SingleInstance.Isolated" : kMutexName);
    if (mutex_ && GetLastError() == ERROR_ALREADY_EXISTS) return false;
    createIpcWindow();
    return true;
  }

  bool forwardToPrimary(const OpenRequest& req) override {
    std::string payload = std::string("WimAnp\n") + (req.enqueue ? "enqueue" : "play") + "\n";
    for (auto& p : req.paths) payload += p + "\n";
    // The primary may still be starting up; wait for its IPC window for a few seconds.
    for (int attempt = 0; attempt < 50; ++attempt) {
      HWND target = FindWindowW(kIpcClass, nullptr);
      if (target) {
        DWORD pid = 0;
        GetWindowThreadProcessId(target, &pid);
        AllowSetForegroundWindow(pid);
        COPYDATASTRUCT cds;
        cds.dwData = kCopyDataMagic;
        cds.cbData = (DWORD)payload.size();
        cds.lpData = (void*)payload.data();
        DWORD_PTR result = 0;
        if (SendMessageTimeoutW(target, WM_COPYDATA, 0, (LPARAM)&cds, SMTO_ABORTIFHUNG, 5000, &result))
          return true;
      }
      Sleep(100);
    }
    return false;
  }

  void attach(SDL_Window* window) override {
    window_ = window;
    mainWnd_ = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    if (!ipcWnd_) createIpcWindow();
  }

  void logDropDiagnostics(const char* when) override {
    // Probe the main thread's COM apartment without changing it.
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const char* apt = hr == S_FALSE ? "STA (OLE/COM initialised)"
                      : hr == S_OK ? "NOT initialised"
                      : hr == RPC_E_CHANGED_MODE ? "MTA" : "unknown";
    if (SUCCEEDED(hr)) CoUninitialize();
    // RegisterDragDrop stores the target in this window property.
    bool target = mainWnd_ && GetPropW(mainWnd_, L"OleDropTargetInterface") != nullptr;
    std::fprintf(stderr, "[platform] drop check (%s): main thread COM %s, OLE drop target %s\n", when, apt,
                 target ? "registered" : "missing");
  }

  bool showTray(const std::string& tooltip) override {
    if (!ipcWnd_) return false;
    tooltip_ = tooltip;
    NOTIFYICONDATAW nid = makeNid();
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    if (trayShown_) return Shell_NotifyIconW(NIM_MODIFY, &nid) != FALSE;
    trayShown_ = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    if (!trayShown_) std::fprintf(stderr, "[platform] tray icon unavailable\n");
    return trayShown_;
  }

  void hideTray() override {
    if (!trayShown_) return;
    NOTIFYICONDATAW nid = makeNid();
    Shell_NotifyIconW(NIM_DELETE, &nid);
    trayShown_ = false;
  }

  void setTrayTooltip(const std::string& tooltip) override {
    if (tooltip == tooltip_) return;
    tooltip_ = tooltip;
    if (!trayShown_) return;
    NOTIFYICONDATAW nid = makeNid();
    nid.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &nid);
  }

  void setHotkeyBindings(const wimanp::Hotkey* bindings) override {
    for (int i = 0; i < wimanp::kHotkeyCount; ++i) bindings_[i] = bindings[i];
  }

  bool hotkeyActive(int action) const override {
    return std::find(registered_.begin(), registered_.end(), kFirstCustomId + action) != registered_.end();
  }

  void setGlobalHotkeys(bool mediaKeys, bool extraHotkeys) override {
    unregisterHotkeys();
    pending_.clear();
    defs_.assign(std::begin(kMediaKeys), std::end(kMediaKeys));
    for (int i = 0; i < wimanp::kHotkeyCount; ++i) {
      const wimanp::Hotkey& b = bindings_[i];
      const UINT vk = wimanp::hotkeyValid(b) ? vkForKey(b.key) : 0;
      if (!vk) continue;
      UINT mods = MOD_NOREPEAT;
      if (b.mods & wimanp::kHotkeyCtrl) mods |= MOD_CONTROL;
      if (b.mods & wimanp::kHotkeyAlt) mods |= MOD_ALT;
      if (b.mods & wimanp::kHotkeyShift) mods |= MOD_SHIFT;
      if (b.mods & wimanp::kHotkeyWin) mods |= MOD_WIN;
      defs_.push_back({kFirstCustomId + i, mods, vk, kCustomCommands[i], false, wimanp::hotkeyToString(b)});
    }
    if (!ipcWnd_) return;
    for (auto& h : defs_) {
      if (h.media ? !mediaKeys : !extraHotkeys) continue;
      if (RegisterHotKey(ipcWnd_, h.id, h.mods, h.vk)) {
        registered_.push_back(h.id);
        std::fprintf(stderr, "[platform] global key %s registered\n", h.name.c_str());
      } else {
        pending_.push_back(h.id);
        std::fprintf(stderr, "[platform] global key %s is in use by another program; will retry\n", h.name.c_str());
      }
    }
    lastRetry_ = GetTickCount64();
  }

  void poll() override {
    // Keys held by another program (e.g. a browser or media app) are retried every few seconds.
    if (pending_.empty() || GetTickCount64() - lastRetry_ < 5000) return;
    lastRetry_ = GetTickCount64();
    for (auto it = pending_.begin(); it != pending_.end();) {
      const HotkeyDef* h = nullptr;
      for (auto& d : defs_)
        if (d.id == *it) h = &d;
      if (h && RegisterHotKey(ipcWnd_, h->id, h->mods, h->vk)) {
        registered_.push_back(h->id);
        std::fprintf(stderr, "[platform] global key %s registered\n", h->name.c_str());
        it = pending_.erase(it);
      } else {
        ++it;
      }
    }
  }

  std::vector<Command> takeCommands() override {
    std::vector<Command> c;
    c.swap(commands_);
    return c;
  }
  std::vector<OpenRequest> takeOpenRequests() override {
    std::vector<OpenRequest> r;
    r.swap(requests_);
    return r;
  }

  bool shellIntegrationSupported() const override { return true; }

  bool shellIntegrationRegistered() override {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, (L"Software\\Classes\\" + std::wstring(kProgId)).c_str(), 0, KEY_READ, &k) != ERROR_SUCCESS)
      return false;
    RegCloseKey(k);
    return true;
  }

  bool registerShellIntegration(std::string& message) override {
    wchar_t exeBuf[MAX_PATH * 2];
    DWORD len = GetModuleFileNameW(nullptr, exeBuf, (DWORD)(sizeof(exeBuf) / sizeof(exeBuf[0])));
    if (!len) {
      message = "cannot determine program path";
      return false;
    }
    std::wstring exe(exeBuf, len);
    std::wstring q = L"\"" + exe + L"\"";
    std::wstring playCmd = q + L" \"%1\"";
    std::wstring enqCmd = q + L" --enqueue \"%1\"";
    const std::wstring classes = L"Software\\Classes\\";
    HKEY H = HKEY_CURRENT_USER;
    bool ok = true;

    // ProgIDs used for file associations (double-click plays).
    auto addProgId = [&](const wchar_t* id, const wchar_t* desc) {
      std::wstring prog = classes + id;
      ok &= setString(H, prog, nullptr, desc);
      ok &= setString(H, prog + L"\\DefaultIcon", nullptr, q + L",0");
      ok &= setString(H, prog + L"\\shell", nullptr, L"open");
      ok &= setString(H, prog + L"\\shell\\open\\command", nullptr, playCmd);
    };
    addProgId(kProgId, L"WimAnp audio file");
    addProgId(kPlaylistProgId, L"WimAnp playlist");

    // "Open with" entry.
    std::wstring app = classes + L"Applications\\wimanp.exe";
    ok &= setString(H, app, L"FriendlyAppName", L"WimAnp");
    ok &= setString(H, app + L"\\shell\\open\\command", nullptr, playCmd);

    // Registered application, so WimAnp is listed in Settings > Default apps.
    std::wstring caps = kCapabilitiesKey;
    ok &= setString(H, caps, L"ApplicationName", L"WimAnp");
    ok &= setString(H, caps, L"ApplicationDescription", L"WimAnp music player");
    ok &= setString(H, L"Software\\RegisteredApplications", L"WimAnp", caps);

    auto addVerbs = [&](const std::wstring& shellKey) {
      ok &= setString(H, shellKey + L"\\WimAnp.Play", nullptr, L"Play in WimAnp");
      ok &= setString(H, shellKey + L"\\WimAnp.Play", L"Icon", q);
      ok &= setString(H, shellKey + L"\\WimAnp.Play\\command", nullptr, playCmd);
      ok &= setString(H, shellKey + L"\\WimAnp.Enqueue", nullptr, L"Enqueue in WimAnp");
      ok &= setString(H, shellKey + L"\\WimAnp.Enqueue", L"Icon", q);
      ok &= setString(H, shellKey + L"\\WimAnp.Enqueue\\command", nullptr, enqCmd);
    };

    for (auto& t : shellTypes()) {
      std::wstring extKey = classes + t.ext;
      ok &= setEmptyNone(H, extKey + L"\\OpenWithProgids", t.progId);
      ok &= setEmptyNone(H, app + L"\\SupportedTypes", t.ext.c_str());
      ok &= setString(H, caps + L"\\FileAssociations", t.ext.c_str(), t.progId);
      std::wstring current;
      bool hasCurrent = getString(H, extKey, nullptr, current);
      if (!hasCurrent || current != t.progId) {
        if (hasCurrent && !current.empty() && current != kProgId && current != kPlaylistProgId)
          setString(H, extKey, kBackupValue, current);
        ok &= setString(H, extKey, nullptr, t.progId);
      }
      addVerbs(classes + L"SystemFileAssociations\\" + t.ext + L"\\shell");
    }
    addVerbs(classes + L"Directory\\shell");

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    // A default the user picked earlier (UserChoice) is protected by Windows and cannot be
    // changed by an application; open Default apps so the user can choose WimAnp there.
    ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps?registeredAppUser=WimAnp", nullptr, nullptr,
                  SW_SHOWNORMAL);
    message = ok ? "registered" : "registered with errors";
    return ok;
  }

  bool unregisterShellIntegration(std::string& message) override {
    const std::wstring classes = L"Software\\Classes\\";
    HKEY H = HKEY_CURRENT_USER;
    deleteTree(H, classes + kProgId);
    deleteTree(H, classes + kPlaylistProgId);
    deleteTree(H, classes + L"Applications\\wimanp.exe");
    deleteValue(H, L"Software\\RegisteredApplications", L"WimAnp");
    deleteTree(H, L"Software\\WimAnp");
    auto removeVerbs = [&](const std::wstring& shellKey) {
      deleteTree(H, shellKey + L"\\WimAnp.Play");
      deleteTree(H, shellKey + L"\\WimAnp.Enqueue");
    };
    for (auto& t : shellTypes()) {
      std::wstring extKey = classes + t.ext;
      deleteValue(H, extKey + L"\\OpenWithProgids", t.progId);
      deleteIfEmpty(H, extKey + L"\\OpenWithProgids");
      std::wstring current, backup;
      if (getString(H, extKey, nullptr, current) && (current == kProgId || current == kPlaylistProgId)) {
        if (getString(H, extKey, kBackupValue, backup))
          setString(H, extKey, nullptr, backup);
        else
          deleteValue(H, extKey, nullptr);
      }
      deleteValue(H, extKey, kBackupValue);
      deleteIfEmpty(H, extKey);
      std::wstring sfa = classes + L"SystemFileAssociations\\" + t.ext;
      removeVerbs(sfa + L"\\shell");
      deleteIfEmpty(H, sfa + L"\\shell");
      deleteIfEmpty(H, sfa);
    }
    removeVerbs(classes + L"Directory\\shell");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    message = "unregistered";
    return true;
  }

  std::vector<std::string> fontDirectories() override {
    std::vector<std::string> dirs;
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Fonts, 0, nullptr, &p))) dirs.push_back(narrow(p));
    CoTaskMemFree(p);
    p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p)))
      dirs.push_back(narrow(p) + "\\Microsoft\\Windows\\Fonts");
    CoTaskMemFree(p);
    return dirs;
  }

 private:
  NOTIFYICONDATAW makeNid() {
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = ipcWnd_;
    nid.uID = kTrayId;
    nid.uCallbackMessage = kTrayMsg;
    nid.hIcon = trayIcon_;
    std::wstring tip = widen(tooltip_);
    if (tip.size() > 127) tip.resize(127);
    std::copy(tip.begin(), tip.end(), nid.szTip);
    nid.szTip[tip.size()] = 0;
    return nid;
  }

  void createIpcWindow() {
    if (ipcWnd_) return;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &WinPlatform::wndProc;
    wc.hInstance = inst;
    wc.lpszClassName = kIpcClass;
    RegisterClassExW(&wc);
    // A hidden top-level window (not message-only) so it can own the tray menu.
    ipcWnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, kIpcClass, L"WimAnp", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    if (!ipcWnd_) return;
    SetWindowLongPtrW(ipcWnd_, GWLP_USERDATA, (LONG_PTR)this);
    ChangeWindowMessageFilterEx(ipcWnd_, WM_COPYDATA, MSGFLT_ALLOW, nullptr);
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");
    trayIcon_ = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                  GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
  }

  void unregisterHotkeys() {
    for (int id : registered_) UnregisterHotKey(ipcWnd_, id);
    registered_.clear();
  }

  void showTrayMenu() {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, kMenuPlayPause, L"Play / Pause");
    AppendMenuW(m, MF_STRING, kMenuStop, L"Stop");
    AppendMenuW(m, MF_STRING, kMenuPrev, L"Previous");
    AppendMenuW(m, MF_STRING, kMenuNext, L"Next");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, kMenuRestore, L"Show WimAnp");
    AppendMenuW(m, MF_STRING, kMenuExit, L"Exit");
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(ipcWnd_);
    int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, ipcWnd_, nullptr);
    PostMessageW(ipcWnd_, WM_NULL, 0, 0);
    DestroyMenu(m);
    switch (id) {
      case kMenuPlayPause: commands_.push_back(Command::PlayPause); break;
      case kMenuStop: commands_.push_back(Command::Stop); break;
      case kMenuPrev: commands_.push_back(Command::Previous); break;
      case kMenuNext: commands_.push_back(Command::Next); break;
      case kMenuRestore: commands_.push_back(Command::Restore); break;
      case kMenuExit: commands_.push_back(Command::Exit); break;
      default: break;
    }
  }

  void onCopyData(const COPYDATASTRUCT* cds) {
    if (!cds || cds->dwData != kCopyDataMagic || !cds->lpData) return;
    std::string s((const char*)cds->lpData, cds->cbData);
    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos < s.size()) {
      size_t nl = s.find('\n', pos);
      if (nl == std::string::npos) nl = s.size();
      lines.push_back(s.substr(pos, nl - pos));
      pos = nl + 1;
    }
    if (lines.size() < 2 || lines[0] != "WimAnp") return;
    OpenRequest req;
    req.enqueue = lines[1] == "enqueue";
    for (size_t i = 2; i < lines.size(); ++i)
      if (!lines[i].empty()) req.paths.push_back(lines[i]);
    requests_.push_back(std::move(req));
  }

  static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = (WinPlatform*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (self) {
      if (msg == WM_COPYDATA) {
        self->onCopyData((const COPYDATASTRUCT*)lp);
        return TRUE;
      }
      if (msg == WM_HOTKEY) {
        for (auto& h : self->defs_)
          if (h.id == (int)wp) self->commands_.push_back(h.cmd);
        return 0;
      }
      if (msg == kTrayMsg) {
        UINT ev = LOWORD(lp);
        if (ev == WM_LBUTTONUP || ev == WM_LBUTTONDBLCLK) self->commands_.push_back(Command::Restore);
        else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) self->showTrayMenu();
        return 0;
      }
      if (msg == self->taskbarCreatedMsg_ && self->taskbarCreatedMsg_ && self->trayShown_) {
        self->trayShown_ = false;
        self->showTray(self->tooltip_);
        return 0;
      }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
  }

  HANDLE mutex_ = nullptr;
  HWND ipcWnd_ = nullptr;
  HWND mainWnd_ = nullptr;
  SDL_Window* window_ = nullptr;
  HICON trayIcon_ = nullptr;
  bool trayShown_ = false;
  UINT taskbarCreatedMsg_ = 0;
  std::string tooltip_ = "WimAnp";
  std::vector<HotkeyDef> defs_;  // media keys plus the configured hotkeys
  wimanp::Hotkey bindings_[wimanp::kHotkeyCount];
  std::vector<int> registered_;
  std::vector<int> pending_;  // hotkeys that failed to register (retried)
  ULONGLONG lastRetry_ = 0;
  std::vector<Command> commands_;
  std::vector<OpenRequest> requests_;
};

}  // namespace

std::unique_ptr<Platform> createPlatform() { return std::make_unique<WinPlatform>(); }

}  // namespace platform
