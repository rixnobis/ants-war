#!/usr/bin/env python3
"""mkexe.py in.bin out.ps-exe entry gp load_addr : wrap a raw image in a PS-EXE."""
import struct, sys
src, dst = sys.argv[1], sys.argv[2]
entry, gp, addr = (int(x, 0) for x in sys.argv[3:6])
data = open(src, 'rb').read()
data += b'\0' * (-len(data) % 2048)
hdr = bytearray(2048)
hdr[0:8] = b'PS-X EXE'
struct.pack_into('<IIIIII', hdr, 0x10, entry, gp, addr, len(data), 0, 0)
open(dst, 'wb').write(bytes(hdr) + data)
