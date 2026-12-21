# obskur_player (roadmap M11.1, ARCHITECTURE.md §16.2): runs a game project with no C++.
add_executable(obskur_player main.cpp)
target_link_libraries(obskur_player PRIVATE obskur)
target_compile_definitions(obskur_player PRIVATE
    OBSKUR_ENGINE_ASSETS="${PROJECT_SOURCE_DIR}/assets")
obskur_set_warnings(obskur_player)

# Controlled world-pass capture, with a conventional main separate from SDL callbacks.
add_executable(obskur_quality quality.cpp)
target_link_libraries(obskur_quality PRIVATE obskur_app SDL3::SDL3 nlohmann_json::nlohmann_json)
target_compile_definitions(obskur_quality PRIVATE OBSKUR_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
obskur_set_warnings(obskur_quality)

# Finite-map travel experiment. tests/world_scale.py supplies a disposable project.
if(OBSKUR_SCRIPTING)
    add_executable(obskur_world_scale world_scale.cpp)
    add_executable(obskur_travel_endurance travel_endurance.cpp)
    foreach(driver IN ITEMS obskur_world_scale obskur_travel_endurance)
        target_link_libraries(${driver} PRIVATE obskur_app SDL3::SDL3 nlohmann_json::nlohmann_json)
        target_compile_definitions(${driver} PRIVATE OBSKUR_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
        if(WIN32)
            target_link_libraries(${driver} PRIVATE psapi)
        endif()
        obskur_set_warnings(${driver})
    endforeach()
endif()
