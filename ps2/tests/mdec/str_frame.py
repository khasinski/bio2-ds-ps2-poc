# Extracts one STR movie frame (its BS bitstream) straight from the raw disc BIN.
# usage: python3 -I str_frame.py <Track 1.bin> ZMOVIE/R109.STR <frame> <out.bs>   then: bs2ppm out.bs 0 out.ppm 320 160
import struct, sys
binp, path, want, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
f = open(binp, 'rb')
def raw(l): f.seek(l * 2352); return f.read(2352)
def data(l): return raw(l)[24:24 + 2048]
pvd = data(16)
root = pvd[156:156 + 34]
def dirent(rec): return struct.unpack_from('<I', rec, 2)[0], struct.unpack_from('<I', rec, 10)[0]
lba, size = dirent(root)
for part in path.split('/'):
    found = None
    for s in range((size + 2047) // 2048):
        d = data(lba + s); o = 0
        while o < 2048 and d[o]:
            l = d[o]; name = d[o + 33:o + 33 + d[o + 32]].decode('latin-1').split(';')[0]
            if name.upper() == part.upper(): found = dirent(d[o:o + l])
            o += l
    lba, size = found
parts = []
for i in range((size + 2047) // 2048):
    r = raw(lba + i)
    if r[18] & 0x20: continue          # form 2 (XA audio)
    s = r[24:24 + 2048]
    if struct.unpack_from('<H', s, 2)[0] != 0x8001: continue
    idx, n, frame = struct.unpack_from('<HHI', s, 4)
    if frame == want: parts.append((idx, s[32:]))
open(out, 'wb').write(b''.join(p for _, p in sorted(parts)) + b'\0' * 0x10000)
print('lba', lba, 'size', size, 'sectors for frame', len(parts))
