"""The Linux side of the build scripts, looked at from any system: which tools they find, what they tell CMake, clang and the linker.
With made-up folders; a few tests compile made-up functions for Linux when there is a clang with ld.lld. (Whether the real sources
compile for Linux: tools/linux_check.py.)
    python -I tools/tests/test_linux.py
"""
import argparse
import hashlib
import importlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)
import build_module  # noqa: E402
import counts  # noqa: E402
import game_copy  # noqa: E402
import fetch_linux  # noqa: E402
import itanium_names  # noqa: E402
import linux_build  # noqa: E402
import lld_xml  # noqa: E402
import made_up  # noqa: E402
import port_paths  # noqa: E402
import rebuild  # noqa: E402
import recomplauncher  # noqa: E402
import report_linux  # noqa: E402
import run_linux  # noqa: E402
import setup_linux  # noqa: E402
import start_linux  # noqa: E402

CLANG, LLD, NM, OBJDUMP = (shutil.which(n) or shutil.which(n, path=os.path.join(port_paths.get("llvm", required=False) or "", "bin"))
                           for n in ("clang", "ld.lld", "llvm-nm", "llvm-objdump"))


class Case(unittest.TestCase):
    def setUp(self):
        self.d = os.path.realpath(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.d, True)

    def put(self, name, text=""):
        f = os.path.join(self.d, *name.split("/"))
        os.makedirs(os.path.dirname(f), exist_ok=True)
        with open(f, "w", encoding="utf-8", newline="\n") as h:
            h.write(text)
        return f


class BuildTools(Case):
    """What Setup downloads has to start on systems that lack libxml2.so.2 (SteamOS, Arch, Ubuntu from 25.10 on)"""

    def test_stand_in(self):
        import struct
        lld_xml.put_beside(self.d)
        path = os.path.join(self.d, "lib", "libxml2.so.2")
        with open(path, "rb") as f:
            b = f.read()
        self.assertEqual(b[:5], b"\x7fELF\2")
        for k in range(4):                                     # nothing points behind the end of the file, and what is loaded lies as it is mapped
            kind, _, at, to, _, size, _, align = struct.unpack_from("<IIQQQQQQ", b, 64 + 56 * k)
            self.assertLessEqual(at + size, len(b))
            self.assertEqual((to - at) % max(align, 1), 0, kind)
        for n in ("xmlReadMemory", "xmlFree", "LIBXML2_2.4.30", "LIBXML2_2.6.0"):
            self.assertIn(n.encode() + b"\0", b)
        self.assertEqual(lld_xml.elf_hash("GLIBC_2.2.5"), 0x09691A75)       # (as in every program for Linux)
        if sys.platform == "linux":
            import ctypes
            lib = ctypes.CDLL(path)
            self.assertEqual([lib.xmlNewDoc(), lib.xmlReadMemory()], [0, 0])
            self.assertTrue(ctypes.c_void_p.in_dll(lib, "xmlFree").value)

    def test_all_that_lld_asks_for(self):
        """The names in the linker that is there now; a newer LLVM may want more"""
        lld = os.path.join(port_paths.get("llvm", required=False) or "", "bin", "lld")
        if not os.path.isfile(lld):
            self.skipTest("no LLVM for Linux here")
        import re
        with open(lld, "rb") as f:
            names = set(re.findall(rb"\0(xml[A-Z][A-Za-z0-9]+)(?=\0)", f.read()))
        self.assertLessEqual({n.decode() for n in names}, {n for n, _ in lld_xml.FUNCTIONS} | {lld_xml.POINTER[0]})

    def test_a_tool_that_does_not_start(self):
        said = "ld.lld: error while loading shared libraries: libxml2.so.2: cannot open shared object file"
        with mock.patch.object(fetch_linux.subprocess, "run", return_value=mock.Mock(returncode=127, stdout="", stderr=said)):
            with self.assertRaises(SystemExit) as e:
                fetch_linux.tools_start(["/x/ld.lld"])
        self.assertIn("libxml2.so.2", str(e.exception))

    def test_a_failed_build_in_few_words(self):
        r = mock.Mock(stdout="[1/2] a.c\nFAILED: libSDL3.so\nclang " + "x.o " * 5000 + "\nld.lld: error while loading shared libraries: libxml2.so.2\n", stderr="ninja: build stopped")
        with mock.patch.object(fetch_linux.port_paths, "ROOT", self.d):
            w = fetch_linux.why(r, "sdl3")
        self.assertIn("libxml2.so.2", w)
        self.assertLess(len(w), 500)
        with open(os.path.join(self.d, "work", "logs", "sdl3.log")) as f:
            self.assertIn("x.o x.o", f.read())

    def test_what_went_well_is_not_the_error(self):
        r = mock.Mock(stdout="[1/3] x.xml\nx.xml:3: validity error : No declaration\n[2/3] a.c\nFAILED: a.c.o\nclang a.c\na.c:7:1: error: unknown type name 'b'\n", stderr="")
        with mock.patch.object(fetch_linux.port_paths, "ROOT", self.d):
            w = fetch_linux.why(r, "sdl3")
        self.assertTrue(w.startswith("a.c:7:1: error: unknown type name 'b' ("), w)

    def test_a_part_of_sdl3_that_does_not_compile(self):
        at = "FAILED: [code=1] CMakeFiles/SDL3-shared.dir/src/"
        def without(files, off=()):
            return fetch_linux.sdl_without("[1/9] a.c\n" + "\n".join(at + f + "\nerror: unknown type" for f in files) + "\nninja: build stopped", list(off))
        self.assertEqual(without(["video/kmsdrm/SDL_kmsdrmvideo.c.o", "video/kmsdrm/SDL_kmsdrmmouse.c.o"]), ["-DSDL_KMSDRM=OFF"])
        self.assertEqual(without(["video/wayland/SDL_waylandvideo.c.o", "camera/v4l2/SDL_camera_v4l2.c.o"]), ["-DSDL_WAYLAND=OFF", "-DSDL_CAMERA=OFF"])
        self.assertEqual(without(["video/wayland/SDL_waylandvideo.c.o"], ["-DSDL_X11=OFF"]), [])                        # no way to a window would be left
        self.assertEqual(without(["video/kmsdrm/SDL_kmsdrmvideo.c.o"], ["-DSDL_KMSDRM=OFF"]), [])                       # left out, and still
        self.assertEqual(without(["video/kmsdrm/SDL_kmsdrmvideo.c.o", "SDL.c.o"]), [])                                  # not a part
        self.assertEqual(fetch_linux.sdl_without("ninja: error: rebuilding 'build.ninja': subcommand failed", []), [])


