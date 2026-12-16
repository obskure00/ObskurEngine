# Game projects with a native module (ARCHITECTURE.md §16.2, roadmap M11.1).
#
#   obskur_add_game_player(<target>
#       PROJECT <project folder>       # the folder with game.json; the player's default project
#       SOURCES <file>...              # the module's C++ (usually <project>/native/*.cpp)
#       [ENTRY <function>])            # its entry function, default obskur_game_module
#
# makes <target>, a player executable with the module linked in. The entry function has the
# signature `void obskur_game_module(obskur::GameModule&)` and registers the module's components,
# systems and Lua bindings.

set(OBSKUR_GAME_MAIN_TEMPLATE "${CMAKE_CURRENT_LIST_DIR}/../apps/player/module_main.cpp.in")

function(obskur_add_game_player target)
    cmake_parse_arguments(GAME "" "PROJECT;ENTRY" "SOURCES" ${ARGN})
    if(NOT GAME_PROJECT)
        message(FATAL_ERROR "obskur_add_game_player(${target}): PROJECT is required")
    endif()
    if(NOT GAME_ENTRY)
        set(GAME_ENTRY obskur_game_module)
    endif()
    get_filename_component(OBSKUR_GAME_PROJECT "${GAME_PROJECT}" ABSOLUTE)
    set(OBSKUR_GAME_ENTRY "${GAME_ENTRY}")
    set(main "${CMAKE_CURRENT_BINARY_DIR}/${target}_main.cpp")
    configure_file("${OBSKUR_GAME_MAIN_TEMPLATE}" "${main}" @ONLY)
    add_executable(${target} "${main}" ${GAME_SOURCES})
    target_link_libraries(${target} PRIVATE obskur)
    target_compile_definitions(${target} PRIVATE
        OBSKUR_ENGINE_ASSETS="${PROJECT_SOURCE_DIR}/assets")
    obskur_set_warnings(${target})
endfunction()
