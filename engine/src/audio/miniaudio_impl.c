/* miniaudio's implementation, with stb_vorbis for OGG (ARCHITECTURE.md §5.1, D11). Compiled
   without the engine's warning flags: it is third-party code. */
#define STB_VORBIS_HEADER_ONLY
#include "extras/stb_vorbis.c"

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#undef STB_VORBIS_HEADER_ONLY
#include "extras/stb_vorbis.c"
