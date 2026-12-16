# Dear ImGui v1.93.1-docking (ARCHITECTURE.md §5.1, D10), fetched in cmake/Dependencies.cmake.
# Built only with OBSKUR_EDITOR; only obskur_editor links it (§5.2).
#
# The OpenGL3 backend is compiled through imgui_impl_opengl3_glad.cpp, which makes it use the
# engine's glad loader instead of ImGui's own, so one set of GL 3.3 core entry points serves the
# whole process.
add_library(obskur_imgui STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp"
    "${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp"
    imgui_impl_opengl3_glad.cpp)
# SYSTEM, so ImGui's headers are exempt from the engine's warning flags.
target_include_directories(obskur_imgui SYSTEM PUBLIC
    "${imgui_SOURCE_DIR}"
    "${imgui_SOURCE_DIR}/backends"
    "${imgui_SOURCE_DIR}/misc/cpp")
target_compile_definitions(obskur_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
target_link_libraries(obskur_imgui PUBLIC SDL3::SDL3 PRIVATE glad::glad)
target_compile_features(obskur_imgui PUBLIC cxx_std_20)
