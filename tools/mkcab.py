#!/usr/bin/env python3
"""
mkcab.py - build Palmweaver's Windows CE installation cabinet (.cab), or
decode any CE cabinet.

    mkcab.py check [VERSION]
    mkcab.py release VERSION
    mkcab.py build --version V [--setup-dll DLL] [-o OUT] EXE
    mkcab.py dump CAB

check, after a batch build, looks at every configuration in palmweaver.dsp
and pwsetup.dsp: each program must be in bin/ (or bin/latest/, if there is
one: a copy of the Windows system's bin/), the version in src/resource.h
(or VERSION), for its CPU and CE version, with the debug tools in Debug
builds only, and have its setup DLL beside it.  It names any that are
missing or stale and exits 1.

release makes every CPU's installer and zip from bin/release/VERSION/,
which collect_release.bat fills (Palmweaver.exe and pwsetup.dll per CPU).

build wraps EXE (a Release build from VC++ and the Windows CE Toolkit) in a
cabinet that the device installs by itself: tap it in Explorer.  It puts

    \\Program Files\\Palmweaver\\Palmweaver.exe
    \\Windows\\Desktop\\Palmweaver.lnk       (the desktop)
    \\Windows\\Programs\\Palmweaver.lnk      (Start, Programs)

and lists Palmweaver in Control Panel's Remove Programs, which takes all
three away again.  It registers the classes Palmweaver.txt and Palmweaver.md
and opens .md files with Palmweaver; the setup DLL (--setup-dll, built from
src/setup/pwsetup.c) hands .txt over and back.

The CPU and version are read from EXE, not from its folder: build refuses
an EXE that isn't version V, has the debug tools, isn't a CE program (x86em
builds are desktop programs), or is an SH3 or MIPS program built for a CE
newer than 2.0 (the H/PC Pro platform); and a setup DLL for another CPU or
a newer CE than EXE.  (0.3.0's MIPS package held 0.2.0's
program.)  The cabinet installs on the CE version EXE was built for and on.

dump prints what any CE cabinet holds and would install: its files, then
the setup file (.000) decoded.

This is what Microsoft's CAB Wizard (cabwiz.exe) makes from an .inf file,
written from the format as cabextract documents it
(https://www.cabextract.org.uk/wince_cab_format/) and as pocketpc-cab
(Shaun Jackman, 2006) writes it.  A CE cabinet is an ordinary Microsoft
cabinet holding a setup file, NAME.000, which says what to install where,
and each file to install, named by number (NAME.001 on).  The setup file
is the same from CE 2.0 on, as far as is known.

Python 3, standard library only.

From the 2089 project's mkcab.py, whose cabinets install on the 620LX.
Author: Claude Opus 5.5 (claude-opus-5-5), November and December 2026.
MIT License; see LICENSE.
"""

import argparse
import os
import re
import struct
import sys
import time
import zipfile
import zlib

APP = "Palmweaver"              # default app: what the device shows and installs
PROVIDER = "NFINIT systems"
APPS = {"palmweaver": "Palmweaver", "weavemark": "Weavemark"}

# Processor types, as GetSystemInfo gives them on CE (and the setup file
# names them), by the machine type in a program's PE header.  ARM is
# StrongARM, as CAB Wizard's ARM cabinets are: the Jornada 720 and 820;
# an ARM720 device reports 1824 instead.  x86 is any CPU: a CE PC reports
# 486, 586 or 686 by its chip, and the cabinet's name says what it's for.
MACHINES = {0x1A2: ("sh3", 10003), 0x166: ("mips", 4000), 0x1A6: ("sh4", 10005),
            0x1C0: ("arm", 2577), 0x1F0: ("ppc", 821), 0x14C: ("x86", 0)}
# The CPUs CE 2.0 runs on: their programs must be built for 2.0 (the H/PC
# 2.0 platform), which then run on 2.11 and later too.
CE20 = ("sh3", "mips")
CE_GUI = 9              # the PE subsystem of a CE program
CPUNAMES = {0: "any", 103: "SHx SH3", 104: "SHx SH4", 386: "Intel 386",
            486: "Intel 486", 586: "Intel Pentium", 821: "PowerPC 821",
            1824: "ARM720", 2577: "StrongARM",
            4000: "MIPS R4000", 10003: "Hitachi SH3", 10004: "Hitachi SH3E",
            10005: "Hitachi SH4", 70001: "ARM 7TDMI"}