class Paths(Case):
    """port_paths.py as it is when it is loaded on Linux"""
    def setUp(self):
        super().setUp()
        with mock.patch.object(os, "name", "posix"):
            self.pp = importlib.reload(port_paths)
        self.addCleanup(importlib.reload, port_paths)
        self.pp.CACHE = os.path.join(self.d, "tools-cache")

    def test_clang_on_path(self):
        """the folder that also has lld, whatever the name on PATH leads to"""
        for n in ("clang", "clang++", "ld.lld"):
            self.put("llvm-19/bin/" + n)
        cc = self.put("bin/clang")
        with mock.patch.object(self.pp.shutil, "which", return_value=cc):
            self.assertIsNone(self.pp.DETECT["llvm"]())               # no lld beside it
            with mock.patch.object(self.pp.os.path, "realpath", return_value=os.path.join(self.d, "llvm-19", "bin", "clang")):
                self.assertEqual(self.pp.DETECT["llvm"](), os.path.join(self.d, "llvm-19"))
        with mock.patch.object(self.pp.shutil, "which", return_value=None):
            self.assertIsNone(self.pp.DETECT["llvm"]())

    def test_cache(self):
        self.put("tools-cache/ninja/ninja")
        self.assertIsNone(self.pp.cached("ninja"))                      # not finished
        self.put("tools-cache/ninja/.ready")
        self.assertEqual(self.pp.cached("ninja"), os.path.join(self.d, "tools-cache", "ninja", "ninja"))
        self.put("tools-cache/llvm/.ready")
        self.assertIsNone(self.pp.cached("llvm"))


class Engine(Case):
    def test_command(self):
        t = dict(cc="/l/clang", cxx="/l/clang++", lld="/l/ld.lld", cmake="/c/cmake", ninja="/n/ninja")
        os.makedirs(os.path.join(self.d, "glslang-install-linux", "lib64", "cmake", "glslang"))
        with mock.patch.dict(os.environ, {"PORT_SDL3_DIR": "/sdl"}):
            os.environ.pop("PORT_GLSLANG_DIR", None)
            c = linux_build.configure_cmd(t, "/r", "/r/engine", "/r/work/port", "/b", self.d, "/py", ' "-fprofile-use=/a b/x"')
        self.assertIn("-DSDL3_DIR=/sdl", c)
        self.assertIn("-Dglslang_DIR=" + os.path.join(self.d, "glslang-install-linux", "lib64", "cmake", "glslang"), c)
        self.assertIn("-DCMAKE_BUILD_RPATH=$ORIGIN", c)
        self.assertTrue(any(x.startswith("-DCMAKE_C_FLAGS_RELEASE=") and x.endswith(' "-fprofile-use=/a b/x"') for x in c))
        self.assertFalse([x for x in c if "/clang:" in x or "clang-cl" in x or ".exe" in x])
        self.assertIn('-DCMAKE_C_FLAGS_RELEASE=-O2 -DNDEBUG -g -ffunction-sections "-fprofile-use=/a b/x"', c)
        self.assertIn('-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG -ffunction-sections "-fprofile-use=/a b/x"', c)
        self.assertIn("-DPS3RECOMP_ENGINE_ISA=", c)

    def test_avx2(self):
        """v3 for all of the engine, and nowhere without the two flags that keep the results"""
        t = dict(cc="/l/clang", cxx="/l/clang++", lld="/l/ld.lld", cmake="/c/cmake", ninja="/n/ninja")
        c = linux_build.configure_cmd(t, "/r", "/r/engine", "/r/work/port", "/b", self.d, "/py", " -DX", "", "v3")
        self.assertIn("-DPS3RECOMP_ENGINE_ISA=v3", c)
        for lang in ("C", "CXX"):
            flags = next(x for x in c if x.startswith(f"-DCMAKE_{lang}_FLAGS_RELEASE=")).split()
            self.assertLess(flags.index("-march=x86-64-v3"), flags.index("-mno-fma"))
            self.assertIn("-ffp-contract=off", flags)
            self.assertIn("-DX", flags)

    def test_which_processor(self):
        new = "processor\t: 0\nflags\t\t: fpu sse4_1 sse4_2 avx f16c fma movbe abm bmi1 avx2 bmi2\n"
        self.assertEqual(linux_build.processor_level(self.put("new", new)), "v3")
        self.assertEqual(linux_build.processor_level(self.put("old", new.replace(" avx2", ""))), "")
        self.assertEqual(linux_build.processor_level(self.put("no_lzcnt", new.replace(" abm", ""))), "")
        self.assertEqual(linux_build.processor_level(self.put("arm", "processor : 0\nFeatures : fp asimd\n")), "")
        self.assertEqual(linux_build.processor_level(os.path.join(self.d, "none")), "")
        with mock.patch.object(linux_build, "processor_level", return_value="v3"):
            for said, isa in (("", "v3"), ("auto", "v3"), ("v3", "v3"), ("0", "")):
                with mock.patch.dict(os.environ, {"PORT_ENGINE_ISA": said}):
                    self.assertEqual(linux_build.engine_isa(), isa)
            with mock.patch.dict(os.environ, {"PORT_ENGINE_ISA": "v4"}):
                self.assertRaises(linux_build.Missing, linux_build.engine_isa)
        with mock.patch.object(linux_build, "processor_level", return_value=""), mock.patch.dict(os.environ, {"PORT_ENGINE_ISA": ""}):
            self.assertEqual(linux_build.engine_isa(), "")

    def test_thin_lto(self):
        """the switch of the Windows build in the words of this one"""
        seen = []
        t = dict(cc="/l/clang", cxx="/l/clang++", lld="/l/ld.lld", cmake="/c/cmake", ninja="/n/ninja")
        with mock.patch.multiple(rebuild, write_title_values=lambda t: None, configure=lambda cmd, env: seen.append(cmd), compile_engine=lambda cmd, env: "",
                                 DEPS=self.d, BUILD=self.d, BUILD_JOBS="7"), \
             mock.patch.multiple(linux_build, tools=lambda: t, processor_level=lambda: "", sdl3_library=lambda deps: None), \
             mock.patch.object(port_paths, "get", return_value=self.d), mock.patch("sys.stdout", io.StringIO()):
            for lto in ("", "1"):
                with mock.patch.dict(os.environ, {"PORT_ENGINE_LTO": lto, "PORT_COUNTS": "0", "PORT_ENGINE_PGO": "", "PORT_ENGINE_ISA": ""}):
                    rebuild.step_engine_linux({})
            with mock.patch.dict(os.environ, {"PORT_ENGINE_PGO": "gen"}):
                self.assertRaises(rebuild.StepError, rebuild.step_engine_linux, {})
        flags = [next(x for x in c if x.startswith("-DCMAKE_CXX_FLAGS_RELEASE=")) for c in seen]
        links = [next(x for x in c if x.startswith("-DCMAKE_EXE_LINKER_FLAGS_RELEASE=")) for c in seen]
        self.assertNotIn("lto", flags[0] + links[0])
        self.assertTrue(flags[1].endswith(" -flto=thin"))
        self.assertTrue(links[1].endswith(" -Wl,--thinlto-jobs=7"))
        self.assertNotIn("/opt:", links[1])

    @unittest.skipUnless(CLANG and LLD and OBJDUMP, "no clang with ld.lld and llvm-objdump here")
    def test_nothing_is_fused(self):
        """a * b + c stays a multiply and an add: in one file, and across files when the linker compiles (ThinLTO). A function that asks for
        the instruction has it, and one compiled for an older processor gets nothing of a newer one"""
        a = self.put("a.c", "float times(float a, float b) { return a * b; }\n"
                            "float both(float a, float b, float c) { return a * b + c; }\n"
                            "__attribute__((target(\"fma\"))) float asked(float a, float b, float c) { return __builtin_fmaf(a, b, c); }\n")
        b = self.put("b.c", "float times(float, float);\nfloat across(float a, float b, float c) { return times(a, b) + c; }\n")
        old = self.put("old.c", "unsigned bits(unsigned x) { return __builtin_bswap32(x) + 1; }\n"
                                "float first(const float* p) { return p[0] * p[1] + p[2]; }\n")
        base = [CLANG, "--target=x86_64-linux-gnu", "-fPIC", "-O2", "-ffunction-sections"] + linux_build.V3_FLAGS.split()
        for lto in ([], ["-flto=thin"]):
            objects = []
            for src, more in ((a, []), (b, []), (old, ["-march=x86-64"])):
                objects.append(src + ".o")
                subprocess.run(base + lto + more + ["-c", src, "-o", objects[-1]], check=True)
            so = os.path.join(self.d, "x.so")
            subprocess.run([LLD, "-shared", "-Bsymbolic", "--thinlto-jobs=2", "-o", so] + objects, check=True)
            code = subprocess.run([OBJDUMP, "-d", "--no-show-raw-insn", so], capture_output=True, text=True, check=True).stdout
            code = dict(re.findall(r"^[0-9a-f]+ <(\w+)>:\n((?:.+\n)*)", code, re.M))
            self.assertIn("vfmadd", code["asked"])
            for f in ("both", "across"):
                self.assertNotIn("vfm", code[f], lto)
                self.assertIn("vaddss", code[f], lto)
            if lto:                                                # (it did look across)
                self.assertIn("vmulss", code["across"])
            for f in ("bits", "first"):
                self.assertNotRegex(code[f], r"\tv[a-z]|movbe", lto)

    def test_missing(self):
        with mock.patch.object(port_paths, "get", return_value=self.d):
            with self.assertRaises(linux_build.Missing):
                linux_build.tools()


