"""What the build does on a PC that is not the first one it ran on: an update unpacked over an older folder, a folder that moved,
tools that are gone, too little memory. With made-up files and a made-up compiler run; nothing is compiled.
    python -I tools/tests/test_build.py
"""
import json
import os
import shutil
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import fetch_tools as ft  # noqa: E402
import port_paths  # noqa: E402
import rebuild  # noqa: E402
import source_times as st  # noqa: E402
import vsenv  # noqa: E402

DAY = 86400 * 10**9


class Case(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.d, True)
        self.now = time.time_ns()

    def p(self, *n):
        return os.path.join(self.d, *n)

    def put(self, name, text, t=None):
        f = self.p(*name.split("/"))
        os.makedirs(os.path.dirname(f), exist_ok=True)
        with open(f, "w", encoding="utf-8") as h:
            h.write(text)
        if t:
            os.utime(f, ns=(t, t))
        return f

    def time(self, name):
        return os.stat(self.p(*name.split("/"))).st_mtime_ns


class Times(Case):
    def version(self, texts, t):
        for n, x in texts.items():
            self.put("engine/" + n, x, t)

    def settle(self):
        self.said = []
        return st.settle(self.d, self.p("work", "port", "build"), ("engine",), ("work/port/spu",), self.said.append)

    def test_update(self):
        """the changed file is newer than the last build though the zip is older; the others are as they were"""
        one = {f"f{i}.c": f"text {i}" for i in range(40)}
        t1, t2 = self.now - 9 * DAY, self.now - 5 * DAY
        self.version(one, t1)
        self.assertEqual(self.settle(), (0, 0))
        self.assertEqual(self.time("engine/f1.c"), t1)                    # the first build: times as they came
        self.version({**one, "f7.c": "new", "g.c": "more"}, t2)           # built today, the zip is 5 days old
        self.assertEqual(self.settle(), (2, 39))
        self.assertEqual(self.time("engine/f1.c"), t1)
        for n in "engine/f7.c", "engine/g.c":
            self.assertGreaterEqual(self.time(n), self.now)
        self.assertEqual(self.settle(), (0, 0))

    def test_back_to_the_version_before(self):
        self.version({"a.c": "1"}, self.now - 9 * DAY)
        self.settle()
        self.version({"a.c": "2"}, self.now - 8 * DAY)
        self.settle()
        second = self.time("engine/a.c")
        self.version({"a.c": "1"}, self.now - 9 * DAY)
        self.settle()
        self.assertGreaterEqual(self.time("engine/a.c"), second)

    def test_built_before_there_was_a_list(self):
        for git in False, True:
            self.version({"a.c": "1"}, self.now - 9 * DAY)
            self.put("work/port/build/.ninja_log", "x")
            if git:
                self.put(".git", "x")
                os.remove(self.p("work", "port", "build", st.LIST))
            self.settle()
            self.assertEqual(self.time("engine/a.c") >= self.now, not git)

    def test_future(self):
        self.version({"a.c": "1"}, self.now + DAY)
        self.settle()
        self.assertLessEqual(self.time("engine/a.c"), time.time_ns())

    def test_translated_again(self):
        self.put("work/port/spu/x/a.c", "same", self.now - DAY)
        self.settle()
        self.put("work/port/spu/x/a.c", "same")
        self.settle()
        self.assertEqual(self.time("work/port/spu/x/a.c"), self.now - DAY)

    def test_left_over(self):
        """a file the new version does not have leaves the engine; a file of the player's own does not make it one"""
        one = {f"f{i}.c": f"text {i}" for i in range(40)}
        self.version(one, self.now - 9 * DAY)
        self.settle()
        two = dict(one)
        del two["f3.c"]
        self.version(two, self.now - 5 * DAY)
        self.settle()
        self.assertFalse(os.path.exists(self.p("engine", "f3.c")))
        self.assertTrue(os.path.isfile(self.p("work", "left-over", "engine", "f3.c")))
        self.settle()
        self.assertEqual(len(os.listdir(self.p("engine"))), 39)

    def test_nothing_left_over(self):
        one = {f"f{i}.c": f"text {i}" for i in range(40)}
        for git in False, True:
            self.version(one, self.now - 9 * DAY)
            self.settle()
            if git:                                       # a checkout: never
                self.put(".git", "x")
                self.version({n: x for n, x in one.items() if n != "f3.c"}, self.now - 5 * DAY)
            else:                                         # one file changed by hand
                self.put("engine/f3.c", "by hand")
            self.settle()
            self.assertEqual(len(os.listdir(self.p("engine"))), 40)


