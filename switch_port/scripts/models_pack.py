"""Put the 3D Pokémon in one file, models.pack: the same for every platform,
with nothing of the game's ROM in it (src/nx_models.c reads it). Those that only
the Game Boy's tables use go in another, models-gb.pack, of the same format.

    models_pack.py OUT NAME=FILE...
    models_pack.py --put PACK OUT NAME=FILE...     PACK with those entries changed
    models_pack.py --list PACK
    models_pack.py --unpack PACK DIR    each entry whole, a file each (the dex's models too)

The entries, each made by the script that knows it, are kept ready for the
renderer (include/nx_boss_models.h, nx_catch_models.h, nx_table_models.h):
  table/NAME    what is always on the main boards       (ruby_models.py)
  catch/ID      a wild encounter, by its species        (catch_models.py; from 1000 on,
                only the Game Boy's tables have it:      gb_catch_models.py)
  boss/NAME     the bonus boards', and egg_NAME hatched (boss_models.py)
  dex           the Pokédex's and the cards', a pack of its own (dex_models.py)
  dex-gb        the same, for the Game Boy's that are not in the game

The file, little endian: "PINBALLM", FORMAT, how many entries, a CRC-32 of the
table, 0, and the file's size (8 bytes); the table, an ENTRY each; their
bytes. An entry that is compressed (stride not 0) has had its bytes sorted
first: of every `stride` bytes, all the first ones, then all the second ones...
"""
from concurrent.futures import ProcessPoolExecutor
import os
from pathlib import Path
import struct
import sys
import zlib

MAGIC, FORMAT = b"PINBALLM", 1
DEX = "dex", "dex-gb"  # their models are compressed one by one
HEAD = "<8s4IQ"
ENTRY = "<32s4IQ"  # name; bytes in the file, whole, their CRC-32 once whole, stride; where


def sort(data, stride):
    return b"".join(data[k::stride] for k in range(stride))


def unpack(data, size, stride):
    if stride == 0:
        return data
    data, whole, at = zlib.decompress(data), bytearray(size), 0
    for k in range(stride):
        part = whole[k::stride]
        whole[k::stride] = data[at:at + len(part)]
        at += len(part)
    return bytes(whole)


def pack(entry):
    name, data = entry
    if name in DEX:
        return name, data, len(data), zlib.crc32(data), 0
    stride = min((1, 4, 16, 32), key=lambda s: len(zlib.compress(sort(data, s), 5)))
    return name, zlib.compress(sort(data, stride), 9), len(data), zlib.crc32(data), stride


def write(out, packed):
    table, at = [], struct.calcsize(HEAD) + struct.calcsize(ENTRY) * len(packed)
    for name, data, size, crc, stride in packed:
        if len(name) > 31:
            sys.exit("models.pack: the name %s is too long" % name)
        table.append(struct.pack(ENTRY, name.encode(), len(data), size, crc, stride, at))
        at += len(data)
    table = b"".join(table)
    temporary = Path(str(out) + ".tmp")
    with open(temporary, "wb") as f:
        f.write(struct.pack(HEAD, MAGIC, FORMAT, len(packed), zlib.crc32(table), 0, at) + table)
        for _, data, *_ in packed:
            f.write(data)
    os.replace(temporary, out)


def read(path):
    data = Path(path).read_bytes()
    magic, version, count, crc, _, size = struct.unpack_from(HEAD, data)
    if magic != MAGIC or version != FORMAT or size != len(data):
        sys.exit("%s is not a models.pack of this format" % path)
    found = []
    for i in range(count):
        name, packed, whole, crc, stride, at = struct.unpack_from(ENTRY, data, struct.calcsize(HEAD) + i * struct.calcsize(ENTRY))
        found.append((name.rstrip(b"\0").decode(), data[at:at + packed], whole, crc, stride))
    return found


def main(args):
    if args[0] == "--list":
        for name, data, size, _, stride in read(args[1]):
            print("%-24s %9d of %9d, stride %d" % (name, len(data), size, stride))
        return
    if args[0] == "--unpack":
        Path(args[2]).mkdir(parents=True, exist_ok=True)
        for name, data, size, _, stride in read(args[1]):
            data = unpack(data, size, stride)
            if name in DEX:
                data = b"".join(
                    zlib.decompress(data[at:at + packed]) for at, packed, _ in struct.iter_unpack(
                        "<3I", data[8:8 + 12 * 2 * struct.unpack_from("<I", data, 4)[0]]) if packed)
            (Path(args[2]) / name.replace("/", "_")).write_bytes(data)
        return
    old = read(args[1]) if args[0] == "--put" else []
    if args[0] == "--put":
        args = args[2:]
    entries = [(name, Path(file).read_bytes()) for name, file in (a.split("=", 1) for a in args[1:])]
    with ProcessPoolExecutor() as pool:
        new = {p[0]: p for p in pool.map(pack, entries)}
    packed = [new.pop(p[0], p) for p in old]
    write(args[0], packed + [new[name] for name, _ in entries if name in new])


if __name__ == "__main__":
    main(sys.argv[1:])
