// Contents of the About panel. Every line is drawn centred, in this order:
//   icon, text logo (kName in its place if logo_text.png is missing), version, "by", authors, copyright, blank, GitHub link, blank, licence notice.
// The GitHub line is a clickable link because it starts with https://.
// The version number comes from core/version.h.
#pragma once
#include <string>

#include "core/version.h"

namespace ui::about {

inline const std::string kName = "WimAnp";
inline const std::string kVersion = "Version " WIMANP_VERSION_STRING;
inline const std::string kBy = "by";
inline const std::string kAuthors = "Creath Carter and Fabl\xC3\xA9 Cinco-Dos";  // "Fablé" (UTF-8)
inline const std::string kCopyright = "Copyright 2026";

inline const std::string kGithubUrl = "https://www.github.com/creathcarter/wimanp";

// Licence notice (GNU GPL, version 3 or later, standard short form).
inline const std::string kLicenseNotice =
    "This program is free software: you can redistribute it and/or modify it under the terms of the "
    "GNU General Public License as published by the Free Software Foundation, either version 3 of the "
    "License, or (at your option) any later version. This program is distributed in the hope that it "
    "will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or "
    "FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.";

}  // namespace ui::about
