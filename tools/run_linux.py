#!/usr/bin/env python3
"""Run the native Linux port with its own disc view and saves.

The disc is an extracted USA disc (the folder that holds default.xbe) or a disc
image of it (.iso or .xiso), which is extracted once into the state directory.
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import struct
import sys
import tempfile

# The recompiled code is the USA release's default.xbe (game_files.c).
USA_XBE_SHA1 = "25e1d77b216a2e557d7a5de6266cda64ae62627b"
NAMES = ["default.xbe", "Game.txt", *(f"supertree{i}.tre" for i in range(6)), "Data"]
SECTOR = 2048
# Where the XDVDFS filesystem starts: an .xiso (0), a full Xbox game disc
# image (0x18300000), and the other layouts game_files.c accepts.
IMAGE_BASES = (0, 0x18300000, 0xFD90000, 0x2080000)


class ImageError(Exception):
    pass


class XboxImage:
    """An XDVDFS disc image: 2048-byte sectors, the volume descriptor at
    sector 32 ("MICROSOFT*XBOX*MEDIA", then the root directory's sector and
    size). A directory is a binary tree of entries: left and right child
    offsets in 4-byte units (0 for none; 0xFFFF padding), the start sector,
    the size, attributes (0x10 a directory) and the name."""

    def __init__(self, path):
        self.file = open(path, "rb")
        self.size = os.fstat(self.file.fileno()).st_size
        for base in IMAGE_BASES:
            # A smaller image can still use one of the later layouts. Do
            # not let an out-of-range probe stop the remaining candidates.
            if base + 32 * SECTOR + 28 > self.size:
                continue
            self.base = base
            if self.read(32 * SECTOR, 20) == b"MICROSOFT*XBOX*MEDIA":
                self.root = struct.unpack("<II", self.read(32 * SECTOR + 20, 8))
                return
        self.file.close()
        raise ImageError("not an Xbox disc image (no XDVDFS volume)")

    def close(self):
        self.file.close()

    def read(self, offset, size):
        self.file.seek(self.base + offset)
        data = self.file.read(size)
        if len(data) != size:
            raise ImageError("the image ends early (incomplete download?)")
        return data

    def table(self, sector, size):
        if size > 64 << 20:
            raise ImageError("a directory table is implausibly large")
        return self.read(sector * SECTOR, (size + SECTOR - 1) // SECTOR * SECTOR) if size else b""

    def entries(self, sector, size):
        """A directory's entries: (name, sector, size, is_directory)."""
        table = self.table(sector, size)
        out, pending, seen = [], [0] if table else [], set()
        while pending:
            offset = pending.pop()
            if offset in seen or offset + 14 > len(table):
                continue
            seen.add(offset)
            left, right, start, length, attributes, name_length = struct.unpack_from("<HHIIBB", table, offset)
            if left == 0xFFFF:
                continue
            name = table[offset + 14:offset + 14 + name_length].decode("latin-1")
            # One path part, nothing that climbs out of the folder.
            if (not name or name in (".", "..") or any(c in name for c in "\\/:") or
                    any(ord(c) < 32 for c in name)):
                raise ImageError(f"bad file name in the image: {name!r}")
            out.append((name, start, length, bool(attributes & 0x10)))
            if left:
                pending.append(left * 4)
            if right:
                pending.append(right * 4)
        return out

    def copy(self, sector, size, destination, progress):
        with open(destination, "wb") as out:
            self.file.seek(self.base + sector * SECTOR)
            left = size
            while left:
                chunk = self.file.read(min(left, 4 << 20))
                if not chunk:
                    raise ImageError("the image ends early (incomplete download?)")
                out.write(chunk)
                left -= len(chunk)
                progress(len(chunk))


def tree_size(image, entries):
    total = 0
    for _, sector, size, directory in entries:
        total += tree_size(image, image.entries(sector, size)) if directory else size
    return total


def extract_tree(image, entries, folder, progress):
    folder.mkdir()
    for name, sector, size, directory in entries:
        if directory:
            extract_tree(image, image.entries(sector, size), folder / name, progress)
        else:
            image.copy(sector, size, folder / name, progress)


