# demo_m10 (roadmap M10.6): scripting. The dusk river of demo_m8 straight into play, with the
# chapel door and the intro cutscene written in Lua; edit the scripts while it runs and they
# reload in place. F1 opens the editor with the Lua console. --autopilot checks the intro, the
# door and a console line.
add_executable(demo_m10 main.cpp)
target_link_libraries(demo_m10 PRIVATE obskur)
target_compile_definitions(demo_m10 PRIVATE OBSKUR_DEMO_ASSETS="${PROJECT_SOURCE_DIR}/assets")
obskur_set_warnings(demo_m10)
