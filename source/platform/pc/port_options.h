// The PC build's own options (port_options.c): options.ini in the data folder.
#ifndef GUARD_PORT_OPTIONS_H
#define GUARD_PORT_OPTIONS_H

#define PORT_KEY_COUNT 10 // the GBA's keys, KEYINPUT order: A B SELECT START RIGHT LEFT UP DOWN R L

extern int gPortKeys[PORT_KEY_COUNT]; // SDL scancodes
extern int gPortTextFont, gPortTextSize; // the dialogue's face (gPortMsgFaces) and size (0 normal, 1 large)
extern int gPortWide; // 1: the field drawn 360 px wide (PORT_WIDE_W), the rest centred in it
extern int gPortVoxel; // 1: the field in 3D (port_voxel.c)
extern int gPortTextSpeed, gPortHdText, gPortFullscreen, gPortIntegerScale, gPortVolume, gPortButtonsArg;

void port_options_load(void); // after the data folder is known; --hidden runs keep the defaults
void port_options_save(void);
void port_options_set_path(const char *path); // --options FILE (tests)
void port_options_reset_keys(void);

#endif
