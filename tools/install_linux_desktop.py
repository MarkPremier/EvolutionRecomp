#!/usr/bin/env python3
"""Install this copy's Turok launcher in the current user's applications menu."""
import argparse
import os
from pathlib import Path
import shutil


def desktop_quote(value):
    # Desktop Entry Exec quoting, including literal percent field codes.
    value = str(value).replace("%", "%%")
    for char in ("\\", '"', "`", "$"):
        value = value.replace(char, "\\" + char)
    return '"' + value.replace("\\", "\\\\") + '"'


def install(launcher, icon, data_home):
    if any(c in str(launcher) for c in "\n\r"):
        raise ValueError("launcher path must not contain a newline")
    applications = data_home / "applications"
    icons = data_home / "icons/hicolor/scalable/apps"
    applications.mkdir(parents=True, exist_ok=True)
    icons.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(icon, icons / "evolutionrecomp.svg")
    entry = applications / "evolutionrecomp.desktop"
    entry.write_text("[Desktop Entry]\nType=Application\nName=Turok: Evolution\n"
                     "Comment=Play the native Linux port\n"
                     f"Exec=/bin/bash {desktop_quote(launcher)}\n"
                     "Icon=evolutionrecomp\nStartupWMClass=turok_evolution\n"
                     "Terminal=false\nCategories=Game;ActionGame;\n")
    return entry


def main():
    here = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--launcher", type=Path, default=here / "play.sh")
    args = parser.parse_args()
    launcher = args.launcher.expanduser().resolve()
    if not launcher.is_file():
        parser.error(f"launcher not found: {launcher}")
    data_home = Path(os.environ.get("XDG_DATA_HOME", Path.home() / ".local/share"))
    print(install(launcher, here / "evolutionrecomp.svg", data_home))


if __name__ == "__main__":
    main()
