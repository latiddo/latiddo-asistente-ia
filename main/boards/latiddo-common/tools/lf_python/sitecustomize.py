# Loaded by Python at start-up when this folder is on PYTHONPATH (tools/build_local.ps1 only).
# Text files written by the build scripts get LF line endings, as on Linux (the CI), instead of
# Windows' CRLF: scripts/build_default_assets.py's index.json and esp-sr's model files would
# otherwise make the assets differ from the CI's. Only text-mode writes with no explicit newline
# change; binary files and explicit newline= are untouched.
import builtins
import io

_open = io.open


def _lf_open(file, mode="r", buffering=-1, encoding=None, errors=None, newline=None, closefd=True, opener=None):
    if newline is None and "b" not in mode and any(c in mode for c in "wax+"):
        newline = "\n"
    return _open(file, mode, buffering, encoding, errors, newline, closefd, opener)


builtins.open = _lf_open
io.open = _lf_open
