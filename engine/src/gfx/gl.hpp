#pragma once

// Private to gfx: the glad GL 3.3 core loader and conversions from gfx enums to GL enums. Only
// files under gfx/ include it; nothing else in the engine may call GL directly (roadmap M1.1,
// checked in CI).

#include "gfx/state.hpp"

#include <glad/gl.h>

namespace obskur::gfx::gl {

inline GLenum textureTarget(TextureTarget target) {
    switch (target) {
    case TextureTarget::Tex2D:
        return GL_TEXTURE_2D;
    case TextureTarget::Tex2DArray:
        return GL_TEXTURE_2D_ARRAY;
    case TextureTarget::Tex3D:
        return GL_TEXTURE_3D;
    }
    return GL_TEXTURE_2D;
}

} // namespace obskur::gfx::gl
