// The save inside a file the player gives, as the game finds it (platform/pc/port_save.c, port_save_find): the 8 KB of
// the EEPROM, at the start or after the 128 KB some emulators put first, or the 64 KB big save. null: there is none.
const has = (b, at, s) => b.length >= at + s.length && [...s].every((c, i) => b[at + i] === c.charCodeAt(0));

export function findSave(b) {
  for (const at of [0, 0x20000])
    if (b.length >= at + 0x2000 && has(b, at, "2TORADEM")) return b.slice(at, at + 0x2000);
  return b.length >= 0x10000 && has(b, 0, "MEDAROT2") ? b.slice() : null;
}
