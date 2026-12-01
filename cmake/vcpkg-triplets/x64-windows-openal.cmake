# Multiplayer edition: OpenAL Soft as a DLL with the static C runtime.
#
# OpenAL Soft is LGPL. Linked statically into OpenLoco.exe, a player could not swap it for
# another build, which the LGPL asks for when the program is passed on without its sources.
# As OpenAL32.dll it can be swapped. The static CRT keeps the DLL free of the Visual C++
# redistributable, just like the exe. Everything else stays in x64-windows-static.
#
# Install (from <repository>\build\windows, see docs/ENTWICKLER.md):
#   _deps\vcpkg-src\vcpkg.exe install openal-soft:x64-windows-openal --classic
#       --overlay-triplets=..\..\cmake\vcpkg-triplets --x-install-root=vcpkg_openal
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE static)
# Only OpenAL itself is a DLL. Its own dependencies (fmt) are linked into it, so
# OpenAL32.dll is the one extra file next to the exe.
set(VCPKG_LIBRARY_LINKAGE static)
if(PORT STREQUAL "openal-soft")
    set(VCPKG_LIBRARY_LINKAGE dynamic)
endif()
