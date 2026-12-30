"""Build and run test_fp_less on Windows (seconds, no game, no GPU): the pixel programs' cheaper forms (RSX_FP_SHADOW_GATHER,
RSX_FP_NAN_NCLAMP, PS3_VK_FP_WAVE) through glslang, as the Vulkan backend compiles them, in every setting.

    python -I test_fp_less_win.py [--out <dir>] [--old <rsx_fp_decompiler.c from before>]

--old: that file's text for the same program must be the text of the settings "as before", byte for byte.
PORT_GLSLANG names a glslang-install folder when there is none above this one. Exit 0 = every check passed.
"""
import argparse, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import test_rsx_draw_delta_win as dw  # noqa: E402


def build(out, name, fp, gl):
    tk = dw.TK
    inc = ["-I" + os.path.join(tk, i) for i in dw.INC] + ["-imsvc" + os.path.join(gl, "include")]
    base = ["/nologo", "/DWIN32", "/D_WINDOWS", "/D_CRT_NONSTDC_NO_DEPRECATE", "/O2", "/DNDEBUG", "-MD", "-w"]
    jobs = [(os.path.join(HERE, "test_fp_less.c"), ["/std:c17"]), (fp, ["/std:c17"]),
            (os.path.join(tk, r"libs\video\rsx_shader_spirv.cpp"), ["-std:c++20", "/EHsc", "-DPS3RECOMP_HAVE_SPIRV_TRANSLATION"])]
    objs = []
    for i, (src, extra) in enumerate(jobs):
        o = os.path.join(out, "%s%d.obj" % (name, i))
        p = subprocess.run([dw.CLANG] + base + extra + inc + ["/Fo" + o, "-c", "--", src], env=dw.ENV, capture_output=True, text=True)
        if p.returncode:
            sys.exit("compile failed: %s\n%s" % (src, (p.stdout + p.stderr)[-3000:]))
        objs.append(o)
    libs = [os.path.join(gl, "lib", n) for n in ("glslang.lib", "MachineIndependent.lib", "GenericCodeGen.lib",
                                                 "OSDependent.lib", "SPIRV.lib", "glslang-default-resource-limits.lib")]
    exe = os.path.join(out, name + ".exe")
    p = subprocess.run([dw.LLD, "/nologo", "/OUT:" + exe] + objs + libs + ["kernel32.lib"], env=dw.ENV, capture_output=True, text=True)
    if p.returncode:
        sys.exit("link failed:\n" + (p.stdout + p.stderr)[-3000:])
    return exe


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(HERE, "..", "..", "..", "..", "work", "tmp", "rsx_fp_less_test"))
    ap.add_argument("--old")
    a = ap.parse_args()
    out = os.path.abspath(a.out)
    os.makedirs(out, exist_ok=True)
    gl, d = os.environ.get("PORT_GLSLANG", ""), dw.TK
    while not os.path.isdir(os.path.join(gl, "include")):
        d, last = os.path.dirname(d), d
        if d == last:
            sys.exit("no deps/glslang-install found above %s (PORT_GLSLANG names one)" % dw.TK)
        gl = os.path.join(d, "deps", "glslang-install")
    exe = build(out, "test_fp_less", os.path.join(dw.TK, r"libs\video\rsx_fp_decompiler.c"), gl)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("RSX_FP_", "PS3"))}
    bad, text = 0, {}
    for g in "012":
        for nan, ncl in (("old", "0"), ("old", "1"), ("rsx", "0"), ("rsx", "1")):
            f = os.path.join(out, "text_%s_%s_%s.hlsl" % (g, nan, ncl))
            p = subprocess.run([exe, g, nan, ncl, f], env=env, capture_output=True, text=True, timeout=120)
            print((p.stdout + p.stderr)[-6000:].strip())
            bad += p.returncode != 0
            text[g, nan, ncl] = open(f, "rb").read()
    if len(set(text.values())) != 9:      # 3 x (old, rsx, rsx with NClamp); without the rsx rules NCLAMP does nothing
        print("[FAIL] %d different texts, 9 expected: two settings would share a cache key" % len(set(text.values()))); bad += 1
    if a.old:
        old = build(out, "test_fp_less_old", os.path.abspath(a.old), gl)
        for nan in ("old", "rsx"):
            f = os.path.join(out, "text_before_%s.hlsl" % nan)
            subprocess.run([old, "0", nan, "0", f], env=env, capture_output=True, timeout=120)
            same = open(f, "rb").read() == text["0", nan, "0"]
            print("%s with the switches at 0: the text %s before (%s)" % ("[PASS]" if same else "[FAIL]", "is the one from" if same else "is NOT the one from", nan))
            bad += not same
    print("all passed" if not bad else "%d FAILED" % bad)
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
