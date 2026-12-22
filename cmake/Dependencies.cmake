# Every third-party dependency, pinned to an exact tag (ARCHITECTURE.md §5.1, §16.1).
# Upgrade deliberately: change the tag here and nowhere else.
#
# To use system or vcpkg packages instead of fetching, configure with
#   -DFETCHCONTENT_TRY_FIND_PACKAGE_MODE=ALWAYS

include(FetchContent)

set(FETCHCONTENT_QUIET ON)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build dependencies as static libraries" FORCE)

# --- SDL3: window, GL context, input, timing (D2) ---------------------------
set(SDL_SHARED        OFF CACHE BOOL "" FORCE)
set(SDL_STATIC        ON  CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY  OFF CACHE BOOL "" FORCE)
set(SDL_TESTS         OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES      OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL       OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG        release-3.4.22
    GIT_SHALLOW    TRUE
    SYSTEM)

# --- GLM: vector maths, header-only ----------------------------------------
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_TESTS   OFF CACHE BOOL "" FORCE)
set(GLM_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG        1.0.3
    GIT_SHALLOW    TRUE
    SYSTEM)

# --- EnTT: entity-component system (D7), header-only -----------------------
FetchContent_Declare(EnTT
    GIT_REPOSITORY https://github.com/skypjack/entt.git
    GIT_TAG        v4.0.0
    GIT_SHALLOW    TRUE
    SYSTEM)

# --- Box2D: xy collision and dynamics (D8) ---------------------------------
set(BOX2D_SAMPLES    OFF CACHE BOOL "" FORCE)
set(BOX2D_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(BOX2D_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(BOX2D_DOCS       OFF CACHE BOOL "" FORCE)
FetchContent_Declare(box2d
    GIT_REPOSITORY https://github.com/erincatto/box2d.git
    GIT_TAG        v3.2.0
    PATCH_COMMAND  "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_LIST_DIR}/Box2DSnapshot.cmake"
    GIT_SHALLOW    TRUE
    SYSTEM)

# --- nlohmann/json: binding files now; Tiled, Aseprite, prefabs and saves later, header-only ---
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install    OFF CACHE BOOL "" FORCE)
FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.12.0
    GIT_SHALLOW    TRUE
    SYSTEM)

# --- doctest: unit-test runner (D14), header-only ----------------------------
set(DOCTEST_WITH_TESTS              OFF CACHE BOOL "" FORCE)
set(DOCTEST_WITH_MAIN_IN_STATIC_LIB OFF CACHE BOOL "" FORCE)
set(DOCTEST_NO_INSTALL              ON  CACHE BOOL "" FORCE)
FetchContent_Declare(doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG        v2.5.3
    GIT_SHALLOW    TRUE
    SYSTEM)

# --- stb: PNG load and save (stb_image, stb_image_write), header-only ------------
# stb has no release tags, so it is pinned to a commit: stb_image 2.34, stb_image_write 1.19.
# The repository has no CMake project; obskur_stb below exposes its headers.
FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        21866938dc8288aec83f31bb02e655a0d3847cd7 # 2026-12-11
    SYSTEM)

# --- miniaudio: mixer, buses, spatial audio, streaming, decoders (D11) ------------------------
# Its own CMake project is skipped (SOURCE_SUBDIR names no CMakeLists); engine/src/audio builds
# miniaudio.c with stb_vorbis for OGG as obskur_miniaudio.
FetchContent_Declare(miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG        0.11.26
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  no-cmake
    SYSTEM)

FetchContent_MakeAvailable(SDL3 glm EnTT box2d nlohmann_json stb miniaudio)

# SYSTEM include directory, so stb's own code is compiled without the engine's warning flags.
add_library(obskur_stb INTERFACE)
target_include_directories(obskur_stb SYSTEM INTERFACE "${stb_SOURCE_DIR}")

if(OBSKUR_BUILD_TESTS)
    FetchContent_MakeAvailable(doctest)
endif()

# --- Lua 5.4 and sol2: scripting (§14, D13), with OBSKUR_SCRIPTING -----------------------------
# Lua has no CMake project: third_party/lua builds its C sources as obskur_lua. sol2 is
# header-only; its CMake project is skipped too.
if(OBSKUR_SCRIPTING)
    FetchContent_Declare(lua
        GIT_REPOSITORY https://github.com/lua/lua.git
        GIT_TAG        v5.4.9
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  no-cmake
        SYSTEM)
    FetchContent_Declare(sol2
        GIT_REPOSITORY https://github.com/ThePhD/sol2.git
        GIT_TAG        v3.5.0
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  no-cmake
        SYSTEM)
    FetchContent_MakeAvailable(lua sol2)
endif()

# --- inkcpp: the Ink dialogue runtime (§15.8, D18) ------------------------------------------
# Its CMake project is skipped: third_party/inkcpp builds the runtime and the JSON compiler as
# obskur_inkcpp.
FetchContent_Declare(inkcpp
    GIT_REPOSITORY https://github.com/JBenda/inkcpp.git
    GIT_TAG        v0.1.12
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  no-cmake
    SYSTEM)
FetchContent_MakeAvailable(inkcpp)

# --- Dear ImGui (docking branch): editor and debug overlay (D10), dev builds only -----------
# Fetched only with OBSKUR_EDITOR, so release builds never see it. ImGui has no CMake project;
# third_party/imgui builds it as obskur_imgui with the SDL3 + OpenGL3 backends.
if(OBSKUR_EDITOR)
    FetchContent_Declare(imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG        v1.93.1-docking
        GIT_SHALLOW    TRUE
        SYSTEM)
    FetchContent_MakeAvailable(imgui)
endif()

# Tracy 0.15.1. Only opted-in developer builds download or link the client.
if(OBSKUR_TRACY)
    set(TRACY_ENABLE ON)
    set(TRACY_STATIC ON)
    set(TRACY_ON_DEMAND ON)
    set(TRACY_ONLY_LOCALHOST ON)
    set(TRACY_NO_BROADCAST ON)
    set(TRACY_NO_CODE_TRANSFER ON)
    set(TRACY_NO_SYSTEM_TRACING ON)
    set(TRACY_NO_SAMPLING ON)
    set(TRACY_NO_CALLSTACK ON)
    set(TRACY_NO_CRASH_HANDLER ON)
    FetchContent_Declare(tracy
        URL https://codeload.github.com/wolfpld/tracy/tar.gz/460c346d4ffae20469ce628e102ba13aace947e7
        URL_HASH SHA256=ebe6a96106196a3e1fe7ebb0454ed80fb9bdf25d8745ee5d351d81a07c757323
        SYSTEM EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(tracy)
endif()
