// Contents of the About panel. Every line is drawn centred, in this order:
//   icon, text logo (kName in its place if logo_text.png is missing), "by", authors, copyright, blank, GitHub link, blank, licence notice.
// Replace kGithubUrl with the real address when it is known; the line becomes a
// clickable link as soon as it starts with http:// or https://.
#pragma once
#include <string>

namespace ui::about {

inline const std::string kName = "WimAnp";
inline const std::string kBy = "by";
inline const std::string kAuthors = "Creath Carter and Fabl\xC3\xA9 Cinco-Dos";  // "Fablé" (UTF-8)
inline const std::string kCopyright = "Copyright 2026";

// PLACEHOLDER: project URL not supplied yet.
inline const std::string kGithubUrl = "(github link)";

// Licence notice (GNU GPL, version 3 or later, standard short form).
inline const std::string kLicenseNotice =
    "This program is free software: you can redistribute it and/or modify it under the terms of the "
    "GNU General Public License as published by the Free Software Foundation, either version 3 of the "
    "License, or (at your option) any later version. This program is distributed in the hope that it "
    "will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or "
    "FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.";

}  // namespace ui::about
