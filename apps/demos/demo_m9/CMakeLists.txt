# demo_m9 (roadmap M9.7): the M9 showcase, a game's front end over the dusk river of demo_m8: a
# title screen, a dissolve into play, a pause menu and the stock options screen (volumes, video,
# rebinding saved to the preference path). --autopilot drives it with a gamepad only and CI checks
# that the rebinding survives a restart (--check-restart).
add_executable(demo_m9 main.cpp)
target_link_libraries(demo_m9 PRIVATE obskur)
target_compile_definitions(demo_m9 PRIVATE OBSKUR_DEMO_ASSETS="${PROJECT_SOURCE_DIR}/assets")
obskur_set_warnings(demo_m9)
