# Test suites (ARCHITECTURE.md §18.2). Run them with `ctest --preset <preset>`.
include("${doctest_SOURCE_DIR}/scripts/cmake/doctest.cmake")

add_subdirectory(support)
add_subdirectory(unit)
add_subdirectory(render)

# The artist handoff runs on committed sheets. Building the engine needs
# neither Python nor Aseprite.
find_package(Python3 3.10 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME "Silent Chapel asset sources"
        COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/art/chapel/test_brief.py")
    add_test(NAME "Silent Chapel room plans"
        COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/art/chapel/test_trial.py")
    if(OBSKUR_SCRIPTING AND TARGET obskur_cook)
        add_dependencies(obskur_render_tests obskur_cook)
        add_test(NAME "Silent Chapel room playthrough"
            COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/art/chapel/test_trial.py"
                    --play "$<TARGET_FILE:obskur_cook>" "$<TARGET_FILE:obskur_render_tests>")
        set_tests_properties("Silent Chapel room playthrough" PROPERTIES LABELS render)
    endif()
    add_test(NAME "Classic actor handoff"
        COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/art/actors/test_actor.py")
endif()

if(Python3_Interpreter_FOUND AND TARGET obskur_world_scale)
    add_test(NAME "World scale comparison"
        COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/tests/world_scale.py"
                "$<TARGET_FILE:obskur_world_scale>" --test)
    set_tests_properties("World scale comparison" PROPERTIES LABELS render)
endif()

if(Python3_Interpreter_FOUND AND TARGET obskur_travel_endurance)
    add_test(NAME "Travel endurance"
        COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/tests/travel_endurance.py"
                "$<TARGET_FILE:obskur_travel_endurance>" --test)
    set_tests_properties("Travel endurance" PROPERTIES LABELS render)
endif()

if(Python3_Interpreter_FOUND AND OBSKUR_EDITOR AND OBSKUR_SCRIPTING AND TARGET obskur_player)
    add_dependencies(obskur_render_tests obskur_player)
    add_test(NAME "Playtest replay exit status"
        COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/tests/playtest_cli.py"
                "$<TARGET_FILE:obskur_player>")
    set_tests_properties("Playtest replay exit status" PROPERTIES LABELS render)
elseif(Python3_Interpreter_FOUND AND NOT OBSKUR_EDITOR AND TARGET obskur_player)
    add_test(NAME "Player rejects replay without the editor"
        COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/tests/playtest_cli.py"
                "$<TARGET_FILE:obskur_player>" --no-editor)
endif()

if(Python3_Interpreter_FOUND AND UNIX AND TARGET obskur_cook)
    add_test(NAME "Independent cook scratch directories"
        COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/tests/cook_checks.py"
                "$<TARGET_FILE:obskur_cook>")
endif()

if(Python3_Interpreter_FOUND AND OBSKUR_SCRIPTING AND TARGET obskur_player
   AND TARGET obskur_cook AND TARGET native_player)
    add_dependencies(obskur_render_tests obskur_player obskur_cook native_player)
    add_test(NAME "Guide examples for Willow Fen and the native module"
        COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/tests/guide_project.py"
                "$<TARGET_FILE_DIR:obskur_player>" --native "$<TARGET_FILE:native_player>")
    set_tests_properties("Guide examples for Willow Fen and the native module" PROPERTIES LABELS render)
endif()

if(Python3_Interpreter_FOUND AND OBSKUR_SCRIPTING AND TARGET obskur_player)
    add_test(NAME "Profiler startup and capture checks"
        COMMAND Python3::Interpreter -B "${PROJECT_SOURCE_DIR}/tests/profile_cli.py"
                "$<TARGET_FILE:obskur_player>" "$<BOOL:${OBSKUR_TRACY}>")
    set_tests_properties("Profiler startup and capture checks" PROPERTIES LABELS render)
endif()
