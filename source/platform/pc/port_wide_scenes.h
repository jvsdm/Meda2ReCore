// The widescreen's scenes: bytes of the image's map scripts moved for the 360-pixel field (tools/native/wide_scenes.py
// -> build_native/wide_scenes.c), applied at boot by port_wide_scenes_apply in either screen mode.
#ifndef GUARD_PORT_WIDE_SCENES_H
#define GUARD_PORT_WIDE_SCENES_H
#include <stdint.h>

struct PortWideEdit {
    uint16_t script, off; // map script id, byte offset in it
    uint8_t old, new_;    // the image's byte (checked first) and its replacement
};
extern const struct PortWideEdit gPortWideEdits[];
extern const int gPortWideEditCount;

// scripts: the image's gMapScripts (banked, as read_map_script_byte reads it). Returns the bytes changed.
int port_wide_scenes_apply(uint8_t *scripts);

#endif
