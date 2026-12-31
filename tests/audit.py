"""Gives rscleanpc hostile zips, programs, folders and arguments, see "The audits" in PLAN.md.

usage: audit.py PROGRAM [SEED] [--short]
Build PROGRAM with -DRSCLEANPC_SANITIZE=ON. Works on Linux, in a new temporary folder.
"""

# SPDX-License-Identifier: GPL-3.0-or-later
import struct, zipfile, zlib, io, os, sys, subprocess, hashlib, random, shutil, time, resource, socket, re, stat, tempfile

P = os.path.abspath(sys.argv[1])
T = tempfile.mkdtemp(prefix="rscleanpc-audit-")
os.chmod(T, 0o755)
W = T + "/w"
bad = []
runs = 0
slow = []
codes = {}


def pe(imports=(), exports=(), dll=False, pad=0, name=b"x.dll", fwd=None, size=None):
    base = 0x1000
    body = bytearray(b"\xc3" * 16)

    def add(b):
        o = base + len(body)
        body.extend(b)
        return o

    dirs = [(0, 0)] * 16
    if exports:
        names = [add(n.encode() + b"\0") for n in exports]
        f = []
        r = base + len(body)
        ts = [add((fwd[n]).encode() + b"\0") if fwd and n in fwd else None for n in exports]
        while len(body) % 4:
            body.append(0)
        tab = add(b"".join(struct.pack("<I", t or 0x1000) for t in ts))
        nt = add(b"".join(struct.pack("<I", n) for n in names))
        ot = add(b"".join(struct.pack("<H", i) for i in range(len(names))))
        while len(body) % 4:
            body.append(0)
        nm = add(name + b"\0")
        while len(body) % 4:
            body.append(0)
        e = add(struct.pack("<IIHHIIIIIII", 0, 0, 0, 0, nm, 1, len(names), len(names), tab, nt, ot))
        dirs[0] = (r if fwd else e, e + 40 - (r if fwd else e))
        if fwd:  # the table has to begin at the directory
            body2 = bytes(body[e - base : e - base + 40])
            dirs[0] = (e, 0x100000)
    if imports:
        d = []
        for dl, fs in imports:
            n = add(dl.encode() + b"\0")
            hs = [add(b"\0\0" + x.encode() + b"\0") for x in fs]
            while len(body) % 8:
                body.append(0)
            t = add(b"".join(struct.pack("<Q", h) for h in hs) + bytes(8))
            d.append((n, t))
        while len(body) % 4:
            body.append(0)
        i = add(b"".join(struct.pack("<IIIII", t, 0, 0, n, t) for n, t in d) + bytes(20))
        dirs[1] = (i, 20 * len(d) + 20)
    body.extend(b"\x90" * pad)
    raw = bytes(body)
    while len(raw) % 512:
        raw += b"\x90"
    img = (base + len(raw) + 0xFFF) // 0x1000 * 0x1000
    h = bytearray(0x400)
    h[0:2] = b"MZ"
    struct.pack_into("<I", h, 0x3C, 0x80)
    h[0x80:0x84] = b"PE\0\0"
    struct.pack_into("<HHIIIHH", h, 0x84, 0x8664, 1, 0, 0, 0, 240, 0x22 | (0x2000 if dll else 0))
    o = 0x98
    struct.pack_into("<HBBIIIII", h, o, 0x20B, 14, 44, len(raw), 0, 0, 0x1000, 0x1000)
    struct.pack_into("<QII", h, o + 24, 0x180000000, 0x1000, 0x200)
    struct.pack_into("<HHHHHHIIIIHH", h, o + 40, 6, 0, 0, 0, 6, 0, 0, img, 0x400, 0, 3, 0)
    struct.pack_into("<II", h, o + 104, 0, 16)
    for k, (a, b) in enumerate(dirs):
        struct.pack_into("<II", h, o + 112 + 8 * k, a, b)
    s = o + 240
    h[s : s + 5] = b".text"
    struct.pack_into("<IIII", h, s + 8, len(raw), 0x1000, len(raw), 0x400)
    struct.pack_into("<I", h, s + 36, 0x60000020)
    return bytes(h) + raw


def Z(items, **k):
    f = io.BytesIO()
    z = zipfile.ZipFile(f, "w", zipfile.ZIP_DEFLATED, **k)
    for n, b in items:
        i = zipfile.ZipInfo(n)
        i.filename = n
        i.compress_type = zipfile.ZIP_DEFLATED
        z.writestr(i, b)
    z.close()
    return f.getvalue()


