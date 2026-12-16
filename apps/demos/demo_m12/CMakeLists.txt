# demo_m12 (roadmap M12.9): the M12 showcase, an arena on the demo_m2/demo_m3 terrain with
# training dummies, loot, a chest with a sword, the stock HUD and character screen. --autopilot
# fights, loots and equips; --record/--replay check that the fight replays to identical hashes.
add_executable(demo_m12 main.cpp)
target_link_libraries(demo_m12 PRIVATE obskur obskur_devart_lib)
obskur_set_warnings(demo_m12)
target_compile_definitions(demo_m12 PRIVATE OBSKUR_DEMO_ASSETS="${PROJECT_SOURCE_DIR}/assets")