class Names(Case):
    """The counts of our C++ functions were made on Windows; Linux has other names for them (tools/itanium_names.py)"""
    SOURCE = """
#include "vec.h"
struct context { unsigned long long r[4]; };
extern "C" void plain(context* c) { c->r[0] = 1; }
int free_one(int a, unsigned b, const char* s) { return a + b + s[0]; }
static __attribute__((noinline)) int hidden(context* c, context* d) { return c->r[1] != d->r[1]; }
namespace game {
typedef void (*Body)(context*);
struct Node { unsigned at; float weight() const; void set(float f); static int all(const Node& n); };
struct Mat4 { vec row[4]; };
enum Kind { kOne, kTwo };
extern const Body kFunctions[3];
bool draw(context* c) { return c->r[2] != 0; }
float Node::weight() const { return (float)at; }
void Node::set(float f) { at = (unsigned)f; }
int Node::all(const Node& n) { return n.at; }
Mat4 motion(context* c, Node n, Node m, int joint) { Mat4 o = {}; o.row[0][0] = (float)(n.at + m.at + joint + c->r[0]); return o; }
bool spread(context* c, Node n, vec* a, vec* b) { *a = *b; return c->r[0] == n.at; }
int planes(const context* c, bool all, double d, Kind k) { return all + (int)d + k + (int)c->r[0]; }
bool block(const context* c, unsigned a, int b, const unsigned (*rows)[4]) { return c->r[0] == rows[1][2] + a + b; }
unsigned char bytes(unsigned char* a, signed char b, short s, unsigned short t, __INT64_TYPE__, __UINT64_TYPE__) { return *a + b + s + t; }
static __attribute__((noinline)) bool only_here(context* c, Node n) { return c->r[3] == n.at; }
namespace {
struct Commands { unsigned write; Commands(unsigned a, unsigned b); void close(); template <int N> void set(int first, const vec (&rows)[N], Body full, unsigned at); };
struct Search { Commands* out; bool step(int i, unsigned a, unsigned b); int mark(int) const; };
template <typename T, int N> struct ByAddress { T* all[N]; T& at(unsigned a); };
__attribute__((noinline)) Commands::Commands(unsigned a, unsigned b) { write = a * b; }
__attribute__((noinline)) void Commands::close() { write++; }
template <int N> __attribute__((noinline)) void Commands::set(int first, const vec (&rows)[N], Body full, unsigned at) { write += first + (int)rows[N - 1][0] + at; full(0); }
__attribute__((noinline)) bool Search::step(int i, unsigned a, unsigned b) { return out->write == i + a + b; }
__attribute__((noinline)) int Search::mark(int i) const { return out->write + i; }
template <typename T, int N> __attribute__((noinline)) T& ByAddress<T, N>::at(unsigned a) { return *all[a & (N - 1)]; }
__attribute__((noinline)) bool write(context* c, Commands& out, const Search& s, const Search& t, Commands& more) { return c->r[0] == out.write + more.write + s.out->write + t.out->write; }
template <int I> __attribute__((noinline)) void hook(context* c, Body body) { if (!draw(c)) { c->r[1] = I; body(c); } }
}
bool all(context* c, Body body)
{
    Commands o((unsigned)c->r[0], (unsigned)c->r[1]);
    Search s = {&o};
    static ByAddress<Commands, 4096> table;
    vec rows[3] = {};
    hook<62>(c, body); hook<0>(c, body); hook<-3>(c, body);
    o.close(); o.set(4, rows, body, 7);
    table.at(5).close();
    return s.step(1, 2, 3) + s.mark(2) + write(c, o, s, s, o) + only_here(c, Node{1}) + hidden(c, c);
}
}
"""
    VEC = "typedef float vec __attribute__((vector_size(16)));\n"

    def defined(self, target):
        """the names of the functions of SOURCE, with "x.cpp;" in front of those only the file sees: as the counts have them"""
        self.put("x.cpp", self.SOURCE)
        # Windows' own name for a vector of four floats is the name of the union that Microsoft's header makes of it
        self.put("vec.h", self.VEC)
        r = subprocess.run([CLANG, "--target=" + target, "-O2", "-fno-exceptions", "-S", "-emit-llvm", "-o", "-", "x.cpp"], cwd=self.d, capture_output=True, check=True)
        return {("x.cpp;" if "internal" in how else "") + name for how, name in re.findall(r'^define ([^@\n]*)@"?([^"(\n]+)"?\(', r.stdout.decode(), re.M)
                if not name.startswith("_GLOBAL__")}

    @unittest.skipUnless(CLANG, "no clang here")
    def test_as_clang_does(self):
        windows, linux = self.defined("x86_64-pc-windows-msvc"), self.defined("x86_64-linux-gnu")
        self.assertGreater(len(linux), 20)
        self.assertEqual(sorted(itanium_names.linux(n) for n in windows), sorted(linux))

    def test_all_of_ours(self):
        """every name that goes out with the port can be read, but for lambdas and destructors: they are left out"""
        for n, _, _ in counts.read(counts.LIBRARY):
            if "<lambda_" in n or "??1" in n:
                self.assertRaises(ValueError, itanium_names.linux, n)
            else:
                self.assertRegex(itanium_names.linux(n), r"^([\w.]+;)?[A-Za-z_]\w*$")

    def test_what_is_not_known(self):
        for n in ("?x", "?f@@YAXPEIAH@Z", "?f@@YAX$$QEAH@Z", "??1Thing@@QEAA@XZ", "?f@@YAXH@Zmore", "?f@@YAX9@Z"):
            self.assertRaises(ValueError, itanium_names.linux, n)


