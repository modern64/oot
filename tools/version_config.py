#!/usr/bin/env python3
"""Writes the recompiler configs for one ROM version.

Each OoT release is a different binary, so addresses differ between versions.
Instead of keeping a config per version, the parts that depend on addresses are
worked out from the decomp's ELF (and the microcode it extracts from the ROM):

    tools/version_config.py n64recomp ELF BASE_TOML STATIC_FUNCS_TOML OUT_TOML VERSION
        N64Recomp config: BASE_TOML (oot.toml) plus
        - elf_path,
        - the static functions from STATIC_FUNCS_TOML (mdebug_static_funcs.py),
        - function_sizes for hand-written asm whose ELF size runs on into the
          data after it (e.g. KanjiTex_CodepointToOffset and its lookup table),
        - a nop for every load into $zero (N64Recomp would emit `0 = ...`),
        - the Bg_Zg anti-piracy check patched to load the value IPL3 would
          have left in RDRAM,
        - the Overlay_Load hook (src/game/overlays.cpp),
        - for the European (PAL) releases, VERSION pal-*, hooks that make
          them use the 60 Hz NTSC video mode and audio frame rate
          (src/game/pal.cpp).

    tools/version_config.py rsp EXTRACTED_DIR OUT_DIR
        RSPRecomp configs for the audio (aspMain) and JPEG (njpgdspMain)
        microcode, read from the decomp's extracted/<version>/incbin/.

Paths written into the configs are relative to the config file, as N64Recomp
and RSPRecomp expect.
"""

import os
import struct
import sys

SHT_SYMTAB = 2
SHT_NOBITS = 8
SHF_EXECINSTR = 0x4
STT_FUNC = 2

KSEG0 = 0x80000000


def cstr(data, offset):
    return data[offset:data.index(b"\0", offset)].decode("ascii", errors="replace")