def state(d):
    h = hashlib.sha256()
    for r, ds, fs in os.walk(d, followlinks=False):
        ds.sort()
        for n in sorted(fs + ds):
            p = os.path.join(r, n)
            s = os.lstat(p)
            h.update(os.fsencode(p) + b"%o %d %d" % (s.st_mode, s.st_size, s.st_mtime_ns))
            if stat.S_ISREG(s.st_mode) and s.st_size < 50_000_000 and os.access(p, os.R_OK):
                h.update(open(p, "rb").read())
    return h.hexdigest()


def lim():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))


def run(label, args, want=(0, 1, 2), limit=20, cwd=None, check=True, **k):
    global runs
    runs += 1
    t = time.time()
    for gh in (["--github"], []) if check else ([],):
        try:
            x = subprocess.run([P] + gh + args, capture_output=True, timeout=limit, cwd=cwd or W, preexec_fn=lim, **k)
        except subprocess.TimeoutExpired:
            bad.append((label, "hangs over %d s" % limit))
            return None
        out = x.stdout + x.stderr
        if x.returncode not in want or b"Sanitizer" in out or b"runtime error" in out:
            bad.append((label, x.returncode, out[-400:]))
        codes[x.returncode] = codes.get(x.returncode, 0) + 1
        if gh:
            L = x.stdout.split(b"\n")
            inside = False
            tok = None
            for l in L:
                if l.startswith(b"::stop-commands::"):
                    tok = l[17:]
                    inside = True
                    continue
                if inside and l == b"::" + tok + b"::":
                    inside = False
                    continue
                if not inside and l.startswith(b"::") and not re.match(rb"::(error|warning) title=rsCleanPC::", l):
                    bad.append((label, "command", l[:100]))
            if re.search(rb"[\x00-\x08\x0b-\x1f\x7f]", x.stdout):
                bad.append((label, "control characters", out[:200]))
            try:
                x.stdout.decode("utf-8")
            except UnicodeDecodeError:
                bad.append((label, "not utf-8"))
    d = time.time() - t
    if d > 6:
        slow.append((label, round(d, 1)))
    return x.returncode


def zrun(label, data, want=(0, 1, 2), limit=20):
    p = W + "/in.zip"
    open(p, "wb").write(data) if isinstance(data, (bytes, bytearray)) else None
    s = hashlib.sha256(open(p, "rb").read()).digest()
    before = state(W)
    r = run(label, ["in.zip"], want, limit)
    if state(W) != before:
        bad.append((label, "files changed"))
    return r


def fresh():
    shutil.rmtree(W, ignore_errors=True)
    os.makedirs(W)


fresh()
random.seed(int(sys.argv[2]) if len(sys.argv) > 2 else 1)
APP = pe([("kernel32.dll", ["Sleep"]), ("own.dll", ["f"])])
OWN = pe([("kernel32.dll", ["Sleep"])], ["f"], dll=True)
good = Z([("app.exe", APP), ("own.dll", OWN)])
assert zrun("good", good) == 0, bad
# ---- zips
names = [
    "../app.exe",
    "../../../../etc/cron.d/x.exe",
    "C:\\x.exe",
    "C:/x.exe",
    "\\\\server\\s\\x.exe",
    "/etc/x.exe",
    "a/../../x.exe",
    "x\0y.exe",
    "x\ny.exe",
    "x\r\n::error::y.exe",
    "::set-output name=a::b.exe",
    "\x1b[2Jx.exe",
    "x" * 65000 + ".exe",
    "./" * 32000 + "x.exe",
    "CON.exe",
    "aux",
    "x.exe:stream",
    ".exe",
    ".dll",
    "/",
    "//x.exe",
    "a//b.exe",
    " x.exe",
    "\u202ex.exe",
    "é" * 20 + ".exe",
]
for n in names:
    try:
        zrun("name " + repr(n)[:30], Z([(n, APP), ("own.dll", OWN)]))
    except Exception as e:
        print("skip", repr(n)[:30], e)
