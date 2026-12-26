#!/usr/bin/env python3
"""Generate the optional native functions from the USA default.xbe.

Run with the recompiler's Python environment (requires capstone), before
configuring CMake. Generated game code stays local, like src/recomp/gen.
"""
import argparse
import hashlib
import json
from pathlib import Path
import sys


SHARED_FILES = 8


def generate(xbe, output):
    from x86_lift import Lift, load_xbe
    from run_linux import USA_XBE_SHA1

    if hashlib.sha1(xbe.read_bytes()).hexdigest() != USA_XBE_SHA1:
        raise ValueError("default.xbe must be the USA release of Turok: Evolution")
    manifest = json.loads(Path(__file__).with_name("native_lifts.json").read_text())
    deltas = {int(address, 16): 1 for address in manifest["float_returns"]}
    read = load_xbe(xbe)
    # Finish translating every function before replacing any existing files.
    sources, shared = {}, []
    for entry in manifest["functions"]:
        start, end = int(entry["start"], 16), int(entry["end"], 16)
        name = f"sub_{start:08X}"
        try:
            calls = {int(address, 16): delta for address, delta in entry.get("x87", {}).items()}
            text = Lift(read, start, end, name + "_native", {**deltas, **calls},
                        ordered=entry.get("ordered", False), shared=entry.get("shared", False),
                        entry=entry.get("entry", 0)).run()
            if entry.get("shared"): shared.append(text)
            else: sources[name + ".c"] = text
        except SystemExit as error:
            raise ValueError(f"{name}: {error}") from error
    # Those found by tools/find_lifts.py, several to a file: all of them or none.
    for part in range(SHARED_FILES):
        sources[f"shared_{part}.c"] = "\n".join(shared[part::SHARED_FILES])
    output.mkdir(parents=True, exist_ok=True)
    for name, text in sources.items():
        path = output / name
        if not path.exists() or path.read_text() != text:
            path.write_text(text)
    print(f"Generated {len(manifest['functions'])} native functions in {output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xbe", type=Path, help="USA disc's default.xbe")
    parser.add_argument("--output", type=Path, default=Path(__file__).resolve().parent.parent / "src/native")
    args = parser.parse_args()
    try:
        generate(args.xbe, args.output)
    except ImportError as error:
        parser.exit(1, f"{error}. Run with the recompiler's Python environment (pip install capstone).\n")
    except (OSError, ValueError, AssertionError) as error:
        parser.exit(1, f"Native generation failed: {error}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
