# obskur_devart (ARCHITECTURE.md §13.3, roadmap M1.6): placeholder art from a curated palette.
# The generator is a GL-free library, so the headless unit tests and the demos link it too.
add_library(obskur_devart_lib STATIC devart.cpp)
target_include_directories(obskur_devart_lib PUBLIC "${PROJECT_SOURCE_DIR}")
target_link_libraries(obskur_devart_lib PUBLIC obskur_sim)
obskur_set_warnings(obskur_devart_lib)

if(OBSKUR_BUILD_APPS)
    add_executable(obskur_devart main.cpp)
    target_link_libraries(obskur_devart PRIVATE obskur_devart_lib)
    obskur_set_warnings(obskur_devart)
endif()
