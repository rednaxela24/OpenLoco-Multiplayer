# TODO: look into using FetchContent's FIND_PACKAGE_ARGS when next increasing CMake version
find_package(yaml-cpp QUIET)
if ( NOT yaml-cpp_FOUND )
    ## yaml-cpp
    # Get rid of yaml uninstall target
    add_library(uninstall INTERFACE)
    set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "")
    set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "")
    set(YAML_CPP_BUILD_CONTRIB OFF CACHE BOOL "")
    set(YAML_BUILD_SHARED_LIBS OFF CACHE BOOL "")
    set(YAML_CPP_INSTALL OFF CACHE BOOL "")
    set(YAML_CPP_FORMAT_SOURCE OFF CACHE BOOL "")

    FetchContent_Declare(
        yaml-cpp
        GIT_REPOSITORY      https://github.com/jbeder/yaml-cpp
        GIT_TAG             c2680200486572baf8221ba052ef50b58ecd816e # 0.8.0 + cmake fix patch 
    )
    FetchContent_MakeAvailable(yaml-cpp)

    # Group all the ThirdParty items under a ThirdParty folder in IDEs
    set_target_properties(yaml-cpp PROPERTIES FOLDER "ThirdParty")
else()
    if (NOT TARGET yaml-cpp::yaml-cpp)
        # Some system versions of yaml-cpp don't have the proper target
        # so we are defining it so we can follow yaml-cpp's conventions
        add_library(yaml-cpp::yaml-cpp ALIAS yaml-cpp)
    endif()
endif()

if (${OPENLOCO_BUILD_TESTS})
    find_package(GTest REQUIRED)
endif()

find_package(SDL3 REQUIRED CONFIG)

find_package(PNG REQUIRED)
find_package(ZLIB REQUIRED) # Dependency of PNG not really required but vcpkg not mapping static png dependencies
if (NOT APPLE AND NOT MSVC)
    find_package(OpenAL CONFIG)
    if (OpenAL_FOUND)
        set(OPENAL_LIBRARIES OpenAL::OpenAL)
    else()
        pkg_check_modules(OPENAL REQUIRED openal)
    endif()
else()
    # Multiplayer edition: OpenAL Soft (LGPL) as OpenAL32.dll instead of linked into the exe,
    # so a player can swap it. Built with the triplet cmake/vcpkg-triplets/x64-windows-openal
    # into <build>/vcpkg_openal (see docs/ENTWICKLER.md). Without
    # that folder the build falls back to the static library of the main triplet.
    set(OPENLOCO_OPENAL_DLL_ROOT "${CMAKE_BINARY_DIR}/vcpkg_openal/x64-windows-openal")
    if (MSVC AND EXISTS "${OPENLOCO_OPENAL_DLL_ROOT}/share/openal-soft/OpenALConfig.cmake")
        # OpenAL_DIR is cached from earlier runs and would win over PATHS, so force it.
        set(OpenAL_DIR "${OPENLOCO_OPENAL_DLL_ROOT}/share/openal-soft" CACHE PATH "OpenAL config (DLL build)" FORCE)
        find_package(OpenAL CONFIG REQUIRED)
        set(OPENLOCO_OPENAL_DLL "${OPENLOCO_OPENAL_DLL_ROOT}/$<$<CONFIG:Debug>:debug/>bin/OpenAL32.dll")
        message(STATUS "OpenAL: DLL from ${OPENLOCO_OPENAL_DLL_ROOT}")
    else()
        find_package(OpenAL CONFIG REQUIRED)
    endif()
    set(OPENAL_LIBRARIES OpenAL::OpenAL)
endif()

# breakpad is also required
#if (MSVC)
#    find_package(unofficial-breakpad CONFIG REQUIRED)
#    set(BREAKPAD_LIBRARIES unofficial::breakpad::libbreakpad unofficial::breakpad::libbreakpad_client)
#endif()

find_package(fmt QUIET)
if ( NOT fmt_FOUND )	
    ## fmt	
    FetchContent_Declare(	
        fmt	
        GIT_REPOSITORY      https://github.com/fmtlib/fmt	
        GIT_TAG             11.1.4	
        GIT_SHALLOW         ON	
    )	
    FetchContent_MakeAvailable(fmt)	

    # Group all the ThirdParty items under a ThirdParty folder in IDEs	
    set_target_properties(fmt PROPERTIES FOLDER "ThirdParty")	
endif()

find_package(sfl QUIET)
if ( NOT sfl_FOUND )
    ## sfl
    FetchContent_Declare(
        sfl
        GIT_REPOSITORY      https://github.com/slavenf/sfl-library
        GIT_TAG             2.2.0
        GIT_SHALLOW         ON
        EXCLUDE_FROM_ALL
    )
    FetchContent_MakeAvailable(sfl)
endif()

if (HAS_LIBSTDCPP)
    find_package(TBB)
    if (NOT TBB_FOUND )
        message(WARNING "TBB could not be found but using libstdc++ multithreding may be broken")
    endif()
endif()