class Order(Case):
    """the functions that run lie together in the library, on Linux as on Windows"""
    def setUp(self):
        super().setUp()
        names = ("00010000", "00010100", "00010200")
        self.put("port/recompiled/ppu_recomp.h", "struct ppu_context;\n" + "".join(f"void func_{n}(ppu_context* ctx);\n" for n in names))
        self.src = self.put("port/recompiled/a.cpp", '#include "ppu_recomp.h"\nstruct ppu_context { int x; };\n'
                            + "".join(f"__attribute__((visibility(\"default\"))) void func_{n}(ppu_context* c) {{ c->x += 0x{n}; }}\n" for n in names))
        import counts
        for name, value in (("heat_file", self.src), ("read_heat", {"hot": ["00010200"], "ran": ["00010100"]})):
            p = mock.patch.object(counts, name, return_value=value)
            p.start()
            self.addCleanup(p.stop)
        os.environ.pop("PORT_HEAT", None)

    def files(self, host):
        a = argparse.Namespace(host=host, port=os.path.join(self.d, "port"), pgo="", lift_opt="-O2", spu_arch="", no_direct=True, kit="")
        a.heat_header, order = build_module.heat_files(a, os.path.join(self.d, host))
        with open(order, encoding="utf-8") as f:
            return a, order, f.read().split()

    def test_names(self):
        self.assertEqual(self.files("windows")[2], ["?func_00010200@@YAXPEAUppu_context@@@Z", "?func_00010100@@YAXPEAUppu_context@@@Z"])
        self.assertEqual(self.files("linux")[2], ["_Z13func_00010200P11ppu_context", "_Z13func_00010100P11ppu_context"])

    @unittest.skipUnless(CLANG and LLD and NM, "no clang with ld.lld and llvm-nm here")
    def test_linked(self):
        a, order, _ = self.files("linux")
        flags = build_module.linux_flags("ppu", a.port, self.d, a)
        o, so = os.path.join(self.d, "a.o"), os.path.join(self.d, "a.so")
        subprocess.run([CLANG, "--target=x86_64-linux-gnu"] + flags + ["-c", self.src, "-o", o], check=True)
        subprocess.run([LLD, "-shared", "-o", so, "--gc-sections", "--icf=all", "--symbol-ordering-file=" + order, "--no-warn-symbol-ordering", o], check=True)
        out = subprocess.run([NM, "-n", "--defined-only", so], check=True, capture_output=True, text=True).stdout
        self.assertEqual([x.split()[-1][12:17] for x in out.splitlines() if "func_" in x], ["10200", "10100", "10000"])


