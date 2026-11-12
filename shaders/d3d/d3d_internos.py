#!/usr/bin/env python3
"""Containers for Direct3D's own vertex shaders, so the library can draw what they draw.

D3D loads a few vertex shaders of its own with IM_LOAD_IMMEDIATE (address 0): they are not created by the game, so
the shader dump never sees a container for them and their draws were skipped ("without VS"). Their microcode comes
from shaders_desconocidos/ of the console's log; each container is built on a game container of the same shape (the
template: same microcode length, same element layout), with the microcode, elements and interpolators replaced.

  d3d_internos.py <template vs container (n361: vs_e5e4a1b25a4ce240.bin)> <output folder>

vs_d3d_rect27: D3D's rectangle shader. vfetch_full r1.xyz1 (FMT_32_32_32_FLOAT, stride 7 dwords) and vfetch_mini r0
(offset 3, FMT_32_32_32_32_FLOAT) from fetch constant 0; o0 = r0, oPos = r1: a pre-transformed position and a
float4 per vertex (its color), drawn as a rect list (primitive 8) with pixel shader n1 (oC0 = COLOR0).
"""
import struct, sys, os

RECT27 = [
    0x30052003, 0x00001200, 0xC4000000, 0x00001005, 0x00001200, 0xC2000000, 0x00001006, 0x10071200, 0x22000000,
    0x30081000, 0x00393A88, 0x00000007, 0x00080000, 0x40263688, 0x00000300, 0xC80F8000, 0x00000000, 0xE2000000,
    0xC80F803E, 0x00000000, 0xE2010100, 0xC8000000, 0x00000000, 0xE2000000, 0x00000000, 0x00000000, 0x00000000,
]

def be(d, o):
    return struct.unpack_from('>I', d, o)[0]

def construir(plantilla, microcodigo, elementos, interpoladores):
    d = bytearray(plantilla)
    virtuales, cabecera = be(d, 4), be(d, 24)
    fisica, tam, previos, n_el = be(d, cabecera), be(d, cabecera + 4), be(d, cabecera + 0x18), be(d, cabecera + 0x1C)
    n_interp = (be(d, cabecera + 0x14) >> 5) & 0x1F
    if tam != len(microcodigo) * 4 or n_el != len(elementos) or n_interp != len(interpoladores):
        raise SystemExit('the template does not have the same shape')
    for i, w in enumerate(microcodigo):
        struct.pack_into('>I', d, virtuales + fisica + 4 * i, w)
    base = cabecera + 0x24 + 4 * previos
    for i, v in enumerate(elementos + interpoladores):
        struct.pack_into('>I', d, base + 4 * i, v)
    return bytes(d)

if __name__ == '__main__':
    plantilla = open(sys.argv[1], 'rb').read()
    os.makedirs(sys.argv[2], exist_ok=True)
    # Elements: instruction | usage << 12 | index << 16 (POSITION 0 at 3, COLOR 0 at 4); interpolator COLOR0 in r0.
    c = construir(plantilla, RECT27, [0x00100003, 0x0030A004], [0x0000F0A0])
    open(os.path.join(sys.argv[2], 'vs_d3d_rect27.bin'), 'wb').write(c)
    print('vs_d3d_rect27.bin', len(c), 'bytes')
