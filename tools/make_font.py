#!/usr/bin/env python3
"""Cuts the weights of Montserrat that the window uses down to the letters it needs,
and writes them to ui/FontData.h.  Needs: pip install fonttools
usage: make_font.py "Montserrat[wght].ttf"   (from github.com/google/fonts, ofl/montserrat)"""
import io, os, sys
from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

TEXT = "".join(map(chr, range(32, 127))) + "\u00bd\u00be\u2212\u2013"
here = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(here, "..", "ui", "FontData.h"), "w") as out:
    out.write("// Montserrat, cut down by tools/make_font.py. Copyright 2024 The Montserrat.Git Project Authors.\n"
              "// Under the SIL Open Font License 1.1, see pkg/FONT-LICENSE.txt.\n#pragma once\n")
    for name, weight, text in (("kFontMedium", 500, TEXT), ("kFontSemiBold", 600, TEXT), ("kFontBold", 700, TEXT), ("kFontExtraBold", 800, "LENTE")):
        font = instancer.instantiateVariableFont(TTFont(sys.argv[1]), {"wght": weight})
        opt = subset.Options(); opt.hinting = False; opt.layout_features = ["kern"]; opt.name_IDs = [0, 1, 2, 13, 14]
        s = subset.Subsetter(opt); s.populate(text=text); s.subset(font)
        b = io.BytesIO(); font.save(b); d = b.getvalue()
        out.write("static const unsigned char %s[] = {\n" % name)
        for i in range(0, len(d), 32): out.write(",".join(map(str, d[i:i + 32])) + ",\n")
        out.write("};\n"); print(name, len(d), "bytes")