class Start(Case):
    def test_folders(self):
        root = os.path.abspath(os.sep)
        self.assertEqual(start_linux.folders({"HOME": root + "h", "XDG_CACHE_HOME": "relative", "XDG_DATA_HOME": root + "d"}),
                         (os.path.join(root + "h", ".config", "infamous-port"), os.path.join(root + "d", "infamous-port"),
                          os.path.join(root + "h", ".cache", "infamous-port")))
        # RecompLauncher's folder: named by it, or there from an earlier start
        env = {"HOME": root + "h"}
        self.assertEqual(start_linux.folders({**env, "RECOMPLAUNCHER_DATA": root + "r"}, self.d), (root + "r",) * 3)
        self.assertEqual(start_linux.folders(env, self.d), start_linux.home_folders(env))
        os.mkdir(os.path.join(self.d, "recompdata"))
        self.assertEqual(start_linux.folders(env, self.d), (os.path.join(self.d, "recompdata"),) * 3)

    def test_same_variables_as_windows(self):
        """what start_game.ps1 sets and this does not, on purpose: the launcher's process and the log's size are Windows' only"""
        import re
        with open(os.path.join(os.path.dirname(HERE), "start_game.ps1"), encoding="utf-8-sig") as f:
            theirs = set(re.findall(r"^        (PS3\w+) +=", f.read(), re.M))
        os.makedirs(os.path.join(self.d, "game", "dev_flash", "sys", "external"))
        self.assertEqual(theirs - set(start_linux.variables(self.d, "s", "d", "c")), {"PS3_LAUNCHER_PID", "PS3_LOG_MAX_MB"})

    def test_environment(self):
        e = start_linux.environment({"PS3_X": "1", "HOME": "/h", "GLIBC_TUNABLES": "a=1"}, {"PS3_TITLE": "t"})
        self.assertEqual(e, {"HOME": "/h", "PS3_TITLE": "t", "GLIBC_TUNABLES": "a=1:glibc.rtld.optional_static_tls=1048576"})
        self.assertEqual(start_linux.environment(e, {}, True), e)

    def test_backup(self):
        saves, backups = os.path.join(self.d, "saves"), os.path.join(self.d, "backup")
        self.assertIsNone(start_linux.backup_saves(saves, backups))
        self.put("saves/A0/STATE", "one")
        first = start_linux.backup_saves(saves, backups)
        with open(os.path.join(first, "A0", "STATE")) as f:
            self.assertEqual(f.read(), "one")
        self.assertIsNone(start_linux.backup_saves(saves, backups))         # nothing changed
        for i in range(4):
            self.put("saves/A0/STATE", "two" * (i + 2))
            self.assertTrue(start_linux.backup_saves(saves, backups, keep=3))
        self.assertEqual(len(os.listdir(backups)), 3)
        self.assertFalse(os.path.exists(first))

    def test_window(self):
        self.assertIsNone(start_linux.no_window("[vk] loading"))
        self.assertTrue(start_linux.no_window("window: SDL video driver 'wayland', 2\nwindow disabled, continuing headless: x"))
        self.assertFalse(start_linux.no_window("window: SDL video driver 'x11', 2\nwindow disabled, continuing headless: x"))
        self.assertFalse(start_linux.no_window("window swapchain 1280x720"))

    def test_handheld(self):
        self.assertTrue(start_linux.handheld({"XDG_CURRENT_DESKTOP": "gamescope"}))
        self.assertTrue(start_linux.handheld({"SteamGamepadUI": "1"}))

    def test_screen_without_dri3(self):
        """asked only on X11: a Wayland desktop has a DISPLAY, too"""
        self.assertFalse(start_linux.without_dri3({}))
        self.assertFalse(start_linux.without_dri3({"DISPLAY": ":0", "WAYLAND_DISPLAY": "wayland-0"}))
        with mock.patch.object(start_linux, "without_dri3", lambda env: True):
            self.assertEqual(start_linux.environment({}, {})["MESA_VK_WSI_DEBUG"], "sw")
            self.assertEqual(start_linux.environment({"MESA_VK_WSI_DEBUG": "x"}, {})["MESA_VK_WSI_DEBUG"], "x")

    def test_test_inputs(self):
        first, *rest = run_linux.inputs(60).split(",")
        self.assertEqual(first, "w5:0x10000:6")
        self.assertEqual(len(rest) + 1, 3 * len(run_linux.LOOP))


class Report(Case):
    def hide(self, text):
        folders = [("/home/zelda.k", "<home>"), ("/home/zelda.k/My games/in FAMOUS (1)", "<port>"), ("/mnt/Zelda/ps3", "<game>")]
        return report_linux.hider(folders, ["zelda.k", "Zelda Kay", "deck"], ["ZELDAPC.lan", "ZELDAPC"])(text)

    def test_taken_out(self):
        for a, b in (("root: /home/zelda.k/My games/in FAMOUS (1)/game/disc", "root: <port>/game/disc"),
                     ("/home/zelda.k/My games/in FAMOUS (12)/x", "<home>/<folder>/x"), ("[shot] in /home/zelda.k/a b/shot.req, x/y", "[shot] in <home>/<folder>/shot.req, x/y"),
                     ("CXX 'CMakeFiles/a.dir/home/zelda.k/My_games/in_FAMOUS_(1)/engine/runtime/x.cpp.o'", "CXX 'CMakeFiles/a.dir/<port>/engine/runtime/x.cpp.o'"),
                     ("CMakeFiles/a.dir/CMakeFiles/b.c.o", "CMakeFiles/a.dir/CMakeFiles/b.c.o"),
                     ("/home/zelda.k/.config/x", "<home>/.config/x"), ("'/mnt/Zelda/ps3/PS3_GAME'", "'<game>/PS3_GAME'"),
                     ("/run/media/zelda.k/My card/a b/file.png and /home/other/one.txt", "<folder>/file.png and <folder>/one.txt"),
                     ("[cellAudio] output: Zelda Kay's AirPods", "[cellAudio] output: <sound device>"), ("X_TOKEN=abc", "X_TOKEN=<removed>"),
                     ("PS3_AUDIO_DEVICE=Zelda's TV: no such output, x", "PS3_AUDIO_DEVICE=<sound device>: no such output, x"),
                     ("a zelda.k@mail.example.org, 192.168.1.23 b", "a <e-mail>, <address> b"), ("Linux zeldapc 6.1, by zelda.k", "Linux <pc> 6.1, by <user>")):
            self.assertEqual(self.hide(a), b)

    def test_left(self):
        for a in ("open '/dev_hdd0/home/00000001/x' and /dev_bdvd/PS3_GAME/USRDIR", "casters / tiles / home", "/usr/lib/x86_64-linux-gnu/libvulkan.so.1", "a deck of cards, 60.0 fps",
                  "https://github.com/llvm/llvm-project", "PS3RECOMP_FPS_CAP=120", "driver 23.2.1 (0x05c02001)", "zeldapcx", "[cellAudio] output: system default"):
            self.assertEqual(self.hide(a), a)

    def test_long_log(self):
        f = self.put("x.log", "first line\n" + "fill\n" * (2 << 20) + "last line\n")
        t = report_linux.read_log(f)
        self.assertTrue(t.startswith("first line\n") and t.endswith("\nlast line\n") and " MB left out here]\n" in t)
        self.assertLess(len(t), report_linux.MOST + 100)


