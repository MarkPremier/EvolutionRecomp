<div align="center">

# EvolutionRecomp

**Turok: Evolution, the 2002 Xbox game, as a native PC game for Windows and Linux.**

[![Latest release](https://img.shields.io/github/v/release/MarkPremier/EvolutionRecomp?include_prereleases&label=latest&color=2f6f4f)](https://github.com/MarkPremier/EvolutionRecomp/releases)
[![Downloads](https://img.shields.io/github/downloads/MarkPremier/EvolutionRecomp/total?color=2f6f4f)](https://github.com/MarkPremier/EvolutionRecomp/releases)
![Windows, Linux, Steam Deck](https://img.shields.io/badge/runs%20on-Windows%20%7C%20Linux%20%7C%20Steam%20Deck-2f6f4f)

[**Download**](https://github.com/MarkPremier/EvolutionRecomp/releases) ·
[Player guide](docs/GUIDE.md) ·
[Linux and Steam Deck](LINUX.md) ·
[Report a problem](https://github.com/MarkPremier/EvolutionRecomp/issues)

<img src="docs/images/raptors.jpg" alt="Raptors feeding in Chapter 3, in a wide view" width="100%">

</div>

This is not an emulator. The Xbox game's own code is translated into a PC program,
with graphics, sound and controls made for a PC around it: widescreen, high
resolutions and frame rates, proper mouse aim, and a long list of extras the
console never had.

You need your own copy of the Xbox game (USA version). No game files are included.

## What's new over the original

<img src="docs/images/comparison.jpg" alt="The same moment with the Xbox's settings and with this version's" width="100%">

<sub>The same moment in this program. Left: the Xbox's picture, 640x480 at 4:3. Right: 1440p at 16:9, with longer draw distance and the new options on.</sub>

| | |
|---|---|
| **Picture** | Up to 4K. Wide screens (16:9, 16:10, 21:9) show more of the world instead of stretching it. MSAA, smoother foliage, NVIDIA DLAA, 16x texture filtering. |
| **Frame rate** | 60, 120, 144, 240 or no limit, where the game's speed stays right. Things the game tied to its frame rate, such as swimming and scoped aim, are corrected. |
| **Mouse and keyboard** | Direct mouse aim with no acceleration or smoothing, a mouse pointer in the menus, mouse steering in the flying levels, and keys you can change in the game. |
| **Controllers** | Xbox, PlayStation (DualShock 4, DualSense) and Switch 2 Pro, with rumble and matching button pictures. Up to four players in split screen. |
| **Weapon wheel** | Made for this version. Hold a button, point at a weapon, let go. Switch it on in PC Settings. |
| **Saving** | Quick save and quick load anywhere in a level (F5 and F9), and ten more save places for each game file. |
| **Shadows and light** | Much sharper shadows that stop at walls and floors, per-pixel lighting on characters, and ambient occlusion. |
| **Water** | Three styles: the original, enhanced, and realistic with reflections. |
| **World** | Plants, animals and detailed models visible up to eight times further away. Bodies, blood and bullet holes can stay. |
| **Sound** | 5.1 and 7.1 surround, and subtitles, which the original never had, in five languages. |
| **Menus** | A widescreen main menu, all the options inside the game, and English, French, German, Spanish and Italian. |
| **Comfort** | Crosshair styles and sizes, less or no fall damage, keeping your weapons between levels, skipping the intro. |
| **Your own textures** | Export the game's textures as pictures, change them, and see them in the game. |
| **Fixes** | Cut-off dialogue, frozen wildlife, effects showing through water and explosions, sounds that never came back, and more. |

Nearly all of this can be changed or switched off. Extras that change how the game
plays, such as the weapon wheel, fall damage and keeping your weapons, start
switched off. The [player guide](docs/GUIDE.md) describes every option.

## Screenshots

| | |
|:---:|:---:|
| <img src="docs/images/weapon-wheel.jpg" alt="The weapon wheel"><br>**Weapon wheel** | <img src="docs/images/city-flight.jpg" alt="Flying through the city"><br>**Flying through the city** |
| <img src="docs/images/jungle.jpg" alt="The jungle of Chapter 1"><br>**Chapter 1's jungle** | <img src="docs/images/widescreen-menu.jpg" alt="The widescreen main menu"><br>**Widescreen main menu** |
| <img src="docs/images/water-original.jpg" alt="The original water"><br>**Water: original** | <img src="docs/images/water-realistic.jpg" alt="The realistic water"><br>**Water: realistic** |
| <img src="docs/images/battlefield.jpg" alt="Flying over the battlefield"><br>**Over the battlefield** | <img src="docs/images/video-options.jpg" alt="The Video Options page"><br>**Options inside the game** |

## How to play

1. **Download** the newest [release](https://github.com/MarkPremier/EvolutionRecomp/releases) for your system and unpack it into a folder.
2. **Put your disc image** (`.iso` or `.xiso`) of Turok: Evolution, Xbox, USA version, beside the program.
3. **Start** `turok_evolution.exe`, or `./play.sh` on Linux. The first start unpacks the disc, about 2.5 GB.

| | Windows | Linux, Steam Deck |
|---|---|---|
| **System** | Windows 10 or 11, 64-bit | 64-bit, glibc 2.38 or newer (Ubuntu 24.04, Fedora 39, Debian 13 or later) |
| **Graphics card** | Direct3D 12; Direct3D 11 and Vulkan 1.3 can be chosen instead | Vulkan 1.3 |
| **More** | The Visual C++ 2015-2022 runtime, which most PCs have | [LINUX.md](LINUX.md) |

On slow or built-in graphics, set Resolution to 720p or 480p and Shadows to
original under **Options > Video Options**.

## Questions

**Does the mouse work properly?**
Yes. On foot the view follows the mouse directly, at any frame rate. It does not
imitate a thumbstick, except in vehicles and turrets. Speed and invert are in the
options, and the [controls](docs/GUIDE.md#controls) can be changed.

**Which version is it based on?**
The Xbox version, USA release. Discs of other regions, and the PlayStation 2,
GameCube and PC versions, do not work with it.

**Can I have it just like the Xbox?**
Very nearly. Set the options to *original* and the aspect ratio to 4:3. Some faults
of the original stay fixed.

**Is it finished?**
It is a beta, with frequent releases. The known problems are listed with each
[release](https://github.com/MarkPremier/EvolutionRecomp/releases). If you find
another, please [open an issue](https://github.com/MarkPremier/EvolutionRecomp/issues)
with `turok_log.txt` (`turok_linux.log` on Linux).

## More to read

| | |
|---|---|
| [Player guide](docs/GUIDE.md) | Controls, every option, saving, custom textures |
| [Linux and Steam Deck](LINUX.md) | Installing, playing and building on Linux |
| [Building it](docs/BUILDING.md) | Making the program from this source and your disc |
| [Technical notes](docs/TECHNICAL.md) | How it works, the source files, switches for testing |

## Credits

Built with the [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) toolkit by
sp00nznet and the renderer from [aknavj's fork](https://github.com/aknavj/xboxrecomp),
with [changes for this game](https://github.com/MarkPremier/xboxrecomp). Parts of the
sound code come from [xemu](https://github.com/xemu-project/xemu). Some widescreen
findings come from phobos665's [turok-evolution-recomp](https://github.com/phobos665/turok-evolution-recomp).
Thank you to everyone who reports problems and suggests features.

This is a fan project, not connected with the game's makers or owners. This
repository has none of the game's code or data; the screenshots are from the game.
Turok: Evolution and its names and artwork belong to their owners.
