# demo_m5 (roadmap M5.8): the M4 map at night (assets/maps/demo_m5), lit by torches and the
# hero's lantern. It mounts the source tree's assets folder, so saving the map in Tiled updates
# the running demo in development builds; --autopilot checks the lights, light pools, smoke and buffer views in CI.
add_executable(demo_m5 main.cpp)
target_link_libraries(demo_m5 PRIVATE obskur)
target_compile_definitions(demo_m5 PRIVATE OBSKUR_DEMO_ASSETS="${PROJECT_SOURCE_DIR}/assets")
obskur_set_warnings(demo_m5)
