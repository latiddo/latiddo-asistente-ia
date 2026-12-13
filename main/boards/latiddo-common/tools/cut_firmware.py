#!/usr/bin/env python3
"""Read the partition table of a Latiddo merged-binary.bin and cut the app and the assets.

The addresses come from the table inside the image itself (0x8000), never assumed:

    python cut_firmware.py merged-binary.bin                       # table, sizes, free space
    python cut_firmware.py merged-binary.bin --xiaozhi xiaozhi.bin \
        --app app.bin --assets assets.bin                          # also cut both

--app writes the whole ota_0 partition (the app, then 0xFF up to its size): flashed at its
address it also clears what an older, longer app left there. --assets writes everything from
the assets partition to the end of the image. Standard library only.
"""
import argparse
import hashlib
import pathlib
import struct
import sys

TABLE_OFFSET = 0x8000
TYPES = {0: "app", 1: "data"}


def read_table(image):
    """[(name, type, subtype, offset, size)] from the partition table at 0x8000."""
    parts = []
    for pos in range(TABLE_OFFSET, TABLE_OFFSET + 0xC00, 32):
        entry = image[pos:pos + 32]
        if len(entry) < 32 or entry[:2] != b"\xaa\x50":
            break  # 0xEBEB (MD5) or 0xFFFF ends the table
        _, ptype, subtype, offset, size, name, _ = struct.unpack("<2sBBII16sI", entry)
        parts.append((name.rstrip(b"\0").decode(), ptype, subtype, offset, size))
    if not parts:
        sys.exit("no partition table at 0x8000: not a merged-binary.bin")
    return parts


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("merged", type=pathlib.Path)
    ap.add_argument("--xiaozhi", type=pathlib.Path, help="xiaozhi.bin, for the free space in the app")
    ap.add_argument("--app", type=pathlib.Path, help="write the ota_0 partition here")
    ap.add_argument("--assets", type=pathlib.Path, help="write the assets partition here")
    args = ap.parse_args()

    image = args.merged.read_bytes()
    parts = read_table(image)
    by_name = {p[0]: p for p in parts}
    print(f"merged-binary.bin: {len(image)} B, sha256 {sha256(image)} (flash at 0x0)")
    print(f"partition table (0x{TABLE_OFFSET:x}), sha256 {sha256(image[TABLE_OFFSET:TABLE_OFFSET + 0x1000])[:12]}:")
    for name, ptype, subtype, offset, size in parts:
        print(f"  {name:<9} {TYPES.get(ptype, ptype)!s:<5} 0x{subtype:02x}  0x{offset:06x}  0x{size:06x} ({size} B)")

    for needed in ("ota_0", "assets"):
        if needed not in by_name:
            sys.exit(f"no '{needed}' partition in the table")
    _, _, _, app_off, app_size = by_name["ota_0"]
    _, _, _, assets_off, assets_size = by_name["assets"]

    app = image[app_off:app_off + app_size]
    assets = image[assets_off:]
    line = f"app (ota_0) at 0x{app_off:x}, partition {app_size} B"
    if args.xiaozhi:
        x = args.xiaozhi.read_bytes()
        if app[:len(x)] != x:
            sys.exit("xiaozhi.bin is not at the start of ota_0")
        line += f": xiaozhi.bin {len(x)} B, free {app_size - len(x)} B"
    print(line)
    print(f"assets at 0x{assets_off:x}, partition {assets_size} B: used {len(assets)} B, "
          f"free {assets_size - len(assets)} B")
    if len(assets) > assets_size:
        sys.exit("the assets do not fit their partition")

    for out, data, offset in ((args.app, app, app_off), (args.assets, assets, assets_off)):
        if out:
            out.write_bytes(data)
            back = out.read_bytes()
            print(f"{out.name}: {len(back)} B, sha256 {sha256(back)} (flash at 0x{offset:x})")


if __name__ == "__main__":
    main()
