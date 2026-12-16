# demo_m11 (roadmap M11.6): game projects. The project template (templates/project) run as a
# game, as obskur_player runs any project, with a language switch. --autopilot reads the sign in
# English and German.
add_executable(demo_m11 main.cpp)
target_link_libraries(demo_m11 PRIVATE obskur)
target_compile_definitions(demo_m11 PRIVATE
    OBSKUR_ENGINE_ASSETS="${PROJECT_SOURCE_DIR}/assets"
    OBSKUR_PROJECT_TEMPLATE="${PROJECT_SOURCE_DIR}/templates/project")
obskur_set_warnings(demo_m11)
