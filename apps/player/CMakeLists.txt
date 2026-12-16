# obskur_player (roadmap M11.1, ARCHITECTURE.md §16.2): runs a game project with no C++.
add_executable(obskur_player main.cpp)
target_link_libraries(obskur_player PRIVATE obskur)
target_compile_definitions(obskur_player PRIVATE
    OBSKUR_ENGINE_ASSETS="${PROJECT_SOURCE_DIR}/assets")
obskur_set_warnings(obskur_player)
