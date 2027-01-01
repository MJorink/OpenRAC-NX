#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds dkgl's shader pack (polaris/backends/dkgl/dkgl.h) from programs a Vulkan build dumped with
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
    """`vert` (SPIRV-Cross's GLSL) without the point size, which nothing here draws points with. The clip distances
    stay: the OpenGL backend turns on the planes that a program's source writes (polaris/backends/opengl/draws.cpp)."""
    return re.sub(r"^ +gl_PointSize = 1\.0;\n", "", vert, flags=re.M)

# With --twins only: dkgl draws with them when glVertexKind names one, and the renderer no longer does (Polaris, launcher
# v1.3.0). Kept for the speedups to be brought back.
# The lighter twins of a mesh program (<key>.static.*.dksh, <key>.moby.*.dksh): the same picture from fewer
# inputs, outputs and registers, for the draws the scene code names (gl::glVertexKind) because every
# vertex of theirs has the values written here as constants. A program without them is drawn as it is.
#   static: neither skinned nor lit as a moby, and lit already or not to be lit (lighting 0).
#   moby:   every instance lit as a moby (|moby_light.w| > 0.5), none a lit tie nor of the 2D layer (w > 1.5),
#           which is cut at the picture's sides: dkgl draws these with the clip planes off.
#   depth:  static's position alone and no fragment stage (<key>.depth.vert.dksh), where the fragment stage
#           discards nothing: the depth static will draw. uam must compile both positions to the same operations.
TWINS = {
    "static": {"vert": {"moby_light": "vec4(0.0)", "moby_ambient": "vec4(0.0)", "palette": "-1.0",
                        "joints": "uvec4(0u)", "weights": "vec4(0.0)"},
               "frag": {"v_lit": "1", "v_glow": "0", "v_normal": "vec3(0.0)"}},
    "moby": {"vert": {}, "frag": {"v_lit": "1", "v_normal": "vec3(0.0)"}},
}

def replace_once(text, old, new):
    if text.count(old) != 1:
        raise RuntimeError(f"mesh shader not as expected: {text.count(old)} times {old!r}")
    return text.replace(old, new)

def constant_inputs(text, values):
    """`text` (SPIRV-Cross's GLSL) with the inputs `values` names as constants."""
    for name, value in values.items():
        text, n = re.subn(rf"^layout\(location = \d+\) (?:flat )?in (\w+) {name};$", rf"const \1 {name} = {value};",
                          text, flags=re.M)
        if n > 1:
            raise RuntimeError(f"input {name} declared {n} times")
    return text

def sum_joints_in_turn(vert):
    """`vert` (after skip_weightless_joints) adding each joint's matrix to the sum as it is fetched, in the order
    it added all four at the end: the same sums from a third of the registers."""
    joint = re.compile(r"^( +)mat4 (\w+) = mat4\(0\.0\);\n( +if \(weights\.[xyzw] != 0\.0\)\n +\{\n)( +)\2 = (.*;)\n", re.M)
    names = [m[2] for m in joint.finditer(vert)]
    if len(names) != 4:
        raise RuntimeError(f"skinning not as expected: {len(names)} joints found")
    def fetch(m):
        head = f"{m[1]}vec4 skin_sum[4] = vec4[](vec4(0.0), vec4(0.0), vec4(0.0), vec4(0.0));\n" if m[2] == names[0] else ""
        adds = "".join(f"{m[4]}skin_sum[{c}] += {m[2]}[{c}];\n" for c in range(4))
        return f"{head}{m[3]}{m[4]}mat4 {m[2]} = {m[5]}\n{adds}"
    vert = joint.sub(fetch, vert)
    a, b, c, d = names
    for column in range(4):
        vert = replace_once(vert, f"(({a}[{column}] + {b}[{column}]) + {c}[{column}]) + {d}[{column}]",
                            f"skin_sum[{column}]")
    return vert

LIGHT_WORD = """layout(binding = 2, std140) uniform LightColours { uvec4 words[4096]; } light_colours[14];
uint light_word(uint i)
{
    uvec4 w = light_colours[i >> 14].words[(i >> 2) & 4095u];
    uvec2 p = (i & 2u) != 0u ? w.zw : w.xy;
    return (i & 1u) != 0u ? p.y : p.x;
}"""

