#!/usr/bin/env python3
"""layouts.py MODEL [GAME.zip...] -- the ways a VIC-20 cartridge comes as files.

Each layout is made from a 16K image and given to the model (mk.sh) with
-blocks, which says what went where. It must be what the plain image gives.
The images are made up here (no ROMs needed). A 16K game's zip of yours
(a .20, .40 or .60 in it) is cut up the same ways too. --list says what each
layout gave, without checking.
"""
import os, random, subprocess, sys, tempfile, zipfile, zlib

args = [a for a in sys.argv[1:] if a != "--list"]
listing = "--list" in sys.argv
model, games = os.path.abspath(args[0]), args[1:]
CBM = b"\x09\xa0\x09\xa0A0\xc3\xc2\xcd"
bad = 0


def rnd(seed, n):
    return bytes(random.Random(seed).randrange(256) for _ in range(n))


def run(files, opened):
    """the files in a folder, one opened: what the model says"""
    with tempfile.TemporaryDirectory() as d:
        for name, data in files.items():
            if isinstance(data, dict):
                with zipfile.ZipFile(os.path.join(d, name), "w", zipfile.ZIP_DEFLATED) as z:
                    for n, b in data.items():
                        z.writestr(n, b)
            else:
                with open(os.path.join(d, name), "wb") as f:
                    f.write(data)
        r = subprocess.run([model, "-cart", os.path.join(d, opened), "-blocks"], capture_output=True, text=True)
        out = r.stdout.strip() if r.returncode == 0 else f"exit {r.returncode} {r.stderr}"
        return out.split(opened + ": ")[-1]


def check(what, files, opened, want):
    global bad
    got = run(files, opened)
    ok = want(got) if callable(want) else got == want
    if listing:
        print(f"  {what:52} {'ok' if ok else got}")
    elif not ok:
        bad += 1
        print(f"  FAIL: {what}: {got}\n        wanted {want if isinstance(want, str) else 'something else'}")


def crc(b):
    return f"{zlib.crc32(b):08x}"


def pre(addr, b):
    return bytes([addr & 255, addr >> 8]) + b


def cartridge(what, base, img, typed=""):
    """a 16K image, first half at base, second at $A000: every way it comes"""
    print(what)
    ext, tag, lo, hi = f"{base >> 8:02x}", f"{base:04x}", img[:0x2000], img[0x2000:]
    want = f"{tag}={crc(lo)} a000={crc(hi)}{typed}"
    a, b = pre(base, lo), pre(0xA000, hi)
    check(f"NAME.{ext}, 16384 bytes", {f"G.{ext}": img}, f"G.{ext}", want)
    check(f"NAME.{ext} in a zip", {"G.zip": {f"G.{ext}": img}}, "G.zip", want)
    check(f"NAME.{ext} with its load address, 16386", {f"G.{ext}": pre(base, img)}, f"G.{ext}", want)
    check("NAME.prg, 16386 bytes", {"G.prg": pre(base, img)}, "G.prg", want)
    check("NAME.prg, 16386 bytes, in a zip", {"G.zip": {"G.prg": pre(base, img)}}, "G.zip", want)
    for n1, n2 in ((f"G-{tag}.prg", "G-a000.prg"), (f"G_{tag}.PRG", "g_A000.prg"), (f"G (1983)(X)[{tag}][multipart].prg", "G (1983)(X)[A000][multipart].prg"),
                   (f"G ${tag}.prg", "G $A000.prg")):
        for o in (n1, n2):
            check(f"{n1} + {n2}, {'first' if o == n1 else 'second'} opened", {n1: a, n2: b}, o, want)
    for o in (f"G.{ext}", "G.a0"):
        check(f"NAME.{ext} + NAME.a0, .{o[2:]} opened", {f"G.{ext}": lo, "G.a0": hi}, o, want)
        check(f"the same with load addresses, .{o[2:]} opened", {f"G.{ext}": a, "G.a0": b}, o, want)
    check(f"NAME.{ext} + NAME.a0 in a zip", {"G.zip": {f"G.{ext}": lo, "G.a0": hi}}, "G.zip", want)
    check("two .prg files in a zip", {"G.zip": {f"G-{tag}.prg": a, "G-a000.prg": b}}, "G.zip", want)
    check("the same, the other way round, any names", {"G.zip": {"two.prg": b, "one.prg": a}}, "G.zip", want)
    check("two .crt files with load addresses in a zip", {"G.zip": {"1.crt": a, "2.crt": b}}, "G.zip", want)
    # variants of one half (the names public dumps have)
    v = pre(base, rnd(5, 0x2000))
    many = {f"G-{tag}-NTSC.prg": a, f"G-{tag}-PAL.prg": v, "G-a000.prg": b}
    check("two first halves, one second: a first opened", many, f"G-{tag}-NTSC.prg", want)
    check("two first halves, one second: the second opened", many, "G-a000.prg", lambda s: "WHICH OTHER HALF" in s)
    pairs = {f"G-{tag}.prg": a, "G-a000.prg": b, f"G-{tag}-orig.prg": v, "G-a000-orig.prg": pre(0xA000, CBM + rnd(6, 0x2000 - 9)),
             f"G-2-{tag}.prg": v, "Other-a000.prg": v}
    check("two whole pairs: the exact names", pairs, f"G-{tag}.prg", want)
    check("two whole pairs, the second half opened", pairs, "G-a000.prg", want)
    check("two games in a zip", {"G.zip": {f"G-{tag}.prg": a, f"H-{tag}.prg": v, "G-a000.prg": b}}, "G.zip", "THE ZIP HAS MORE THAN ONE GAME")
    check("16K named .a0", {"G.a0": img}, "G.a0", lambda s: "NAME IT .20, .40 OR .60" in s)
    check("16K .bin in a zip", {"G.zip": {"G.bin": img}}, "G.zip", lambda s: "NAME IT .20, .40 OR .60" in s)


