#!/usr/bin/env python3
"""ps2raw.pk3: game files the PS2 reads where they lie, stored (not packed),
each at a multiple of 16 bytes. The PS2 maps the file into virtual memory
(code/ps2/ps2_pakmap.c): its pages are read when touched and, never written,
dropped when memory is needed, without the swap file, and these files take
nothing of the game's memory (the zone).

- the animations (.gla) as they are (_humanoid.gla alone is 11.8 MB);
- the music (music/*.mp3) as they are, and each also as SPU ADPCM in stereo
  (<name>.ads), for the SPU2's voices (maxsdk's ADPCM stream: the EE does not
  decode it). ffmpeg makes it 16-bit stereo at RATE (the engine's mixing rate,
  as the MP3 decoder gives it now), quake3's ps2conv encodes each side.

.ads layout (little-endian):
    char  magic[4]   "ADS1"
    u32   rate       Hz
    u32   samples    of each side
    u32   chunk      bytes of one side in a pair (CHUNK)
    then pairs: CHUNK bytes of the left side's ADPCM, CHUNK of the right's
    (blocks of 16 bytes for 28 samples, no flags: the stream loops and ends
    them itself); the last pair padded with silent blocks.

usage: mkps2raw.py BASEDIR OUT.pk3 [PS2CONV]   (BASEDIR: the game's base/)
"""
import os
import struct
import subprocess
import sys
import tempfile
import zipfile
from concurrent.futures import ThreadPoolExecutor

ALIGN = 16  # the data of each file: the PS2 reads its words where they lie
RATE = 22050
CHUNK = 0x800

SKIP = ("ps2tex.pk3", "ps2snd.pk3", "ps2raw.pk3")


def wanted(low):
    return low.endswith(".gla") or is_music(low)


def is_music(low):
    return low.startswith("music/") and low.endswith(".mp3")


def to_wav(data, channel):
    """one side (0 left, 1 right) of the sound as a 16-bit mono .wav at RATE"""
    r = subprocess.run(["ffmpeg", "-v", "error", "-i", "pipe:0", "-af", f"pan=mono|c0=c{channel}",
                        "-ar", str(RATE), "-c:a", "pcm_s16le", "-f", "wav", "pipe:1"],
                       input=data, capture_output=True)
    return r.stdout if r.returncode == 0 and r.stdout else None


def ads(left, right):
    """two .adp (ps2conv: "ADP1", rate, samples, blocks) as one .ads"""
    (rl, nl), (rr, nr) = struct.unpack_from("<II", left, 4), struct.unpack_from("<II", right, 4)
    assert left[:4] == right[:4] == b"ADP1" and rl == rr == RATE, "not ps2conv's .adp"
    n = min(nl, nr)

    def side(a):
        b = bytearray(a[12:12 + (n + 27) // 28 * 16])
        for i in range(1, len(b), 16):
            b[i] = 0  # no flags
        b += bytes(-len(b) % CHUNK)  # silent blocks: filter 0, shift 0, data 0
        return b
    l, r = side(left), side(right)
    out = bytearray(struct.pack("<4sIII", b"ADS1", RATE, n, CHUNK))
    for o in range(0, len(l), CHUNK):
        out += l[o:o + CHUNK] + r[o:o + CHUNK]
    return bytes(out)


def music_ads(music, conv):
    """the music's .ads by name (music/<x>.ads)"""
    with tempfile.TemporaryDirectory() as tmp:
        def one(item):
            name, (pk3, n) = item
            with zipfile.ZipFile(pk3) as z:
                data = z.read(n)
            return name, to_wav(data, 0), to_wav(data, 1)
        with zipfile.ZipFile(os.path.join(tmp, "m.pk3"), "w", zipfile.ZIP_STORED) as w:
            with ThreadPoolExecutor(os.cpu_count() or 4) as ex:
                for name, l, r in ex.map(one, sorted(music.items())):
                    if l is None or r is None:
                        print("mkps2raw: skipped", name, file=sys.stderr)
                        continue
                    w.writestr(f"sound/l/{name[:-4]}.wav", l)
                    w.writestr(f"sound/r/{name[:-4]}.wav", r)
        adp = os.path.join(tmp, "adp.pk3")
        subprocess.run([conv, "snd", adp, tmp], check=True, stdout=subprocess.DEVNULL)
        made = {}
        with zipfile.ZipFile(adp) as z:
            names = set(z.namelist())
            for name in music:
                ln, rn = f"sound/l/{name[:-4]}.adp", f"sound/r/{name[:-4]}.adp"
                if ln in names and rn in names:
                    made[name[:-4] + ".ads"] = ads(z.read(ln), z.read(rn))
        return made


def main():
    base, out = sys.argv[1], sys.argv[2]
    here = os.path.dirname(os.path.abspath(__file__))
    conv = sys.argv[3] if len(sys.argv) > 3 else os.path.join(
        here, "../../../../../build/games/quake3/ps2conv/ps2conv")
    # by lower-case name: a later pk3 wins, as in the game's file system
    files = {}
    for p in sorted(os.listdir(base)):
        if not p.endswith(".pk3") or p in SKIP:
            continue
        z = zipfile.ZipFile(os.path.join(base, p))
        for n in z.namelist():
            if wanted(n.lower()):
                files[n.lower()] = (os.path.join(base, p), n)
    made = music_ads({k: v for k, v in files.items() if is_music(k)}, conv)
    tmp = out + ".tmp"
    total = 0

    def add(w, name, data):
        # an extra field (zipalign's id, 0xD935) pads the local header so
        # that the data starts at a multiple of ALIGN
        zi = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
        zi.compress_type = zipfile.ZIP_STORED
        at = w.fp.tell() + 30 + len(name.encode()) + 6
        pad = -at % ALIGN
        zi.extra = struct.pack("<HHH", 0xD935, 2 + pad, ALIGN) + bytes(pad)
        w.writestr(zi, data)
    with zipfile.ZipFile(tmp, "w", zipfile.ZIP_STORED) as w:
        for name, (pk3, n) in sorted(files.items()):
            with zipfile.ZipFile(pk3) as z:
                data = z.read(n)
            add(w, name, data)
            total += len(data)
        for name, data in sorted(made.items()):
            add(w, name, data)
            total += len(data)
    os.replace(tmp, out)
    print(f"mkps2raw: {len(files)} files and {len(made)} .ads, {total >> 10} KB")


if __name__ == "__main__":
    main()
