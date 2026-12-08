# manifest_check: tssm.exe carries dist/pc/tssm.manifest's activeCodePage
# (CMakeLists.txt, "tssm.exe's manifest"). The unit-test programs are built
# without the manifest, so none of them would notice it gone; without it an
# accented game or save folder names a file that is not there again.
#   cmake -DEXE=<tssm.exe> -P manifest_check.cmake
# The embedded manifest is plain XML in the exe's resources.
if(NOT EXISTS "${EXE}")
  message(FATAL_ERROR "manifest_check: no program at '${EXE}'")
endif()
file(STRINGS "${EXE}" found REGEX "<activeCodePage[^>]*>UTF-8</activeCodePage>")
if(NOT found)
  message(FATAL_ERROR "manifest_check: ${EXE} has no activeCodePage UTF-8 in its manifest")
endif()
message(STATUS "manifest_check: ${EXE} asks for UTF-8 as its code page")
