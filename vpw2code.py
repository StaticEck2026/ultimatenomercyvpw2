import struct, sys

rom = open(sys.argv[1], "rb").read()
TABLE, ENTRIES, BASE = 0x130A794, 13091, 0x152DF0
t = [struct.unpack_from(">I", rom, TABLE + 4*i)[0] for i in range(ENTRIES)]

def get_file(fid):
    a, b = (t[fid-1] & ~1) + BASE, (t[fid] & ~1) + BASE
    raw = rom[a:b]
    if (t[fid-1] & 1) and len(raw) >= 4:
        dn = struct.unpack_from(">I", raw, 0)[0]
        if dn < 0x400000:
            out, ring = bytearray(dn), bytearray(0x1000)
            r, i, o, flags = 0xFEE, 4, 0, 0
            while o < dn and i < len(raw):
                flags >>= 1
                if not (flags & 0x100): flags = raw[i] | 0xFF00; i += 1
                if flags & 1:
                    c = raw[i]; i += 1; out[o] = c; o += 1; ring[r] = c; r = (r+1)&0xFFF
                else:
                    lo, hi = raw[i], raw[i+1]; i += 2
                    pos, ln = lo | ((hi & 0xF0) << 4), (hi & 0xF) + 3
                    for k in range(ln):
                        c = ring[(pos+k)&0xFFF]
                        if o < dn: out[o] = c; o += 1
                        ring[r] = c; r = (r+1)&0xFFF
            return bytes(out)
    return raw

f5 = get_file(5)
def name_at(idx):
    off = struct.unpack_from(">H", f5, 2 * idx)[0]
    end = f5.find(b"\x00", off)
    return f5[off:end].decode("shift_jis", "replace")

print("=== Records from 0x3FBE4 (0..19) ===")
for k in range(20):
    rec = rom[0x3FBE4 + k*20 : 0x3FBE4 + (k+1)*20]
    wid, nidx = struct.unpack_from(">HH", rec, 0)
    print(f"  [{k:2d}] id=0x{wid:04X} nidx={nidx:3d} ({name_at(nidx)}) | {rec[4:].hex(' ')}")

f1 = get_file(1)
print(f"\nFile 1 len={len(f1)}; 215163 / 36 = {len(f1)/36:.2f}, / 38 = {len(f1)/38:.2f}, / 39 = {len(f1)/39:.2f}")
print("File 1 bytes [0:120]:", f1[:120].hex(" "))