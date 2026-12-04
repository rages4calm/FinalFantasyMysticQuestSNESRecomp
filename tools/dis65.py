"""Linear 65816 disassembly of an FFMQ routine, for lifting to C.

usage: dis65.py ROM BANK:ADDR [count] [m x]
Tracks REP/SEP for operand widths; stops after RTS/RTL/RTI unless count says
otherwise. Uses snesrecomp's own decoder (recompiler/snes65816.py).
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "snesrecomp", "recompiler"))
import snes65816 as d  # noqa: E402

rom = d.load_rom(sys.argv[1])
bank, addr = (int(v, 16) for v in sys.argv[2].split(":"))
count = int(sys.argv[3]) if len(sys.argv) > 3 else 400
m, x = (int(sys.argv[4]), int(sys.argv[5])) if len(sys.argv) > 5 else (1, 1)
stop_at_return = len(sys.argv) <= 3
for _ in range(count):
    off = d.rom_offset(bank, addr)
    i = d.decode_insn(rom, off, addr, bank, m, x)
    if i is None:
        print(f"{bank:02X}:{addr:04X}  ?? {rom[off]:02X}"); break
    raw = rom[off:off + i.length].hex(" ")
    op = i.operand
    mode = str(i.mode)
    print(f"{bank:02X}:{addr:04X}  {raw:<12} {i.mnem:<4} {mode:<10} ${op:X}   m{m}x{x}")
    if i.mnem == "REP":
        if op & 0x20: m = 0
        if op & 0x10: x = 0
    if i.mnem == "SEP":
        if op & 0x20: m = 1
        if op & 0x10: x = 1
    addr = (addr + i.length) & 0xFFFF
    if stop_at_return and i.mnem in ("RTS", "RTL", "RTI"):
        break
