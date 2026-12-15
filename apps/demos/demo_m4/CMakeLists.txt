# demo_m4 (roadmap M4.7): a Tiled map (assets/maps/demo_m4) with an animated hero. It mounts the
# source tree's assets folder, so saving the map in Tiled (or an image) updates the running demo
# in development builds; --autopilot checks the walk and idle clips in CI.
add_executable(demo_m4 main.cpp)
target_link_libraries(demo_m4 PRIVATE obskur)
target_compile_definitions(demo_m4 PRIVATE OBSKUR_DEMO_ASSETS="${PROJECT_SOURCE_DIR}/assets")
obskur_set_warnings(demo_m4)
