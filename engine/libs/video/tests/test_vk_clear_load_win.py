"""Build and run test_vk_clear_load on Windows: clears done by the pass behind them (no GPU, no window).

    python -I test_vk_clear_load_win.py [--out <dir>]
"""
import argparse, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import test_vk_draws_win as vd  # noqa: E402


def main(name="vk_clear_load", switch="PS3_VK_CLEAR_LOAD", other=None, values=("",)):
    """The test with `switch` on and off, each with every one of `values` of the switch `other`."""
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.normpath(os.path.join(HERE, "..", "..", "..", "..", "work", "tmp", name)))
    a = ap.parse_args(); os.makedirs(a.out, exist_ok=True)
    vd.ThreadPoolExecutor = lambda n: ThreadPoolExecutor(4)
    exe = vd.build(a.out, "test_%s.c" % name)
    bad = 0
    for v, o in ((v, o) for o in values for v in ("1", "0")):
        env = {k: w for k, w in os.environ.items() if not k.startswith("PS3")}; env[switch] = v
        if other: env[other] = o
        p = subprocess.run([exe], env=env, capture_output=True, text=True, timeout=120)
        print("%s=%s %s%s" % (switch, v, "%s=%s " % (other, o) if other else "", p.stdout.strip()))
        if p.returncode not in (0, 1): print("exit 0x%X\n%s" % (p.returncode & 0xFFFFFFFF, p.stderr[-2500:]))
        bad |= p.returncode != 0
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