class Launcher(Case):
    """recomplauncher.py: RecompLauncher's lines and exit codes, with a made-up Setup"""
    def run_it(self, does, *args, built=True):
        out = io.StringIO()
        lines = recomplauncher.Lines(out)
        given = []

        def setup(argv):
            given.append(argv)
            setup_linux.stopped = None
            try:
                does()
            except setup_linux.Stop as e:
                setup_linux.stopped = e
                return 1
            return 0
        with mock.patch.multiple(recomplauncher, ROOT=self.d, STAMP=os.path.join(self.d, "work", "built.txt"), Lines=lambda: lines), \
                mock.patch.multiple(setup_linux, DISC=os.path.join(self.d, "disc"), ELF=os.path.join(self.d, "EBOOT.elf"), is_built=lambda: built, main=setup), \
                mock.patch.object(sys, "argv", ["recomplauncher.py", *args]), mock.patch.object(sys, "stderr", io.StringIO()), mock.patch.dict(os.environ):
            os.environ.pop("RECOMPLAUNCHER_DATA", None)
            code = recomplauncher.main()
        return code, out.getvalue().splitlines(), given

    def setUp(self):
        super().setUp()
        self.addCleanup(setattr, setup_linux, "tell", setup_linux.tell)
        self.addCleanup(setattr, setup_linux, "stopped", None)
        for f, text in {"port-version.txt": "Release v1\nsomebody/port abc\n", "EBOOT.elf": "", "disc/PS3_GAME/PARAM.SFO": "", "work/x": ""}.items():
            self.put(f, text)

    def test_steps(self):
        def does():
            for text, passing in (("[1/5] Looking", False), ("[2/5] The game's files", False), ("copying: 1.0 of 4.0 GB", True), ("[4/5] The build tools", False),
                                  ("compiler: 50 %", True), ("[5/5] Building", False), ("translate: done (3 s)", False), ("compiling, 30 of 60", True), ("a line of its own", False)):
                setup_linux.tell(text, passing)
        code, lines, given = self.run_it(does, "--prepare", "--game=/g/my game", "--accept-msvc-license")
        self.assertEqual((code, given), (0, [["--yes", "--no-menu", "--game", "/g/my game"]]))
        self.assertIn("a line of its own", lines)
        far = [float(x.split()[1]) for x in lines if x.startswith("progress ")]
        self.assertEqual((far, far[0], far[-1]), (sorted(far), 0, 1))
        self.assertTrue(os.path.isdir(os.path.join(self.d, "recompdata")))
        code, lines, given = self.run_it(does)
        self.assertEqual((code, given, lines[-1]), (0, [], "progress 1 Already built"))
        self.put("port-version.txt", "Release v2\nsomebody/port def\n")
        self.assertEqual(self.run_it(does)[2], [["--yes", "--no-menu"]])

    def test_own_folders(self):
        """the windows of install_gui.sh: no recompdata, an entry in the menu; only a look leaves everything as it is"""
        self.assertEqual(self.run_it(lambda: None, "--prepare", "--own-folders", "--link-game", "--game=/g")[::2], (0, [["--yes", "--link-game", "--game", "/g"]]))
        self.assertFalse(os.path.exists(os.path.join(self.d, "recompdata")))
        self.put("port-version.txt", "Release v2\nsomebody/port def\n")
        self.assertEqual(self.run_it(lambda: None, "--own-folders", "--check")[::2], (0, [["--yes", "--check"]]))
        with open(os.path.join(self.d, "work", "built.txt")) as f:
            self.assertIn("abc", f.read())

    def test_stops(self):
        for made, code, said in ((("no game\nin there", 71), 71, "wrong-input game no game in there"), (("no key", 84), 84, "wrong-input disckey no key"),
                                 (("x could not be downloaded",), 74, None), (("the build stopped",), 79, None), (("too full", 73), 73, None)):
            def does():
                raise setup_linux.Stop(*made)
            got, lines, _ = self.run_it(does, built=False)
            self.assertEqual(got, code)
            self.assertEqual([x for x in lines if x.startswith("wrong-input")], [said] if said else [])
            self.assertFalse(os.path.exists(os.path.join(self.d, "work", "built.txt")))