for base in (0x2000, 0x4000, 0x6000):
    cartridge(f"a made-up 16K cartridge at ${base:04X} and $A000", base, rnd(base, 0x2000) + CBM + rnd(base + 1, 0x2000 - 9))

print("smaller and bigger ones in parts")
lo4, lo8, mid8, hi8, hi4 = rnd(1, 0x1000), rnd(2, 0x2000), rnd(3, 0x2000), CBM + rnd(4, 0x2000 - 9), CBM + rnd(7, 0x1000 - 9)
check("4K + 8K", {"G-2000.prg": pre(0x2000, lo4), "G-a000.prg": pre(0xA000, hi8)}, "G-2000.prg", f"2000={crc(lo4 * 2)} a000={crc(hi8)}")
check("8K + 4K", {"G-6000.prg": pre(0x6000, lo8), "G-a000.prg": pre(0xA000, hi4)}, "G-a000.prg", f"6000={crc(lo8)} a000={crc(hi4 * 2)}")
check("4K $7000 + 4K $A000 + 4K $B000", {"G.70": lo4, "G.a0": hi4, "G.b0": lo4}, "G.70", f"6000={crc(lo4 * 2)} a000={crc(hi4 + lo4)}")
check("24K: $2000, $6000, $A000", {"G-2000.prg": pre(0x2000, lo8), "G-6000.prg": pre(0x6000, mid8), "G-a000.prg": pre(0xA000, hi8)}, "G-6000.prg",
      f"2000={crc(lo8)} 6000={crc(mid8)} a000={crc(hi8)}")

print("what isn't a cartridge in parts stays as it was")
ram = "2000=ram 4000=ram 6000=ram "


def prog(addr, b, more=""):
    return f"program={addr:04x}+{len(b):04x}:{crc(b)}{more}"


for addr, before, after in ((0x0401, "0400=ram ", " type=RUN"), (0x1001, "", " type=RUN"), (0x1201, ram, " type=RUN"), (0x2000, ram, ""), (0x6000, ram, ""),
                            (0x7000, ram, "")):
    b = rnd(addr, 0xC00)
    check(f"a program at ${addr:04X}", {"P.prg": pre(addr, b)}, "P.prg", before + prog(addr, b, after))
big = rnd(9, 0x6D00)
check("a 27K program at $1201", {"P.prg": pre(0x1201, big)}, "P.prg", ram + prog(0x1201, big, " type=RUN"))
check("the same in a zip", {"P.zip": {"P.prg": pre(0x1201, big), "READ.TXT": b"hi"}}, "P.zip", ram + prog(0x1201, big, " type=RUN"))
for addr in (0x2000, 0x4000):
    b = rnd(addr, 0x4000)
    check(f"a 16K program at ${addr:04X}", {"P.prg": pre(addr, b)}, "P.prg", ram + prog(addr, b))
