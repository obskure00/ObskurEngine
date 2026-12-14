# demo_m2 (roadmap M2.4): a multi-level isometric map from the devart terrain sheet, with ramps,
# stairs, block props and walking characters; the F1 overlay shows what is under the cursor.
add_executable(demo_m2 main.cpp)
target_link_libraries(demo_m2 PRIVATE obskur obskur_devart_lib)
obskur_set_warnings(demo_m2)
