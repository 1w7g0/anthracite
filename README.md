<div align="center">

# Anthracite

**Experimental graphics, speed and interface mod for Combat Mission: Cold War**

Better lighting, faster drawing, unit list, map view, NATO icons, quick camera, quicker menus.

[![C++](https://img.shields.io/badge/C%2B%2B-32--bit-00599c?style=flat-square&logo=cplusplus&logoColor=white)](#install)

[Install](#install) · [Features](#features) · [Keys](#keys) · [Games](#games)

</div>

> [!WARNING]
> This project is work in progress and has only been tested on one PC, with the GOG version of the game. There is no ready-made download: you build it yourself.

<div align="center">

## Features

|  | State |
|---|---|
| Better lighting, shadows and textures | Working, not tested at night or in bad weather |
| Steady detail distance and longer shadows | Working |
| Edge smoothing | Working |
| 3D supersampling | Experimental, off by default |
| Topographic map view with contour lines and grid | Working |
| Faster drawing, on its own thread | Working |
| Faster loading, fewer "Out of memory" crashes | Working |
| Quick camera | Working |
| Unit list for your whole force | Working |
| Reliable box selection | Working |
| NATO APP-6E unit icons | Working |
| Quicker menus and controls | Working |
| Resolution and frame rate settings in the game | Experimental |
| Faster turn calculation | Experimental, not for multiplayer |

</div>

<div align="center">

## Keys

| Key | Function |
|---|---|
| `Ctrl+Shift+F7` | Graphics page |
| `Ctrl+Shift+F8` | Contour lines, map view, normal view |
| `F11` | Window or fullscreen (Coke) |
| `F10` | FPS counter (Coke) |

</div>

<div align="center">

## Games

| Game | Version | Status |
|---|---|---|
| Cold War | GOG 32-bit | working |
| Cold War | Steam 32-bit | not tested |
| Other Combat Mission titles | | not supported yet |

</div>

## Install

You need Windows, the Visual Studio Build Tools with C++, and Python with `numpy` and `pillow`.

1. Run `build.bat`.
2. Add the optional parts you want (below).
3. Close the game and run this in PowerShell, with your own game folder:

   ```powershell
   .\install.ps1 -NoCoke -Game "C:\path\to\Combat Mission - Cold War"
   ```

| Optional part | Before you install |
|---|---|
| Coke | Build it as described in [coke/README.md](coke/README.md), then leave out `-NoCoke` |
| Unit list | Run `python tools/uipack.py` |
| APP-6E icons | Follow the setup line in `tools/app6_draw.js` (needs Node.js), then run `python tools/app6.py` |

For the unit list and the icons, first set `D` in `tools/brz.py` to the `Data` folder of your game.

To remove it, run `install.ps1` with the same `-Game` folder and `-Uninstall`.

<div align="center">

## Coke

Made to run together with [Combat Mission Coke](https://github.com/aktionkokain/coke), which adds the window modes and FPS counter.

[MIT license](LICENSE) · No game files included · Not affiliated with the makers of Combat Mission

</div>
