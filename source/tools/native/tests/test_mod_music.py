"""Music in mods (docs/MODS.md, "Music"): music/NNN.ogg plays in place of the game's song NNN.

Usage: py -3.12 tools/native/tests/test_mod_music.py <tree>

Needs ffmpeg with libvorbis (the songs are tones made here).

--mod-check counts the songs; broken ones are refused, the file named (a name that is not a number, id 0 (the game's silence), id 255, a file
that is not Ogg Vorbis, LOOPSTART past the end).
In the game (--playtest in area 2, --wav):
  swap: every game song (001-053) is a 440 Hz tone: the field plays 440 Hz;
  loop: area 2's song 049 is 1 s of 440 Hz then 1 s of 660 Hz with LOOPSTART at 1 s: once past its first pass, only
        660 Hz is heard;
  --song 49 plays the game's song 49 from the first second; with --song-mod the mod's 440 Hz .ogg.
  new:  area 2's song is 60 (maps/area_002/area.json), music/060.ogg a 550 Hz tone: the field plays 550 Hz."""
import json
import shutil
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import numpy as np


def tone(path, parts, loopstart=None):
    """parts: [(Hz, seconds)] one after the other, 44.1 kHz stereo Ogg Vorbis."""
    ins, flt = [], ""
    for i, (hz, sec) in enumerate(parts):
        ins += ["-f", "lavfi", "-i", f"sine=frequency={hz}:sample_rate=44100:duration={sec}"]
        flt += f"[{i}:a]"
    meta = ["-metadata", f"LOOPSTART={loopstart}"] if loopstart is not None else []
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", *ins, "-filter_complex",
                    f"{flt}concat=n={len(parts)}:v=0:a=1,volume=4", "-ac", "2", "-c:a", "libvorbis", "-q:a", "4",
                    *meta, str(path)], check=True)


def manifest(mod):
    mod.mkdir(parents=True, exist_ok=True)
    (mod / "manifest.json").write_text(json.dumps({
        "id": mod.name, "name": mod.name, "version": "1.0", "api": 2,
        "rulesets": [{"key": "p", "base": "none", "name": {"en-US": "P"}, "description": {"en-US": "music"}}]}),
        encoding="utf-8")


def check(exe, mod):
    r = subprocess.run([str(exe), "--mod-check", str(mod)], cwd=exe.parent, capture_output=True, text=True,
                       encoding="utf-8", errors="replace", timeout=300)
    return r.returncode, r.stdout + r.stderr


def play(exe, mods, wav, frames=1500):
    r = subprocess.run([str(exe), "--hidden", "--mute", "--scale", "1", "--mods", str(mods), "--playtest",
                        "mod:music_t:p@2,7,5", "--frames", str(frames), "--wav", str(wav)], cwd=exe.parent,
                       capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600)
    return r.stderr


def peaks(wav, t0, t1):
    """The loudest frequency of each second from t0 to t1 (left channel)."""
    w = wave.open(str(wav))
    d = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, 2)[:, 0].astype(float)
    out = []
    for t in range(t0, t1):
        s = d[t * 48000:(t + 1) * 48000]
        out.append(int(np.argmax(np.abs(np.fft.rfft(s))[20:]) + 20) if len(s) == 48000 and s.any() else 0)
    return out


def main(tree):
    exe = Path(tree).resolve() / "build_native/medabots.exe"
    if not shutil.which("ffmpeg"):
        return "no ffmpeg"
    tmp = Path(tempfile.mkdtemp(prefix="mb_music_"))
    try:
        a440 = tmp / "a440.ogg"
        tone(a440, [(440, 2)])
        # ---- --mod-check
        mod = tmp / "ok/music_t"
        manifest(mod)
        (mod / "music").mkdir()
        for i in range(1, 54):
            shutil.copy(a440, mod / f"music/{i:03d}.ogg")
        (mod / "music/readme.txt").write_text("not a song")
        rc, txt = check(exe, mod)
        if rc or "music: 53 songs" not in txt:
            return f"--mod-check: {txt[-300:]}"
        cases = [("music/5.ogg", lambda p: shutil.copy(a440, p), "a song is named by its number"),
                 ("music/0049.ogg", lambda p: shutil.copy(a440, p), "a song is named by its number"),
                 ("music/000.ogg", lambda p: shutil.copy(a440, p), "song 0 is the game's silence"),
                 ("music/255.ogg", lambda p: shutil.copy(a440, p), "a song id is 0-254"),
                 ("music/010.ogg", lambda p: p.write_bytes(b"RIFF....WAVE"), "not an Ogg Vorbis file"),
                 ("music/011.ogg", lambda p: tone(p, [(440, 1)], loopstart=44100 * 5), "LOOPSTART is past")]
        for i, (name, make, want) in enumerate(cases):
            bad = tmp / f"bad{i}/music_bad"
            manifest(bad)
            (bad / "music").mkdir()
            make(bad / name)
            rc, txt = check(exe, bad)
            if not rc and "error" not in txt or name not in txt or want not in txt:
                return f"broken {name} ({want}): {txt[-300:]}"

        # ---- in the game
        swap = tmp / "swap"
        shutil.copytree(tmp / "ok", swap)
        log = play(exe, swap, tmp / "swap.wav")
        p = peaks(tmp / "swap.wav", 10, 14)
        if "port: music song 49" not in log or any(abs(f - 440) > 3 for f in p):
            return f"swap: peaks {p} (440 Hz expected)\n{log[-300:]}"

        loop = tmp / "loop"
        shutil.copytree(tmp / "ok", loop)
        tone(loop / "music_t/music/049.ogg", [(440, 1), (660, 1)], loopstart=44100)
        play(exe, loop, tmp / "loop.wav", 1800)
        p = peaks(tmp / "loop.wav", 14, 20)
        if any(abs(f - 660) > 3 for f in p):
            return f"loop: peaks {p} (only 660 Hz past the first pass)"

        new = tmp / "new"
        m = new / "music_t"
        manifest(m)
        (m / "music").mkdir()
        tone(m / "music/060.ogg", [(550, 2)])
        (m / "maps/area_002").mkdir(parents=True)
        (m / "maps/area_002/area.json").write_text(json.dumps({"id": 2, "song": 60}), encoding="utf-8")
        log = play(exe, new, tmp / "new.wav")
        p = peaks(tmp / "new.wav", 10, 14)
        if "port: music song 60" not in log or any(abs(f - 550) > 3 for f in p):
            return f"new: peaks {p} (550 Hz expected)\n{log[-300:]}"
        # --song ID (--song-mod DIR): the song alone from the first frame, the game's or the mod's
        for name, extra, want in (("g49", [], None), ("m49", ["--song-mod", str(tmp / "ok/music_t")], 440)):
            r = subprocess.run([str(exe), "--hidden", "--mute", "--scale", "1", "--song", "49", *extra, "--frames",
                                "400", "--wav", str(tmp / f"{name}.wav")], cwd=exe.parent, capture_output=True,
                               text=True, encoding="utf-8", errors="replace", timeout=300)
            p = peaks(tmp / f"{name}.wav", 0, 5)
            if 0 in p or (want and any(abs(f - want) > 3 for f in p)):
                return f"--song 49 {' '.join(extra)}: peaks {p}\n{r.stderr[-300:]}"
        return None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    err = main(sys.argv[1])
    if err:
        print("FAIL:", err)
        sys.exit(1)
    print("PASS: 53 songs counted, 6 broken ones refused; in the game a swapped song, its LOOPSTART and new song 60; --song and --song-mod")
