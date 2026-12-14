#!/usr/bin/env python3
"""Collect the licenses of what goes into a Latiddo firmware build, for the notices that go with
the binaries (the CI runs it after the build; standard library only).

    python collect_licenses.py OUT_DIR

Run from the project root after `idf.py build`. Writes to OUT_DIR:
  esp-idf__LICENSE, esp-idf__COPYRIGHT.rst, esp-idf__VERSION.txt   ESP-IDF ($IDF_PATH)
  xiaozhi__LICENSE                                                   this project (upstream MIT)
  <component>__<license file>                                        each managed component's own
  78__esp-wifi-connect__LICENSE                                      our copy of esp-wifi-connect (MIT,
                                                                     main/boards/latiddo-common/esp-wifi-connect)
  components.tsv          component, version, declared license, whether it is in the build, files
  build_components.txt    the components of the build (build/project_description.json)
  dependencies.lock       the resolved versions, when there is one
"""
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

LICENSE_FILE = re.compile(r"(?i)^(licen[cs]e|copying|notice|copyright)")

# Components copied into the repository (override_path in main/idf_component.yml): not in
# managed_components, so listed here with the name they had there (0.6.30)
LOCAL_COMPONENTS = [
    ("78__esp-wifi-connect", pathlib.Path("main/boards/latiddo-common/esp-wifi-connect")),
]


def first(pattern, text):
    m = re.search(pattern, text, re.M)
    return m.group(1).strip() if m else "?"


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = pathlib.Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)

    if not os.environ.get("IDF_PATH"):
        sys.exit("IDF_PATH is not set: run it in ESP-IDF's environment (export.sh / export.ps1)")
    idf = pathlib.Path(os.environ["IDF_PATH"])
    if (idf / "LICENSE").is_file():
        shutil.copyfile(idf / "LICENSE", out / "esp-idf__LICENSE")
    for name in ("COPYRIGHT.rst", "docs/en/COPYRIGHT.rst"):   # v6: under docs/en
        if (idf / name).is_file():
            shutil.copyfile(idf / name, out / "esp-idf__COPYRIGHT.rst")
            break
    try:
        ver = subprocess.run(["git", "describe", "--tags", "--always"], cwd=idf, capture_output=True,
                             text=True, check=False).stdout.strip()
    except OSError:
        ver = ""
    (out / "esp-idf__VERSION.txt").write_text((ver or "?") + "\n", encoding="utf-8")
    if pathlib.Path("LICENSE").is_file():
        shutil.copyfile("LICENSE", out / "xiaozhi__LICENSE")
    for lock in ("dependencies.lock", "main/dependencies.lock"):
        if pathlib.Path(lock).is_file():
            shutil.copyfile(lock, out / "dependencies.lock")
            break

    desc_path = pathlib.Path("build/project_description.json")
    used = set()
    if desc_path.is_file():
        used = set(json.loads(desc_path.read_text(encoding="utf-8")).get("build_components", []))
    (out / "build_components.txt").write_text("\n".join(sorted(used)) + "\n", encoding="utf-8")

    rows = ["component\tversion\tlicense\tin build\tfiles"]
    for d in sorted(pathlib.Path("managed_components").glob("*")):
        if not d.is_dir():
            continue
        yml = d / "idf_component.yml"
        text = yml.read_text(encoding="utf-8", errors="replace") if yml.is_file() else ""
        files = sorted(f for f in d.iterdir() if f.is_file() and LICENSE_FILE.match(f.name))
        for f in files:
            shutil.copyfile(f, out / f"{d.name}__{f.name}")
        rows.append("\t".join([
            d.name,
            first(r"^version:\s*['\"]?([^'\"\n]+)", text),
            first(r"^license:\s*['\"]?([^'\"\n]+)", text),
            "linked" if d.name in used else "not linked",
            ",".join(f.name for f in files) or "-",
        ]))
    for name, d in LOCAL_COMPONENTS:
        if not d.is_dir():
            sys.exit(f"{d}: missing (a local copy of a component)")
        yml = d / "idf_component.yml"
        text = yml.read_text(encoding="utf-8", errors="replace") if yml.is_file() else ""
        files = sorted(f for f in d.iterdir() if f.is_file() and LICENSE_FILE.match(f.name))
        if not files:
            sys.exit(f"{d}: no license file")
        for f in files:
            shutil.copyfile(f, out / f"{name}__{f.name}")
        # build_components.txt: 78__esp-wifi-connect or esp-wifi-connect (its directory)
        linked = name in used or d.name in used
        rows.append("\t".join([
            name,
            first(r"^version:\s*['\"]?([^'\"\n]+)", text) + " (local copy, modified)",
            first(r"^license:\s*['\"]?([^'\"\n]+)", text),
            "linked" if linked else "not linked",
            ",".join(f.name for f in files),
        ]))
    (out / "components.tsv").write_text("\n".join(rows) + "\n", encoding="utf-8")
    print("\n".join(rows))


if __name__ == "__main__":
    main()