class Elf:
    """Just enough of a 32-bit big-endian ELF reader for the decomp's ELF."""

    def __init__(self, path):
        self.data = data = open(path, "rb").read()
        if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 2:
            sys.exit(f"error: {path}: expected a 32-bit big-endian ELF")
        e_shoff, = struct.unpack_from(">I", data, 0x20)
        e_shentsize, e_shnum, e_shstrndx = struct.unpack_from(">HHH", data, 0x2E)
        raw = [struct.unpack_from(">IIIIIIIIII", data, e_shoff + i * e_shentsize) for i in range(e_shnum)]
        shstr = raw[e_shstrndx][4]
        self.sections = [
            dict(index=i, name=cstr(data, shstr + r[0]), type=r[1], flags=r[2], addr=r[3],
                 offset=r[4], size=r[5], link=r[6])
            for i, r in enumerate(raw)
        ]
        self.symbols = []  # (name, value, size, type, section index)
        for sec in self.sections:
            if sec["type"] != SHT_SYMTAB:
                continue
            strtab = self.sections[sec["link"]]["offset"]
            for i in range(sec["size"] // 16):
                st_name, value, size, info, _, shndx = struct.unpack_from(">IIIBBH", data, sec["offset"] + i * 16)
                if st_name:
                    self.symbols.append((cstr(data, strtab + st_name), value, size, info & 0xF, shndx))
        self.by_name = {}
        for sym in self.symbols:
            self.by_name.setdefault(sym[0], sym)

    def code_sections(self):
        return [s for s in self.sections
                if s["flags"] & SHF_EXECINSTR and s["type"] != SHT_NOBITS and s["addr"] >= KSEG0]

    def word(self, section, vram):
        return struct.unpack_from(">I", self.data, section["offset"] + vram - section["addr"])[0]

    def symbol(self, name):
        if name not in self.by_name:
            sys.exit(f"error: symbol {name} not found in the ELF")
        return self.by_name[name]


def functions(elf):
    """Yields (name, vram, size, section) for each function, with sizes cut
    short where an ELF size runs on into the next symbol. The bool says
    whether the size was corrected."""
    code = {s["index"]: s for s in elf.code_sections()}
    starts = {}
    for name, value, size, typ, shndx in elf.symbols:
        if shndx in code:
            starts.setdefault(shndx, set()).add(value)
    sorted_starts = {k: sorted(v) for k, v in starts.items()}
    seen = set()
    for name, value, size, typ, shndx in elf.symbols:
        if typ != STT_FUNC or shndx not in code or size == 0 or (name, value) in seen:
            continue
        seen.add((name, value))
        later = [a for a in sorted_starts[shndx] if value < a < value + size]
        if later:
            yield name, value, later[0] - value, code[shndx], True
        else:
            yield name, value, size, code[shndx], False


def function_words(elf, name):
    """A function's start address and instruction words."""
    _, vram, size, _, shndx = elf.symbol(name)
    section = elf.sections[shndx]
    return vram, [elf.word(section, a) for a in range(vram, vram + size, 4)]


def pal_audio_rate_hook(elf):
    """Where the PAL AudioLoad_Init sets the audio frame rate, and the register
    holding &gAudioCtx there. It ends (decomp/src/audio/internal/load.c):
        li    rT, 50                         # REFRESH_RATE_PAL
        sw    rT, RATE(rB)                   # gAudioCtx.refreshRate
        jal   AudioThread_InitMesgQueues
        swc1  fT, RATE-4(rB)                 # gAudioCtx.maxTempoTvTypeFactors
    Returns the address after the delay slot, rB and RATE."""
    vram, words = function_words(elf, "AudioLoad_Init")
    target = elf.symbol("AudioThread_InitMesgQueues")[1]
    for i in range(2, len(words) - 2):
        li, sw, jal, swc1 = words[i - 2:i + 2]
        rt, rb, rate = (li >> 16) & 0x1F, (sw >> 21) & 0x1F, sw & 0xFFFF
        if li >> 21 == 0x09 << 5 and li & 0xFFFF == 50 \
                and sw >> 26 == 0x2B and (sw >> 16) & 0x1F == rt \
                and jal >> 26 == 0x03 and (jal & 0x3FFFFFF) << 2 == target & 0x0FFFFFFF \
                and swc1 >> 26 == 0x39 and (swc1 >> 21) & 0x1F == rb and swc1 & 0xFFFF == rate - 4:
            return vram + 4 * (i + 2), rb, rate
    sys.exit("error: the PAL audio frame rate setup in AudioLoad_Init wasn't found")


def n64recomp_skipped_funcs():
    """Functions N64Recomp never recompiles (libultra internals it ignores or
    the runtime reimplements), read from its source. It refuses patches for
    them."""
    path = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                        "lib", "N64ModernRuntime", "N64Recomp", "src", "symbol_lists.cpp")
    names, inside = set(), False
    for line in open(path):
        if line.startswith("const std::unordered_set<std::string> N64Recomp::"):
            inside = "::reimplemented_funcs" in line or "::ignored_funcs" in line
        elif inside:
            stripped = line.strip()
            if stripped.startswith("};"):
                inside = False
            elif stripped.startswith('"'):
                names.add(stripped.split('"')[1])
    if not names:
        sys.exit(f"error: no function lists found in {path}")
    return names


# Loads (lb, lh, lwl, lw, lbu, lhu, lwr, lwu, ld). One into $zero does nothing.
LOAD_OPCODES = {0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x37}