def import_image(path, state):
    """The disc files of a USA disc image, extracted once into
    <state>/disc-files (only what the game reads). Reused while the image is
    the same file (path, size and time)."""
    target = state / "disc-files"
    stamp = target / ".imported-from"
    info = path.stat()
    identity = f"{path}\n{info.st_size}\n{int(info.st_mtime)}\n"
    if stamp.is_file() and stamp.read_text() == identity:
        return target

    print(f"Reading disc image {path}", flush=True)
    image = XboxImage(path)
    try:
        root = {name.lower(): entry for entry in image.entries(*image.root) for name in [entry[0]]}
        wanted = []
        for name in NAMES:
            entry = root.get(name.lower())
            if not entry:
                raise ImageError(f"the image has no {name}: not a Turok: Evolution disc")
            wanted.append(entry)
        _, sector, size, _ = root["default.xbe"]
        if size > 64 << 20 or hashlib.sha1(image.read(sector * SECTOR, size)).hexdigest() != USA_XBE_SHA1:
            raise ImageError("this image is not the USA release of Turok: Evolution "
                             "(its default.xbe differs; the port needs the USA disc)")
        total = tree_size(image, wanted)
        state.mkdir(parents=True, exist_ok=True)
        free = shutil.disk_usage(state).free
        if free < total + (256 << 20):
            raise ImageError(f"not enough disk space to import it: needs {total / 2**30:.1f} GB "
                             f"in {state}, {free / 2**30:.1f} GB free")
        partial = state / "disc-files.partial"
        shutil.rmtree(partial, ignore_errors=True)
        done, shown = 0, -1

        def progress(count):
            nonlocal done, shown
            done += count
            percent = done * 100 // max(total, 1)
            if percent // 5 != shown // 5:
                shown = percent
                print(f"Importing the disc image: {percent}%", flush=True)

        print(f"Importing {total / 2**30:.1f} GB into {target} (once)", flush=True)
        partial.mkdir()
        for name, sector, size, directory in wanted:
            if directory:
                extract_tree(image, image.entries(sector, size), partial / name, progress)
            else:
                image.copy(sector, size, partial / name, progress)
        (partial / ".imported-from").write_text(identity)
        if target.exists():
            shutil.rmtree(target)
        partial.rename(target)
        print("Disc image imported.", flush=True)
        return target
    finally:
        image.close()


def named_child(folder, name):
    """Find an extracted Xbox file without assuming the host's casing."""
    return next((path for path in folder.iterdir() if path.name.lower() == name.lower()), None)


def movie_data(data, path, state):
    """Overlay other languages' movies while leaving the source Data untouched."""
    info = path.stat()
    video = named_child(data, "Video")
    key = repr((str(data), data.stat().st_mtime_ns, video.stat().st_mtime_ns if video else None,
                str(path), info.st_size, info.st_mtime_ns))
    cache = state / "movie-data"
    target = cache / hashlib.sha256(key.encode()).hexdigest()
    if target.is_dir():
        return target

    image = XboxImage(path)
    try:
        entries = image.root
        for part in ("Data", "Video"):
            match = next((entry for entry in image.entries(*entries)
                          if entry[3] and entry[0].lower() == part.lower()), None)
            if match is None:
                raise ImageError("the movie image has no Data/Video directory")
            entries = match[1:3]
        present = {entry.name.lower() for entry in video.iterdir()} if video else set()
        # These are the localized story movies referenced by the USA game.
        wanted = {"gamestar.xmv", "tarkeen.xmv", "tyrannus.xmv", "end.xmv"}
        movies = {}
        for name, sector, size, directory in image.entries(*entries):
            if (not directory or name.lower() in present or name.lower() == "english"):
                continue
            files = [entry for entry in image.entries(sector, size)
                     if not entry[3] and entry[0].lower() in wanted]
            if files:
                movies[name] = files
                present.add(name.lower())
        if not movies:
            print(f"No additional story movies in {path}", flush=True)
            return data

        cache.mkdir(parents=True, exist_ok=True)
        required = sum(entry[2] for files in movies.values() for entry in files)
        if shutil.disk_usage(cache).free < required:
            raise ImageError(f"not enough disk space to copy {required / 2**20:.0f} MiB of movies into {cache}")
        with tempfile.TemporaryDirectory(prefix=".import-", dir=cache) as staging:
            overlay = Path(staging) / "Data"
            overlay.mkdir()
            for entry in data.iterdir():
                if entry != video:
                    (overlay / entry.name).symlink_to(entry, target_is_directory=entry.is_dir())
            output = overlay / "Video"
            output.mkdir()
            if video:
                for entry in video.iterdir():
                    (output / entry.name).symlink_to(entry, target_is_directory=entry.is_dir())
            print(f"Importing story movies from {path}: {', '.join(movies)}", flush=True)
            for language, files in movies.items():
                folder = output / language
                folder.mkdir()
                for name, sector, size, _ in files:
                    image.copy(sector, size, folder / name, lambda _: None)
            try:
                overlay.rename(target)
            except OSError:
                # Another launcher using the same images may have finished first.
                if not target.is_dir():
                    raise
        return target
    finally:
        image.close()