zrun("500 long dotted names", Z([("./" * 32000 + "%d.exe" % i, b"MZ") for i in range(500)]))
zrun("same twice", Z([("app.exe", APP), ("app.exe", OWN), ("APP.EXE", b"")]))
zrun("file and folder", Z([("a", APP), ("a/", b""), ("a/app.exe", APP)]))
zrun("65536 entries", Z([("d%d/x.txt" % i, b"a") for i in range(65536)]))
zrun("70000 exe", Z([("%d.exe" % i, b"MZ") for i in range(70000)]))
b = bytearray(good)
i = b.index(b"PK\1\2")
j = b.index(b"PK\1\2", i + 4)
struct.pack_into("<I", b, j + 42, 0)
zrun("overlap", bytes(b))
for o, f in ((16, "<I"), (20, "<I"), (24, "<I"), (28, "<H"), (30, "<H"), (32, "<H"), (42, "<I"), (8, "<H"), (10, "<H")):
    for v in (0, 1, 0x7FFF, 0xFFFF, 0x7FFFFFFF, 0xFFFFFFFF):
        b = bytearray(good)
        struct.pack_into(f, b, i + o, v & (0xFFFF if f == "<H" else 0xFFFFFFFF))
        zrun("central %d=%x" % (o, v), bytes(b))
bomb = Z([("app.exe", b"MZ" + bytes(300_000_000))])
zrun("300 MB of zeros", bomb, limit=60)
zrun("300 MB of zeros four times", Z([("%d/app.exe" % i, APP + bytes(300_000_000)) for i in range(4)]), (1, 2), 60)
zrun("a name 3000 times, and its settings", Z([("app.exe", APP)] * 3000 + [("own.dll", OWN), ("app.exe.manifest", b"<a>" + b" " * 16_000_000 + b"</a>")]), limit=60)


def big(n):  # a program of n bytes that says so
    c = zlib.compressobj(9, 8, -15)
    crc = zlib.crc32(b"MZ")
    o = [c.compress(b"MZ")]
    z = bytes(1 << 24)
    left = n - 2
    while left:
        k = min(left, len(z))
        o.append(c.compress(z[:k]))
        crc = zlib.crc32(z[:k], crc)
        left -= k
    o.append(c.flush())
    d = b"".join(o)
    l = (
        struct.pack(
            "<IHHHHHIIIHH", 0x04034B50, 45, 0, 8, 0, 0, crc, 0xFFFFFFFF if n >= 2**32 else len(d), 0xFFFFFFFF if n >= 2**32 else n, 7, 20 if n >= 2**32 else 0
        )
        + b"app.exe"
    )
    x = struct.pack("<HHQQ", 1, 16, n, len(d)) if n >= 2**32 else b""
    l += x
    c = (
        struct.pack("<IHHHHHHIIIHHHHHII", 0x02014B50, 45, 45, 0, 8, 0, 0, crc, 0xFFFFFFFF if x else len(d), 0xFFFFFFFF if x else n, 7, len(x), 0, 0, 0, 0, 0)
        + b"app.exe"
        + x
    )
    return l + d + c + struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, 1, 1, len(c), len(l) + len(d), 0)


zrun("4.5 GB in a small zip", big(4_500_000_000), (2,), 60)
n = good
for k in range(50):
    n = Z([("in%d.zip" % k, n)])
zrun("50 deep", n)
zrun("contains its name", Z([("in.zip", b"PK\3\4" + bytes(100))]))
b = bytearray(good)
b[i + 8] |= 1
b[6] |= 1
zrun("encrypted", bytes(b), (2,))
for k in range(0, len(good), 1 if len(good) < 3000 else 3):
    zrun("prefix %d" % k, good[:k])
for k in range(len(good)):
    b = bytearray(good)
    b[k] ^= random.choice([1, 0x80, 0xFF])
    zrun("byte %d" % k, bytes(b))
for t in range(1500):
    b = bytearray(good)
    for _ in range(random.randrange(1, 6)):
        b[random.randrange(len(b))] = random.randrange(256)
    zrun("random zip %d" % t, bytes(b))


# ---- programs in a folder
def frun(label, files, want=(0, 1, 2), limit=20):
    fresh()
    os.makedirs(W + "/p")
    for n, d in files.items():
        p = W + "/p/" + n
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, "wb").write(d)
    s = state(W)
    r = run(label, ["p"], want, limit)
    if state(W) != s:
        bad.append((label, "files changed"))
    return r


