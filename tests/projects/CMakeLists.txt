# Sample game projects (roadmap M11.1): `minimal` runs in the prebuilt obskur_player; `native`
# has a native game module and gets its own player build, as a game repository would.
obskur_add_game_player(native_player
    PROJECT ${CMAKE_CURRENT_SOURCE_DIR}/native
    SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/native/native/module.cpp)
