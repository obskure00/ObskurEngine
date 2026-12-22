# Engine targets (ARCHITECTURE.md §6.3). Each third-party library is linked only
# into the module that owns it (§5.2).

set(OBSKUR_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")
set(OBSKUR_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/include")

# core: maths, logging. Depends only on GLM and the standard library.
add_library(obskur_core STATIC
    src/core/arena.cpp
    src/core/assert.cpp
    src/core/clock.cpp
    src/core/det_math.cpp
    src/core/frame_stats.cpp
    src/core/job_system.cpp
    src/core/log.cpp
    src/core/loop.cpp
    src/core/color.cpp
    src/core/projection.cpp
    src/core/rng.cpp)
target_include_directories(obskur_core PUBLIC "${OBSKUR_INCLUDE}" "${OBSKUR_SRC}")
# The job system runs worker threads (§7.1).
find_package(Threads REQUIRED)
target_link_libraries(obskur_core PUBLIC glm::glm Threads::Threads)
target_compile_features(obskur_core PUBLIC cxx_std_20)
# Development builds (dev presets): editor code is compiled in only when this is 1 (§17).
target_compile_definitions(obskur_core PUBLIC OBSKUR_EDITOR=$<BOOL:${OBSKUR_EDITOR}>)
obskur_set_warnings(obskur_core)
obskur_set_deterministic_math(obskur_core)

# sim: headless simulation. No GL, no SDL video, no audio (§6.2).
add_library(obskur_sim STATIC
    src/sim/anim/animator.cpp
    src/sim/anim/saddle.cpp
    src/sim/anim/composition.cpp
    src/sim/anim/graph.cpp
    src/sim/anim/sprite_sheet.cpp
    src/sim/assets/asset_manager.cpp
    src/sim/assets/image.cpp
    src/sim/assets/palette.cpp
    src/sim/assets/sound.cpp
    src/sim/assets/vfs.cpp
    src/sim/input/actions.cpp
    src/sim/input/devices.cpp
    src/sim/input/rebind.cpp
    src/sim/input/recording.cpp
    src/sim/fx/palette.cpp
    src/sim/fx/weather.cpp
    src/sim/fx/wind.cpp
    src/sim/particles/particles.cpp
    src/sim/physics/physics_world.cpp
    src/sim/scene/camera_rig.cpp
    src/sim/scene/components.cpp
    src/sim/scene/map_loader.cpp
    src/sim/scene/player_control.cpp
    src/sim/scene/prefab.cpp
    src/sim/data/game_manifest.cpp
    src/sim/data/record_db.cpp
    src/sim/data/record_links.cpp
    src/sim/data/record_save.cpp
    src/sim/data/records.cpp
    src/sim/data/strings.cpp
    src/sim/scene/inspect.cpp
    src/sim/scene/reflect.cpp
    src/sim/scene/atmosphere.cpp
    src/sim/scene/audio_source.cpp
    src/sim/scene/environment.cpp
    src/sim/scene/zones.cpp
    src/sim/scene/light.cpp
    src/sim/scene/scene.cpp
    src/sim/scene/scheduler.cpp
    src/sim/scene/shadow.cpp
    src/sim/scene/state_hash.cpp
    src/sim/scene/tween.cpp
    src/sim/scene/tiled_project.cpp
    src/sim/world/terrain_geometry.cpp
    src/sim/world/terrain_walls.cpp
    src/sim/world/tile_map.cpp
    src/sim/world/tiled_map.cpp)
target_link_libraries(obskur_sim PUBLIC obskur_core EnTT::EnTT
    nlohmann_json::nlohmann_json PRIVATE box2d::box2d obskur_stb)
obskur_set_warnings(obskur_sim)
obskur_set_deterministic_math(obskur_sim)

# platform: SDL3 window, GL context, events.
add_library(obskur_platform STATIC
    src/platform/input_events.cpp
    src/platform/window.cpp)
target_link_libraries(obskur_platform PUBLIC obskur_core obskur_sim PRIVATE SDL3::SDL3)
obskur_set_warnings(obskur_platform)

# The gfx shader preprocessor (#include, variant #defines, the #version preamble). Plain text
# processing with no GL, split out of obskur_render so the headless unit tests can link it.
add_library(obskur_shader_preprocessor STATIC
    src/gfx/shader_preprocessor.cpp)
target_link_libraries(obskur_shader_preprocessor PUBLIC obskur_core)
obskur_set_warnings(obskur_shader_preprocessor)

# GL-free render policy: the output scale calculation (§9.12, roadmap M1.2), atlas page
# packing with the per-page alpha bitmask (§9.4, roadmap M1.3), and the universal quad and render
# list (§9.3, roadmap M1.4), and camera snapping (§4.7, roadmap M1.5). Split out like the preprocessor
# so the headless unit tests can link them.
add_library(obskur_render_policy STATIC
    src/render/atlas_packer.cpp
    src/render/block_prop.cpp
    src/render/camera.cpp
    src/render/grading.cpp
    src/render/extract.cpp
    src/render/output_scale.cpp
    src/render/physics_debug.cpp
    src/render/pick.cpp
    src/render/quad.cpp
    src/render/terrain_quads.cpp)
target_link_libraries(obskur_render_policy PUBLIC obskur_core obskur_sim PRIVATE obskur_stb)
obskur_set_warnings(obskur_render_policy)

# ui: the game UI, headless (§12): fonts, the draw list and layout helpers. render draws it.
add_library(obskur_ui STATIC
    src/ui/draw_list.cpp
    src/ui/font.cpp
    src/ui/layout.cpp
    src/ui/hud_layout.cpp
    src/ui/hud_content.cpp
    src/ui/rich_text.cpp
    src/ui/screen.cpp
    src/ui/theme.cpp
    src/ui/widgets.cpp)
target_link_libraries(obskur_ui PUBLIC obskur_core obskur_sim PRIVATE nlohmann_json::nlohmann_json)
obskur_set_warnings(obskur_ui)

# render: gfx (GL 3.3 mechanism) and render (policy). Only gfx/ calls GL; glad stays private
# here, so no other module can (roadmap M1.1).
add_library(obskur_render STATIC
    src/gfx/buffer.cpp
    src/gfx/debug.cpp
    src/gfx/device.cpp
    src/gfx/framebuffer.cpp
    src/gfx/handle.cpp
    src/gfx/program.cpp
    src/gfx/state.cpp
    src/gfx/texture.cpp
    src/gfx/timer.cpp
    src/gfx/vertex_array.cpp
    src/render/atlas.cpp
    src/render/gbuffer.cpp
    src/render/heightfield.cpp
    src/render/palette.cpp
    src/render/output.cpp
    src/render/pipeline.cpp
    src/render/quad_batcher.cpp
    src/render/surface.cpp
    src/render/terrain.cpp
    src/render/ui_renderer.cpp)
target_link_libraries(obskur_render PUBLIC obskur_core obskur_sim obskur_shader_preprocessor
    obskur_render_policy obskur_ui PRIVATE glad::glad)
# KHR_debug output, object labels and debug groups (§9.1): development builds (the editor) and
# Debug builds only.
target_compile_definitions(obskur_render PUBLIC
    OBSKUR_GL_DEBUG=$<IF:$<OR:$<BOOL:${OBSKUR_EDITOR}>,$<CONFIG:Debug>>,1,0>)
obskur_set_warnings(obskur_render)

# Headless map authoring model. Only the editor and its tests consume it.
add_library(obskur_map_document STATIC
    src/editor/map_document.cpp
    src/editor/map_session.cpp
    src/editor/hud_session.cpp
    src/editor/timeline_session.cpp
    src/editor/actor_trial.cpp
    src/editor/quest_flow.cpp
    src/editor/story_preview.cpp
    src/editor/world_workspace.cpp
    src/editor/geometry.cpp
    src/editor/structure.cpp
    src/editor/map_storage.cpp)
target_link_libraries(obskur_map_document PUBLIC obskur_sim obskur_rpg obskur_ui nlohmann_json::nlohmann_json)
obskur_set_warnings(obskur_map_document)

# editor: Dear ImGui debug overlay and, later, the editor panels (§17). Development builds only
# (OBSKUR_EDITOR, the dev presets); ImGui is linked nowhere else, so release builds contain none.
if(OBSKUR_EDITOR)
    add_library(obskur_editor STATIC
        src/editor/world_panel.cpp
        src/editor/animation_timeline.cpp
        src/editor/effect_editor.cpp
        src/editor/hud_panel.cpp
        src/editor/timeline_panel.cpp
        src/editor/actor_panel.cpp
        src/editor/quest_panel.cpp
        src/editor/record_panel.cpp
        src/editor/geometry_panel.cpp
        src/editor/preview.cpp
        src/editor/debug_overlay.cpp)
    target_link_libraries(obskur_editor PUBLIC obskur_core obskur_platform obskur_render_policy
        PRIVATE obskur_imgui SDL3::SDL3 obskur_render obskur_map_document)
    obskur_set_warnings(obskur_editor)
endif()

# audio: miniaudio (D11) behind the audio engine and the AudioSource system (§11, roadmap M9.1).
# miniaudio and stb_vorbis compile as C in their own target, without the engine's warnings.
add_library(obskur_miniaudio STATIC src/audio/miniaudio_impl.c)
target_include_directories(obskur_miniaudio SYSTEM PUBLIC "${miniaudio_SOURCE_DIR}")
target_compile_definitions(obskur_miniaudio PUBLIC MA_NO_ENCODING)
target_link_libraries(obskur_miniaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
if(APPLE)
    target_link_libraries(obskur_miniaudio PUBLIC "-framework CoreFoundation"
        "-framework CoreAudio" "-framework AudioToolbox")
elseif(UNIX)
    target_link_libraries(obskur_miniaudio PUBLIC m)
endif()

add_library(obskur_audio STATIC
    src/audio/audio_engine.cpp
    src/audio/audio_system.cpp
    src/audio/reverb.cpp
    src/audio/soundscape.cpp)
target_link_libraries(obskur_audio PUBLIC obskur_core obskur_sim PRIVATE obskur_miniaudio)
obskur_set_warnings(obskur_audio)

# rpg: the RPG framework's headless modules (§15, D15): the world state (M11.3), stats (M12.1).
add_library(obskur_rpg STATIC
    src/rpg/dialogue/ink.cpp
    src/rpg/dialogue/timeline.cpp
    src/rpg/dialogue/npc.cpp
    src/rpg/quests/quests.cpp
    src/rpg/state/world_state.cpp
    src/rpg/state/regions.cpp
    src/rpg/state/reputation.cpp
    src/rpg/stats/formula.cpp
    src/rpg/stats/stats.cpp
    src/rpg/stats/skills.cpp
    src/rpg/stats/status.cpp
    src/rpg/actors/controller.cpp
    src/rpg/items/items.cpp
    src/rpg/items/exchange.cpp
    src/rpg/items/crafting.cpp
    src/rpg/items/equipment.cpp
    src/rpg/combat/hitboxes.cpp
    src/rpg/combat/damage.cpp
    src/rpg/combat/effects.cpp
    src/rpg/abilities/abilities.cpp
    src/rpg/ai/nav_grid.cpp
    src/rpg/ai/pathfinding.cpp
    src/rpg/ai/steering.cpp
    src/rpg/ai/perception.cpp
    src/rpg/ai/brain.cpp
    src/rpg/ai/enemies.cpp
    src/rpg/party/party.cpp
    src/rpg/shops/shops.cpp
    src/rpg/save/save.cpp
    src/rpg/save/campaign.cpp
    src/rpg/project_runtime.cpp
    src/rpg/record_links.cpp
    src/rpg/records.cpp)
target_link_libraries(obskur_rpg PUBLIC obskur_core obskur_sim PRIVATE nlohmann_json::nlohmann_json
    obskur_inkcpp)
obskur_set_warnings(obskur_rpg)

# script: the Lua runtime and Script components (§14, roadmap M10.4), with OBSKUR_SCRIPTING.
if(OBSKUR_SCRIPTING)
    add_library(obskur_script STATIC
        src/script/lua_runtime.cpp
        src/script/script_host.cpp
        src/script/script_api.cpp
        src/script/script_api_rpg.cpp)
    target_link_libraries(obskur_script PUBLIC obskur_core obskur_sim obskur_rpg obskur_sol2)
    target_compile_definitions(obskur_script PUBLIC OBSKUR_SCRIPTING=1)
    obskur_set_warnings(obskur_script)
endif()

# app: the Engine class (window, loop, frame), without an entry point. The render tests link it
# directly and drive Engine::step(n) from their own main().
add_library(obskur_app STATIC
    src/app/cutscene.cpp
    src/app/director_timeline.cpp
    src/app/shop_screen.cpp
    src/app/engine_schedules.cpp
    src/app/save_game.cpp
    src/app/encounter_save.cpp
    src/app/dialogue.cpp
    src/app/engine.cpp
    src/app/journal_screen.cpp
    src/app/engine_travel.cpp
    src/app/engine_mounts.cpp
    src/app/prepared_travel.cpp
    src/app/engine_overlay.cpp
    src/app/engine_map.cpp
    src/app/engine_lighting.cpp
    src/app/engine_ui.cpp
    src/app/attack_warning.cpp
    src/app/combat_feedback.cpp
    src/app/engine_settings.cpp
    src/app/minimap.cpp
    src/app/game_flow.cpp
    src/app/game_project.cpp
    src/app/options_screen.cpp
    src/app/rpg_hud.cpp
    src/app/live_hud.cpp
    src/app/character_screen.cpp
    src/app/inventory_panel.cpp
    src/app/settings.cpp)
target_link_libraries(obskur_app PUBLIC obskur_core obskur_sim obskur_platform obskur_render
    obskur_audio obskur_rpg PRIVATE nlohmann_json::nlohmann_json SDL3::SDL3)
if(OBSKUR_EDITOR)
    target_sources(obskur_app PRIVATE src/app/checkpoint.cpp src/app/playtest.cpp src/app/rpg_tools.cpp)
    target_link_libraries(obskur_app PUBLIC obskur_editor PRIVATE obskur_imgui)
endif()
if(OBSKUR_SCRIPTING)
    target_link_libraries(obskur_app PUBLIC obskur_script)
endif()
obskur_set_warnings(obskur_app)

# obskur: facade. The SDL main callbacks are compiled into each executable,
# which supplies obskurMain() (§7.1).
add_library(obskur INTERFACE)
target_sources(obskur INTERFACE "${OBSKUR_SRC}/app/entry.cpp")
target_link_libraries(obskur INTERFACE obskur_app SDL3::SDL3)

# Keep profiler headers and build definitions out of public interfaces.
if(OBSKUR_TRACY)
    target_sources(obskur_render PRIVATE src/gfx/profile.cpp)
    foreach(target obskur_core obskur_sim obskur_render obskur_editor obskur_app)
        target_link_libraries(${target} PRIVATE Tracy::TracyClient)
        target_compile_definitions(${target} PRIVATE OBSKUR_TRACY=1)
    endforeach()
endif()
