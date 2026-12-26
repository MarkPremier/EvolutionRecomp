#!/usr/bin/env python3
"""Which functions of the game tools/x86_lift.py can lift, for native_lifts.json.

    py -3 tools/find_lifts.py <default.xbe> <functions.json> <addresses.txt>

functions.json is the disassembler's (tools.disasm), for where each function
ends; addresses.txt names the wanted ones, one a line in hexadecimal, such as
those a profiler finds the game thread in. Adds the ones that can be lifted to
the manifest as "shared" lifts, with the calls that leave a float on the x87
stack ("x87"), says why each of the others cannot, and lists them for the build
in src/recomp_manual.c. Generate the native functions and, as the generated code
of a listed function is named sub_X_gen, src/recomp/gen again afterwards.

A function's x87 depth has to be the same on every path and enough for each
instruction; where it is not, some call before that place returns a float. The
callees are worked out first, and then the calls that are left (virtual ones,
mostly) are tried, nearest first.
"""
import json
from pathlib import Path
import re
import sys

from x86_lift import Lift, load_xbe

MANIFEST = Path(__file__).with_name("native_lifts.json")
MANUAL = Path(__file__).resolve().parent.parent / "src/recomp_manual.c"
# The game's own code and the texture library's; the others have their own rules
# (native_d3d.c, the native sound).
CODE = ((0x00011000, 0x00192470), (0x001A5660, 0x001AE510))


class Finder:
    def __init__(self, read, bounds, returns):
        self.read, self.bounds, self.returns = read, bounds, dict(returns)
        self.done = {}

    def lift(self, start, deltas, entry):
        return Lift(self.read, start, self.bounds[start], "sub_%08X_native" % start, {**self.returns, **deltas},
                    shared=True, entry=entry)

    def solve(self, start, stack=()):
        """(deltas by call, values taken from the caller, the function's own delta), or why not."""
        if start in self.done: return self.done[start]
        if start not in self.bounds: return "no such function"
        first = self.lift(start, {}, 0)
        if len(stack) < 40:
            for i in first.ins:
                if i.mnemonic != "call" or not i.op_str.startswith("0x"): continue
                callee = int(i.op_str, 16)
                if callee in self.returns or callee in stack or callee == start: continue
                found = self.solve(callee, stack + (start,))
                if not isinstance(found, str) and found[2]: self.returns[callee] = found[2]
        calls = [i.address for i in first.ins if i.mnemonic == "call"]
        seen, tries, why = set(), [({}, 0)], None
        while tries and len(seen) < 400:
            deltas, entry = tries.pop(0)
            key = (tuple(sorted(deltas.items())), entry)
            if key in seen: continue
            seen.add(key)
            lift = self.lift(start, deltas, entry)
            try:
                depth = lift.depths()
                left = {depth[k] - entry for k, i in enumerate(lift.ins) if k in depth and i.mnemonic == "ret"}
                result = (deltas, entry, left.pop() if len(left) == 1 else 0)
                break
            except (SystemExit, AssertionError) as error:
                why = why or str(error)
                place = re.search(r" at ([0-9a-f]+)", str(error))
                if not place or "x87" not in str(error): return self.finish(start, str(error))
                place = int(place[1], 16)
                near = sorted((c for c in calls if c not in deltas), key=lambda c: (c > place, abs(place - c)))
                more = [({**deltas, c: 1}, entry) for c in near[:6] if len(deltas) < 6]
                if not deltas and entry < 2 and not any(c < place for c in calls): more.insert(0, ({}, entry + 1))
                tries += more
        else:
            return self.finish(start, why or "too many ways")
        return self.finish(start, result)

    def finish(self, start, result):
        self.done[start] = result
        return result


def moves_frame(lift):
    """Whether a function hands its caller another ebp (the C library's exception
    prologue and epilogue): written, and never pushed. The generated code of its
    callers reads the frame back; a lifted function would not."""
    if any(i.mnemonic == "push" and i.op_str == "ebp" for i in lift.ins): return False
    return any(i.mnemonic == "leave" or i.op_str.split(",")[0] == "ebp" and i.mnemonic not in ("cmp", "test", "push")
               for i in lift.ins)


