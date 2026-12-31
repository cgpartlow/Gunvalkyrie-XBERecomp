#!/usr/bin/env python3
"""A stand-in for the game, to try the native Linux build where there is no copy of it: fake_game.py <folder>

Takes a built out/build/linux and puts a copy of it in <folder> with an xbe of this script's own making in assets. The
xbe has none of the game's code: a `ret` at every address the config names, and at the entry point a loop that opens
Direct3D and DirectSound, clears the screen in changing colours, draws a triangle and reads
controller 1, whose A button (Enter) turns the screen blue. Everything around it is the real
thing: the first start's window, xbe_recomp, clang and ld.lld, the library's loading, the window, renderer and sound.
"""
import hashlib
import re
import shutil
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "out/build/linux"
BASE, TEXT, DATA = 0x10000, 0x11000, 0x1C0000
SCRATCH = 0x2F0000  # past the game's own data
END = 0x300000


def config():
    text = (ROOT / "config/game.toml").read_text(encoding="utf-8")
    symbols = {m[1]: int(m[2], 16) for m in re.finditer(r"^(\w+) *= (0x[0-9A-Fa-f]+)", text, re.M)}
    # hooks sit on the game's own instructions, which are not here
    first = min(text.find(t) for t in ("[[hook]]", "[[function]]", "[[switch]]") if t in text)
    return text[:first], symbols


def program(symbols):
    code = b""
    at = symbols["entry"]
    push = lambda v: b"\x68" + struct.pack("<I", v & 0xFFFFFFFF)

    def call(name):
        nonlocal code
        code += b"\xE8" + struct.pack("<i", symbols[name] - (at + len(code) + 5))

    present, device, sound, count, corners = SCRATCH, SCRATCH + 0x80, SCRATCH + 0x84, SCRATCH + 0x88, SCRATCH + 0x100
    pad, report = SCRATCH + 0x8C, SCRATCH + 0x90
    code += push(device) + push(present) + push(0x40) + push(0) + push(1) + push(0)
    call("Direct3D_CreateDevice")
    code += push(0) + push(sound) + push(0)
    call("DirectSoundCreate")
    code += push(0) + push(0)
    call("XInitDevices")
    code += push(0) + push(0) + push(0) + push(symbols["XPP_GamepadType"])
    call("XInputOpen")
    code += b"\xA3" + struct.pack("<I", pad)              # mov [pad], eax
    code += b"\xB9" + struct.pack("<I", 0x40358) + b"\xBA" + struct.pack("<I", 0x01010101)
    call("D3DDevice_SetRenderState_Simple")               # colour writes on
    loop = len(code)
    code += push(report) + b"\xFF\x35" + struct.pack("<I", pad)
    call("XInputGetState")
    code += b"\xFF\x05" + struct.pack("<I", count)        # inc dword [count]
    code += push(0) + push(0x3F800000)                    # stencil, z
    code += b"\xA1" + struct.pack("<I", count)            # mov eax, [count]
    code += b"\xC1\xE0\x09" + b"\x25" + struct.pack("<I", 0x007F00) + b"\x05" + struct.pack("<I", 0x400000)
    code += b"\x0A\x05" + struct.pack("<I", report + 6)   # or al, the A button (Enter): the screen turns blue
    code += b"\x50" + push(0xF3) + push(0) + push(0)      # colour, flags, rects, count
    call("D3DDevice_Clear")
    code += push(0x44)                                    # XYZRHW | DIFFUSE
    call("D3DDevice_SetVertexShader")
    code += push(20) + push(corners) + push(3) + push(5)  # a triangle list
    call("D3DDevice_DrawVerticesUP")
    code += push(0)
    call("D3DDevice_Swap")
    code += b"\xE9" + struct.pack("<i", loop - (len(code) + 5))
    data = bytearray(0x200)
    struct.pack_into("<13I", data, 0, 640, 480, 0x1E, 1, 0, 1, 0, 0, 1, 0x2E, 0, 60, 0)
    for i, (x, y, colour) in enumerate([(320, 60, 0xFFFF4040), (560, 420, 0xFF40FF40), (80, 420, 0xFF4040FF)]):
        struct.pack_into("<4fI", data, 0x100 + i * 20, x, y, 0.5, 1.0, colour)
    return code, bytes(data)


def xbe(symbols):
    code, scratch = program(symbols)
    text = bytearray(b"\xCC" * (DATA - TEXT))
    for va in symbols.values():
        if TEXT <= va < DATA:
            text[va - TEXT] = 0xC3
    text[symbols["entry"] - TEXT:symbols["entry"] - TEXT + len(code)] = code
    data = bytearray(END - DATA)
    data[SCRATCH - DATA:SCRATCH - DATA + len(scratch)] = scratch
    thunk = SCRATCH + 0x1000  # one import, KeTickCount
    struct.pack_into("<II", data, thunk - DATA, 0x80000000 | 156, 0)
    head = bytearray(0x1000)
    head[0:4] = b"XBEH"
    names, cert, sections = 0x600, 0x400, 0x500
    head[names:names + 12] = b".text\0.data\0"
    for off, v in {0x104: BASE, 0x108: 0x1000, 0x10C: END - BASE, 0x118: BASE + cert, 0x11C: 2, 0x120: BASE + sections,
                   0x128: symbols["entry"] ^ 0xA8FC57AB, 0x130: 0x10000, 0x158: thunk ^ 0x5B6D40B6}.items():
        struct.pack_into("<I", head, off, v)
    struct.pack_into("<I", head, cert + 8, 0x5345000B)
    raw = 0x1000
    for i, (flags, va, body, name) in enumerate([(6, TEXT, text, 0), (7, DATA, data, 6)]):
        struct.pack_into("<6I", head, sections + i * 56, flags, va, len(body), raw, len(body), BASE + names + name)
        raw += len(body)
    return bytes(head) + bytes(text) + bytes(data)


def main():
    out = Path(sys.argv[1])
    toml, symbols = config()
    game = xbe(symbols)
    shutil.copytree(BUILD / "compiler", out / "compiler", dirs_exist_ok=True)
    shutil.copytree(BUILD / "lib", out / "lib", dirs_exist_ok=True)
    shutil.copytree(ROOT / "fonts", out / "fonts", dirs_exist_ok=True)
    (out / "art").mkdir(exist_ok=True)
    for picture in (ROOT / "art").glob("*.png"):
        shutil.copy(picture, out / "art")
    (out / "compiler/config/game.toml").write_text(toml, encoding="utf-8")
    (out / "assets").mkdir(exist_ok=True)
    (out / "assets/default.xbe").write_bytes(game)
    # the executable runs this xbe in place of the game's
    want = re.search(r'^sha1 = "(\w+)"', toml, re.M)[1].encode()
    program_bytes = (BUILD / "Gunvalkyrie").read_bytes()
    assert program_bytes.count(want) == 1
    (out / "Gunvalkyrie").write_bytes(program_bytes.replace(want, hashlib.sha1(game).hexdigest().encode()))
    (out / "Gunvalkyrie").chmod(0o755)


main()
