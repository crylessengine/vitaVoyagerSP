"""Minimal PS Vita core dump (.psp2dmp) reader for vitaVoyagerSP crash triage.

Prints the crashed thread's registers and stack words, with addresses inside the eboot
translated back to ELF addresses (the Vita loader relocates the eboot), ready for
arm-vita-eabi-addr2line -e vitaVoyagerSP.elf.unstripped.elf.

usage: python parse_psp2dmp.py <dump.psp2dmp> [module-name] [elf-text-base] [elf-data-base]
"""
import gzip
import struct
import sys

STOP = {0x30002: "undefined instruction", 0x30003: "prefetch abort", 0x30004: "data abort",
        0x60080: "division by zero"}


def notes(d):
    phoff = struct.unpack_from("<I", d, 0x1c)[0]
    phnum = struct.unpack_from("<H", d, 0x2c)[0]
    out, segs = {}, []
    for i in range(phnum):
        t, off, va, pa, fs, ms, fl, al = struct.unpack_from("<8I", d, phoff + i * 32)
        if t == 4:
            p = off
            while p < off + fs:
                nsz, dsz, typ = struct.unpack_from("<3I", d, p)
                name = d[p + 12:p + 12 + nsz].rstrip(b"\0").decode("latin1")
                dp = p + 12 + ((nsz + 3) & ~3)
                out[name] = (dp, dsz)
                p = dp + ((dsz + 3) & ~3)
        elif t == 1:
            segs.append((va, off, fs))
    return out, segs


def main():
    d = gzip.open(sys.argv[1]).read()
    modname = sys.argv[2] if len(sys.argv) > 2 else "vitaVoyagerSP.elf"
    elf_text = int(sys.argv[3], 16) if len(sys.argv) > 3 else 0x81000000
    elf_data = int(sys.argv[4], 16) if len(sys.argv) > 4 else None
    n, segs = notes(d)

    # module bases: find the module name, then its two segment bases follow in the record
    mp, msz = n["MODULE_INFO"]
    m = d[mp:mp + msz]
    i = m.find(modname.encode())
    text_base = data_base = None
    if i >= 0:
        rec = m[i:i + 0x60]
        vals = [struct.unpack_from("<I", rec, o)[0] for o in range(0, len(rec) - 3, 4)]
        bases = [v for v in vals if 0x81000000 <= v < 0x90000000 and v & 0xfff == 0]
        if bases:
            text_base = bases[0]
            data_base = bases[1] if len(bases) > 1 else None
    print("module %s text @ %s data @ %s" % (modname, hex(text_base or 0), hex(data_base or 0)))

    def xlate(v):
        if text_base and text_base <= v < text_base + 0x800000:
            return "ELF 0x%08x (text)" % (v - text_base + elf_text)
        if data_base and elf_data and data_base <= v < data_base + 0x4000000:
            return "ELF 0x%08x (data)" % (v - data_base + elf_data)
        return ""

    tp, tsz = n["THREAD_INFO"]
    cnt = struct.unpack_from("<I", d, tp + 4)[0]
    p = tp + 8
    crashed = []
    for _ in range(cnt):
        sz, uid = struct.unpack_from("<2I", d, p)
        name = d[p + 8:p + 40].split(b"\0")[0].decode("latin1")
        stop = struct.unpack_from("<I", d, p + 0x74)[0]
        if stop:
            crashed.append((uid, name, stop))
        p += sz
    rp, rsz = n["THREAD_REG_INFO"]
    regs = {}
    cnt = struct.unpack_from("<I", d, rp + 4)[0]
    p = rp + 8
    for _ in range(cnt):
        sz, uid = struct.unpack_from("<2I", d, p)
        regs[uid] = struct.unpack_from("<16I", d, p + 8)
        p += sz
    for uid, name, stop in crashed:
        print("\nthread %s (0x%x): %s (0x%x)" % (name, uid, STOP.get(stop, "?"), stop))
        r = regs.get(uid)
        if not r:
            continue
        for j, v in enumerate(r):
            print("  r%-2d %08x %s" % (j, v, xlate(v)))
        sp = r[13]
        for va, off, fs in segs:
            if va <= sp < va + fs:
                words = struct.unpack_from("<%dI" % min(128, (va + fs - sp) // 4), d, off + sp - va)
                print("  stack code refs:")
                for w in words:
                    x = xlate(w & ~1)
                    if "text" in x:
                        print("    %08x %s" % (w, x))
                break


if __name__ == "__main__":
    main()
