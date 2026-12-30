"""Build and run test_msaa_ownread on Windows (seconds, no game, no GPU): the multisampled form of the programs that read their
own target (PS3RECOMP_MSAA_OWNREAD) through glslang, as the Vulkan backend compiles it.

    python -I test_msaa_ownread_win.py [--out <dir>]        (PORT_GLSLANG=<dir> in a worktree without deps/)

Exit 0 = every check passed.
"""
import argparse, os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import test_rsx_draw_delta_win as dw  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(HERE, "..", "..", "..", "..", "work", "tmp", "msaa_ownread_test"))
    out = os.path.abspath(ap.parse_args().out)
    os.makedirs(out, exist_ok=True)
    gl, d = os.environ.get("PORT_GLSLANG", ""), dw.TK
    while not os.path.isdir(os.path.join(gl, "include")):
        d, last = os.path.dirname(d), d
        if d == last: sys.exit("no deps/glslang-install found above %s (PORT_GLSLANG names one)" % dw.TK)
        gl = os.path.join(d, "deps", "glslang-install")
    inc = ["-I" + os.path.join(dw.TK, i) for i in dw.INC] + ["-imsvc" + os.path.join(gl, "include")]
    base = ["/nologo", "/DWIN32", "/D_WINDOWS", "/D_CRT_SECURE_NO_WARNINGS", "/O2", "/DNDEBUG", "-MD", "-w"]
    objs = dw.compile_all([(os.path.join(HERE, "test_msaa_ownread.c"), ["/std:c17"]),
                           (os.path.join(dw.TK, r"libs\video\rsx_fp_decompiler.c"), ["/std:c17"]),
                           (os.path.join(dw.TK, r"libs\video\rsx_shader_spirv.cpp"), ["-std:c++20", "/EHsc", "-DPS3RECOMP_HAVE_SPIRV_TRANSLATION"])],
                          base, inc, out)
    libs = [os.path.join(gl, "lib", n + ".lib") for n in ("glslang", "MachineIndependent", "GenericCodeGen", "OSDependent", "SPIRV",
                                                         "glslang-default-resource-limits")]
    exe = dw.link(os.path.join(out, "test_msaa_ownread.exe"), objs, libs + ["kernel32.lib"])
    env = {k: v for k, v in os.environ.items() if not k.startswith(("RSX_FP_", "PS3"))}
    p = subprocess.run([exe], env=env, capture_output=True, text=True, timeout=120)
    print((p.stdout + p.stderr)[-20000:].strip())
    sys.exit(p.returncode)


if __name__ == "__main__":
    main()
