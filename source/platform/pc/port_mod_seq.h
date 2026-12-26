// Move scripts in mods (docs/MODS.md, "Moves"): a mod's anim/seq/<name>.json is a battle sequence script in the
// format of ../Medabots/data/anim/seq (tools/anim_seq.py): {"name": "...", "ops": [["actor_pose", 0, ...], ["label",
// 128], ..., ["end"]]}. Each one gets a free move id (60-79, 132-255: none of the game's) while the mod is read; a part
// plays it with "anim": "<name>" (gPartAnimSkill), a Drive with "anim": "<name>".
// And poses: anim/poses/<name>.json is a pose script in the format of ../Medabots/data/anim/poses (tools/anim_poses.py):
// {"ends": [frames of each keyframe], "angles": {"core/NN": [per keyframe]}, "offsets": {"core/NN": [[down, right], ...]}}.
// It gets a pose line past the game's while the mod is read, for every kind of legs; a move names it ("uppercut") in
// the place of a line of actor_pose, target_pose and their loops.
#ifndef PORT_MOD_SEQ_H
#define PORT_MOD_SEQ_H
#include <stdint.h>

#define PORT_GAME_MOVES 132 // the game's move scripts 0-131 (gBattleSeqScripts)

#define PORT_GAME_POSES 47  // the game's pose lines 0-46 (gPoseAnimIds)
#define PORT_POSE_LINES 128 // a pose line fits 7 bits: bit 7 of closeupLeftPose / closeupRightPose says it is over

// Reads mod_dir/anim/poses and mod_dir/anim/seq (if any) for mod mod_id. 0 = ok; -1 = an error in err.
int port_mod_seq_load(const char *mod_dir, const char *mod_id, char *err, int errlen);
void port_mod_seq_drop(const char *mod_id);
int port_mod_seq_count(const char *mod_id);
int port_mod_pose_count(const char *mod_id);
int port_mod_seq_id(const char *mod_id, const char *name); // the move id of anim/seq/<name>.json, -1 none
// The script the battle plays for move id: a mod's, else the game's (battle_sequence.c).
const int16_t *port_seq_script(uint32_t id);
// A mod's pose: the tables of pose line `line` (medabot_pose_anim_step). 0: the line is the game's.
int port_pose_line(uint32_t line, int16_t **angles, int8_t **offsets, uint8_t **ends);
// --seq-log FILE (tests): each command a move script runs, once, as "<move id> <offset> <command> <operands...> @<frame>";
// and each frame of a mod's pose, as "pose <name> <keyframe> <angle of mold 17> @<frame>".
void port_seq_log_open(const char *path);
void port_seq_log(uint32_t id, uint32_t offset);
void port_pose_log(uint32_t line, int key, int angle);

#endif
