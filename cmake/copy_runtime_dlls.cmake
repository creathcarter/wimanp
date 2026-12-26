# Copies every non-system DLL that EXE depends on (recursively) into DEST.
if(POLICY CMP0207)
  cmake_policy(SET CMP0207 NEW)
endif()
# Invoked as a post-build step: cmake -DEXE=... -DDEST=... -DSEARCH_DIR=... -DOBJDUMP=... -P this_file
set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM "windows+pe")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL "objdump")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${OBJDUMP}")

file(GET_RUNTIME_DEPENDENCIES
  EXECUTABLES "${EXE}"
  RESOLVED_DEPENDENCIES_VAR deps
  UNRESOLVED_DEPENDENCIES_VAR unresolved
  DIRECTORIES "${SEARCH_DIR}"
  PRE_EXCLUDE_REGEXES "^api-ms-.*" "^ext-ms-.*"
  POST_EXCLUDE_REGEXES ".*[/\\\\][Ss]ystem32[/\\\\].*" ".*[/\\\\][Ww]indows[/\\\\].*"
)
set(count 0)
foreach(dll IN LISTS deps)
  file(COPY "${dll}" DESTINATION "${DEST}")
  math(EXPR count "${count} + 1")
endforeach()
message(STATUS "WimAnp: copied ${count} runtime DLLs to ${DEST}")
