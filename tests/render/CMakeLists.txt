# obskur_render_tests: golden-image tests (ARCHITECTURE.md §18.2). Each test opens a hidden SDL
# window with a GL 3.3 core context, drives it with Engine::step(n), reads the frame back and
# compares it with a committed PNG in goldens/.
#
# They need a display and OpenGL 3.3, so CTest registers them with the label "render" and the
# default test presets leave them out. Run them with a *-render test preset; on headless Linux:
#   LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a ctest --preset linux-gcc-release-render
# Update the goldens after an intended change, then review and commit the PNGs:
#   OBSKUR_UPDATE_GOLDENS=1 ctest --preset linux-gcc-release-render
# On a failure, <build>/render_out/ holds <name>.actual.png, .expected.png and .diff.png.
add_executable(obskur_render_tests
    main.cpp
    window_test.cpp
    anim_test.cpp
    actor_test.cpp
    layers_test.cpp
    combat_test.cpp
    combat_feedback_test.cpp
    rpg_hud_test.cpp
    inventory_navigation_test.cpp
    live_hud_test.cpp
    assets_test.cpp
    atlas_test.cpp
    batcher_test.cpp
    camera_test.cpp
    devart_test.cpp
    gfx_test.cpp
    heightfield_test.cpp
    golden_test.cpp
    light_sprite_test.cpp
    lighting_test.cpp
    translucent_test.cpp
    normals_test.cpp
    hot_reload_test.cpp
    output_test.cpp
    ui_test.cpp
    transition_test.cpp
    settings_test.cpp
    pick_test.cpp
    inspector_test.cpp
    engine_panels_test.cpp
    day_cycle_test.cpp
    dialogue_test.cpp
    timeline_test.cpp
    quest_test.cpp
    atmosphere_test.cpp
    shaft_backdrop_test.cpp
    bloom_test.cpp
    particles_test.cpp
    palette_fx_test.cpp
    reveal_test.cpp
    water_test.cpp
    weather_test.cpp
    sway_test.cpp
    cover_test.cpp
    debug_view_test.cpp
    depth_test.cpp
    projection_test.cpp
    replay_test.cpp
    terrain_test.cpp
    tiled_test.cpp
    travel_test.cpp
    regions_test.cpp
    crafting_test.cpp
    modules_test.cpp
    segment_test.cpp
    courtyard_test.cpp
    courtyard_review_test.cpp
    river_test.cpp
    world_workspace_test.cpp
    grading_test.cpp
    palette_test.cpp
    shadow_test.cpp
    sun_shadow_test.cpp
    shapes_test.cpp
    overlay_test.cpp
    extract_test.cpp)
if(OBSKUR_EDITOR)
    target_sources(obskur_render_tests PRIVATE preview_test.cpp)
    if(OBSKUR_SCRIPTING)
        target_sources(obskur_render_tests PRIVATE designer_test.cpp)
    endif()
    if(TARGET obskur_player)
        add_dependencies(obskur_render_tests obskur_player)
        set_source_files_properties(preview_test.cpp PROPERTIES COMPILE_DEFINITIONS OBSKUR_TEST_PLAYER=1)
    endif()
    # Keep ImGui headers and compile definitions local to the panel tests.
    add_library(obskur_panel_tests OBJECT world_panel_test.cpp hud_panel_test.cpp record_panel_test.cpp
        actor_panel_test.cpp quest_panel_test.cpp timeline_panel_test.cpp animation_timeline_test.cpp)
    target_link_libraries(obskur_panel_tests PRIVATE obskur_editor obskur_map_document
        obskur_imgui doctest::doctest)
    target_compile_definitions(obskur_panel_tests PRIVATE OBSKUR_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    obskur_set_warnings(obskur_panel_tests)
    target_sources(obskur_render_tests PRIVATE $<TARGET_OBJECTS:obskur_panel_tests>)
endif()
if(OBSKUR_SCRIPTING)
    target_sources(obskur_render_tests PRIVATE cutscene_test.cpp director_test.cpp slice_test.cpp guardian_test.cpp chapel_test.cpp) # Lua (M10.5)
    target_sources(obskur_render_tests PRIVATE project_test.cpp) # game projects (M11.1)
endif()
# obskur_app, not the obskur facade: the facade brings SDL's main callbacks, and this runner has
# its own main().
target_link_libraries(obskur_render_tests PRIVATE obskur_app obskur_map_document obskur_golden obskur_devart_lib SDL3::SDL3
    doctest::doctest)
target_include_directories(obskur_render_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
# Fixtures (tests/fixtures/) are read from the source tree.
target_compile_definitions(obskur_render_tests PRIVATE OBSKUR_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
obskur_set_warnings(obskur_render_tests)

doctest_discover_tests(obskur_render_tests
    TEST_PREFIX "render/"
    PROPERTIES LABELS render)

# Launch both SDL entry points so that a logged startup failure cannot pass CI as a normal quit.
if(OBSKUR_SCRIPTING AND TARGET obskur_player AND TARGET native_player)
    add_dependencies(obskur_render_tests obskur_player native_player)
    add_test(NAME "render/player startup and exit codes"
        COMMAND "${CMAKE_COMMAND}"
            "-DPLAYER=$<TARGET_FILE:obskur_player>"
            "-DNATIVE=$<TARGET_FILE:native_player>"
            "-DMINIMAL=${PROJECT_SOURCE_DIR}/tests/projects/minimal"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/player_startup.cmake")
    set_tests_properties("render/player startup and exit codes" PROPERTIES LABELS render)
endif()
