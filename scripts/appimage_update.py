"""What lets AppImageUpdate, AppImageLauncher and the like update the AppImage: the address of the newest release inside
it, and beside it a .zsync file, with which they download only the parts that changed.

Formats: github.com/AppImage/AppImageSpec (draft.md) and zsyncmake (github.com/AppImageCommunity/zsync2, src/zsmake.cpp).
Needs numpy: MD4, which .zsync files use, is no longer in Python's hashlib.
"""
import hashlib
import math
import struct
import time

import numpy as np


def embed(runtime, text):
    """The AppImage runtime with `text` in its .upd_info section, which is empty in the runtime as published."""
    table, = struct.unpack_from("<Q", runtime, 0x28)
    size, count, names = struct.unpack_from("<HHH", runtime, 0x3A)
    sections = [struct.unpack_from("<IIQQQQ", runtime, table + i * size) for i in range(count)]
    for name, _, _, _, offset, length in sections:
        start = sections[names][4] + name
        if runtime[start:runtime.index(b"\0", start)] == b".upd_info":
            break
    else:
        raise ValueError("the AppImage runtime has no .upd_info section")
    data = text.encode("ascii")
    if len(data) >= length or any(runtime[offset:offset + length]):
        raise ValueError("the update information does not fit, or the runtime already has some")
    return runtime[:offset] + data + runtime[offset + len(data):]


def md4(blocks):
    """MD4 of every row at once. blocks: (count, size) bytes, size a multiple of 64."""
    count, size = blocks.shape
    words = blocks.reshape(count, -1, 16, 4).copy().view("<u4").reshape(count, -1, 16)
    tail = np.zeros((count, 1, 16), "<u4")
    tail[:, 0, 0], tail[:, 0, 14] = 0x80, size * 8
    state = [np.full(count, v, np.uint32) for v in (0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476)]
    straight, by4 = list(range(16)), [0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15]
    swapped = [0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15]
    rounds = ((straight, (3, 7, 11, 19), 0, lambda x, y, z: (x & y) | (~x & z)),
              (by4, (3, 5, 9, 13), 0x5A827999, lambda x, y, z: (x & y) | (x & z) | (y & z)),
              (swapped, (3, 9, 11, 15), 0x6ED9EBA1, lambda x, y, z: x ^ y ^ z))
    for part in np.concatenate([words, tail], axis=1).transpose(1, 2, 0):
        a, b, c, d = state
        for order, shifts, add, mix in rounds:
            for step, word in enumerate(order):
                a = a + mix(b, c, d) + part[word] + np.uint32(add)
                shift = shifts[step % 4]
                a = (a << np.uint32(shift)) | (a >> np.uint32(32 - shift))
                a, b, c, d = d, a, b, c
        state = [s + n for s, n in zip(state, (a, b, c, d))]
    return np.stack(state, axis=1).astype("<u4").view(np.uint8)


def zsync(data, name, stamp, block=2048):
    """The .zsync file for `data`, to be published as `name` in the same folder."""
    length = len(data)
    blocks = np.frombuffer(data + bytes(-length % block), np.uint8).reshape(-1, block)
    a = blocks.sum(axis=1, dtype=np.uint64)
    b = (blocks * np.arange(block, 0, -1, dtype=np.uint64)).sum(axis=1, dtype=np.uint64)
    rolling = np.stack([a, b], axis=1).astype(">u2").view(np.uint8)
    # How many bytes of each checksum to keep, by zsyncmake's formulas (for a file of more than one block).
    count = 1 + length // block
    keep_rolling = min(4, max(2, math.ceil((math.log2(length) + math.log2(block) - 8.6) / 2 / 8)))
    keep_md4 = max(math.ceil((20 + math.log2(length) + math.log2(count)) / 2 / 8), int((7.9 + 20 + math.log2(count)) / 8))
    head = {"zsync": "0.6.2", "Filename": name, "MTime": time.strftime("%a, %d %b %Y %H:%M:%S +0000", time.gmtime(stamp)),
            "Blocksize": block, "Length": length, "Hash-Lengths": f"2,{keep_rolling},{keep_md4}", "URL": name,
            "SHA-1": hashlib.sha1(data).hexdigest()}
    text = "".join(f"{key}: {value}\n" for key, value in head.items()) + "\n"
    return text.encode("ascii") + np.concatenate([rolling[:, 4 - keep_rolling:], md4(blocks)[:, :keep_md4]], axis=1).tobytes()
