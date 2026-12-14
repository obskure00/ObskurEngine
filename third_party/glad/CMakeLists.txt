# Generated with glad v2.0.8 (ARCHITECTURE.md §5.1):
#   glad --api gl:core=3.3 --extensions GL_KHR_debug --out-path third_party/glad --reproducible c
# The loader only knows GL 3.3 core functions, so nothing newer can slip into the renderer.
add_library(glad STATIC src/gl.c)
target_include_directories(glad SYSTEM PUBLIC include)
add_library(glad::glad ALIAS glad)