class Copies(Case):
    """Setup from any copy of the game to the end, with made-up copies and stand-ins for what decrypts, downloads and compiles"""
    US, EU, STORE = "BCUS98119", "BCES00220", "NPUA80480"
    CONTENT = "UP9000-NPUA80480_00-SOMETHING0000001"

    def setUp(self):
        super().setUp()
        self.port, self.calls, self.said = os.path.join(self.d, "port"), [], []
        tools = os.path.dirname(HERE)
        for n in ("sony_files.py", "game_image.py", "game_copy.py", "fetch_tools.py", "port_paths.py"):
            os.makedirs(os.path.join(self.port, "tools"), exist_ok=True)
            shutil.copy(os.path.join(tools, n), os.path.join(self.port, "tools", n))
        with mock.patch.object(sys, "argv", ["made_up.py", "port", self.port]):
            made_up.main()
        with open(os.path.join(os.path.dirname(tools), "titles", self.US + ".json"), encoding="utf-8") as f:
            title = json.load(f)
        title.update(eboot_elf_sha256=hashlib.sha256(made_up.PROGRAM).hexdigest(),
                     archives=[dict(path=n[7:], bytes=len(b)) for n, b in made_up.copy().items() if "/infamous" in n])
        self.put("port/titles/BCUS98119.json", json.dumps(title))
        p = lambda *n: os.path.join(self.port, *n)      # noqa: E731
        real = setup_linux.run

        def tool(name, *args, **k):
            self.calls.append(" ".join([name, *args]))
            if name in ("sony_files.py", "game_image.py", "game_copy.py"):
                return real([sys.executable, "-I", p("tools", name), *args], **k)
            if name == "rebuild.py":
                if args[0] == "--title-file":               # (each step finds the edition's places again, and writes this file)
                    real([sys.executable, "-I", p("tools", "edition.py"), "--elf", setup_linux.ELF, "--title-id", self.title(), "--out", os.path.dirname(args[1])])
                for n in ("InfamousRecomp", "libSDL3.so.0", "libInfamousGame.so"):
                    self.put("port/work/port/build/" + n)
        for m in (mock.patch.multiple(setup_linux, ROOT=self.port, HERE=p("tools"), TITLE=p("titles", self.US + ".json"), EDITION=p("work", "edition", "title.json"), COPY=p("work", "edition", "copy.json"),
                                      STATE=p("work", "setup.json"), LOGS=p("work", "logs"), BUILD=p("work", "port", "build"), DISC=p("game", "disc"),
                                      HDD=p("game", "dev_hdd0", "game"), ELF=p("eboot", "EBOOT.elf"), FIRMWARE=p("firmware"), tool=tool, look_at_pc=lambda: None,
                                      jobs=lambda a: 1, rpcs3_folders=lambda: [os.path.join(self.d, "rpcs3")], say=lambda t="": self.said.append(t), progress=lambda t: None),
                  mock.patch.object(game_copy, "ROOT", self.port), mock.patch.object(game_copy.sf, "OWN", p("Sony files"))):
            m.start()
            self.addCleanup(m.stop)

    def copy(self, name, sub="PS3_GAME", **k):
        d = os.path.join(self.d, *name.split("/"))
        made_up.put(made_up.copy(**k), os.path.join(d, sub))
        return d

    def setup(self, **k):
        self.calls.clear(), self.said.clear()
        setup_linux.setup(argparse.Namespace(**{**dict(game="", disc_key="", link_game=False, copy_game=False, check=False, yes=True, no_shaders=True, no_menu=True), **k}))
        return [c.split(" ")[1:3] for c in self.calls if c.startswith("rebuild.py")][0]

    def stops(self, words, code, **k):
        with self.assertRaises(setup_linux.Stop) as e:
            self.setup(**k)
        self.assertRegex(str(e.exception), words)
        self.assertEqual(e.exception.code, code, str(e.exception))
        self.assertFalse([c for c in self.calls if c.startswith("rebuild.py")])

    def there(self):
        return made_up.files_of(os.path.join(self.port, "game", "disc", "PS3_GAME"))

    def title(self):
        with open(setup_linux.COPY, encoding="utf-8") as f:
            t = json.load(f)
        self.assertEqual(start_linux.bad_archive(os.path.join(self.port, "game", "disc", "PS3_GAME"), t), "")
        return t["title_id"]

    def test_us_disc(self):
        """as before: no other edition's file is made or used"""
        g = self.copy("us", title_id=self.US)
        self.assertEqual(self.setup(game=g), ["--title", self.US])
        self.assertTrue(self.there() == made_up.copy(self.US))
        self.assertFalse(os.path.exists(setup_linux.EDITION) or os.path.exists(setup_linux.COPY) or [c for c in self.calls if c.startswith("game_copy.py")])
        shutil.rmtree(g)
        self.assertEqual(self.setup(), ["--title", self.US])
        changed = self.copy("changed", title_id=self.US, program=b"SCE\0" + made_up.PROGRAM + b"MADE-UP-UNKNOWN")
        shutil.rmtree(os.path.join(self.port, "game")), os.remove(setup_linux.ELF)
        self.stops(r"US disc 01\.00 \(BCUS98119\).*not work with this one yet", 72, game=changed)

    def test_other_disc(self):
        g = self.copy("eu")
        self.assertEqual(self.setup(game=g), ["--title-file", setup_linux.EDITION])
        self.assertEqual((self.title(), self.there() == made_up.copy()), (self.EU, True))
        state = setup_linux.read_state()["stamp"]
        self.assertEqual(self.setup(), ["--title-file", setup_linux.EDITION])       # the port's own copy, without another word
        self.assertEqual(setup_linux.read_state()["stamp"], state)
        us = self.copy("us", title_id=self.US)
        self.stops(r"holds another copy of the game: inFAMOUS, European disc", 72, game=us)
        self.assertTrue(self.there() == made_up.copy())
        shutil.rmtree(os.path.join(self.port, "game", "disc"))
        self.assertEqual(self.setup(game=us), ["--title", self.US])
        self.assertFalse(os.path.exists(setup_linux.EDITION) or os.path.exists(setup_linux.COPY))
        self.assertNotEqual(setup_linux.read_state()["stamp"], state)

    def test_disc_that_does_not_work_yet(self):
        """nothing is copied or built"""
        with mock.patch.object(setup_linux, "note") as note:
            self.stops(r"\(BCES00220\).*not work with this one yet.*report\.txt", 72, game=self.copy("eu", program=b"SCE\0" + made_up.PROGRAM + b"MADE-UP-UNKNOWN"))
        self.assertIn("  made up", [x[0][0] for x in note.call_args_list])                             # what did not fit, in the log
        self.assertFalse(os.path.exists(os.path.join(self.port, "game", "disc")) or os.path.exists(setup_linux.ELF))
        self.stops("first inFAMOUS", 72, game=self.copy("two", title="inFAMOUS 2", title_id="BCES01143"))

    def test_image(self):
        image = os.path.join(self.d, "eu.iso")
        for key in (0, 77):
            with open(image, "wb") as f:
                f.write(made_up.make_iso({"PS3_GAME/" + n: bytes(c ^ key for c in b) for n, b in made_up.copy().items()} | {"PS3_DISC.SFB": bytes(c ^ key for c in b"disc")}))
            if key:
                self.stops("its key is not there", 84, game=image)
                self.put("eu.dkey", "77")
            self.assertEqual(self.setup(game=image), ["--title-file", setup_linux.EDITION])
            self.assertEqual((self.title(), self.there() == made_up.copy()), (self.EU, True))
            shutil.rmtree(os.path.join(self.port, "game"))

    def test_store(self):
        """its folder, its package; with the license beside it, in an RPCS3, or given"""
        about = dict(title_id=self.STORE, category="HG", program=made_up.store_program(self.CONTENT))
        g = self.copy("s/" + self.STORE, "", **about)
        self.stops(f"your own license for it, the file {self.CONTENT}.rap", 84, game=g)
        self.stops("copy of the disc", 0, game=g, link_game=True)
        rap = os.path.join(self.d, "my.rap")
        with open(rap, "wb") as f:
            f.write(made_up.license_file(self.CONTENT))
        self.assertEqual(self.setup(game=g, disc_key=rap), ["--title-file", setup_linux.EDITION])
        self.assertEqual((self.title(), self.there() == made_up.copy(**about)), (self.STORE, True))
        os.remove(rap)
        self.setup()                                        # it is opened already: no license is needed any more
        shutil.rmtree(self.port + "/game"), shutil.rmtree(self.port + "/eboot"), shutil.rmtree(self.port + "/work")
        exdata = os.path.join(self.d, "rpcs3", "dev_hdd0", "home", "00000001", "exdata")
        made_up.put({self.CONTENT + ".rap": made_up.license_file(self.CONTENT)}, exdata)
        package = os.path.join(self.d, "s", "a.pkg")
        with open(package, "wb") as f:
            f.write(made_up.package(made_up.copy(**about), self.CONTENT))
        self.assertEqual(self.setup(game=package), ["--title-file", setup_linux.EDITION])
        self.assertTrue(self.there() == made_up.copy(**about))
        shutil.rmtree(self.port + "/game"), shutil.rmtree(self.port + "/eboot"), shutil.rmtree(self.port + "/work")
        self.copy("rpcs3/dev_hdd0/game/" + self.STORE, "", **about)
        self.setup()                                        # found in the RPCS3
        self.assertIn("  found on this PC: " + os.path.join(self.d, "rpcs3", "dev_hdd0", "game", self.STORE), self.said)      # (the path alone: the window reads it)

    def test_nothing_chosen(self):
        self.stops("No game was chosen", 71)
        self.stops("does not exist", 71, game=os.path.join(self.d, "nothing"))

    def test_another_copy_broken_off(self):
        """what an unfinished copy left does not mix with another"""
        self.put("port/game/disc/PS3_GAME/USRDIR/old.txt", "old")
        setup_linux.save_state(dict(setup_linux.read_state(), copying=self.US))
        self.setup(game=self.copy("eu"))
        self.assertTrue(self.there() == made_up.copy())


