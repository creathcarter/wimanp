// The application version, defined once. Plain preprocessor only: this file is included
// by C++ sources and by res/wimanp.rc, and CMakeLists.txt reads the two numbers from it.
#pragma once

#define WIMANP_VERSION_MAJOR 0
#define WIMANP_VERSION_MINOR 2

#define WIMANP_STR2(x) #x
#define WIMANP_STR(x) WIMANP_STR2(x)
// "0.2": shown in the About panel, the exe's file properties and the HTTP user agent.
#define WIMANP_VERSION_STRING WIMANP_STR(WIMANP_VERSION_MAJOR) "." WIMANP_STR(WIMANP_VERSION_MINOR)
