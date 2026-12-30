"""Build and run test_inf1_archive on Windows or Linux (no game, no graphics card; some seconds). Exit 0 = every byte was right.

    python -I test_inf1_archive.py [--out <dir>] [--requests <per thread>] [--cc <compiler>] [<archive> ..]

Without an archive it makes two of its own: files of all lengths around the blocks' edges, of bytes that pack well, badly and not at all.
Windows: clang and MinGW-w64's gcc in PATH, as test_pc_fx_emitters.py. Linux: clang or gcc.
"""
import argparse, hashlib, os, random, shutil, struct, subprocess, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
E = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
WIN = os.name == "nt"
BLOCK = 65536


def content(r, n):
    """n bytes: text-like, noise (a block that is not packed), or both by turns"""
    kind, out = r.randrange(4), bytearray()
    words = [r.randbytes(r.randrange(2, 12)) for _ in range(300)]
    while len(out) < n:
        if kind == 0 or (kind == 3 and r.random() < 0.3):
            out += r.randbytes(r.choice((500, 9000, 70000)))
        elif kind == 1:
            out += bytes([r.randrange(256)]) * r.randrange(1, 3000)
        else:
            out += b"".join(r.choices(words, k=200))
    return bytes(out[:n])


def make_archive(path, seed, files):
    """A PSARC as the game has them: a head of 32 bytes, entries of 30, the blocks' sizes of 2, then the blocks"""
    r = random.Random(seed)
    lengths = [1, 100, BLOCK - 1, BLOCK, BLOCK + 1, 2 * BLOCK, 64 * BLOCK, 65 * BLOCK + 7, 12 << 20]
    lengths += [r.randrange(1, r.choice((3000, 200000, 3 << 20))) for _ in range(files - len(lengths))]
    sizes, blocks, entries, at = [], [], [], 0
    for i, n in enumerate(lengths):
        data = content(r, n)
        entries.append((hashlib.md5(b"%d/%d" % (seed, i)).digest(), len(sizes), n, at))
        for o in range(0, n, BLOCK):
            plain = data[o:o + BLOCK]
            packed = zlib.compress(plain, 9)
            if len(packed) >= len(plain):
                packed = plain
            sizes.append(len(packed) & 0xFFFF)              # 0 = a whole block as it is
            blocks.append(packed)
            at += len(packed)
    toc = 32 + 30 * len(entries) + 2 * len(sizes)
    with open(path, "wb") as f:
        f.write(b"PSAR" + struct.pack(">HH4sIIIII", 1, 4, b"zlib", toc, 30, len(entries), BLOCK, 0))
        for name, first, n, o in entries:
            f.write(name + struct.pack(">I", first) + n.to_bytes(5, "big") + (toc + o).to_bytes(5, "big"))
        f.write(struct.pack(">%dH" % len(sizes), *sizes))
        f.write(b"".join(blocks))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("archives", nargs="*")
    ap.add_argument("--out", default=os.path.join(E, "..", "work", "tmp", "inf1_archive"))
    ap.add_argument("--requests", type=int, default=1500)
    ap.add_argument("--cc", default=shutil.which("clang") or shutil.which("gcc") or "cc")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    if not a.archives:
        for i in (1, 2):
            a.archives.append(os.path.join(a.out, "made%d.psarc" % i))
            make_archive(a.archives[-1], i, 60)
    exe = os.path.join(a.out, "test_inf1_archive" + (".exe" if WIN else ""))
    src = [os.path.join(HERE, "test_inf1_archive.c"), os.path.join(HERE, "..", "inf1_archive.c"), os.path.join(E, "libs", "codec", "pc_inflate.c")]
    more = ["-static"]
    if WIN:
        gcc = shutil.which("gcc") or sys.exit("no gcc (MinGW-w64) in PATH")
        # (MinGW's own headers may be older than SetThreadDescription)
        more += ["-DSetThreadDescription(thread,name)=0", "--target=x86_64-w64-mingw32", "--sysroot=" + os.path.dirname(os.path.dirname(gcc))]
    else:
        src.append(os.path.join(E, "runtime", "platform", "win32_compat.c"))
        more = ["-ldl"]
    r = subprocess.run([a.cc, "-std=gnu17", "-O2", "-g", "-msse4.1", "-fno-strict-aliasing", "-D_GNU_SOURCE", "-w", "-I", os.path.join(E, "include")]
                       + src + ["-o", exe, "-lpthread"] + more, capture_output=True, text=True)
    if r.returncode:
        sys.exit("build failed:\n" + (r.stdout + r.stderr)[-6000:])
    r = subprocess.run([exe, str(a.requests)] + a.archives, capture_output=True, text=True, timeout=300)
    print((r.stdout + r.stderr)[-6000:])
    sys.exit(r.returncode)


if __name__ == "__main__":
    main()
