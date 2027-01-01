# obskur_tests: headless doctest suite (§18.2). It links the headless modules only
# (core and sim now; ui and rpg once they exist), never platform or render, so it runs on any
# CI machine without a display or a GPU. The gfx shader preprocessor and the render policy (the
# output scale calculation) are GL-free and have their own targets for this reason.
add_executable(obskur_tests
    main.cpp
    editor/map_document_test.cpp
    editor/hud_session_test.cpp
    editor/actor_trial_test.cpp
    editor/quest_flow_test.cpp
    editor/timeline_test.cpp
    ui/hud_content_test.cpp
    editor/geometry_test.cpp
    audio/audio_test.cpp
    audio/soundscape_test.cpp
    ui/ui_test.cpp
    ui/rich_text_test.cpp
    ui/widgets_test.cpp
    core/arena_test.cpp
    core/assert_test.cpp
    core/det_math_test.cpp
    core/frame_stats_test.cpp
    core/job_system_test.cpp
    core/log_test.cpp
    core/loop_test.cpp
    core/color_test.cpp
    core/projection_test.cpp
    core/rng_test.cpp
    core/spsc_queue_test.cpp
    gfx/shader_preprocessor_test.cpp
    render/atlas_packer_test.cpp
    render/block_prop_test.cpp
    render/camera_test.cpp
    render/extract_test.cpp
    render/water_test.cpp
    render/grading_test.cpp
    render/output_scale_test.cpp
    render/physics_debug_test.cpp
    render/pick_test.cpp
    render/quad_test.cpp
    render/terrain_quads_test.cpp
    sim/anim/animator_test.cpp
    sim/anim/composition_test.cpp
    sim/anim/graph_test.cpp
    sim/anim/motion_test.cpp
    sim/anim/saddle_test.cpp
    sim/anim/sprite_sheet_test.cpp
    sim/assets/asset_manager_test.cpp
    sim/assets/image_test.cpp
    sim/assets/palette_test.cpp
    sim/assets/vfs_test.cpp
    sim/input/input_test.cpp
    sim/input/latch_test.cpp
    sim/input/rebind_test.cpp
    sim/input/recording_test.cpp
    sim/physics/body_test.cpp
    sim/physics/height_rules_test.cpp
    sim/physics/triggers_queries_test.cpp
    sim/physics_world_test.cpp
    sim/scene/character_test.cpp
    sim/scene/environment_test.cpp
    sim/scene/zones_test.cpp
    sim/scene/tween_test.cpp
    sim/scene/inspect_test.cpp
    sim/scene/light_test.cpp
    sim/scene/prefab_test.cpp
    sim/data/game_manifest_test.cpp
    sim/data/record_db_test.cpp
    sim/data/records_test.cpp
    sim/data/strings_test.cpp
    rpg/controller_test.cpp
    rpg/ink_test.cpp
    rpg/npc_test.cpp
    rpg/quest_test.cpp
    rpg/shop_test.cpp
    rpg/regions_test.cpp
    rpg/reputation_test.cpp
    rpg/equipment_test.cpp
    rpg/hitbox_test.cpp
    rpg/damage_test.cpp
    rpg/ability_test.cpp
    rpg/effects_test.cpp
    rpg/nav_grid_test.cpp
    rpg/pathfinding_test.cpp
    rpg/steering_test.cpp
    rpg/perception_test.cpp
    rpg/brain_test.cpp
    rpg/enemies_test.cpp
    rpg/party_test.cpp
    rpg/items_test.cpp
    rpg/crafting_test.cpp
    rpg/record_links_test.cpp
    rpg/stats_test.cpp
    rpg/skills_test.cpp
    rpg/status_test.cpp
    rpg/world_state_test.cpp
    rpg/campaign_test.cpp
    sim/scene/reflect_test.cpp
    sim/fx/palette_test.cpp
    sim/fx/weather_test.cpp
    sim/fx/wind_test.cpp
    sim/particles/particles_test.cpp
    sim/scene/scene_test.cpp
    sim/scene/segment_prop_test.cpp
    sim/scene/tiled_project_test.cpp
    sim/world/terrain_geometry_test.cpp
    sim/world/terrain_walls_test.cpp
    sim/world/tile_map_test.cpp
    sim/world/ground_cover_test.cpp
    sim/world/tiled_map_test.cpp
    support/alloc_counter.cpp
    support/golden_test.cpp
    tools/cook_aseprite_test.cpp
    tools/material_preview_test.cpp
    tools/cook_ink_test.cpp
    tools/cook_strings_test.cpp
    tools/validate_project_test.cpp
    tools/devart_test.cpp)
target_link_libraries(obskur_tests PRIVATE obskur_map_document obskur_sim obskur_rpg obskur_audio obskur_ui obskur_shader_preprocessor
    obskur_render_policy obskur_golden obskur_cook_lib obskur_devart_lib
    doctest::doctest)
# The devart test compares the committed assets/devart with a fresh generation.
target_compile_definitions(obskur_tests PRIVATE OBSKUR_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
# The Lua runtime (§14, roadmap M10.4), when it is built.
if(OBSKUR_SCRIPTING)
    target_sources(obskur_tests PRIVATE script/lua_test.cpp)
    target_link_libraries(obskur_tests PRIVATE obskur_script)
endif()
target_include_directories(obskur_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
obskur_set_warnings(obskur_tests)
obskur_set_deterministic_math(obskur_tests)

# Register every TEST_CASE as its own CTest test, so failures are reported by name.
doctest_discover_tests(obskur_tests)

if(TARGET obskur_cook)
    add_dependencies(obskur_tests obskur_cook)
    add_test(NAME "cook/local file handling"
        COMMAND "${CMAKE_COMMAND}" "-DCOOK=$<TARGET_FILE:obskur_cook>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cook_paths.cmake")
endif()
