# Modern64: The Legend of Zelda: Ocarina of Time

A native port of The Legend of Zelda: Ocarina of Time for the **Modern64**
mini console, a Raspberry Pi based N64 "mini" with a frontend for playing
recompiled N64 games. It also builds as a regular desktop PC port.

The game code is statically recompiled from the N64 binary with
[N64Recomp](https://github.com/N64Recomp/N64Recomp). It runs on
[N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime) and is
rendered with [RT64](https://github.com/rt64/rt64). Symbols and function
boundaries come from the [OoT decompilation](https://github.com/zeldaret/oot).

> **Bring your own ROM.** This repository contains no game assets or ROM data.
> You need a legally obtained copy of the N64 cartridge version of the game
> (`.z64`).

## Repository layout

| Path                   | What it is                                                          |
| ---------------------- | ------------------------------------------------------------------- |
| `decomp/`              | The OoT decompilation (upstream `zeldaret/oot`, history kept). Builds the ELF that drives recompilation. |
| `lib/N64ModernRuntime` | Submodule: runtime for recompiled code (`librecomp`, `ultramodern`). |
| `lib/N64ModernRuntime/N64Recomp` | Nested submodule: the recompiler (`N64Recomp`, `RSPRecomp`). Pinned by the runtime so generated code always matches it. |
| `lib/rt64`             | Submodule: RT64 renderer.                                            |

Port sources, the recompiler config and build files will be added at the top
level as the port takes shape.

## Getting started

```sh
git clone --recursive https://github.com/modern64/oot.git
# or, in an existing clone:
git submodule update --init --recursive
```

### Building the decomp

See [`decomp/README.md`](decomp/README.md). In short, for version `<v>` (e.g.
`ntsc-1.0`), put your ROM at `decomp/baseroms/<v>/baserom.z64`, then from
`decomp/` run:

```sh
make setup VERSION=<v>
make VERSION=<v>      # add REGION=US for a US NTSC ROM
```

You need a MIPS binutils toolchain (`mips64-elf-`, `mips-linux-gnu-`, ...),
Python 3.10+ and a host C compiler. `make setup` downloads the recompiled IDO
compilers and Python packages, and extracts assets from your ROM into
`decomp/extracted/` (never committed).

## License

The decompilation in `decomp/` comes from
[zeldaret/oot](https://github.com/zeldaret/oot), which does not ship a license
file of its own; some of its bundled tools carry their own licenses. Each
submodule is under its own license.