def main():
    repo = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game_dir", type=Path,
                        help="extracted USA disc directory, or a disc image (.iso/.xiso) of it")
    parser.add_argument("--executable", type=Path,
                        default=repo / "build/linux-native/turok_evolution")
    parser.add_argument("--state-dir", type=Path,
                        help="Linux disc view, saves and cache (default: XDG data directory)")
    parser.add_argument("--movies-iso", type=Path,
                        help="optional Xbox disc image containing localized story movies (or RECOMP_MOVIES_ISO)")
    parser.add_argument("--export-textures", nargs="?", const="some", choices=["some", "all"],
                        help="write the game's textures as PNG files (all: its light maps too) and stop")
    parser.add_argument("--prepare-only", action="store_true", help="prepare the disc view without launching")
    args = parser.parse_args()
    source = args.game_dir.expanduser().resolve()
    data_home = Path(os.environ.get("XDG_DATA_HOME", Path.home() / ".local/share"))
    state = (args.state_dir or data_home / "evolutionrecomp/linux-native").expanduser().resolve()
    executable = args.executable.expanduser().resolve()
    if source.is_file():
        try:
            source = import_image(source, state)
        except (ImageError, OSError) as error:
            parser.error(f"cannot use the disc image {source}: {error}")
    try:
        entries = {p.name.lower(): p for p in source.iterdir()}
        files = {name: entries[name.lower()] for name in NAMES}
    except (OSError, KeyError) as error:
        parser.error(f"incomplete extracted disc at {source}: {error}")
    if not args.prepare_only and not os.access(executable, os.X_OK):
        parser.error(f"native executable not found or not executable: {executable}")
    view = state / "disc"
    if source == view or source in view.parents or view in source.parents:
        parser.error("the Linux state directory must be separate from the source disc")
    movie_path = args.movies_iso or os.environ.get("RECOMP_MOVIES_ISO")
    if movie_path:
        movie_path = Path(movie_path).expanduser().resolve()
        try:
            files["Data"] = movie_data(files["Data"], movie_path, state)
        except (ImageError, OSError) as error:
            parser.error(f"cannot import story movies from {movie_path}: {error}")
    view.mkdir(parents=True, exist_ok=True)
    marker = view / ".linux-native-view"
    if not marker.exists() and any(view.iterdir()):
        parser.error(f"refusing to reuse an unmanaged directory: {view}")
    marker.write_text("Managed native Linux disc view. Saves in TDATA and UDATA stay here.\n")
    for name, target in files.items():
        link = view / name
        if link.is_symlink():
            if link.resolve() == target.resolve():
                continue
            link.unlink()
        elif link.exists():
            parser.error(f"expected a managed symlink: {link}")
        link.symlink_to(target, target_is_directory=target.is_dir())
    # Only original disc assets enter this view. The Windows settings patch,
    # TDATA and UDATA are never linked or modified (the Options menu writes
    # the Linux build's own patch0.tre here).
    for name in ("TDATA", "UDATA"):
        path = view / name
        if path.is_symlink():
            parser.error(f"save directory must not be a symlink: {path}")
        path.mkdir(exist_ok=True)
    environment = os.environ.copy()
    environment["XDG_DATA_HOME"] = str(state / "runtime")
    environment.setdefault("RECOMP_KEYBOARD", "1")
    # The render scale is the Options menu's Video Options > Resolution
    # (480p until one is chosen on Linux; turok_settings.ini keeps it).
    # RECOMP_RENDER_SCALE set by hand still overrides it.
    print(f"Linux disc view and saves: {view}", flush=True)
    if args.prepare_only:
        return 0
    os.chdir(state)
    command = [str(executable), str(view)]
    if args.export_textures:
        command.append("--export-textures" + ("=all" if args.export_textures == "all" else ""))
    os.execve(executable, command, environment)


if __name__ == "__main__":
    sys.exit(main())