# CE versions it installs on: the program's own (2.0, or 2.11 for CPUs
# only H/PC Pro has) to 6.99, any build (CAB Wizard's defaults above the
# minimum).
MAXVERSION = (6, 99, 0, 0xE0000000)

# The standard directories, %CE1% to %CE17%, on an H/PC.
CEDIRS = {1: r"\Program Files", 2: r"\Windows", 3: r"\Windows\Desktop",
          4: r"\Windows\StartUp", 5: r"\My Documents",
          6: r"\Program Files\Accessories", 7: r"\Program Files\Communications",
          8: r"\Program Files\Games", 9: r"\Program Files\Pocket Outlook",
          10: r"\Program Files\Office", 11: r"\Windows\Programs",
          12: r"\Windows\Programs\Accessories",
          13: r"\Windows\Programs\Communications",
          14: r"\Windows\Programs\Games", 15: r"\Windows\Fonts",
          16: r"\Windows\Recent", 17: r"\Windows\Favorites"}

DESKTOP = 3
PROGRAMS = 11


def padded(s):
    """An ASCII string, its NUL, and NULs to a multiple of 4 bytes."""
    b = s.encode("ascii") + b"\0"
    return b + b"\0" * (-len(b) % 4)


def ids(seq):
    """A list of 16-bit string IDs, ended with 0."""
    return b"".join(struct.pack("<H", i) for i in list(seq) + [0])


# The setup file (.000).


# Registry roots, as REGHIVES numbers them.
ROOTS = {"HKCR": 1, "HKCU": 2, "HKLM": 3}

# REGKEYS types (cabextract's wince_cab_format page; bit 1 is NOCLOBBER).
SZ, DWORD = 0x00000000, 0x00010001

# The file types, as classes: Explorer's icon and Open for each. .md
# names its class here; .txt is handed over by the setup DLL (src/setup/
# pwsetup.c), which saves the class it had and gives it back on removal.
# Paths use %CE1%, the folder the files go in: %InstallDir% is only the
# place the install prompt offers (\Program Files), tested on the 620LX.
# Pocket Word's txtfile on the 620LX: "\Windows\pword.exe %1", icon
# "\Windows\pword.exe,-108". Ours is quoted: its path has a space.
EXE_PATH = "%CE1%\\" + "Palmweaver\\Palmweaver.exe"
CLASSES = [("Palmweaver.txt", "Text Document", 2),      # icon IDs: resource.h
           ("Palmweaver.md", "Markdown Document", 3)]   # IDI_DOCTXT, IDI_DOCMD


def associations():
    regs = [("HKCR", [".md"], "", SZ, "Palmweaver.md", 0)]
    for cls, desc, icon in CLASSES:
        regs += [("HKCR", [cls], "", SZ, desc, 0),
                 ("HKCR", [cls, "DefaultIcon"], "", SZ, "%s,-%d" % (EXE_PATH, icon), 1),
                 ("HKCR", [cls, "Shell", "Open", "Command"], "", SZ,
                  '"%s" "%%1"' % EXE_PATH, 1)]
    return regs


