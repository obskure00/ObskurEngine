cmake_minimum_required(VERSION 3.28)

project(ObskurEngine
    VERSION 0.0.1
    DESCRIPTION "2D pixel-art action RPG engine with a 2:1 isometric projection"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

option(OBSKUR_WARNINGS_AS_ERRORS "Treat compiler warnings in engine code as errors" OFF)
option(OBSKUR_BUILD_APPS "Build the sandbox and demo applications" ON)
option(OBSKUR_BUILD_TESTS "Build the doctest suites and register them with CTest" ON)
option(OBSKUR_EDITOR "Build the development editor and ImGui overlay (dev presets)" OFF)
option(OBSKUR_SCRIPTING "Build the Lua scripting runtime (Lua 5.4 + sol2, ARCHITECTURE.md §14)" ON)
option(OBSKUR_SANITIZERS "Build everything with ASan + UBSan (asan presets; GCC/Clang only)" OFF)
option(OBSKUR_TRACY "Enable local Tracy capture in an editor build" OFF)
if(OBSKUR_TRACY AND NOT OBSKUR_EDITOR)
    message(FATAL_ERROR "OBSKUR_TRACY requires OBSKUR_EDITOR. Use a separate dev build directory.")
endif()

# MinGW-w64: link libgcc, libstdc++ and winpthread statically, so the programs run outside the
# MSYS2 shell and a packaged game ships without GCC runtime DLLs (ARCHITECTURE.md §16.4).
if(MINGW)
    add_link_options(-static)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(Warnings)
include(Sanitizers) # before Dependencies, so fetched libraries are instrumented too
include(Dependencies)
include(ObskurGame) # obskur_add_game_player: game projects with a native module

add_subdirectory(third_party/glad)
add_subdirectory(third_party/inkcpp)
if(OBSKUR_EDITOR)
    add_subdirectory(third_party/imgui)
endif()
if(OBSKUR_SCRIPTING)
    add_subdirectory(third_party/lua)
endif()
add_subdirectory(engine)

# Tools: obskur_devart (placeholder art). Its generator library is also used by the demos and the
# unit tests, so it is always configured; the executable follows OBSKUR_BUILD_APPS.
add_subdirectory(tools/devart)
# obskur_cook (content pipeline): its library is linked by the unit tests too.
add_subdirectory(tools/cook)

if(OBSKUR_BUILD_APPS)
    add_subdirectory(apps/sandbox)
    add_subdirectory(apps/demos/demo_m1)
    add_subdirectory(apps/demos/demo_m2)
    add_subdirectory(apps/demos/demo_m3)
    add_subdirectory(apps/demos/demo_m4)
    add_subdirectory(apps/demos/demo_m5)
    add_subdirectory(apps/demos/demo_m6)
    add_subdirectory(apps/demos/demo_m7)
    add_subdirectory(apps/demos/demo_m8)
    add_subdirectory(apps/demos/demo_m9)
    add_subdirectory(apps/demos/demo_m10)
    add_subdirectory(apps/demos/demo_m11)
    add_subdirectory(apps/demos/demo_m12)
    add_subdirectory(apps/demos/demo_m13)
    add_subdirectory(apps/player)
    # The sample projects that CI runs in the player (M11.1), one with a native module.
    add_subdirectory(tests/projects)
endif()

if(OBSKUR_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