if "--short" not in sys.argv:
    for o in range(0x80, 0x400, 2):
        if o >= 0x1B0:
            break
        for v in (0, 1, 0x7FFFFFFF, 0xFFFFFFFF):
            b = bytearray(APP)
            struct.pack_into("<I", b, o, v)
            frun("header %x=%x" % (o, v), {"app.exe": bytes(b), "own.dll": OWN})
    for k in range(0, len(APP), 7):
        frun("exe prefix %d" % k, {"app.exe": APP[:k], "own.dll": OWN})
    for t in range(1500):
        b = bytearray(APP if t % 2 else OWN)
        for _ in range(random.randrange(1, 5)):
            b[random.randrange(0x80, min(len(b), 0x700))] = random.randrange(256)
        frun("random pe %d" % t, {"app.exe": bytes(b) if t % 2 else APP, "own.dll": OWN if t % 2 else bytes(b)})
frun("circle", {"app.exe": pe([("a.dll", ["f"])]), "a.dll": pe([("b.dll", ["f"])], ["f"], True), "b.dll": pe([("a.dll", ["f"])], ["f"], True)}, (0,))
frun("itself", {"app.exe": pe([("a.dll", ["f"])]), "a.dll": pe([("a.dll", ["f"])], ["f"], True)}, (0,))
frun(
    "chain of 5000",
    {**{"%d.dll" % i: pe([("%d.dll" % (i + 1), ["f"])], ["f"], True) for i in range(5000)}, "app.exe": pe([("0.dll", ["f"])]), "5000.dll": OWN},
    (0,),
    60,
)
frun("forward circle", {"app.exe": pe([("a.dll", ["f"])]), "a.dll": pe([], ["f"], True, fwd={"f": "b.f"}), "b.dll": pe([], ["f"], True, fwd={"f": "a.f"})})
many = {}
for i in range(1500):
    many["d%d/app.exe" % i] = APP
    many["d%d/own.dll" % i] = pe([("other.dll", ["g"])], ["f"], True)
    many["d%d/other.dll" % i] = pe([], ["g"], True)
frun("1500 folders with the same names", many, (0,), 60)
late = {}
for i in range(1500):
    late["d%d/app.exe" % i] = pe([("kernel32.dll", ["Sleep"])])
    late["d%d/own.dll" % i] = pe([("gone.dll", ["g"]), ("other.dll", ["g"])], ["f"], True)
    late["e%d/other.dll" % i] = pe([], ["g"], True)
frun("1500 folders, needed later", late, (0, 1), 60)
# ---- texts that repeat, and settings
xml = b"<assembly>" + b'<dependentAssembly><assemblyIdentity name="a" /></dependentAssembly>' * 200000
frun("manifest that never ends", {"app.exe": APP, "own.dll": OWN, "app.exe.manifest": xml}, (2,))
frun(
    "config",
    {"app.exe": APP, "own.dll": OWN, "app.exe.config": b"<" * 50_000_000, "app.runtimeconfig.json": b"[" * 50_000_000, "app.deps.json": b'{"a":' * 9_000_000},
    (2,),
)
frun("1 GB file", {"app.exe": APP, "own.dll": OWN, "x.dll": b"MZ" + bytes(1_000_000_000)}, limit=40)
frun("200000 imports", {"app.exe": pe([("own.dll", ["f"] * 200000)]), "own.dll": OWN}, (0,))
frun("20000 DLLs", {"app.exe": pe([("d%d.dll" % i, ["f"]) for i in range(20000)])}, (1,), 40)
for lab, x in (
    ("endings .exe", b".exe" * 50_000_000),
    ("endings redist", b"vc_redist.x64.exe.exe" * 10_000_000),
    ("costura names", b"".join(b"costura.%d.dll\0" % i for i in range(3_000_000))),
):
    frun(lab, {"app.exe": pe([("kernel32.dll", ["Sleep"])]) + x}, (0,), 40)
fresh()
zrun("long name of a .NET host", Z([("a" * 65000 + ".exe", pe([("kernel32.dll", ["Sleep"])]) + "hostfxr.dll".encode("utf-16le") + b"a" * 20_000_000)]))


# ---- folders
def folder(label, make, want=(0, 1, 2), limit=20, args=None):
    fresh()
    os.makedirs(W + "/p")
    open(W + "/p/app.exe", "wb").write(APP)
    open(W + "/p/own.dll", "wb").write(OWN)
    make()
    s = state(W)
    r = run(label, args or ["p"], want, limit)
    if state(W) != s:
        bad.append((label, "files changed"))
    print(label, "->", r)