check("an 8K program at $6000, alone", {"P.prg": pre(0x6000, lo8), "P-a000.prg": pre(0xA000, hi8)}, "P.prg", ram + prog(0x6000, lo8))
check("Vicmon-6000 with Vicmon-b000: two programs", {"V-6000.prg": pre(0x6000, lo4), "V-b000.prg": pre(0xB000, lo4)}, "V-6000.prg", ram + prog(0x6000, lo4))
check("its second file doesn't start a cartridge", {"P-6000.prg": pre(0x6000, lo8), "P-a000.prg": pre(0xA000, mid8)}, "P-6000.prg", ram + prog(0x6000, lo8))
check("its second file goes somewhere else", {"P-6000.prg": pre(0x6000, lo8), "P-a000.prg": pre(0x1201, mid8)}, "P-6000.prg", ram + prog(0x6000, lo8))
check("a first half, alone", {"G-6000-x.prg": pre(0x6000, lo8), "H-a000.prg": pre(0xA000, hi8)}, "G-6000-x.prg", "needs G-a000-x.prg, or: " + ram + prog(0x6000, lo8))
check("a second half, alone", {"G_A000.PRG": pre(0xA000, hi8), "GG_6000.PRG": pre(0x6000, lo8)}, "G_A000.PRG", f"needs G_6000.PRG (or 2000), or: a000={crc(hi8)}")
x, y = pre(0x6000, mid8), pre(0xA000, CBM + rnd(11, 0x2000 - 9))
orig = {"G-6000.prg": pre(0x6000, lo8), "G-6000-orig.prg": x, "G-a000.prg": pre(0xA000, hi8)}
check("-orig first half, plain second: -orig opened", orig, "G-6000-orig.prg", f"6000={crc(mid8)} a000={crc(hi8)}")
check("-orig first half, plain second: plain opened", orig, "G-6000.prg", f"6000={crc(lo8)} a000={crc(hi8)}")
check("-orig first half, plain second: second opened", orig, "G-a000.prg", f"6000={crc(lo8)} a000={crc(hi8)}")
both = dict(orig, **{"G-a000-orig.prg": y})
check("both with -orig: its own", both, "G-6000-orig.prg", f"6000={crc(mid8)} a000={crc(y[2:])}")
check("both with -orig, the second opened", both, "G-a000-orig.prg", f"6000={crc(mid8)} a000={crc(y[2:])}")
check("a plain second half with only an -orig first", {"G-6000-orig.prg": x, "G-a000.prg": pre(0xA000, hi8)}, "G-a000.prg", f"needs G-6000.prg (or 2000), or: a000={crc(hi8)}")
check("G and G.NTSC are two games", {"G-6000.prg": pre(0x6000, lo8), "G-a000.prg": pre(0xA000, hi8), "G.NTSC-6000.prg": x, "G.NTSC-a000.prg": y}, "G.NTSC-a000.prg",
      f"6000={crc(mid8)} a000={crc(y[2:])}")
check("the load address counts, not the name's", {"G-6000.prg": pre(0x2000, lo8), "G-a000.prg": pre(0xA000, hi8)}, "G-a000.prg", f"2000={crc(lo8)} a000={crc(hi8)}")
check("two files for one place", {"G-6000.prg": pre(0xA000, hi8), "G-a000.prg": pre(0xA000, hi8)}, "G-a000.prg", lambda s: "SAME ADDRESS" in s)
check("8K at $6000 and 4K at $7000", {"G.60": lo8, "G.70": lo4}, "G.60", lambda s: "SAME ADDRESS" in s)
check("a game's name with 2000 in it", {"Space 2000.prg": pre(0x1201, lo4), "Space A000.prg": pre(0xA000, hi8)}, "Space 2000.prg", ram + prog(0x1201, lo4, " type=RUN"))
check("an 8K game in a .prg", {"G.prg": pre(0xA000, hi8), "H-6000.prg": pre(0x6000, lo8)}, "G.prg", f"a000={crc(hi8)}")
check("16K at $6000 that isn't a cartridge", {"P.prg": pre(0x6000, rnd(8, 0x4000))}, "P.prg", "THE PROGRAM IS TOO BIG")
check("a .60 of 5000 bytes", {"G.60": rnd(8, 5000)}, "G.60", lambda s: "THIS ONE ISN'T" in s)

for g in games:
    with zipfile.ZipFile(g) as z:
        names = z.namelist()
        data = z.read(names[0])
    base = int(names[0].rsplit(".", 1)[-1] or "0", 16) << 8 if names[0][-3:] in (".20", ".40", ".60") else 0
    if len(names) != 1 or len(data) != 0x4000 or data[0x2004:0x2009] != CBM[4:]:
        print(f"{os.path.basename(g)}: (left out: not one 16K file for two places)")
        continue
    raw = run({"G" + names[0][-3:]: data}, "G" + names[0][-3:])
    cartridge(os.path.basename(g), base, data, raw[len(f"2000={0:08x} a000={0:08x}"):])

if not listing:
    print("FAILED" if bad else "every layout went where it should")
sys.exit(1 if bad else 0)
