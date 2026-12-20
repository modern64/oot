// Registers the code sections produced by N64Recomp with the runtime, so it
// can find recompiled functions by address (function pointers, jump tables).

#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "../../RecompiledFuncs/recomp_overlays.inl"

#include "librecomp/overlays.hpp"

#include "oot_platform.h"
#include "oot_symbols.h" // generated: RecompiledFuncs/oot_symbols.h

void oot::register_overlays() {
    recomp::overlays::overlay_section_table_data_t sections{
        .code_sections = section_table,
        .num_code_sections = ARRLEN(section_table),
        .total_num_sections = num_sections,
    };

    recomp::overlays::overlays_by_index_t overlays{
        .table = overlay_sections_by_index,
        .len = ARRLEN(overlay_sections_by_index),
    };

    recomp::overlays::register_overlays(sections, overlays);
}

// The runtime registers the first 1 MiB of ROM at the entrypoint when the game
// starts, as IPL3 loads it. For OoT that covers the entry stub and `boot`.
// `code` and `n64dd` are DMA'd in later at their fixed link addresses (the
// game always loads `n64dd`, to check whether a 64DD is attached), but PI DMA
// never registers code, so register them here. Registering `n64dd` before the
// game loads it is harmless: nothing calls into it before then.
//
// Overlays are registered as the game loads them (src/game/overlays.cpp).
void oot::load_code_sections(uint8_t*, recomp_context*) {
    int found = 0;
    for (const SectionTableEntry& section : section_table) {
        if (section.ram_addr == OOT_SYM__codeSegmentStart || section.ram_addr == OOT_SYM__n64ddSegmentStart) {
            load_overlays(section.rom_addr, int32_t(section.ram_addr), section.size);
            found++;
        }
    }
    if (found != 2) {
        fprintf(stderr, "The code or n64dd segment is missing from the recompiled section table.\n");
        std::exit(EXIT_FAILURE);
    }
}
