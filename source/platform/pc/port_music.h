// Music in mods (docs/MODS.md, "Music"): a mod's music/NNN.ogg plays in place of the game's song NNN while the open
// save's ruleset is one of the mod's. Ids 1-53 are the game's songs (0 is its silence,
// not replaced); 54-254 are new songs only an .ogg plays.
#ifndef PORT_MUSIC_H
#define PORT_MUSIC_H
#include <stdint.h>

#define PORT_GAME_SONGS 54  // gSongTable
#define PORT_MUSIC_IDS 255  // the field keeps a song in a byte; 255 is its "script song" mark

// Reads mod_dir/music (if any) for mod mod_id: each NNN.ogg is opened and checked. 0 = ok; -1 = error in err.
int port_music_load(const char *mod_dir, const char *mod_id, char *err, int errlen);
int port_music_count(const char *mod_id); // songs the mod brings
int port_music_has(const char *mod_id, int id); // 1 when the mod has music/<id>.ogg
void port_music_drop(const char *mod_id);
// The open save's ruleset: a mod's ruleset uses its songs, any other ruleset the game's.
void port_music_apply(const char *ruleset);

// --song-mod: mod mod_id's songs whatever the ruleset (port_music_apply leaves them on).
void port_music_use(const char *mod_id);
// --song ID: every song request plays ID, fades are skipped, no sound effect starts (-1: off).
extern int gPortSongLock;

// The sound driver (src/audio/sound_driver.c): 1 when an .ogg of the applied mod took song `id` (it plays now).
int port_music_start(unsigned id);
void port_music_stop(void);
int port_music_playing(void);
void port_music_fade(unsigned frames);
int port_music_fading(void);
// port_audio_frame: adds n stereo samples of the .ogg (48 kHz) into buf.
void port_music_mix(int16_t *buf, int n);

#endif