class Setup(Case):
    TITLE = {"title_id": "BCUS98119", "archives": [{"path": "cache/a.psarc", "bytes": 8}]}

    def test_archives(self):
        g = os.path.join(self.d, "g", "PS3_GAME")
        self.assertIn("missing", start_linux.bad_archive(g, self.TITLE))
        self.put("g/PS3_GAME/USRDIR/cache/a.psarc", "xxxx1234")
        self.assertIn("encrypted", start_linux.bad_archive(g, self.TITLE))
        self.put("g/PS3_GAME/USRDIR/cache/a.psarc", "PSAR")
        self.assertIn("not whole", start_linux.bad_archive(g, self.TITLE))
        self.put("g/PS3_GAME/USRDIR/cache/a.psarc", "PSAR1234")
        self.assertEqual(start_linux.bad_archive(g, self.TITLE), "")

    def test_built_once(self):
        """the build sets the sources' times; the next start plays all the same, and an update is seen"""
        build = os.path.join(self.d, "work", "port", "build")
        source = self.put("engine/runtime/a.c", "one")
        steps = []

        def tool(name, *args, **k):
            steps.append(args[-1])
            os.utime(source, (1000 + len(steps), 1000 + len(steps)))
            for n in ("InfamousRecomp", "libSDL3.so.0", "libInfamousGame.so"):
                self.put("work/port/build/" + n)
        with mock.patch.multiple(setup_linux, ROOT=self.d, BUILD=build, STATE=os.path.join(self.d, "work", "setup.json"), tool=tool, say=lambda *a: None):
            self.assertFalse(setup_linux.is_built())
            state = setup_linux.read_state()
            setup_linux.compile_game(argparse.Namespace(jobs=1), {"title_id": "BCUS98119"}, state)
            setup_linux.save_state(state)
            self.assertEqual(steps, list(setup_linux.STEPS))
            self.assertTrue(setup_linux.is_built())
            level = linux_build.processor_level()
            with mock.patch.object(linux_build, "processor_level", return_value="" if level else "v3"):
                self.assertFalse(setup_linux.is_built())           # the folder came to a PC of another kind
            self.assertTrue(setup_linux.is_built())
            self.put("engine/runtime/a.c", "another")
            self.assertFalse(setup_linux.is_built())

    def test_menu_entry(self):
        """a folder with every sign that these files treat in a special way"""
        with mock.patch.object(setup_linux, "HERE", "/g/a \"b\" $c 100%/tools"):
            setup_linux.menu_entry(os.path.join(self.d, "infamous-port"))
        with open(os.path.join(self.d, "applications", "infamous-port.desktop"), encoding="utf-8") as f:
            line = next(x for x in f if x.startswith("Exec="))
        line = line.strip().replace(4 * "\\" + "play.sh", "/play.sh")         # (as Windows puts it together)
        self.assertEqual(line, r'Exec="/g/a \\"b\\" \\$c 100%%/tools/play.sh"')

    def test_folder_moved(self):
        """the entry goes with a folder that was renamed, stays when its program is still there, and is not made where there was none"""
        data, old, new = os.path.join(self.d, "infamous-port"), "a $b 100%", "c"
        entry = os.path.join(self.d, "applications", "infamous-port.desktop")
        self.put(old + "/play.sh")

        def exe():
            with open(entry, encoding="utf-8") as f:
                return next(x for x in f if x.startswith("Exec="))
        with mock.patch.object(setup_linux, "HERE", os.path.join(self.d, new).replace("\\", "/")):
            setup_linux.follow_move(data)
            self.assertFalse(os.path.exists(entry))
        with mock.patch.object(setup_linux, "HERE", os.path.join(self.d, old).replace("\\", "/")):
            setup_linux.menu_entry(data)
        first = exe()
        with mock.patch.object(setup_linux, "HERE", os.path.join(self.d, new).replace("\\", "/")):
            setup_linux.follow_move(data)
            self.assertEqual(exe(), first)
            os.remove(os.path.join(self.d, old, "play.sh"))
            setup_linux.follow_move(data)
            self.assertNotEqual(exe(), first)


if __name__ == "__main__":
    unittest.main()
