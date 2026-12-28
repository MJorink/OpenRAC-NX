#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds dkgl's shader pack (renderer/dkgl/dkgl.h) from programs a Vulkan build dumped with
# OPENRAC_DUMP_SHADERS: for each <key>.prog with its .vert/.frag sources, the SPIR-V the Vulkan
# backend compiled goes through SPIRV-Cross (GLSL 460) and uam (deko3d's compiler) into
# <pack key>.vert.dksh / .frag.dksh, beside a copy of the .prog (its reflection). The pack key is
# FNV-1a 64 over "vertex source\0fragment source\0", what dkgl hashes at glLinkProgram.
# Compute programs (the Vulkan backend's own culling) are skipped.
#
#   dk_pack.py DUMP_DIR... --out PACK_DIR --spirv-cross PATH --uam PATH
# A vertex output the program's fragment shader does not read is made a plain variable: uam compiles
# each stage alone, so it would keep it, and the world's vertices wrote 37 components for 8 to 20 read.
import argparse, os, re, shutil, struct, subprocess, sys

def fnv(*parts):
    h = 0xcbf29ce484222325
    for p in parts:
        for c in p + b"\0":
            h = ((h ^ c) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return h

def spirv_words(blob):
    at = 0
    out = []
    for _ in range(3):  # vertex, fragment, compute
        n = struct.unpack_from("<I", blob, at)[0]
        at += 4
        out.append(blob[at:at + 4 * n])
        at += 4 * n
    return out

def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    return r.returncode, (r.stdout + r.stderr).strip()

INTERFACE = re.compile(r"^layout\(location = (\d+)\)\s*(?:(?:flat|smooth|noperspective|centroid)\s+)*(in|out)\s+"
                       r"(\w+ (\w+)(?:\[\d+\])?;)", re.M)

def drop_unread_outputs(vert, frag):
    """`vert` with the outputs `frag` (both SPIRV-Cross's GLSL) does not name past their declaration as globals."""
    read = {m[1] for m in INTERFACE.finditer(frag)
            if m[2] == "in" and len(re.findall(rf"\b{m[4]}\b", frag)) > 1}
    return INTERFACE.sub(lambda m: m[3] if m[2] == "out" and m[1] not in read else m[0], vert)

JOINT = re.compile(r"^( +)mat4 (\w+) = (mat4\(texelFetch\(palette_texture, .*\) \* (weights\.[xyzw]));$", re.M)

def skip_weightless_joints(vert):
    """`vert` (SPIRV-Cross's GLSL) fetching a joint's matrix, four texels, only for a weight other than 0: most
    vertices of a moby hang on one or two joints of the four, and the others added 0 x a matrix."""
    text, joints = JOINT.subn(r"\1mat4 \2 = mat4(0.0);\n\1if (\4 != 0.0)\n\1{\n\1    \2 = \3;\n\1}", vert)
    if joints not in (0, 4) or (joints == 0 and "texelFetch(palette_texture" in vert):
        raise RuntimeError(f"skinning not as expected: {joints} joints found")
    return text

def lighter_vertex(vert, frag):
    """The changes to a vertex stage, in turn."""
    return drop_unused_builtins(skip_weightless_joints(drop_unread_outputs(vert, frag)))

def drop_unused_builtins(vert):
    """`vert` (SPIRV-Cross's GLSL) without the point size, which nothing here draws points with, and without the
    clip distances where it skins nothing: only the mobys' draws turn those on (scene/level_renderer.cpp)."""
    vert = re.sub(r"^ +gl_PointSize = 1\.0;\n", "", vert, flags=re.M)
    if "palette_texture" not in vert and "picture_scale" in vert:
        vert = vert.replace("out float gl_ClipDistance[2];\n", "")
        vert = re.sub(r"^ +gl_ClipDistance\[[01]\] = \w+;\n", "", vert, flags=re.M)
    return vert

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dumps", nargs="+")
    ap.add_argument("--out", required=True)
    ap.add_argument("--spirv-cross", default="spirv-cross")
    ap.add_argument("--uam", default="uam")
    ap.add_argument("--work", default=None)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    work = a.work or os.path.join(a.out, "..", "dk_pack_work")
    os.makedirs(work, exist_ok=True)
    made, failed, warnings = 0, 0, []
    seen = set()
    for dump in a.dumps:
        for name in sorted(os.listdir(dump)):
            if not name.endswith(".prog"):
                continue
            base = os.path.join(dump, name[:-5])
            if not (os.path.exists(base + ".vert") and os.path.exists(base + ".frag")):
                continue  # compute
            vert = open(base + ".vert", "rb").read()
            frag = open(base + ".frag", "rb").read()
            key = fnv(vert, frag)
            if key in seen:
                continue
            seen.add(key)
            blob = open(base + ".prog", "rb").read()
            vs, fs, _ = spirv_words(blob)
            ok = True
            glsl = {}
            for stage, spv in (("vert", vs), ("frag", fs)):
                w = os.path.join(work, f"{key:016x}.{stage}")
                open(w + ".spv", "wb").write(spv)
                flip = ["--flip-vert-y"] if stage == "vert" else []  # deko3d 0.5: row 0 at NDC y = -1 (dkgl.h)
                rc, log = run([a.spirv_cross, w + ".spv", "--version", "460", "--no-es", *flip, "--output", w + ".glsl"])
                if rc != 0:
                    print(f"FAIL {key:016x} {stage} spirv-cross: {log}", file=sys.stderr)
                    ok = False
                    continue
                glsl[stage] = open(w + ".glsl").read()
            if ok:
                vert_text = lighter_vertex(glsl["vert"], glsl["frag"])
                open(os.path.join(work, f"{key:016x}.vert.glsl"), "w").write(vert_text)
            for stage in ("vert", "frag") if ok else ():
                w = os.path.join(work, f"{key:016x}.{stage}")
                out = os.path.join(a.out, f"{key:016x}.{stage}.dksh")
                rc, log = run([a.uam, "-s", stage, "-o", out, w + ".glsl"])
                if rc != 0 or not os.path.exists(out):
                    print(f"FAIL {key:016x} {stage} uam: {log}", file=sys.stderr)
                    ok = False
                elif log:
                    warnings.append(f"{key:016x} {stage}: {log}")
            if ok:
                shutil.copyfile(base + ".prog", os.path.join(a.out, f"{key:016x}.prog"))
                made += 1
            else:
                failed += 1
    for w in warnings:
        print("warning", w)
    print(f"pack: {made} programs, {failed} failed -> {a.out}")
    return 1 if failed else 0

if __name__ == "__main__":
    sys.exit(main())
