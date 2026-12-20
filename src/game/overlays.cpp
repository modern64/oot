// Registers overlays with the runtime as the game loads them.
//
// OoT keeps most of its code in overlays: actors, particle effects, game
// states (title, file select, ...), the pause menu, Link himself. The game
// allocates each one wherever it has room and relocates it there, all through
// Overlay_Load() in decomp/src/libu64/load_gc.c. N64Recomp emits relocatable
// code for every overlay section (see oot.ntsc-1.0.us.toml), and the runtime
// needs to know where each one lives:
//   - to point the overlay's own symbol references at its load address, and
//   - to find its functions when they're called through pointers (actor
//     init/update/draw functions, for example).
//
// The config hooks the start of Overlay_Load to call this. Registering before
// the game has DMA'd and relocated the overlay is fine: nothing runs from
// RDRAM, so only the address matters.
//
// Overlays are never unregistered. The game only ever has one copy of an
// overlay loaded, so registering it again at a new address replaces its
// section address, and the functions of whatever overlay is loaded over an
// old one replace its entries in the function map. (The runtime's
// unload_overlays() would also abort on a section that starts right where
// the unloaded range ends.)

#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "recomp.h"
#include "librecomp/overlays.hpp"

// size_t Overlay_Load(uintptr_t vromStart, uintptr_t vromEnd, void* vramStart, void* vramEnd,
//                     void* allocatedRamAddr)
extern "C" void oot_on_overlay_load(uint8_t* rdram, recomp_context* ctx) {
    const uint32_t vrom_start = uint32_t(ctx->r4);
    const uint32_t vrom_end = uint32_t(ctx->r5);
    const int32_t ram_addr = int32_t(MEM_W(0x10, ctx->r29));

    static const bool log = std::getenv("OOT_LOG_OVERLAYS") != nullptr;
    if (log) {
        fprintf(stderr, "[overlay] load vrom %08X-%08X at %08X\n", vrom_start, vrom_end, uint32_t(ram_addr));
    }

    load_overlays(vrom_start, ram_addr, vrom_end - vrom_start);
}