def setup(app, provider, cpu, exename, regs=(), cever=(2, 0)):
    """
    The setup file for one program: exename in %CE1%\\app, with a shortcut
    named app on the desktop and in Start, Programs. regs: registry values
    to write, as (root, [key path], name, type, data, substitute).
    """
    strings = ["%CE1%", app, app + ".lnk"]      # string IDs 1, 2, 3
    dirs = [(1, [1, 2])]                        # %CE1%\app
    files = [(1, 1, 0, exename)]                # file 1, in dir 1, no flags
    links = [(1, DESKTOP, 1, [3]), (2, PROGRAMS, 1, [3])]  # id, base, file, name

    def sid(text):
        if text not in strings:
            strings.append(text)
        return strings.index(text) + 1

    hives, keys = [], []                        # (root, [string ids]); entries
    for root, path, name, kind, data, subst in regs:
        hive = (ROOTS[root], [sid(part) for part in path])
        if hive not in hives:
            hives.append(hive)
        if kind == DWORD:
            value = struct.pack("<I", data)
        else:
            value = data.encode("ascii") + b"\0"
        entry = name.encode("ascii") + b"\0" + value
        # NULs to a multiple of 4, counted in its length, as the strings
        # are: the next entry stays aligned (the SH3 faults on odd reads).
        keys.append((hives.index(hive) + 1, subst, kind,
                     entry + b"\0" * (-(12 + len(entry)) % 4)))

    body = []
    off = 100

    def part(data):
        nonlocal off
        start = off
        body.append(data)
        off += len(data)
        return start

    appb, provb = padded(app), padded(provider)
    appoff = part(appb)
    provoff = part(provb)
    unsoff = part(b"")
    stroff = part(b"".join(struct.pack("<HH", i + 1, len(padded(s))) + padded(s)
                           for i, s in enumerate(strings)))
    diroff = part(b"".join(struct.pack("<HH", d, 2 * (len(spec) + 1)) + ids(spec)
                           for d, spec in dirs))
    fileoff = part(b"".join(struct.pack("<HHHIH", f, d, f, flags, len(padded(n)))
                            + padded(n) for f, d, flags, n in files))
    hiveoff = part(b"".join(struct.pack("<HHHH", i + 1, root, 0, 2 * (len(spec) + 1))
                            + ids(spec) for i, (root, spec) in enumerate(hives)))
    keyoff = part(b"".join(struct.pack("<HHHIH", i + 1, hive, subst, kind, len(data))
                           + data for i, (hive, subst, kind, data) in enumerate(keys)))
    linkoff = part(b"".join(struct.pack("<HHHHHH", l, 0, base, target, 1,
                                        2 * (len(spec) + 1)) + ids(spec)
                            for l, base, target, spec in links))

    head = b"MSCE" + struct.pack(
        "<11I6H6I8H", 0, off, 0, 1, cpu, *(cever + MAXVERSION),
        len(strings), len(dirs), len(files), len(hives), len(keys), len(links),
        stroff, diroff, fileoff, hiveoff, keyoff, linkoff,
        appoff, len(appb), provoff, len(provb), unsoff, 0, 0, 0)
    assert len(head) == 100
    return head + b"".join(body)


# The cabinet: one folder, stored (not compressed), as CE cabinets
# usually are.

BLOCK = 32768


def checksum(data, seed=0):
    """The cabinet's CFDATA checksum (as cabextract computes it)."""
    n = len(data) & ~3
    for (w,) in struct.iter_unpack("<I", data[:n]):
        seed ^= w
    ul = 0
    for b in data[n:]:
        ul = (ul << 8) | b
    return seed ^ ul


