# obskur_cook (ARCHITECTURE.md §13, §16.3; roadmap M4.3): the content pipeline's command-line
# tool. The commands live in a GL-free library, so the headless unit tests cover them.
add_library(obskur_cook_lib STATIC aseprite_cook.cpp ink_cook.cpp strings_cook.cpp
    material_preview.cpp validate_project.cpp)
target_include_directories(obskur_cook_lib PUBLIC "${PROJECT_SOURCE_DIR}")
target_link_libraries(obskur_cook_lib PUBLIC obskur_sim obskur_rpg)
if(OBSKUR_SCRIPTING)
    target_link_libraries(obskur_cook_lib PRIVATE obskur_lua) # validate compiles scripts
    target_compile_definitions(obskur_cook_lib PRIVATE OBSKUR_SCRIPTING=1)
endif()
# obskur_cook new copies this template unless --template names another.
target_compile_definitions(obskur_cook_lib PUBLIC
    OBSKUR_PROJECT_TEMPLATE="${PROJECT_SOURCE_DIR}/templates/project"
    OBSKUR_ENGINE_ASSETS="${PROJECT_SOURCE_DIR}/assets")
obskur_set_warnings(obskur_cook_lib)

if(OBSKUR_BUILD_APPS)
    add_executable(obskur_cook main.cpp)
    target_link_libraries(obskur_cook PRIVATE obskur_cook_lib obskur_rpg) # RPG record types
    obskur_set_warnings(obskur_cook)
endif()
