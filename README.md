# Modern64: The Legend of Zelda: Ocarina of Time

A native port of The Legend of Zelda: Ocarina of Time for the **Modern64**
mini console, a Raspberry Pi based N64 "mini" with a frontend for playing
recompiled N64 games. It also builds as a regular desktop PC port.

The game code is statically recompiled from the N64 binary with
[N64Recomp](https://github.com/N64Recomp/N64Recomp). It runs on
[N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime) and is
rendered with [RT64](https://github.com/rt64/rt64). Symbols and function
boundaries come from the [OoT decompilation](https://github.com/zeldaret/oot).

**Status:** boots and plays on Linux x86-64: the intro, title screen, file
select (files save to SRAM), the opening cutscenes, controlling Link and the
pause menu work, with audio. Supports the USA 1.0 cartridge only for now.
Gameplay beyond Link's house, the prerendered JPEG backgrounds (e.g. the
Market), and the Raspberry Pi (aarch64) build are not tested yet.

> **Bring your own ROM.** This repository contains no game assets or ROM data.
> You need a legally obtained copy of Ocarina of Time (USA, 1.0, `.z64`):
> No-Intro's "Legend of Zelda, The - Ocarina of Time (USA).z64", sha1
> `ad69c91157f6705e8ab06c79fe08aad47bb57ba7`.

## Repository layout

| Path                   | What it is                                                          |
| ---------------------- | ------------------------------------------------------------------- |
| `decomp/`              | The OoT decompilation (upstream `zeldaret/oot`, history kept). Builds the ELF that drives recompilation. |
| `lib/N64ModernRuntime` | Submodule: runtime for recompiled code (`librecomp`, `ultramodern`). |
| `lib/N64ModernRuntime/N64Recomp` | Nested submodule: the recompiler (`N64Recomp`, `RSPRecomp`). Pinned by the runtime so generated code always matches it. |
| `lib/rt64`             | Submodule: RT64 renderer.                                            |
| `oot.ntsc-1.0.us.toml` | N64Recomp config: recompiles the decomp ELF into `RecompiledFuncs/`. |
| `aspMain.ntsc-1.0.toml`, `njpgdspMain.ntsc-1.0.toml` | RSPRecomp configs: recompile the audio and JPEG microcode into `rsp/`. |
| `install.sh`           | Generates, builds and installs the game to `~/.local/share/modern64/oot/`. |
| `play.sh`              | Runs the installed game.                                             |
| `tools/generate.sh`    | Runs the whole generation step from your ROM.                       |
| `src/`, `include/`     | The port: SDL window/audio/input, RT64 renderer glue, game fixes.    |

`RecompiledFuncs/`, `rsp/*.cpp` and `decomp/extracted/` are generated from
your ROM and are never committed.

## Getting started

```sh
git clone --recursive https://github.com/modern64/oot.git
# or, in an existing clone:
git submodule update --init --recursive
```

### Requirements

- CMake 3.20+, Ninja, and Clang (recommended) or GCC with C++20
- SDL2 development files, and a Vulkan driver
- For the generation step: a MIPS binutils toolchain (`mips64-elf-` or
  `mips-linux-gnu-`), Python 3.10+ and a host C compiler, as for the decomp
  itself (see [`decomp/README.md`](decomp/README.md)). The decomp's
  `make setup` downloads its own compilers and Python packages.

### Install and play

```sh
./install.sh path/to/oot.ntsc-1.0.us.z64   # first time; later just ./install.sh
./play.sh                                  # any arguments go to the game, e.g. --fullscreen
```

`install.sh` runs the steps below and installs to
`~/.local/share/modern64/oot/` (`$XDG_DATA_HOME/modern64/oot/` if set). That
folder is also the game's data folder: it holds the game, a copy of
`play.sh`, your ROM as the game stores it (`oot.n64.us.1.0.z64`) and saves.
F11 or Alt+Enter toggles fullscreen.

### Building by hand

#### 1. Generate the recompiled code

```sh
tools/generate.sh path/to/oot.ntsc-1.0.us.z64
```

This checks the ROM, copies it to `decomp/baseroms/ntsc-1.0/baserom.z64`,
builds the decomp's matching ELF (running `make setup` the first time, which
extracts assets from your ROM), builds N64Recomp and RSPRecomp, and writes
`RecompiledFuncs/`, `rsp/aspMain.cpp` and `rsp/njpgdspMain.cpp`. The output is
plain C/C++ that doesn't depend on the platform, so it can be generated once
on a PC and then cross-compiled (e.g. for the Raspberry Pi).

#### 2. Build the port

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build
```

#### 3. Run

```sh
build/oot --rom path/to/oot.ntsc-1.0.us.z64   # first run: validates and stores the ROM
build/oot                                     # afterwards
```

The build uses the same data folder as the installed game.

Default controls: left stick / WASD to move, A (X key), B (C key), Z (Z key),
Start (Enter), L/R (Q/E), C buttons on the right stick / IJKL.

To run without a display (for testing), use gamescope's headless backend,
and `gamescopectl screenshot out.png` to capture frames (set
`GAMESCOPE_WAYLAND_DISPLAY` to the `gamescope-N` socket in
`$XDG_RUNTIME_DIR`). Set `OOT_LOG_OVERLAYS=1` to log every overlay the game
loads.

```sh
gamescope --backend headless -W 640 -H 480 -- build/oot
```

### Port-specific code

Most of the game runs as recompiled, unmodified. The port replaces or
corrects a few things (`src/game/`, `src/main/register_overlays.cpp`, and
the `[patches]` in `oot.ntsc-1.0.us.toml`):

- **Overlays.** Actors, effects, game states, the pause menu and Link himself
  are overlays that the game relocates to wherever it allocates them. N64Recomp
  emits relocatable code for them, and a hook at the start of `Overlay_Load`
  (through which the game loads every one) registers each with the runtime at
  its load address.
- **Fixed code segments.** `code` and `n64dd` (which the game always loads, to
  check for a 64DD) are registered at their link addresses.
- **Hardware the runtime doesn't emulate.** The CIC-6105 anti-piracy checks and
  the 64DD probes read hardware registers and IPL3 leftovers through uncached
  addresses; they are stubbed or replaced (there's never a 64DD). The anti-piracy
  check on the bars in Ganon's Castle (`Bg_Zg`) is patched to load the value
  IPL3 would have left, so the check still passes.
- **Recompiler details.** OoT's audio microcode is laid out from the start of
  IMEM, unlike SM64's. Three hand-written asm functions get their real sizes
  (their ELF sizes include the data table after them), and a load into `$zero`
  is patched to a `nop` because N64Recomp can't emit it.
- Static functions aren't in the decomp ELF's symbol table, so
  `tools/mdebug_static_funcs.py` reads them from its `.mdebug` section (OoT
  has only a few).

## License

The decompilation in `decomp/` comes from
[zeldaret/oot](https://github.com/zeldaret/oot), which does not ship a license
file of its own; some of its bundled tools carry their own licenses. Each
submodule is under its own license.
