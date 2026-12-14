#!/usr/bin/env python3
# ARDENLINK - Luigi Laplace - GPLv3
# Genere la description (EDID) de l'ecran virtuel ARDENLINK : ardenlink-virtuel.bin
#   python3 make_edid.py [sortie.bin]
# Bloc de base + extension CTA-861 : definitions jusqu'a 4095 pixels de large (DTD).
# 2e extension CTA-861 : modes a 120 Hz. Extension DisplayID 1.3 : 5120 x 1440.
# Timings : CVT a intervalle de suppression reduit (CVT-RB).
import math
import struct
import sys

def cvt_rb(w, h, hz=60):
    hb, hfp, hs, vfp = 160, 48, 32, 3
    r = w / h
    vsync = 10
    for k, v in {4 / 3: 4, 16 / 9: 5, 16 / 10: 6, 5 / 4: 7, 15 / 9: 7}.items():
        if abs(r - k) < 0.01:
            vsync = v
    hper = ((1e6 / hz) - 460) / h            # periode de ligne estimee (us)
    vbi = max(math.floor(460 / hper) + 1, vfp + vsync + 6)
    pclk = (w + hb) * (h + vbi) * hz / 1e6
    pclk = math.floor(pclk / 0.25) * 0.25
    return dict(pclk=int(round(pclk * 1000)), ha=w, hb=hb, hfp=hfp, hs=hs, va=h, vb=vbi, vfp=vfp, vs=vsync)

def dtd(m):
    d = bytearray(18)
    d[0:2] = struct.pack('<H', m['pclk'] // 10)
    ha, hb, va, vb = m['ha'], m['hb'], m['va'], m['vb']
    assert ha < 4096 and va < 4096, "DTD limite a 4095 pixels"
    d[2] = ha & 255; d[3] = hb & 255; d[4] = ((ha >> 8) << 4) | (hb >> 8)
    d[5] = va & 255; d[6] = vb & 255; d[7] = ((va >> 8) << 4) | (vb >> 8)
    hfp, hs, vfp, vs = m['hfp'], m['hs'], m['vfp'], m['vs']
    d[8] = hfp & 255; d[9] = hs & 255; d[10] = ((vfp & 15) << 4) | (vs & 15)
    d[11] = ((hfp >> 8) << 6) | ((hs >> 8) << 4) | ((vfp >> 4) << 2) | (vs >> 4)
    d[17] = 0x1A                              # numerique separe, H+ V-
    return d

def displayid_t1(m):
    d = bytearray(20)
    pc = m['pclk'] // 10 - 1
    d[0:3] = bytes([pc & 255, (pc >> 8) & 255, (pc >> 16) & 255])
    def le(i, v):
        d[i] = v & 255; d[i + 1] = (v >> 8) & 255
    le(4, m['ha'] - 1); le(6, m['hb'] - 1); le(8, (m['hfp'] - 1) | 0x8000); le(10, m['hs'] - 1)
    le(12, m['va'] - 1); le(14, m['vb'] - 1); le(16, m['vfp'] - 1); le(18, m['vs'] - 1)
    return d

BASE = [(3840, 1080, 60), (1920, 1080, 60), (1280, 800, 60)]          # le 1er est la definition preferee
CTA = [(2560, 1440, 60), (3840, 2160, 60), (3440, 1440, 60), (1920, 1200, 60), (2560, 1600, 60), (1280, 720, 60)]
# 2e extension CTA : modes a 120 Hz (dans l'extension DisplayID, plusieurs modes font planter KWin)
CTA2 = [(1920, 1080, 120), (1280, 800, 120), (2560, 1440, 120)]
# DisplayID : definitions au-dela de 4095 pixels de large (5120 x 1440 a 60 et 120 Hz)
DISPLAYID = [(5120, 1440, 60), (5120, 1440, 120)]

def build():
    e = bytearray(128)
    e[0:8] = bytes([0, 255, 255, 255, 255, 255, 255, 0])
    v = ((ord('A') - 64) << 10) | ((ord('D') - 64) << 5) | (ord('L') - 64)
    e[8:10] = struct.pack('>H', v); e[10:12] = struct.pack('<H', 0x3811); e[12:16] = struct.pack('<I', 1)
    e[16] = 49; e[17] = 2026 - 1990; e[18] = 1; e[19] = 4
    e[20] = 0xA5; e[23] = 120; e[24] = 0x06
    e[25:35] = bytes.fromhex('EE91A3544C99260F5054')
    e[35] = 0x20
    for i in range(38, 54, 2):
        e[i] = 1; e[i + 1] = 1
    off = 54
    for w, h, hz in BASE:
        e[off:off + 18] = dtd(cvt_rb(w, h, hz)); off += 18
    nm = bytearray(18); nm[3] = 0xFC; n = b'ARDENLINK\n'; nm[5:5 + len(n)] = n
    for i in range(5 + len(n), 18):
        nm[i] = 0x20
    e[off:off + 18] = nm
    e[126] = 3
    e[127] = (-sum(e[:127])) & 255

    x = bytearray(128)
    x[0] = 0x02; x[1] = 0x03; x[2] = 7; x[3] = 0x80
    x[4:7] = bytes([0xE2, 0x00, 0x40])        # bloc video : quantification RGB selectionnable
    off = 7
    for w, h, hz in CTA:
        x[off:off + 18] = dtd(cvt_rb(w, h, hz)); off += 18
    assert off <= 127
    x[127] = (-sum(x[:127])) & 255

    x2 = bytearray(128)
    x2[0] = 0x02; x2[1] = 0x03; x2[2] = 4; x2[3] = 0x80
    off = 4
    for w, h, hz in CTA2:
        x2[off:off + 18] = dtd(cvt_rb(w, h, hz)); off += 18
    x2[127] = (-sum(x2[:127])) & 255

    tim = bytearray()
    for w, h, hz in DISPLAYID:
        tim += displayid_t1(cvt_rb(w, h, hz))
    # bloc d'identification du produit : sans lui, KWin (Plasma 6) plante en lisant l'extension
    name = b'ARDENLINK'
    pid = bytes([0x00, 0x00, 0x00, 0x11, 0x38, 1, 0, 0, 0, 49, 2026 - 2000, len(name)]) + name
    blocks = bytes([0x00, 0x00, len(pid)]) + pid + bytes([0x03, 0x00, len(tim)]) + tim
    sec = bytearray([0x12, len(blocks), 0x03, 0x00]) + blocks
    sec.append((-sum(sec)) & 255)
    assert len(sec) <= 126, "extension DisplayID pleine"
    did = bytearray(128)
    did[0] = 0x70
    did[1:1 + len(sec)] = sec
    did[127] = (-sum(did[:127])) & 255
    return bytes(e + x + x2 + did)

if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else 'ardenlink-virtuel.bin'
    with open(out, 'wb') as f:
        f.write(build())