def dostime(t):
    tm = time.localtime(t)
    return (((tm.tm_year - 1980) << 9) | (tm.tm_mon << 5) | tm.tm_mday,
            (tm.tm_hour << 11) | (tm.tm_min << 5) | (tm.tm_sec // 2))


def cabinet(entries, when):
    """A cabinet holding entries, a list of (name, data), in that order."""
    date, tod = dostime(when)
    stream = b"".join(data for _, data in entries)
    blocks = [stream[i:i + BLOCK] for i in range(0, len(stream), BLOCK)] or [b""]

    cffiles = b""
    pos = 0
    for name, data in entries:
        cffiles += struct.pack("<IIHHHH", len(data), pos, 0, date, tod, 0x20)
        cffiles += name.encode("ascii") + b"\0"
        pos += len(data)

    head = 36 + 8                       # CFHEADER, one CFFOLDER
    datastart = head + len(cffiles)
    cfdata = b""
    for blk in blocks:
        sizes = struct.pack("<HH", len(blk), len(blk))
        cfdata += struct.pack("<I", checksum(sizes, checksum(blk))) + sizes + blk
    total = datastart + len(cfdata)

    return (b"MSCF" + struct.pack("<IIIIIBBHHHHH", 0, total, 0, head, 0, 3, 1,
                                  1, len(entries), 0, 0x5057, 0)
            + struct.pack("<IHH", datastart, len(blocks), 0)
            + cffiles + cfdata)


def cabname(name, number):
    """A file's name in the cabinet: 8 characters, then its number."""
    stem = os.path.splitext(os.path.basename(name))[0].replace(" ", "")[:8]
    return "%s.%03d" % (stem.rjust(8, "0"), number)


def machineof(exe, path):
    """A program or DLL's machine type, from its PE header."""
    pe = struct.unpack_from("<I", exe, 0x3C)[0] if exe[:2] == b"MZ" else len(exe)
    if exe[pe:pe + 4] != b"PE\0\0":
        sys.exit("mkcab: %s is not a Windows program" % path)
    return struct.unpack_from("<H", exe, pe + 4)[0]


def subsystem(exe):
    """A program's PE subsystem and its version, (major, minor)."""
    opt = struct.unpack_from("<I", exe, 0x3C)[0] + 24
    major, minor = struct.unpack_from("<HH", exe, opt + 48)
    return struct.unpack_from("<H", exe, opt + 68)[0], (major, minor)


def versions(exe):
    """PALMWEAVER_VERSION: the UTF-16 strings in exe that are only N.N.N or
    N.N.N.N (one, in a Palmweaver program)."""
    return set(m.group(1).decode("utf-16-le") for m in re.finditer(
        rb"(?<![^\0]\0)((?:[0-9]\0)+(?:\.\0(?:[0-9]\0)+){2,3})\0\0", exe))


def linktime(exe):
    """When a program or DLL was linked (its PE header's time stamp)."""
    return struct.unpack_from("<I", exe, struct.unpack_from("<I", exe, 0x3C)[0] + 8)[0]


def hasdebug(exe):
    """Whether a PE image carries a debug directory (VC6 Debug builds do;
    Release builds don't)."""
    opt = struct.unpack_from("<I", exe, 0x3C)[0] + 24
    ndirs = struct.unpack_from("<I", exe, opt + 92)[0]
    if ndirs <= 6:
        return False
    _, size = struct.unpack_from("<II", exe, opt + 144)
    return size > 0


def inspect(exe, path, app=APP):
    """A Palmweaver or Weavemark program's CPU name, CPU number, version and
    the CE version it was built for, (major, minor)."""
    machine = machineof(exe, path)
    if machine not in MACHINES:
        sys.exit("mkcab: %s is for machine %#x, not a known CE CPU" % (path, machine))
    kind, cever = subsystem(exe)
    if kind != CE_GUI:
        sys.exit("mkcab: %s is not a CE program (subsystem %d): x86em?" % (path, kind))
    if MACHINES[machine][0] in CE20 and cever != (2, 0):
        sys.exit("mkcab: %s is built for CE %d.%d: build SH3 and MIPS for H/PC 2.0"
                 % ((path,) + cever))
    found = versions(exe)
    if len(found) != 1:
        sys.exit("mkcab: can't tell the version of %s: %s" % (path, sorted(found)))
    if app == "Palmweaver":
        if "debug tools".encode("utf-16-le") in exe:
            sys.exit("mkcab: %s has the debug tools: not a Release build" % path)
    elif hasdebug(exe):
        sys.exit("mkcab: %s has debug info: not a Release build" % path)
    return MACHINES[machine] + (found.pop(), cever)


def checkdll(dll, dllpath, exe, exepath):
    """Refuse a setup DLL for another CPU than exe, or one that is not a CE
    DLL built for a CE no newer than exe's (a 2.11 DLL won't load on 2.0)."""
    if machineof(dll, dllpath) != machineof(exe, exepath):
        sys.exit("mkcab: %s is for another CPU than %s" % (dllpath, exepath))
    (kind, dllce), (_, exece) = subsystem(dll), subsystem(exe)
    if kind != CE_GUI or dllce > exece:
        sys.exit("mkcab: %s is built for CE %d.%d (subsystem %d), %s for CE %d.%d"
                 % ((dllpath,) + dllce + (kind, exepath) + exece))


def resolveapp(name):
    if not name:
        return APP
    key = name.lower()
    if key not in APPS:
        sys.exit("mkcab: unknown app %r (expected %s)" % (name, ", ".join(APPS.values())))
    return APPS[key]


def build(args):
    makecab(args.exe, args.setup_dll, args.version, args.output, resolveapp(args.app))


def makecab(exepath, dllpath, want, out=None, app=APP):
    """The cabinet for exepath (and setup DLL dllpath, if given), which must
    be version want; written to out. Returns out."""
    with open(exepath, "rb") as f:
        exe = f.read()
    cpuname, cpu, version, cever = inspect(exe, exepath, app)
    if version != want:
        sys.exit("mkcab: %s is version %s, not %s" % (exepath, version, want))
    out = out or "%s-%s-%s.cab" % (app, version, cpuname)
    when = int(os.environ.get("SOURCE_DATE_EPOCH", os.stat(exepath).st_mtime))

    regs = associations() if app == "Palmweaver" else ()
    data000 = setup(app, PROVIDER, cpu, app + ".exe", regs, cever)
    # The setup file first, then the rest in descending order of number;
    # a setup DLL is .999, outside the setup file's file list.
    entries = [(cabname(app, 0), data000)]
    if dllpath:
        with open(dllpath, "rb") as f:
            dll = f.read()
        checkdll(dll, dllpath, exe, exepath)
        entries.append((cabname(app, 999), dll))
    cab = cabinet(entries + [(cabname(app, 1), exe)], when)
    with open(out, "wb") as f:
        f.write(cab)
    print("%s: %d bytes, %s %s %s for %s, CE %d.%d on, from %s%s"
          % (out, len(cab), PROVIDER, app, version, CPUNAMES[cpu], cever[0], cever[1], exepath,
             " and " + dllpath if dllpath else ""))
    return out


def findfile(folder, name):
    """folder's file called name, any case (VC6 writes palmweaver.exe)."""
    for f in sorted(os.listdir(folder)):
        if f.lower() == name.lower():
            return os.path.join(folder, f)
    return None


def release(args):
    """
    For each CPU folder collect_release.bat made in RELEASE\\VERSION: the
    installer (APP-VERSION-CPU.cab) and the bare program (APP-VERSION-CPU.zip,
    holding CPU\\APP.exe). Palmweaver includes pwsetup.dll and file types;
    Weavemark is standalone (no file types or setup DLL). Folders of other
    programs (x86em) are skipped. Refuses to replace a package.
    """
    app = resolveapp(args.app)
    top = os.path.join(args.release, args.version)
    if not os.path.isdir(top):
        sys.exit("mkcab: no %s: run collect_release %s first" % (top, args.version))
    jobs = []           # (exe, dll, cpu name, stem): all checked before any is made
    for cpudir in sorted(os.listdir(top)):
        folder = os.path.join(top, cpudir)
        exepath = os.path.isdir(folder) and findfile(folder, app + ".exe")
        if not exepath:
            continue
        with open(exepath, "rb") as f:
            exe = f.read()
        if machineof(exe, exepath) not in MACHINES or subsystem(exe)[0] != CE_GUI:
            print("%s: not a CE program, skipped" % folder)
            continue
        cpuname, _, version, _ = inspect(exe, exepath, app)
        if version != args.version:
            sys.exit("mkcab: %s is version %s, not %s" % (exepath, version, args.version))
        dllpath = None
        if app == "Palmweaver":
            dllpath = findfile(folder, "pwsetup.dll")
            if not dllpath:
                sys.exit("mkcab: no pwsetup.dll in %s: build pwsetup, then collect again"
                         % folder)
            with open(dllpath, "rb") as f:
                checkdll(f.read(), dllpath, exe, exepath)
        stem = os.path.join(top, "%s-%s-%s" % (app, args.version, cpuname))
        for out in (stem + ".cab", stem + ".zip"):
            if os.path.exists(out):
                sys.exit("mkcab: %s exists; not replacing it" % out)
        jobs.append((exepath, dllpath, cpuname, stem))
    for exepath, dllpath, cpuname, stem in jobs:
        makecab(exepath, dllpath, args.version, stem + ".cab", app)
        when = time.localtime(int(os.environ.get("SOURCE_DATE_EPOCH",
                                                 os.stat(exepath).st_mtime)))
        info = zipfile.ZipInfo("%s/%s.exe" % (cpuname, app), when[:6])
        info.compress_type = zipfile.ZIP_DEFLATED
        with zipfile.ZipFile(stem + ".zip", "w") as z, open(exepath, "rb") as f:
            z.writestr(info, f.read())
        print("%s.zip: %d bytes" % (stem, os.path.getsize(stem + ".zip")))
    if not jobs:
        sys.exit("mkcab: no CE %s program in %s" % (app, top))


# Checking a batch build.

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
# The CPU in a configuration's name, and its PE machine type.
CFGCPUS = {"SH3": 0x1A2, "MIPS": 0x166, "SH4": 0x1A6, "ARM": 0x1C0, "PPC": 0x1F0,
           "x86": 0x14C, "x86em": 0x14C}
NOSDK = ("PPC", "x86")   # configured, but the owner's H/PC Pro 2.11 SDK lacks them
DESKTOP_GUI = 2          # x86em programs are NT programs


def configs(dsp):
    """A VC6 project's configurations, as a list of (CPU, Release or Debug,
    output folder), in the project's order."""
    out, cfg = [], None
    with open(os.path.join(ROOT, dsp), encoding="latin-1") as f:
        for line in f:
            m = re.match(r'!(?:ELSE)?IF\s+"\$\(CFG\)" == ".*\(WCE (\S+)\) (\w+)"', line)
            if m:
                cfg = m.groups()
            m = re.match(r'# PROP Output_Dir "(.*)"', line)
            if m and cfg:
                out.append(cfg + (m.group(1).replace("\\", os.sep),))
                cfg = None
    return out


def buildfolder(folder):
    """Where a configuration's build is here: the project's bin/CONFIG, or
    bin/latest/CONFIG if there is a bin/latest (the builds copied from the
    Windows system, kept apart from bin/release and the rest)."""
    latest = os.path.join("bin", "latest")
    if folder.startswith("bin" + os.sep) and os.path.isdir(os.path.join(ROOT, latest)):
        folder = os.path.join(latest, folder[len("bin" + os.sep):])
    return folder


def projectversion():
    """PALMWEAVER_VERSION in src/resource.h."""
    with open(os.path.join(ROOT, "src", "resource.h"), encoding="latin-1") as f:
        m = re.search(r'#define\s+PALMWEAVER_VERSION\s+L"([0-9.]+)"', f.read())
    if not m:
        sys.exit("mkcab: no PALMWEAVER_VERSION in src/resource.h")
    return m.group(1)


def check_project(app, dsp, want, dll_dsp=None):
    """Check every configuration of dsp in bin/latest/ (or bin/). Returns
    (problems, stamps)."""
    dlls = dict(((cpu, kind), buildfolder(folder))
                for cpu, kind, folder in configs(dll_dsp)) if dll_dsp else {}
    problems, rows, stamps = [], [], []
    for cpu, kind, folder in configs(dsp):
        name = "%s %s" % (cpu, kind)
        folder = buildfolder(folder)
        exepath = os.path.isdir(os.path.join(ROOT, folder)) and \
            findfile(os.path.join(ROOT, folder), app + ".exe")
        if not exepath:
            if cpu in NOSDK:
                rows.append((name, "not built (no SDK)", ""))
            else:
                rows.append((name, "MISSING", ""))
                problems.append("%s %s: no program in %s" % (app, name, folder))
            continue
        with open(exepath, "rb") as f:
            exe = f.read()
        bad = []
        machine = machineof(exe, exepath)
        if machine != CFGCPUS.get(cpu):
            bad.append("built for machine %#x" % machine)
        sub, cever = subsystem(exe)
        if cpu == "x86em":
            target = "desktop"
            if sub != DESKTOP_GUI:
                bad.append("subsystem %d" % sub)
        else:
            target = "CE %d.%d" % cever
            if sub != CE_GUI:
                bad.append("not a CE program (subsystem %d)" % sub)
            elif machine in MACHINES and MACHINES[machine][0] in CE20 and cever != (2, 0):
                bad.append("built for CE %d.%d, not 2.0" % cever)
        found = versions(exe)
        version = found.pop() if len(found) == 1 else "?"
        if version != want:
            bad.append("version %s, not %s" % (version, want))
        if app == "Palmweaver":
            tools = "debug tools".encode("utf-16-le") in exe
            if tools != (kind == "Debug"):
                bad.append("debug tools in Release" if tools else "no debug tools")
        else:
            dbg = hasdebug(exe)
            if dbg != (kind == "Debug"):
                bad.append("debug info in Release" if dbg else "no debug info")
        stamp = linktime(exe)
        stamps.append(stamp)
        dllnote = ""
        if (cpu, kind) in dlls:
            dllpath = findfile(os.path.join(ROOT, dlls[(cpu, kind)]), "pwsetup.dll") \
                if os.path.isdir(os.path.join(ROOT, dlls[(cpu, kind)])) else None
            if not dllpath:
                bad.append("no pwsetup.dll")
            else:
                with open(dllpath, "rb") as f:
                    dll = f.read()
                dsub, dce = subsystem(dll)
                if machineof(dll, dllpath) != machine:
                    bad.append("pwsetup.dll for another CPU")
                elif dsub != CE_GUI or dce > cever:
                    bad.append("pwsetup.dll for CE %d.%d" % dce)
                dllnote = "pwsetup.dll linked %s" % time.strftime(
                    "%Y-%m-%d %H:%M", time.gmtime(linktime(dll)))
        rows.append((name, "%s, %s, linked %s" % (version, target, time.strftime(
            "%Y-%m-%d %H:%M", time.gmtime(stamp))), dllnote))
        problems.extend("%s %s: %s" % (app, name, b) for b in bad)
    width = max(len(r[0]) for r in rows)
    for name, what, dllnote in rows:
        print("%-*s  %s%s" % (width, name, what, "; " + dllnote if dllnote else ""))
    return problems, stamps


def check(args):
    """
    After a batch build: is every configuration in palmweaver.dsp / pwsetup.dsp
    (and weavemark.dsp, when built or selected) present and matching
    src/resource.h? Prints a line per configuration and exits 1 on any problem.
    PPC and x86 are skipped when not built (no SDK for them yet).
    """
    want = args.version or projectversion()
    app_arg = resolveapp(args.app) if args.app else None
    wm_dir = os.path.join(ROOT, buildfolder(os.path.join("bin", "weavemark")))
    projects = []
    if app_arg in (None, "Palmweaver"):
        projects.append(("Palmweaver", "palmweaver.dsp", "pwsetup.dsp"))
    if app_arg == "Weavemark" or (
            app_arg is None and os.path.isfile(os.path.join(ROOT, "weavemark.dsp"))
            and os.path.isdir(wm_dir)):
        projects.append(("Weavemark", "weavemark.dsp", None))

    problems, stamps = [], []
    for idx, (app, dsp, dll_dsp) in enumerate(projects):
        if len(projects) > 1:
            if idx:
                print()
            print("[%s]" % app)
        p, s = check_project(app, dsp, want, dll_dsp)
        problems.extend(p)
        stamps.extend(s)

    if stamps and max(stamps) - min(stamps) > 6 * 3600:
        print("note: the programs were linked over %.1f hours: from more than one batch?"
              % ((max(stamps) - min(stamps)) / 3600.0))
    if problems:
        print()
        for p in problems:
            print("mkcab: " + p)
        sys.exit(1)
    print("\nAll %d builds are %s." % (len(stamps), want))


# Decoding.


def readcab(cab):
    """The files in a cabinet, as a list of (name, data)."""
    if cab[:4] != b"MSCF":
        sys.exit("mkcab: not a cabinet")
    (_, total, _, coff, _, vmin, vmaj, nfolders, nfiles, flags, _, icab
     ) = struct.unpack_from("<IIIIIBBHHHHH", cab, 4)
    pos = 36
    reserve = (0, 0, 0)
    if flags & 4:
        hres, fres, dres = struct.unpack_from("<HBB", cab, pos)
        pos += 4 + hres
        reserve = (hres, fres, dres)
    if flags & 3:
        sys.exit("mkcab: a cabinet in a set; not handled")
    folders = []
    for _ in range(nfolders):
        start, nblocks, comp = struct.unpack_from("<IHH", cab, pos)
        folders.append(folderdata(cab, start, nblocks, comp, reserve[2]))
        pos += 8 + reserve[1]
    files = []
    pos = coff
    for _ in range(nfiles):
        size, off, folder, date, tod, attr = struct.unpack_from("<IIHHHH", cab, pos)
        end = cab.index(b"\0", pos + 16)
        name = cab[pos + 16:end].decode("latin-1")
        files.append((name, folders[folder][off:off + size], attr))
        pos = end + 1
    return files


def folderdata(cab, pos, nblocks, comp, dres):
    out = b""
    for _ in range(nblocks):
        csum, clen, ulen = struct.unpack_from("<IHH", cab, pos)
        pos += 8 + dres
        blk = cab[pos:pos + clen]
        if csum and checksum(cab[pos - 4 - dres:pos - dres], checksum(blk)) != csum:
            sys.exit("mkcab: bad checksum at offset %d" % pos)
        pos += clen
        if comp & 15 == 0:
            out += blk
        elif comp & 15 == 1:
            if blk[:2] != b"CK":
                sys.exit("mkcab: bad MSZIP block")
            d = zlib.decompressobj(-15, zdict=out[-32768:]) if out else zlib.decompressobj(-15)
            out += d.decompress(blk[2:]) + d.flush()
        else:
            sys.exit("mkcab: compression type %d not handled" % (comp & 15))
    return out


def dump(args):
    with open(args.cab, "rb") as f:
        files = readcab(f.read())
    print("%-14s %8s  attr" % ("file", "bytes"))
    for name, data, attr in files:
        print("%-14s %8d  %04x" % (name, len(data), attr))
    setups = [d for n, d, _ in files if n.endswith(".000")]
    if not setups:
        sys.exit("mkcab: no .000 file: not a CE installation cabinet")
    print()
    decode(setups[0])


def decode(s):
    if s[:4] != b"MSCE":
        sys.exit("mkcab: the .000 file isn't a CE setup file")
    h = struct.unpack_from("<11I6H6I8H", s, 4)
    (u4, length, u12, u16, cpu, vmin, vmn, vmax, vmx, bmin, bmax) = h[:11]
    counts, offs = h[11:17], h[17:23]
    appoff, applen, provoff, provlen, unsoff, unslen, u96, u98 = h[23:]

    def text(off, n):
        return s[off:off + n].split(b"\0")[0].decode("latin-1")

    print("setup file: %d bytes (header says %d); unknowns %d %d %d %d %d"
          % (len(s), length, u4, u12, u16, u96, u98))
    print("app %r, provider %r" % (text(appoff, applen), text(provoff, provlen)))
    print("cpu %d (%s); CE %d.%d to %d.%d, builds %d to %#x"
          % (cpu, CPUNAMES.get(cpu, "?"), vmin, vmn, vmax, vmx, bmin, bmax))
    if unslen:
        print("unsupported: %s" % [x.decode("latin-1")
                                  for x in s[unsoff:unsoff + unslen].split(b"\0") if x])

    def entries(sec, fixed):
        pos = offs[sec]
        for _ in range(counts[sec]):
            f = struct.unpack_from(fixed, s, pos)
            pos += struct.calcsize(fixed)
            yield f, s[pos:pos + f[-1]]
            pos += f[-1]

    def idlist(b):
        out = []
        for (i,) in struct.iter_unpack("<H", b[:len(b) & ~1]):
            if i == 0:
                break
            out.append(i)
        return out

    strings = {}
    for (i, n), b in entries(0, "<HH"):
        strings[i] = b.split(b"\0")[0].decode("latin-1")
    path = lambda spec: "\\".join(strings.get(i, "?%d" % i) for i in spec)
    print("strings: %s" % ", ".join("%d %r" % kv for kv in sorted(strings.items())))
    dirs = {}
    for (d, n), b in entries(1, "<HH"):
        dirs[d] = path(idlist(b))
        print("dir %d: %s   (string ids %s, %d bytes)" % (d, dirs[d], idlist(b), n))
    names = {}
    for (f, d, u, flags, n), b in entries(2, "<HHHIH"):
        names[f] = b.split(b"\0")[0].decode("latin-1")
        print("file %d: %s\\%s   (flags %#010x, unknown %d)"
              % (f, dirs.get(d, "?dir%d" % d), names[f], flags, u))
    hives = {}
    for (i, root, u, n), b in entries(3, "<HHHH"):
        hives[i] = "%s\\%s" % ({1: "HKCR", 2: "HKCU", 3: "HKLM", 4: "HKU"}.get(root, "?"),
                               path(idlist(b)))
        print("hive %d: %s" % (i, hives[i]))
    for (i, hive, subst, kind, n), b in entries(4, "<HHHIH"):
        name, _, data = b.partition(b"\0")
        print("key %d: %s, %r, type %#010x, %r%s" % (i, hives.get(hive, "?"),
              name.decode("latin-1"), kind, data, " (substituted)" if subst else ""))
    for (i, u, base, target, kind, n), b in entries(5, "<HHHHHH"):
        where = CEDIRS.get(base, "%%CE%d%%" % base) if base else "%InstallDir%"
        what = names.get(target, "?file%d" % target) if kind else dirs.get(target, "?dir")
        print("link %d: %s\\%s -> %s   (unknown %d, string ids %s, %d bytes)"
              % (i, where, path(idlist(b)), what, u, idlist(b), n))


def main():
    p = argparse.ArgumentParser(description="Build or decode a Windows CE cabinet.")
    sub = p.add_subparsers(dest="cmd")
    b = sub.add_parser("build", help="a cabinet that installs EXE")
    b.add_argument("exe")
    b.add_argument("-o", "--output")
    b.add_argument("--app", help="Palmweaver (default) or Weavemark")
    b.add_argument("--version", required=True, help="the version EXE must be")
    b.add_argument("--setup-dll", help="a setup DLL for wceload to run (.999)")
    rl = sub.add_parser("release", help="every CPU's .cab and .zip for a version")
    rl.add_argument("version")
    rl.add_argument("--app", help="Palmweaver (default) or Weavemark")
    rl.add_argument("--release", default=os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "bin", "release"),
        help="the release folder (default: bin/release beside tools/)")
    c = sub.add_parser("check", help="is every configuration in bin/latest/ (or bin/) built, as this version")
    c.add_argument("version", nargs="?", help="default: PALMWEAVER_VERSION in src/resource.h")
    c.add_argument("--app", help="check only Palmweaver or Weavemark (default: both when present)")
    d = sub.add_parser("dump", help="what a CE cabinet holds")
    d.add_argument("cab")
    args = p.parse_args()
    if args.cmd == "build":
        build(args)
    elif args.cmd == "release":
        release(args)
    elif args.cmd == "check":
        check(args)
    elif args.cmd == "dump":
        dump(args)
    else:
        p.print_help()
        sys.exit(2)


if __name__ == "__main__":
    main()
