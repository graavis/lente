#!/usr/bin/env python3
"""wav.py make <in.wav>          a few seconds of plucked chords, for the tests
wav.py same <a.wav> <b.wav> [s]   says how far two 32-bit float stereo files are apart, leaving out the first s seconds; fails if that can be heard"""
import array, math, struct, sys

def read(path):
    d = open(path, "rb").read(); i = 12
    while i < len(d):
        name, n = d[i:i + 4], struct.unpack("<I", d[i + 4:i + 8])[0]
        if name == b"data": a = array.array("f"); a.frombytes(d[i + 8:i + 8 + n // 4 * 4]); return a
        i += 8 + n + (n & 1)

if sys.argv[1] == "make":
    sr = 48000; x = array.array("h")
    for i in range(sr * 6):
        t = i / sr; k = t % 1.5; v = sum(math.sin(2 * math.pi * f * t) * math.exp(-k * 2) for f in (110, 220.5, 277.2, 329.6)) * .15
        for c in (v, v * .9): x.append(int(max(-1, min(1, c)) * 32767))
    b = x.tobytes(); open(sys.argv[2], "wb").write(b"RIFF" + struct.pack("<I", 36 + len(b)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 2, sr, sr * 4, 4, 16) + b"data" + struct.pack("<I", len(b)) + b)
else:
    a, b = read(sys.argv[2]), read(sys.argv[3]); skip = int(float(sys.argv[4]) * 96000) if len(sys.argv) > 4 else 0; a, b = a[skip:], b[skip:]; n = min(len(a), len(b)); loud = math.sqrt(sum(v * v for v in a) / max(1, len(a))); worst = max((abs(p - q) for p, q in zip(a, b)), default=1)
    ok = n > 400000 and len(a) == len(b) and loud > .01 and worst < 1e-4
    print("%s %d samples, level %.4f, largest difference %.2g" % ("ok   the same sound:" if ok else "FAIL", n, loud, worst)); sys.exit(not ok)
