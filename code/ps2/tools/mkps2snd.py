#!/usr/bin/env python3
"""ps2snd.pk3: the sounds as SPU ADPCM (<name>.adp), for the SPU2's voices
(code/ps2/snd_ps2.cpp, s_ps2hw 1: a sound's .adp is taken before its .wav or
.mp3, so the PS2 neither unpacks nor encodes it at its load).

Every sound/ file of the game's pk3s (.wav and .mp3; the music, music/, is
streamed and stays as it is) is made 16-bit mono at 22050 Hz (the engine's
mixing rate: its loader resamples every sound to it) with ffmpeg, into a pk3
of .wav, and quake3's ps2conv makes the .adp of each.

usage: mkps2snd.py BASEDIR OUT.pk3 [PS2CONV]   (BASEDIR: the game's base/)
"""
import os
import subprocess
import sys
import tempfile
import zipfile
from concurrent.futures import ThreadPoolExecutor

RATE = 22050


def to_wav(data):
    """the sound file's bytes as a 16-bit mono .wav at RATE, or None"""
    r = subprocess.run(["ffmpeg", "-v", "error", "-i", "pipe:0", "-ac", "1", "-ar", str(RATE),
                        "-c:a", "pcm_s16le", "-f", "wav", "pipe:1"],
                       input=data, capture_output=True)
    return r.stdout if r.returncode == 0 and r.stdout else None


def main():
    base, out = sys.argv[1], sys.argv[2]
    here = os.path.dirname(os.path.abspath(__file__))
    conv = sys.argv[3] if len(sys.argv) > 3 else os.path.join(
        here, "../../../../../build/games/quake3/ps2conv/ps2conv")
    # the sounds by their name without extension: a later pk3 wins
    files = {}
    for p in sorted(os.listdir(base)):
        if not p.endswith(".pk3") or p in ("ps2tex.pk3", "ps2snd.pk3"):
            continue
        z = zipfile.ZipFile(os.path.join(base, p))
        for n in z.namelist():
            low = n.lower()
            if low.startswith("sound/") and low.endswith((".wav", ".mp3")):
                files[low[:-4]] = (os.path.join(base, p), n)
    with tempfile.TemporaryDirectory() as tmp:
        def one(item):
            name, (pk3, n) = item
            with zipfile.ZipFile(pk3) as z:
                return name, to_wav(z.read(n))
        made = 0
        with zipfile.ZipFile(os.path.join(tmp, "snd.pk3"), "w", zipfile.ZIP_STORED) as w:
            with ThreadPoolExecutor(os.cpu_count() or 4) as ex:
                for name, wav in ex.map(one, sorted(files.items())):
                    if wav is None:
                        print("mkps2snd: skipped", name, file=sys.stderr)
                        continue
                    w.writestr(name + ".wav", wav)
                    made += 1
        print(f"mkps2snd: {made} of {len(files)} sounds")
        subprocess.run([conv, "snd", os.path.abspath(out), tmp], check=True)


if __name__ == "__main__":
    main()
