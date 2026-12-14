# demo_m3 (roadmap M3.8): a controllable character on the multi-level map, with physics, the
# height rules and the following camera; --autopilot checks the M3 acceptance in CI.
add_executable(demo_m3 main.cpp)
target_link_libraries(demo_m3 PRIVATE obskur obskur_devart_lib)
obskur_set_warnings(demo_m3)
