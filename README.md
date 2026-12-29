<img src="docs/banner.jpg" alt="Maximo vs Army of Zin, Xbox 360 port">

# Maximo vs Army of Zin for Xbox 360

[Leia em português](README.pt-BR.md)

Maximo vs Army of Zin came out on the PS2 in 2003 and never reached the Xbox 360. This port brings it there as a native `.xex`. The PS2 code is converted to C and compiled for the console, so there is no emulator running underneath.

You need your own copy of the game. The download is a builder: it reads your ISO and makes the Xbox 360 version on your PC in a minute or two. No game files are included here.

**[Download the builder](../../releases/latest)**

| | |
|---|---|
| ![](docs/ship.jpg) | ![](docs/sea-monster.jpg) |
| ![](docs/village.jpg) | ![](docs/forest.jpg) |
| ![](docs/reef.jpg) | ![](docs/swamp.jpg) |

## What you get

- 720p, true widescreen, 60 fps. The most crowded fights can dip to around 50.
- Panda_Venom's HD textures.
- English, French, German, Spanish and Brazilian Portuguese. Portuguese takes the place of Italian. Voices are in English.
- Xbox buttons on screen, rumble, and saves on the storage device you pick.
- Movies with subtitles. Press BACK to skip them.
- Two covers and a background for your dashboard, in the game folder.

The whole game has been played from start to finish on a real console.

## What you need

- A modded Xbox 360 that runs `.xex` files. Tested with BadAvatar.
- An ISO of the **European** version, SLES-51759, ripped from your own disc. The US, Japanese and Korean versions do not work.
- 64-bit Windows 10 or 11 with 6 GB free. There is nothing to install.
- 2 GB free on the Xbox drive.

## How to build it

1. Download one of the two zips from the [releases page](../../releases/latest) and extract it to a short path such as `C:\Maximo`.
2. Drag your ISO onto `BUILD.bat`.
3. Wait for DONE.
4. Copy the `Maximo vs Army of Zin` folder to the games folder on your Xbox drive.
5. Open `default.xex` on the console.

| File | HD textures |
|---|---|
| `maximo-x360-builder-full.zip` | Included |
| `maximo-x360-builder-lite.zip` | Not included. Download them from [Panda_Venom's thread](https://gbatemp.net/threads/maximo-vs-army-of-zin-usa-hd-remaster.621528/) and put the `.7z` next to `BUILD.bat`, or play without them. |

Please don't share the folder it builds. That one has the game inside.

## Controls

The game shows them under Options. BACK + START closes it and returns to the dashboard.

## Problems

**"This ISO is not the European one"**  
Check the SHA-1 of your ISO. It has to be `b7b9f37270577c681193507a05a407ef8f65174e`.

**Black screen in Xenia**  
The port is made for the console. Xenia runs it but shows no picture.

**Windows or the antivirus complains**  
The builder is a Python script that calls a compiler, and neither is signed. The code is in this repository and inside the zip if you want to read it first.

**Something else**  
Open an [issue](../../issues) with the level, what happened, and the `default.log` file from the game folder on your Xbox.

## Source

[`source/fonte`](source/fonte) has the code that goes in the zip: the PS2 to C converter (`recomp`), the runtime that stands in for the PS2 hardware (`runtime`) and the Xbox 360 side (`xex`). It is written in Python and C, with comments in Portuguese. The compiler and libraries come in the release zips.

## Credits

- **Ryutta**: port, Brazilian Portuguese translation, testing on the console.
- **Panda_Venom**: HD textures. They are the reason the game looks this good. [Thread](https://gbatemp.net/threads/maximo-vs-army-of-zin-usa-hd-remaster.621528/) and [Ko-fi](https://ko-fi.com/pandavenom).
- **Capcom**: the original game. Character by Susumu Matsushita.
- **[xsdk](https://github.com/xenosworks/xsdk)**: the open Xbox 360 SDK this is built with.

The full list is in [CREDITS.txt](CREDITS.txt).

The code of this port is under the [MIT license](LICENSE). Third-party parts, the HD textures and the game keep their own terms.

This is a free fan project. It is not affiliated with or endorsed by Capcom or Microsoft.
