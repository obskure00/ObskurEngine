# demo_m7 (roadmap M7.6): the M5 map through a day and night cycle with the `dusk` environment
# preset (assets/environments/dusk.json): fog, cloud shadows, light shafts, backdrop layers,
# bloom and the vignette. --autopilot runs the cycle quickly and checks it in CI.
add_executable(demo_m7 main.cpp)
target_link_libraries(demo_m7 PRIVATE obskur)
target_compile_definitions(demo_m7 PRIVATE OBSKUR_DEMO_ASSETS="${PROJECT_SOURCE_DIR}/assets")
obskur_set_warnings(demo_m7)
