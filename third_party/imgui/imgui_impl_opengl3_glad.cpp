// Compiles ImGui's OpenGL3 backend against the engine's glad GL 3.3 core loader
// (IMGUI_IMPL_OPENGL_LOADER_CUSTOM) instead of the gl3w copy that ImGui embeds.
#include <glad/gl.h>

#define IMGUI_IMPL_OPENGL_LOADER_CUSTOM
#include "imgui_impl_opengl3.cpp"
