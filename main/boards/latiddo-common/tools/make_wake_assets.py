#!/usr/bin/env python3
"""0.6.32: the «Hey Gigi» assets of a Latiddo build, made from its «Latido» assets. Standard library
only; it uses the packing functions of scripts/build_default_assets.py (the same as the build).

    python make_wake_assets.py --base build/generated_assets.bin --sdkconfig sdkconfig \
        --esp-sr-models managed_components/espressif__esp-sr/model --out assets-heygigi.bin

One app, two asset packages: the app uses MultiNet when srmodels.bin has a MultiNet model («Latido»,
the build's own assets) and WakeNet when it has only a WakeNet model («Hey Gigi», ESP-SR's
wn9l_heygigi_tts3). Everything else in the assets (faces, font, sounds) is the same, so this takes
the build's assets and changes only two entries, in place and in the same order:
  srmodels.bin  only the WakeNet model wn9l_heygigi_tts3 (packed as the build does)
  index.json    the same, without "multinet_model" (the command list of MultiNet)
Checks (nothing is written if one fails): the base is a «Latido» package (srmodels.bin and
"multinet_model" in index.json, written as the build writes it); the new srmodels.bin has the
WakeNet model and no MultiNet one; every other entry is byte for byte the same; it fits the assets
partition (--max-size, 0x550000 by default: partitions_16m.csv).
"""
import argparse
import hashlib
import importlib.util
import json
import pathlib
import sys
import struct
import tempfile

WAKENET_MODEL = "wn9l_heygigi_tts3"
ASSETS_SIZE = 0x550000   # partitions_16m.csv, "assets"


def fail(msg):
    sys.exit("ERROR: " + msg)


def model_names(srmodels):
    """The model names in a srmodels.bin (pack_models: model count, then per model its name of
    32 bytes, its file count and 40 bytes per file)."""
    count = struct.unpack_from("<I", srmodels, 0)[0]
    pos, names = 4, []
    for _ in range(count):
        names.append(srmodels[pos:pos + 32].split(b"\0", 1)[0].decode("ascii", "replace"))
        files = struct.unpack_from("<I", srmodels, pos + 32)[0]
        pos += 36 + 40 * files
    return names


def load_packer():
    repo = pathlib.Path(__file__).resolve().parents[4]
    path = repo / "scripts" / "build_default_assets.py"
    if not path.is_file():
        fail(f"no {path}")
    spec = importlib.util.spec_from_file_location("build_default_assets", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--base", required=True, help="the build's assets (build/generated_assets.bin)")
    ap.add_argument("--sdkconfig", required=True, help="the build's sdkconfig (for the IDF target)")
    ap.add_argument("--esp-sr-models", required=True, help="managed_components/espressif__esp-sr/model")
    ap.add_argument("--out", required=True)
    ap.add_argument("--max-size", type=lambda s: int(s, 0), default=ASSETS_SIZE)
    args = ap.parse_args()

    bda = load_packer()
    files = bda.read_assets_entries(args.base)
    if "index.json" not in files or "srmodels.bin" not in files:
        fail(f"{args.base}: no index.json or srmodels.bin")
    index_raw = files["index.json"][0]
    index = json.loads(index_raw)
    if index.get("srmodels") != "srmodels.bin" or "multinet_model" not in index:
        fail(f"{args.base}: not a 'Latido' package (no MultiNet in index.json)")
    # index.json written as the build writes it (json.dump, indent 4): the only change is the key
    if json.dumps(index, indent=4, ensure_ascii=False).encode("utf-8") != index_raw:
        fail(f"{args.base}: index.json is not written as build_default_assets.py writes it")

    sdk = pathlib.Path(args.sdkconfig)
    if not sdk.is_file():
        fail(f"no {sdk}")
    target = bda.read_idf_target_from_sdkconfig(str(sdk))
    paths = bda.get_wakenet_model_paths([WAKENET_MODEL], args.esp_sr_models)
    if len(paths) != 1:
        fail(f"no WakeNet model {WAKENET_MODEL} in {args.esp_sr_models}")
    with tempfile.TemporaryDirectory(prefix="latiddo-wake-") as d:
        if bda.process_sr_models(paths, [], d, d, idf_target=target) != "srmodels.bin":
            fail("could not pack srmodels.bin")
        srmodels = (pathlib.Path(d) / "srmodels.bin").read_bytes()
    old_models, new_models = model_names(files["srmodels.bin"][0]), model_names(srmodels)
    if len(new_models) != 1 or not new_models[0].startswith("wn9l_heygigi"):
        fail(f"the new srmodels.bin is not only the WakeNet model: {new_models}")

    new_index = dict(index)
    del new_index["multinet_model"]
    out = {}
    for name, (data, w, h) in files.items():
        if name == "srmodels.bin":
            data = srmodels
        elif name == "index.json":
            data = json.dumps(new_index, indent=4, ensure_ascii=False).encode("utf-8")
        out[name] = (data, w, h)
    packed = bda.pack_assets_entries(out)
    if len(packed) > args.max_size:
        fail(f"{len(packed)} bytes do not fit the assets partition ({args.max_size})")

    # read back what is written: the same entries, the same order, only the two changed
    dest = pathlib.Path(args.out)
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_name(dest.name + ".tmp")
    tmp.write_bytes(packed)
    back = bda.read_assets_entries(str(tmp))
    if list(back) != list(files):
        tmp.unlink()
        fail("the entries changed order")
    changed = [n for n in files if back[n] != files[n]]
    if sorted(changed) != ["index.json", "srmodels.bin"]:
        tmp.unlink()
        fail(f"unexpected changes: {changed}")
    tmp.replace(dest)
    print(f"Hey Gigi assets: {dest} ({len(packed):,} bytes, {len(files)} entries; srmodels.bin "
          f"{'+'.join(old_models)} {len(files['srmodels.bin'][0]):,} -> {'+'.join(new_models)} {len(srmodels):,})")
    print(f"  sha256 {hashlib.sha256(packed).hexdigest()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