class Build(Case):
    """rebuild.py's engine step with a run() that only plays the compiler"""
    def setUp(self):
        super().setUp()
        self.ran, self.answers = [], []
        for m, n, v in ((rebuild, "BUILD", self.p("build")), (rebuild, "LOGS", self.p("logs")), (rebuild, "run", self.run_it),
                        (rebuild, "BUILD_JOBS", "8")):
            self.addCleanup(setattr, m, n, getattr(m, n))
            setattr(m, n, v)

    def run_it(self, step, cmd, env=None, base=None):
        self.ran.append(cmd)
        said = self.answers.pop(0) if self.answers else ""
        self.put("logs/" + step + ".log", "\n$ before\nout of memory\n\n$ cmd\n" + said)
        if said:
            raise rebuild.StepError(said)

    def cache(self, made):
        self.put("build/CMakeCache.txt", "CMAKE_CACHEFILE_DIR:INTERNAL=" + made.replace("\\", "/") + "\n")
        self.put("build/CMakeFiles/x", "x")

    def test_tools_gone(self):
        self.cache(self.p("build"))
        self.answers = ["clang-cl is not there"]
        rebuild.configure(["cmake"], {})
        self.assertEqual(len(self.ran), 2)
        self.assertFalse(os.path.exists(self.p("build", "CMakeFiles")))

    def test_first_time_wrong(self):
        self.answers = ["a real fault"]
        with self.assertRaises(rebuild.StepError):
            rebuild.configure(["cmake"], {})
        self.assertEqual(len(self.ran), 1)

    def test_moved(self):
        self.cache(r"C:\elsewhere\build")
        rebuild.configure(["cmake"], {})
        self.assertEqual(len(self.ran), 1)
        self.assertFalse(os.path.exists(self.p("build", "CMakeCache.txt")))

    def test_memory(self):
        self.answers = ["LLVM ERROR: out of memory", "The paging file is too small"]
        rebuild.compile_engine(["cmake"], {})
        self.assertEqual([c[c.index("-j") + 1] for c in self.ran], ["8", "4", "2"])

    def test_other_faults_are_said(self):
        self.answers = ["error: no such type"]
        with self.assertRaises(rebuild.StepError):
            rebuild.compile_engine(["cmake"], {})
        self.assertEqual(len(self.ran), 1)


class Environment(Case):
    def test_letters_and_an_update_of_visual_studio(self):
        """what vcvars sets arrives letter by letter; a kept environment goes when its folders are gone"""
        for n in "vc14.1", "inc":
            os.makedirs(self.p(n))
        bat = self.put("vcvars64.bat", f"@set VCToolsInstallDir={self.p('vc14.1')}\n@set INCLUDE={self.p('inc')}\n", self.now - DAY)
        self.addCleanup(setattr, vsenv, "CACHE", vsenv.CACHE)
        vsenv.CACHE = self.p("kept", "vsenv.json")
        odd = "\u042e\u0440\u0438\u0439 \u0645\u062d\u0645\u062f \u5c71 \u00e9 & (x)"
        for k, v in (("PORT_VCVARS", bat), ("PORT_ODD_NAME", odd)):
            self.addCleanup(os.environ.pop, k, None)
            os.environ[k] = v
        self.assertEqual(vsenv._vcvars_env()["PORT_ODD_NAME"], odd)
        self.assertIsNotNone(vsenv._cached_env(bat))
        os.rename(self.p("vc14.1"), self.p("vc14.2"))
        self.assertIsNone(vsenv._cached_env(bat))

    def test_other_projects(self):
        """_CL_ and the like, set for something else on this PC, do not reach the compiler"""
        for k, v in dict(PORT_LLVM=self.d, _CL_="/Zp1", CXXFLAGS="-m32", PORT_VCVARS="x").items():
            self.addCleanup(os.environ.pop, k, None)
            os.environ[k] = v
        for m, n, v in ((port_paths, "portable_msvc", lambda: None), (vsenv, "_vcvars_env", lambda: dict(os.environ))):
            self.addCleanup(setattr, m, n, getattr(m, n))
            setattr(m, n, v)
        env = {k.upper() for k in vsenv.vs_env()}
        self.assertFalse(env & {"_CL_", "CXXFLAGS"})
        self.assertIn("PATH", env)


class Taken(Case):
    def test_a_tool_that_was_taken_away(self):
        """.ready alone does not make a tool: a virus scanner may have taken the program"""
        self.addCleanup(setattr, port_paths, "CACHE", port_paths.CACHE)
        port_paths.CACHE = self.d
        self.put("ninja/.ready", "Ninja\n")
        self.assertIsNone(port_paths.cached("ninja"))
        self.assertFalse(ft.is_ready(dict(to=self.p("ninja"), label="Ninja"), ft.HOLDS["ninja"]))
        self.put("ninja/ninja.exe", "x")
        self.assertEqual(port_paths.cached("ninja"), self.p("ninja", "ninja.exe"))
        self.assertTrue(ft.is_ready(dict(to=self.p("ninja"), label="Ninja"), ft.HOLDS["ninja"]))
        self.assertEqual(set(ft.HOLDS) - set(ft.PARTS), {"python", "msvc", "sdk"})

    def test_words(self):
        full = OSError(28, "No space left on device")
        self.assertIn("drive is full", ft.in_words(full))
        held = PermissionError(13, "Access is denied", "C:\\x\\ninja.exe", 5)
        self.assertIn("antivirus", ft.in_words(held))
        self.assertIn("date of this PC", ft.why_not(OSError("<urlopen error [SSL: CERTIFICATE_VERIFY_FAILED] certificate verify failed>")))
        self.assertIn("proxy", ft.why_not(OSError("Tunnel connection failed: 407 Proxy Authentication Required")))


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
