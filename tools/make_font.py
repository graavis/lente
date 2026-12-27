#!/usr/bin/env python3
"""Cuts the two weights of Rounded M+ 1c that the window uses down to the letters it needs,
and writes them to ui/FontData.h.  Needs: pip install fonttools
usage: make_font.py MPLUSRounded1c-Bold.ttf MPLUSRounded1c-ExtraBold.ttf   (from github.com/google/fonts, ofl/mplusrounded1c)"""
import io, os, sys
from fontTools import subset
from fontTools.ttLib import TTFont

TEXT = "".join(map(chr, range(32, 127))) + "\u00bd\u00be\u2212\u2013"
here = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(here, "..", "ui", "FontData.h"), "w") as out:
    out.write("// Rounded M+ 1c, cut down by tools/make_font.py. Copyright 2016 The Rounded M+ Project Authors.\n"
              "// Under the SIL Open Font License 1.1, see pkg/FONT-LICENSE.txt.\n#pragma once\n")
    for name, path, text in (("kFontBold", sys.argv[1], TEXT), ("kFontExtraBold", sys.argv[2], "lente")):
        font = TTFont(path)
        opt = subset.Options(); opt.hinting = False; opt.layout_features = []; opt.name_IDs = [0, 1, 2, 13, 14]
        s = subset.Subsetter(opt); s.populate(text=text); s.subset(font)
        b = io.BytesIO(); font.save(b); d = b.getvalue()
        out.write("static const unsigned char %s[] = {\n" % name)
        for i in range(0, len(d), 32): out.write(",".join(map(str, d[i:i + 32])) + ",\n")
        out.write("};\n"); print(name, len(d), "bytes")
