# Fast native static x64 triplet (no /GL or /LTCG) used when SNOW_DISABLE_LTCG=1.
# Keeps /O2, /Gw, /Gy, /OPT:REF, and /OPT:ICF for full runtime speed and dead-code stripping
# while avoiding whole-program bitcode re-optimization during link.
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE static)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_BUILD_TYPE release)
string(APPEND VCPKG_C_FLAGS_RELEASE " /O2 /GL- /Gw /Gy")
string(APPEND VCPKG_CXX_FLAGS_RELEASE " /O2 /GL- /Gw /Gy")
string(APPEND VCPKG_LINKER_FLAGS_RELEASE " /OPT:REF /OPT:ICF")
set(VCPKG_PROVIDED_FORTRAN ON)
include("${CMAKE_CURRENT_LIST_DIR}/../vcpkg-windows-triplet-environment.cmake")
