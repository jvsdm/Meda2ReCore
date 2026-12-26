// Map scripts in text (.evt), the format of the Medabots data/events (../Medabots/tools/events_text.py): one command
// a line, jumps by label. The assembler is a port of events_text.py's asm(); the bytes come out the same.
//
//     ; a comment
//     L_0012:                         a label
//     Show_Message_A bank=17, id=272  a command: its name and arguments (name=value, in the opcode's order)
//     Jump jump=@L_0012               a jump: @label (or a raw number)
//     Switch_Event_Counter @L_1, @L_2 the jump table of opcode 0x2F
//     .db 0x00, 0xFF                  raw bytes
//
// The command names come from a table (_opcodes.json, the Medabots data/events format): the exe holds none.
#ifndef PORT_EVT_H
#define PORT_EVT_H
#include <stdint.h>

struct PortEvtOps;

// _opcodes.json: {"opcodes": {"0x01": {"name": "Show_Message_A", "args": [{"name": "bank", "type": "EventBank"}...]}}}.
// NULL with the reason in err.
struct PortEvtOps *port_evt_ops_load(const char *path, char *err, int errlen);
void port_evt_ops_free(struct PortEvtOps *ops);

// Assembles text (UTF-8, '\n' or "\r\n"). where: the file's name for the errors ("0471.evt"). mod_bank: the byte a
// "bank=mod" argument becomes (a mod's numbered lines), -1 = bank=mod is an error. Returns the length, *out malloc'd;
// -1 with "where:line: reason" in err.
int port_evt_asm(const struct PortEvtOps *ops, const char *text, const char *where, int mod_bank, uint8_t **out,
                 char *err, int errlen);

// A whole file. Returns the length, or -1 (err).
int port_evt_asm_file(const struct PortEvtOps *ops, const char *path, const char *where, int mod_bank, uint8_t **out,
                      char *err, int errlen);

// --evt-asm DIR OUTDIR (tests): every NNNN.evt (or sXXX.evt) of DIR with DIR/_opcodes.json, bank=mod as 0xE0, each
// written as OUTDIR/<name>.bin. Prints "ok: N scripts" or the first error; 0 = ok.
int port_evt_asm_dir(const char *dir, const char *outdir);

#endif
