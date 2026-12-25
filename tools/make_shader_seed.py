"""make_shader_seed.py <file.variants> [more ...]  -- writes src/shader_seed.inc.

The pixel shaders a new player's game compiles at its start instead of when
something first needs them (src/shader_seed.c). Taken from the lists the game
keeps of what a machine has drawn (turok_evolution.variants in the shader
cache folder): pixel shaders only, which are the renderer's own settings --
combiner words and flags. A vertex shader's entry is the game's program, so
those are left out, always.

Run it again before a release if the renderer's settings words changed (their
length is checked when they are read); entries nothing uses cost a compile at
the first start and no more.
"""
import struct
import sys
from pathlib import Path

PIXEL, VERTEX = 0x31584950, 0x31585456
WORDS = 45                            # ShaderVariant::key, nv2a_gpu.cpp


def pixel_entries(path):
    data = Path(path).read_bytes()
    words = struct.unpack("<%dI" % (len(data) // 4), data[: len(data) // 4 * 4])
    at = 0
    while at + 2 <= len(words):
        tag, count = words[at], words[at + 1]
        if tag not in (PIXEL, VERTEX) or at + 2 + count > len(words):
            break
        if tag == PIXEL:
            yield (words[at + 2: at + 2 + count] + (0,) * WORDS)[:WORDS]    # an older list's are a word short
        at += 2 + count


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    entries = {}
    for path in sys.argv[1:]:
        for entry in pixel_entries(path):
            entries.pop(entry, None)      # the last to use it counts, as in the game's own list
            entries[entry] = True
    lines = ["/* Pixel shaders to compile at a first start: made by tools/make_shader_seed.py.",
             " * Each line is one, its word count first; the renderer's settings only. */"]
    for entry in entries:
        lines.append("%du," % len(entry) + "".join("%s," % (hex(word) if word > 9 else word) for word in entry))
    out = Path(__file__).resolve().parent.parent / "src" / "shader_seed.inc"
    out.write_bytes(("\r\n".join(lines) + "\r\n").encode())
    print(len(entries), "pixel shaders,", out.stat().st_size, "bytes")


if __name__ == "__main__":
    main()