def n64recomp_config(elf_path, base_toml, static_funcs_toml, out_toml, version):
    elf = Elf(elf_path)
    out_dir = os.path.dirname(os.path.abspath(out_toml))

    skipped = n64recomp_skipped_funcs()
    sizes, zero_loads = [], []
    for name, vram, size, section, corrected in functions(elf):
        if name in skipped:
            continue
        if corrected:
            sizes.append((name, size))
        for addr in range(vram, vram + size, 4):
            word = elf.word(section, addr)
            if word >> 26 in LOAD_OPCODES and (word >> 16) & 0x1F == 0:
                zero_loads.append((name, addr))

    # Bg_Zg (the bars in Ganon's Castle) only opens if a word IPL3 leaves at
    # RDRAM 0x2E8 matches, read through KSEG1:
    #   lui rA, 0xA000 ; lw rB, 0x2E8(rA)  ->  lui rB, 0xC86E ; ori rB, rB, 0x2000
    bg_zg = "func_808C0CD4"
    vram, words = function_words(elf, bg_zg)
    bg_zg_patch = None
    for i in range(len(words) - 1):
        lui, lw = words[i], words[i + 1]
        if lui >> 26 == 0x0F and lui & 0xFFFF == 0xA000 and lw >> 26 == 0x23 \
                and (lw >> 21) & 0x1F == (lui >> 16) & 0x1F and lw & 0xFFFF == 0x02E8:
            rb = (lw >> 16) & 0x1F
            bg_zg_patch = [(vram + 4 * i, 0x3C000000 | rb << 16 | 0xC86E),
                           (vram + 4 * i + 4, 0x34000000 | rb << 21 | rb << 16 | 0x2000)]
            break
    if bg_zg_patch is None:
        sys.exit(f"error: the anti-piracy check in {bg_zg} wasn't found")

    overlay_load = elf.symbol("Overlay_Load")[1]

    lines = []
    lines.append("# Generated by tools/version_config.py: version-specific parts.")
    lines.append(f'elf_path = "{os.path.relpath(os.path.abspath(elf_path), out_dir)}"')
    lines.append("")
    lines.extend(open(static_funcs_toml).read().rstrip().splitlines())
    lines.append("")
    lines.append("# Hand-written asm whose ELF size runs on into the data after it.")
    lines.append("function_sizes = [")
    for name, size in sizes:
        lines.append(f'    {{ name = "{name}", size = 0x{size:X} }},')
    lines.append("]")
    generated_input = "\n".join(lines) + "\n\n"

    patches = []
    patches.append("# Generated by tools/version_config.py: version-specific patches.")
    patches.append("")
    for name, addr in zero_loads:
        patches.append("# A load into $zero (N64Recomp would emit `0 = ...`): nop.")
        patches.append("[[patches.instruction]]")
        patches.append(f'func = "{name}"')
        patches.append(f"vram = 0x{addr:08X}")
        patches.append("value = 0x00000000")
        patches.append("")
    for addr, value in bg_zg_patch:
        patches.append("# Bg_Zg anti-piracy check: load the value IPL3 would have left.")
        patches.append("[[patches.instruction]]")
        patches.append(f'func = "{bg_zg}"')
        patches.append(f"vram = 0x{addr:08X}")
        patches.append(f"value = 0x{value:08X}")
        patches.append("")
    patches.append("# Overlay_Load: register each overlay with the runtime as it's loaded")
    patches.append("# (src/game/overlays.cpp). Runs before the first instruction, while the")
    patches.append("# arguments are still in a0-a3 and on the stack.")
    patches.append("[[patches.hook]]")
    patches.append('func = "Overlay_Load"')
    patches.append(f"before_vram = 0x{overlay_load:08X}")
    patches.append('text = "void oot_on_overlay_load(uint8_t* rdram, recomp_context* ctx); '
                   'oot_on_overlay_load(rdram, ctx);"')
    if version.startswith("pal-"):
        # The PAL releases only support 50 Hz, and the runtime runs at 60:
        # make them run as the NTSC releases do (src/game/pal.cpp).
        args = ", ".join(f"0x{elf.symbol(name)[1]:08X}u" for name in
                         ("gViConfigMode", "gViConfigModeType", "gViConfigYScale", "osViModeNtscLan1"))
        patches.append("")
        patches.append("# PAL: use the NTSC video mode whenever the game (re)applies its video")
        patches.append("# settings (src/game/pal.cpp).")
        patches.append("[[patches.hook]]")
        patches.append('func = "ViConfig_UpdateVi"')
        patches.append(f"before_vram = 0x{elf.symbol('ViConfig_UpdateVi')[1]:08X}")
        patches.append('text = "void oot_use_ntsc_vi_mode(uint8_t* rdram, uint32_t mode, uint32_t mode_type, '
                       f'uint32_t y_scale, uint32_t ntsc_mode); oot_use_ntsc_vi_mode(rdram, {args});"')
        after, rb, rate = pal_audio_rate_hook(elf)
        patches.append("")
        patches.append("# PAL: make audio frames 1/60 s, as in the NTSC releases, once AudioLoad_Init")
        patches.append("# has set them to 1/50 s, before anything uses them (src/game/pal.cpp).")
        patches.append("[[patches.hook]]")
        patches.append('func = "AudioLoad_Init"')
        patches.append(f"before_vram = 0x{after:08X}")
        patches.append('text = "void oot_use_ntsc_audio_rate(uint8_t* rdram, uint32_t refresh_rate, '
                       'uint32_t tempo_factor); oot_use_ntsc_audio_rate(rdram, '
                       f'(uint32_t)(ctx->r{rb} + 0x{rate:X}), (uint32_t)(ctx->r{rb} + 0x{rate - 4:X}));"')
    generated_patches = "\n".join(patches) + "\n"

    base = open(base_toml).read()
    marker = "\n[patches]\n"
    if base.count(marker) != 1:
        sys.exit(f"error: {base_toml} needs exactly one [patches] table")
    head, tail = base.split(marker)
    # Relative paths in the base config are relative to it; rebase them.
    base_dir = os.path.dirname(os.path.abspath(base_toml))
    for key in ("output_func_path", "relocatable_sections_path"):
        for line in head.splitlines():
            if line.startswith(key + " = "):
                path = line.split("=", 1)[1].strip().strip('"')
                rebased = os.path.relpath(os.path.join(base_dir, path), out_dir)
                head = head.replace(line, f'{key} = "{rebased}"')
    with open(out_toml, "w") as f:
        f.write(head.rstrip() + "\n\n" + generated_input + "[patches]\n" + tail.rstrip() + "\n\n" + generated_patches)


