#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Attaches the native versions of the game's busiest functions (src/native) to the translated code of main.

native_units.py <translated file> <copy to write>
Prints the extra compiler flags and writes the changed copy, or prints nothing when the file holds none of these functions. Which file a
function is in depends on how the translator cut the module, so files are recognised by what they hold: a file is changed only when all the
places of a header are there exactly once. Anything unfamiliar (another game version) is compiled as it is.
After Aionios Native's tools/setup/xc3_setup.py (UNIT_CALLS)."""
import sys

CALLS = {   # header: (return address of the call, function called, replacement, which gets the function as its fallback)
    "xc3_vector.h": [("7100fa03b8", "f_7100f9fff0", "xc3_planes"), ("7100fa05b8", "f_7100f9fff0", "xc3_planes")],
    "xc3_occlusion.h": [("7100fc6ab0", "f_7100fc6c20", "xc3_occluders"), ("7100fc7790", "f_7100fc77a0", "xc3_sightline")],
    "xc3_grass_cells.h": [("710102a654", "f_7101492ae0", "xc3_grass_trig<false>"), ("710102a664", "f_7101492af0", "xc3_grass_trig<true>"),
                          ("710102a8a4", "f_7101492ae0", "xc3_grass_trig<false>"), ("710102a8b4", "f_7101492af0", "xc3_grass_trig<true>"),
                          ("710102aa80", "f_7101492ae0", "xc3_grass_trig<false>"), ("710102aa90", "f_7101492af0", "xc3_grass_trig<true>")],
}
TEXT = {    # header: (text, replacement)
    "xc3_occlusion.h": [("void f_7100fca250(Ctx *__restrict c) {", 'extern "C" void xc3_lifted_7100fca250(Ctx *__restrict c) {')],
    "xc3_grass_cells.h": [("void f_7101025820(Ctx *__restrict c) {", "void f_7101025820(Ctx *__restrict c) {\n  Xc3GrassPrefetch grass;"),
                          ("L_71010258ec:", "L_71010258ec: grass.visit(c->x[22]);")],
}
WALKER = ("0x7101118708ULL", "0x7101118768ULL", "void f_7101117de0(Ctx *__restrict c) {", "void f_7101114dc0(Ctx *__restrict c) {")


def convert(text):
    headers = []
    for header, calls in CALLS.items():
        edits = [(f"0x{lr}ULL; {fn}(c);", f"0x{lr}ULL; {to}(c, {fn});") for lr, fn, to in calls] + TEXT.get(header, [])
        if all(text.count(a) == 1 for a, _ in edits):
            for a, b in edits:
                text = text.replace(a, b)
            headers.append(header)
    if all(w in text for w in WALKER):      # the header takes over every indirect call of the file
        headers.append("xc3_query.h")
    return text, headers


def main():
    source, target = sys.argv[1:3]
    with open(source, encoding="utf-8", newline="") as f:
        text, headers = convert(f.read())
    if not headers:
        return
    with open(target, "w", encoding="utf-8", newline="") as f:
        f.write(text)
    print("-O3" if "xc3_query.h" in headers else "-O2", *(f"-include src/native/{h}" for h in headers))     # compile.sh runs in the repository


if __name__ == "__main__":
    main()