def write_list(manifest):
    """The LIFTED_SHARED list in recomp_manual.c; LIFTED_BODY for what it wraps by hand."""
    text = MANUAL.read_bytes().decode()
    newline = "\r\n" if "\r\n" in text else "\n"
    head, rest = re.split(r"(?<=/\* find_lifts\.py: \*/)", text)
    old, tail = re.split(r"(?=/\* find_lifts\.py ends \*/)", rest)
    rows = []
    for f in manifest["functions"]:
        if not f.get("shared"): continue
        address = f["start"][2:]
        wrapped = "extern void sub_%s_gen(void);" % address in head + tail
        rows.append("%s(%s)" % ("LIFTED_BODY" if wrapped else "LIFTED_SHARED", address))
    MANUAL.write_bytes((head + newline + newline.join(sorted(rows)) + newline + tail).encode())


def main():
    if len(sys.argv) != 4: sys.exit(__doc__)
    manifest = json.loads(MANIFEST.read_text())
    functions = json.loads(Path(sys.argv[2]).read_text())
    bounds = {int(f["start"], 16): int(f["end"], 16) for f in functions}
    have = {int(f["start"], 16) for f in manifest["functions"]}
    wanted = [int(w, 16) for w in Path(sys.argv[3]).read_text().split()]
    # by hand, whole; a function that is wrapped has its own code lifted
    manual = MANUAL.read_text(encoding="utf-8")
    by_hand = {int(a, 16) for a in re.findall(r"^void sub_([0-9A-F]{8})\(void\)\s*(?:\{|$)", manual, re.M)}
    by_hand -= {int(a, 16) for a in re.findall(r"^extern void sub_([0-9A-F]{8})_gen\(void\);", manual, re.M)}
    by_hand |= {0x000230E0, 0x000765B0, 0x000E7570}      # replaced; their own code is only there to compare with
    by_hand |= {int(a, 16) for a in re.findall(r"^void sub_([0-9A-F]{8})_enter\(void\)", manual, re.M)}
    finder = Finder(load_xbe(sys.argv[1]), bounds, {int(a, 16): 1 for a in manifest["float_returns"]})
    sys.setrecursionlimit(5000)
    added = 0
    for start in wanted:
        if start in have: continue
        try:
            if start in by_hand: raise SystemExit("written by hand")
            if not any(a <= start < b for a, b in CODE): raise SystemExit("not the game's own code")
            found = finder.solve(start)
            if isinstance(found, str): raise SystemExit(found)
            deltas, entry, _ = found
            lift = finder.lift(start, deltas, entry)
            lift.run()
            missing = [c for c in lift.calls if c not in bounds]
            if missing: raise SystemExit("calls %08X, which is no function" % missing[0])
            if moves_frame(lift): raise SystemExit("sets up its caller's frame")
            helper = [c for c in lift.calls if moves_frame(finder.lift(c, {}, 0))]
            if helper: raise SystemExit("its frame is set up by %08X" % helper[0])
        except (SystemExit, AssertionError, KeyError, IndexError) as error:
            print("%08X not lifted: %s" % (start, error))
            continue
        # Only what differs from the depth the manifest's float_returns already give.
        known = {int(a, 16) for a in manifest["float_returns"]}
        x87 = {}
        for i in lift.ins:
            if i.mnemonic != "call": continue
            delta = lift.call_delta(i)
            target = int(i.op_str, 16) if i.op_str.startswith("0x") else None
            if delta != (1 if i.address in known or target in known else 0): x87["0x%08X" % i.address] = delta
        entry_ = {"start": "0x%08X" % start, "end": "0x%08X" % bounds[start], "shared": True}
        if x87: entry_["x87"] = x87
        if entry: entry_["entry"] = entry
        manifest["functions"].append(entry_)
        have.add(start)
        added += 1
    MANIFEST.write_text(json.dumps(manifest, indent=2) + "\n", newline="\n")
    write_list(manifest)
    print("%d added, %d in all" % (added, len(manifest["functions"])))


if __name__ == "__main__":
    main()