def rsp_configs(extracted_dir, out_dir):
    incbin = os.path.join(extracted_dir, "incbin")
    # The recompiled microcode goes to rsp/ in the repository.
    rsp_out = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "rsp")

    def rel(path):
        return os.path.relpath(os.path.abspath(path), os.path.abspath(out_dir))

    # Audio. Its text is laid out from the start of IMEM (unlike SM64's): its
    # subroutine calls and command loop only line up at 0x1000.
    text = os.path.join(incbin, "aspMainText")
    text_size = os.path.getsize(text)
    text_address = 0x1000
    data = open(os.path.join(incbin, "aspMainData"), "rb").read()
    # Command dispatch table at DMEM 0x10: the commands are reached with `jr`,
    # so the recompiler can't find them itself. It ends at the first entry
    # that isn't a code address.
    targets = []
    for offset in range(0x10, len(data), 2):
        target, = struct.unpack_from(">H", data, offset)
        if not text_address <= target < text_address + text_size or target & 3:
            break
        targets.append(target)
    if len(targets) < 16:
        sys.exit(f"error: aspMainData: only {len(targets)} dispatch table entries found")
    lines = [
        "# Generated by tools/version_config.py: OoT's audio microcode.",
        f'rom_file_path = "{rel(text)}"',
        "text_offset = 0x0",
        f"text_size = 0x{text_size:X}",
        f"text_address = 0x0400{text_address:04X}",
        f'output_file_path = "{rel(os.path.join(rsp_out, "aspMain.cpp"))}"',
        'output_function_name = "aspMain"',
        "# Command dispatch table (aspMainData, DMEM 0x10).",
        "extra_indirect_branch_targets = [",
    ]
    for i in range(0, len(targets), 8):
        lines.append("    " + " ".join(f"0x{t:04X}," for t in targets[i:i + 8]))
    lines.append("]")
    with open(os.path.join(out_dir, "aspMain.toml"), "w") as f:
        f.write("\n".join(lines) + "\n")

    # JPEG decoding, for the prerendered backgrounds of some rooms.
    text = os.path.join(incbin, "njpgdspMainText")
    lines = [
        "# Generated by tools/version_config.py: OoT's JPEG decoding microcode.",
        f'rom_file_path = "{rel(text)}"',
        "text_offset = 0x0",
        f"text_size = 0x{os.path.getsize(text):X}",
        "text_address = 0x04001080",
        f'output_file_path = "{rel(os.path.join(rsp_out, "njpgdspMain.cpp"))}"',
        'output_function_name = "njpgdspMain"',
    ]
    with open(os.path.join(out_dir, "njpgdspMain.toml"), "w") as f:
        f.write("\n".join(lines) + "\n")


def main():
    if len(sys.argv) == 7 and sys.argv[1] == "n64recomp":
        n64recomp_config(*sys.argv[2:])
    elif len(sys.argv) == 4 and sys.argv[1] == "rsp":
        rsp_configs(*sys.argv[2:])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