def lights_from_buffers(vert):
    """`vert` reading the light texture's texels from dkgl's linear copy of it (Image::linear, kLinearBinding and
    kLinearBuffers in dkgl_internal.h), which a vertex stage has sooner than a texel. All four words are read and one
    is picked: uam rounds an address in a uniform buffer down to 16 bytes, so words[..][i & 3] reads the first."""
    vert, n = re.subn(r"^layout\(binding = \d+\) uniform sampler2D light_texture;$", LIGHT_WORD, vert, flags=re.M)
    vert, m = re.subn(r"texelFetch\(light_texture, ivec2\((\w+) % 1024, \1 / 1024\), 0\)",
                      r"unpackUnorm4x8(light_word(uint(\1)))", vert)
    if (n, m) != (1, 1):
        raise RuntimeError(f"light texture not as expected: declared {n} times, read {m} times")
    return vert

JOINTS = """struct Joint { vec4 c0; vec4 c1; vec4 c2; vec4 c3; };
layout(binding = 2, std140) uniform Joints { Joint joints[1024]; } joint_columns[14];"""

def joints_from_buffers(vert):
    """`vert` reading the joints' columns from dkgl's linear copy of the palette texture, as lights_from_buffers
    reads the lights: the same floats, sooner than texels. A struct a joint, so that uam makes one address of it."""
    vert, n = re.subn(r"^layout\(binding = \d+\) uniform sampler2D palette_texture;$", JOINTS, vert, flags=re.M)
    vert, m = re.subn(r"int (\w+) = 4 \* (\(\w+ \+ int\(joints\.[xyzw]\)\));\n( +)ivec2 (\w+) = ivec2\(\1 % 1024, \1 / 1024\);",
                      r"uint \4 = uint\2;", vert)
    vert, k = re.subn(r"texelFetch\(palette_texture, (\w+)(?: \+ ivec2\((\d), 0\))?, 0\)",
                      lambda f: f"joint_columns[{f[1]} >> 10].joints[{f[1]} & 1023u].c{f[2] or 0}", vert)
    if (n, m, k) != (1, 4, 16):
        raise RuntimeError(f"palette texture not as expected: declared {n} times, {m} joints, {k} columns read")
    return vert

# effect_quad.frag for quads of one colour, which are nearly all: the colour comes flat and weighed already, so the
# fragment stage interpolates two values less, divides once less, and does not weigh each channel in two steps. The same
# colours: the parts it folds are whole numbers over powers of two, within the margins the shader's floors leave. The pair
# run's texture is picked by its index (tex_T2 and tex_T0 follow each other), not by a branch that interpolated ST twice.
# over: (Cs - Cd) As + Cd, whose source_scale is 5 (As, cut).
# Measured (2026-12-31): a smoke pixel costs its instructions and its texel; blending, the depth test and the discard cost
# nothing. So: colours are scaled for their limit to be 1, where the GPU clamps for nothing. "over" leaves the last rounding to
# the target, as effect_quad.frag does; "flat" may not (added light then comes out up to 8 steps off).
# Each in three: any quad; "one", no pair run, so the texture is tex_T0; "facing", that and all four corners equally
# far from the camera, where interpolation needs no division by W.
FLAT_QUAD = """layout(binding = 1) uniform sampler2D pair_textures[2];

layout(location = 2) %(straight)sin vec3 v_stq;
%(pair)slayout(location = 3) flat in vec4 v_colour;
layout(location = 0) out vec4 out_colour;

void main()
{
    vec4 t = texture(pair_textures[%(which)s], v_stq.xy);
    float a = floor(floor(((t.w * 255.0) * _12.tex_alpha_scale) + 0.05) * v_colour.w);
    a = %(alpha)s;
    if (a <= 0.0)
        discard;
    vec3 c = clamp(v_colour.xyz * t.xyz, vec3(0.0), vec3(1.0));
    out_colour = vec4(%(weigh)s, a);
}
"""
FLAT_BLENDS = {
    "flat": {"alpha": "min(a, 255.0) * (1.0 / 128.0)",
             "weigh": "floor(fma(c, vec3(a * 255.0), vec3(0.001))) * (1.0 / 255.0)"},
    "over": {"alpha": "clamp(a * (1.0 / 128.0), 0.0, 1.0)",
             "weigh": "clamp(fma(c, vec3(a), vec3(-0.498 / 255.0)), vec3(0.0), vec3(1.0))"},
}
FLAT_KINDS = {
    "": {"straight": "", "pair": "layout(location = 0) flat in float v_pair;\n", "which": "floatBitsToInt(v_pair)"},
    "-one": {"straight": "", "pair": "", "which": "1"},
    "-facing": {"straight": "noperspective ", "pair": "", "which": "1"},
}

