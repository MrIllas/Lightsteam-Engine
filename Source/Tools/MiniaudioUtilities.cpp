// miniaudio 0.11.26 and stb_vorbis f0569113c93ad095470c54bf34a17b36646bbbb5.
#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX
#define STB_VORBIS_HEADER_ONLY
#include "Miniaudio/stb_vorbis.c"
#define MINIAUDIO_IMPLEMENTATION
#include "Miniaudio/miniaudio.h"
#undef STB_VORBIS_HEADER_ONLY
#include "Miniaudio/stb_vorbis.c"
