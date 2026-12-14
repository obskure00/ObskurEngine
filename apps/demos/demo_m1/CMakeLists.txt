# demo_m1 (roadmap M1.6): a 10k-sprite field of devart tiles and walking characters, scrolled by
# the camera through the quad batcher.
add_executable(demo_m1 main.cpp)
target_link_libraries(demo_m1 PRIVATE obskur obskur_devart_lib)
obskur_set_warnings(demo_m1)
