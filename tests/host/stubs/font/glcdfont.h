#pragma once

#ifndef PROGMEM
#define PROGMEM
#endif

// Host-only placeholder for Arduino_GFX's bundled 5x7 font table. Tests
// verify derived font dimensions and bounds; physical glyph appearance is
// checked on the target display using the library's real table.
static const unsigned char font[1280] PROGMEM = {0};