def flat_quads(vert, frag):
    """The twins of effect_quad.frag's program (above)."""
    samplers = "layout(binding = 1) uniform sampler2D tex_T2;\nlayout(binding = 2) uniform sampler2D tex_T0;\n"
    if frag.count(samplers) != 1 or "} _12;" not in frag:
        raise RuntimeError("effect quad shader not as expected")
    vert = replace_once(vert, "    v_colour = colour * 255.0;",
                        "    v_colour = floor((colour * 255.0) + vec4(0.01)) * vec4(1.0 / 128.0);")
    vert = replace_once(vert, "    v_pair = pair;", "    v_pair = intBitsToFloat(pair > 0.5 ? 0 : 1);")
    vert = replace_once(vert, "    v_colour *= gl_Position.w;\n", "")
    out = {}
    for kind, parts in FLAT_KINDS.items():
        for blend, sums in FLAT_BLENDS.items():
            f = frag[:frag.index(samplers)] + FLAT_QUAD % (parts | sums)
            out[blend + kind] = drop_unread_outputs(vert, f), f
    return out

def twins(vert, frag):
    """The lighter stages of a mesh program, {twin: (vertex, fragment)}, from lighter_vertex's and SPIRV-Cross's GLSL; empty for
    another program, and for one whose fragment stage reads more than the game's own look needs."""
    if "v_pair" in frag and "v_colour_w" in frag and "16384.0" in frag:
        return flat_quads(vert, frag)
    light = "abs(dot(normalize(v_normal), "
    if "uniform sampler2D light_texture;" not in vert or frag.count(light) != 1 or len(re.findall(r"\bv_normal\b", frag)) != 2:
        return {}
    out = {}
    skinned = "palette_texture" in vert
    for twin, values in TWINS.items():
        if twin == "moby" and not skinned:
            continue
        f = constant_inputs(frag, values["frag"])
        v = constant_inputs(vert, values["vert"])
        if twin == "static" and skinned:
            v = replace_once(v, "_35.skinning != 0", "false")
        elif twin == "moby":
            v = sum_joints_in_turn(v)
            v = replace_once(v, "= lights >= 0.0;", "= false;")
            v = replace_once(v, "if (abs(moby_light.w) > 0.5)", "if (true)")
        v = v.replace("out float gl_ClipDistance[2];\n", "")
        v = re.sub(r"^ +gl_ClipDistance\[[01]\] = \w+;\n", "", v, flags=re.M)
        v = lights_from_buffers(v) if twin == "static" else joints_from_buffers(v)
        out[twin] = drop_unread_outputs(v, f), f
        if twin == "static" and "discard;" not in f:
            out["depth"] = drop_unread_outputs(v, ""), None
    return out

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dumps", nargs="+")
    ap.add_argument("--out", required=True)
    ap.add_argument("--spirv-cross", default="spirv-cross")
    ap.add_argument("--uam", default="uam")
    ap.add_argument("--work", default=None)
    ap.add_argument("--twins", action="store_true", help="also make the lighter stages")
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
                stages = [("vert", ""), ("frag", "")]
                for twin, texts in (twins(vert_text, glsl["frag"]) if a.twins else {}).items():
                    for stage, text in zip(("vert", "frag"), texts):
                        if text is None:
                            continue
                        open(os.path.join(work, f"{key:016x}.{twin}.{stage}.glsl"), "w").write(text)
                        stages.append((stage, twin + "."))
            for stage, twin in stages if ok else ():
                w = os.path.join(work, f"{key:016x}.{twin}{stage}")
                out = os.path.join(a.out, f"{key:016x}.{twin}{stage}.dksh")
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
