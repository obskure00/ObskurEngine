# demo_m8 (roadmap M8.8): the forest-and-river showcase with the dusk courtyard of the reference
# look (assets/maps/demo_m8): zones blending the dusk environment, water reflections, palette
# cycling, ground cover, wind, weather, fireflies and occlusion reveal. --autopilot walks the
# hero from the forest into the courtyard and checks the zone blend in CI.
add_executable(demo_m8 main.cpp)
target_link_libraries(demo_m8 PRIVATE obskur)
target_compile_definitions(demo_m8 PRIVATE OBSKUR_DEMO_ASSETS="${PROJECT_SOURCE_DIR}/assets")
obskur_set_warnings(demo_m8)