def sock():
    s = socket.socket(socket.AF_UNIX)
    s.bind(W + "/p/s.dll")


folder("links in a circle", lambda: (os.symlink("b.dll", W + "/p/a.dll"), os.symlink("a.dll", W + "/p/b.dll")), (0,))
folder("link to its own folder", lambda: os.symlink(".", W + "/p/loop"), (0,))
folder("link to above", lambda: os.symlink("../..", W + "/p/up"), (0,))
folder("link to nothing", lambda: os.symlink("/nowhere/x.dll", W + "/p/x.dll"))
folder("link out to a device", lambda: os.symlink("/dev/zero", W + "/p/z.exe"))
folder("pipe", lambda: os.mkfifo(W + "/p/pipe.dll"), (0,))
folder("socket", sock, (0,))
folder("pipe as the argument", lambda: os.mkfifo(W + "/f.zip"), (2,), args=["f.zip"])
folder("/dev/zero as the argument", lambda: None, (2,), args=["/dev/zero"])
folder("/dev/null", lambda: None, (2,), args=["/dev/null"])
folder("names not utf-8", lambda: open(os.fsencode(W) + b"/p/\xff\xfe\x80.dll", "wb").write(OWN))
folder("name with a line break", lambda: open(W + "/p/x\n::error::y.dll", "wb").write(APP[:900]))


def deep():
    d = W + "/p"
    os.chdir(d)
    for i in range(300):
        os.mkdir("f" * 20)
        os.chdir("f" * 20)
    open("x.exe", "wb").write(APP)
    os.chdir("/")


fresh()
os.makedirs(W + "/p")
open(W + "/p/app.exe", "wb").write(pe([("kernel32.dll", ["Sleep"])]))
deep()
print("300 deep ->", run("300 deep", ["p"]))
subprocess.run(["rm", "-rf", W + "/p"])
if os.getuid() == 0:

    def unread(what):
        fresh()
        os.makedirs(W + "/p/closed")
        open(W + "/p/app.exe", "wb").write(APP)
        open(W + "/p/own.dll", "wb").write(OWN)
        open(W + "/p/closed/z.dll", "wb").write(OWN)
        os.chmod(W + "/p/" + what, 0)
        r = run("not readable " + what, ["p"], (2,), user=65534, group=65534, extra_groups=[])
        print("not readable", what, "->", r)
        os.chmod(W + "/p/" + what, 0o755)

    unread("closed")
    unread("own.dll")
# ---- the command
fresh()
open(W + "/a.zip", "wb").write(good)
for a in (
    [],
    ["--nothing"],
    ["--windows"],
    ["--windows", ""],
    ["--windows", "x" * 100000],
    ["--allow"],
    ["--allow", ""],
    ["--skip", ""],
    ["--skip", "*" * 2000 + "x"],
    ["--skip", "*a" * 3000],
    ["a.zip", "a.zip"],
    [""],
    ["nowhere"],
    ["-"],
    ["--"],
    ["--allow", "\x1b[2J"],
    ["--windows", "99999999999999999999"],
    ["x\n::error::y"],
):
    r = run("args " + repr(a)[:40], a + (["a.zip"] if a and a[0] in ("--allow", "--skip", "--windows") and len(a) > 1 else []), (0, 1, 2), check=False)
    print(repr(a)[:40], "->", r)
fl = open("/dev/full", "w")
x = subprocess.run([P, "a.zip"], stdout=fl, stderr=subprocess.PIPE, cwd=W)
print("full disk ->", x.returncode)
if x.returncode != 2:
    bad.append(("output to a full disk", x.returncode))
r, w = os.pipe()
os.close(r)
x = subprocess.run([P, "a.zip"], stdout=w, stderr=subprocess.PIPE, cwd=W)
print("closed pipe ->", x.returncode)
x = subprocess.run(["bash", "-c", '"$0" a.zip >&-', P], cwd=W, capture_output=True)
print("no output ->", x.returncode)
print(runs, "inputs; exit codes", codes, "; slow", slow)
print("PROBLEMS", len(bad))
[print(str(b)[:500]) for b in bad[:40]]
shutil.rmtree(T, ignore_errors=True)
sys.exit(bool(bad))
