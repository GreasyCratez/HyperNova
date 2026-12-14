#!/usr/bin/env python3
"""Reference decoder for Supernova II OS EPROM images (the C++ loader in src/hn_rom.h must agree with it).

  romtool.py check <image.bin|pack.zip>        decode every factory program, report out-of-range values
  romtool.py dump  <image.bin|pack.zip> <n>    print program n's parameters
  romtool.py vectors <image.bin|pack.zip> <out.txt>   write test vectors (program index, parameter values)

The user's EPROMs are never copied into the project; tests read them from where the user keeps them.
"""
import io
import os
import sys
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import spec  # noqa: E402

PROG_BASE, PROG_SIZE, NPROG = 0x80000, 286, 512
EXT_BASE, EXT_SIZE = 0xC0000, 88
DRUM_BASE, NDRUM = 0xE9000, 200
KNOWN = {0x04093E11: "Keyboard OS 1.5", 0x035137EF: "Keyboard OS 2.0", 0x05130994: "Rack OS 1.3",
         0x04736430: "Rack OS 1.5", 0x03CEE713: "Rack OS 2.0"}


def images(path):
    """Yield (name, bytes) for every 1 MB image in a .bin or a .zip."""
    if path.lower().endswith(".zip"):
        with zipfile.ZipFile(path) as z:
            for info in z.infolist():
                if info.file_size == 1 << 20:
                    yield info.filename, z.read(info)
    else:
        with open(path, "rb") as f:
            yield os.path.basename(path), f.read()


def checksum(img):
    return sum(img) & 0xFFFFFFFF


def is_name(b):
    return all(32 <= x < 127 for x in b)


def valid_prog(rec):
    return len(rec) == PROG_SIZE and is_name(rec[:16]) and all(x < 128 for x in rec[16:])


def programs(img):
    out = []
    for k in range(NPROG):
        rec = img[PROG_BASE + k * PROG_SIZE: PROG_BASE + (k + 1) * PROG_SIZE]
        ext = img[EXT_BASE + k * EXT_SIZE: EXT_BASE + (k + 1) * EXT_SIZE]
        if not valid_prog(rec):
            return None
        if not (len(ext) == EXT_SIZE and all(x < 128 for x in ext)):
            ext = None
        out.append((rec, ext))
    return out


def drums(img):
    out = []
    for k in range(NDRUM):
        rec = img[DRUM_BASE + k * PROG_SIZE: DRUM_BASE + (k + 1) * PROG_SIZE]
        if not valid_prog(rec):
            break
        out.append((rec, None))
    return out


def name_of(rec):
    return "".join(chr(x) if 32 <= x < 127 else " " for x in rec[:16]).rstrip()


def chorus_from_name(name):
    n = name.lower()
    if "phas" in n:
        return 0
    if "rotary" in n or "leslie" in n or "organ" in n:
        return 4
    if "ensem" in n or "string" in n or "strg" in n:
        return 3
    if "quad" in n:
        return 2
    return 1


def decode(rec, ext):
    """Return {param id: plain value} for one program (plugin-only parameters are not included)."""
    vals = {}
    for p in spec.PARAMS:
        if p["plugin"]:
            continue
        src, v = p["src"], None
        if p["fn"]:
            fn = p["fn"]
            if fn == "envtrig":
                i = min(max(rec[235] - 34, 0), 7)
                bit = {"e1multi": 4, "e2multi": 2, "e3multi": 1}[p["id"]]
                v = 0 if (i & bit) else 1
            elif fn == "poly":
                v = 0 if (rec[238] & 3) == 1 else 1
            elif fn == "univ":
                v = rec[237] & 7
            elif fn == "arpon":
                v = 1 if rec[250] == 72 else 0
            elif fn == "arpkey":
                v = 1 if rec[243] == 74 else 0
            elif fn == "chtype":
                v = chorus_from_name(name_of(rec))
            elif fn == "dlratio":
                v = rec[281] - 96 if 96 <= rec[281] <= 106 else p["default"]
        elif src is None:
            v = p["default"]
        else:
            where = src[0]
            buf = rec if where in ("R", "RB") else ext
            if buf is None:
                v = p["default"]
            elif where in ("RB", "XB"):
                v = (buf[src[1]] >> src[2]) & src[3]
            else:
                v = buf[src[1]] - (src[2] if len(src) > 2 else 0)
        v = min(max(int(v), p["lo"]), p["hi"])
        vals[p["id"]] = v
    return vals


def raw_range_report(progs):
    """Values that had to be clamped (out of the parameter's range)."""
    bad = {}
    for rec, ext in progs:
        for p in spec.PARAMS:
            if p["plugin"] or p["fn"] or p["src"] is None:
                continue
            src = p["src"]
            buf = rec if src[0] in ("R", "RB") else ext
            if buf is None:
                continue
            if src[0] in ("RB", "XB"):
                v = (buf[src[1]] >> src[2]) & src[3]
            else:
                v = buf[src[1]] - (src[2] if len(src) > 2 else 0)
            if not (p["lo"] <= v <= p["hi"]):
                bad.setdefault(p["id"], []).append(v)
    return bad


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    cmd, path = sys.argv[1], sys.argv[2]
    for fname, img in images(path):
        cs = checksum(img)
        progs = programs(img)
        print("%s: sum %08X %s, %s programs, %d drum programs" % (fname, cs, KNOWN.get(cs, "unknown image"),
                                                                  len(progs) if progs else "no",
                                                                  len(drums(img))))
        if not progs:
            continue
        if cmd == "check":
            bad = raw_range_report(progs)
            for pid, vs in sorted(bad.items()):
                print("   clamped %-10s %d programs, e.g. %s" % (pid, len(vs), sorted(set(vs))[:8]))
            # the Init Program follows the factory banks in the OS 2.0 image only; the defaults must match it
            i = img.find(b"Init Program    ")
            if i > 0:
                init = decode(img[i:i + PROG_SIZE], None)
                diffs = [(pid, v, spec.PARAMS[spec.IDX[pid]]["default"]) for pid, v in init.items()
                         if spec.PARAMS[spec.IDX[pid]]["src"] and spec.PARAMS[spec.IDX[pid]]["src"][0] in ("R", "RB")
                         and v != spec.PARAMS[spec.IDX[pid]]["default"]]
                print("   init program vs spec defaults: %d differences %s" % (len(diffs), diffs[:20]))
        elif cmd == "dump":
            rec, ext = progs[int(sys.argv[3])]
            print(name_of(rec))
            for pid, v in decode(rec, ext).items():
                print("  %-10s %d" % (pid, v))
        elif cmd == "vectors":
            with open(sys.argv[3], "w", newline="\n") as f:
                for k in (0, 1, 20, 21, 100, 255, 300, 511):
                    rec, ext = progs[k]
                    vals = decode(rec, ext)
                    f.write("%d %s\n" % (k, " ".join("%s=%d" % kv for kv in vals.items())))
            print("   vectors written")
            break


if __name__ == "__main__":
    main()
