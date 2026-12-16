# demo_m13 (roadmap M13.7): the M13 showcase, a two-map crypt with a patrol that crosses levels,
# gallery guards, a boss, a companion and the minimap. --autopilot clears it, checks that it
# stays cleared and logs "demo_m13: acceptance ok".
add_executable(demo_m13 main.cpp)
target_link_libraries(demo_m13 PRIVATE obskur obskur_devart_lib)
obskur_set_warnings(demo_m13)
target_compile_definitions(demo_m13 PRIVATE OBSKUR_DEMO_ASSETS="${PROJECT_SOURCE_DIR}/assets")
