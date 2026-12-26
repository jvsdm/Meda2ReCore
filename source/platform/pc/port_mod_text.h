// The mods' dialogue lines: encoded in the game's text codes and kept in text banks of their own, which the map
// scripts reach with a bank byte of 0xF0 and up (port_scenes.c writes it for s:say).
#ifndef PORT_MOD_TEXT_H
#define PORT_MOD_TEXT_H
#include <stdint.h>

#define PORT_MOD_TEXT_BANK0 0xF0   // the bank byte of the first mod with lines (the game's banks are bytes 0..17)
#define PORT_MOD_TEXT_BANKS 15

// One line in the game's text codes, the format of ../Medabots/tools/text_build.py: the font's characters,
// "|" new line (FD), "||" new box (FC), "<FB 00 44 00>" raw bytes; FF 00 is added at the end. Returns the bytes
// written, or -1 with the reason in err (a character the font does not have, a broken <..>, no room).
int port_text_encode(const char *utf8, uint8_t *out, int cap, char *err, int errcap);

// A line for the bank byte `bank` (PORT_MOD_TEXT_BANK0 + n): its id in the bank, or -1 (bad bank, too many lines,
// the text does not encode: the reason in err).
int port_mod_text_add(int bank, const char *utf8, char *err, int errcap);

// The line pointers of bank byte `bank` (the shape of gTextBankTables' entries), or NULL when no mod uses it.
const uint32_t *port_mod_text_table(int bank);

#define PORT_MOD_NUM_BANK0 0xE0 // a script's bank=mod: bank byte PORT_MOD_TEXT_BANK0 + n written as 0xE0 + n, id = key
#define PORT_MOD_LINE_MAX 4096  // bytes of one encoded line

// A numbered line (messages.txt key of digits, "921 = ..."): key -> its id in the bank, for language code.
void port_mod_text_number(int bank, const char *code, int key, int id);
// The id of numbered line `key` of bank byte `bank` (PORT_MOD_TEXT_BANK0 + n) in the language shown, else en-US, else
// the first language that has it; -1 none.
int port_mod_text_resolve(int bank, int key);

// A line by its messages.txt key (any key, digits or not): recorded as read, for battles/NNN.json's "line".
void port_mod_text_name(int bank, const char *code, const char *key, int id);
// The id of line `key` of bank byte `bank` in the language shown, else en-US, else the first language that has it;
// -1 none.
int port_mod_text_find(int bank, const char *key);
// The encoded bytes of line id of bank byte `bank` (they end FF 00), or NULL.
const uint8_t *port_mod_text_bytes(int bank, int id);

// Forgets every mod line (before the mods are applied again for another save).
void port_mod_text_clear(void);

// --text-encode FILE (tests): encodes the line in FILE (UTF-8: Windows hands argv over in its own code page) and
// prints the bytes in hex, or the error. The exit code: 0 ok, 1 error.
int port_text_encode_print(const char *path);

#endif
