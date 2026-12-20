// The European (PAL) releases at 60 Hz.
//
// The PAL releases only support 50 Hz, and the runtime always runs at 60 (it
// times the VI interrupts as an NTSC console would). The config hooks two
// places in those releases (tools/version_config.py) so that they run as the
// NTSC releases do, at the same speed; a PAL60 console would show them like
// this. The NTSC releases don't get the hooks.

#include <cstdint>

#include "recomp.h"

namespace {
    constexpr uint32_t vi_mode_size = 0x4C;         // sizeof(OSViMode)
    constexpr uint8_t os_vi_ntsc_lan1 = 2;          // OS_VI_NTSC_LAN1
    constexpr uint32_t one_f32 = 0x3F800000;        // 1.0f
    constexpr uint32_t refresh_rate_ntsc = 60;      // REFRESH_RATE_NTSC
    constexpr uint32_t ntsc_tempo_factor = 0x4185B439; // 1000 * REFRESH_RATE_DEVIATION_NTSC / 60, as an f32
}

// Video. decomp/src/boot/idle.c gives the PAL releases the 288-line PAL video
// mode and a 0.833 vertical scale, which fits their 320x240 picture into it;
// RT64 would show that picture in only part of the screen. Hooked at the start
// of ViConfig_UpdateVi() (decomp/src/boot/viconfig.c), through which the game
// (re)applies its video settings: use the NTSC mode the other releases use.
// Addresses: OSViMode gViConfigMode, u8 gViConfigModeType, f32 gViConfigYScale,
// OSViMode osViModeNtscLan1.
extern "C" void oot_use_ntsc_vi_mode(uint8_t* rdram, uint32_t mode, uint32_t mode_type, uint32_t y_scale,
                                     uint32_t ntsc_mode) {
    const gpr mode_addr = gpr(int32_t(mode));
    const gpr mode_type_addr = gpr(int32_t(mode_type));
    const gpr y_scale_addr = gpr(int32_t(y_scale));
    const gpr ntsc_addr = gpr(int32_t(ntsc_mode));
    // Both are word aligned, so whole words keep RDRAM's byte order.
    for (uint32_t offset = 0; offset < vi_mode_size; offset += 4) {
        MEM_W(offset, mode_addr) = MEM_W(offset, ntsc_addr);
    }
    MEM_B(0, mode_type_addr) = os_vi_ntsc_lan1;
    MEM_W(0, y_scale_addr) = one_f32;
}

// Audio. AudioLoad_Init() (decomp/src/audio/internal/load.c) sizes audio
// frames, and times music, for 50 frames a second. At 60 the game would make
// 20% more sound than plays, and the output would drop what doesn't fit.
// Hooked just after it sets them, before anything uses them: use the NTSC
// values. Addresses: s32 gAudioCtx.refreshRate, f32
// gAudioCtx.maxTempoTvTypeFactors.
extern "C" void oot_use_ntsc_audio_rate(uint8_t* rdram, uint32_t refresh_rate, uint32_t tempo_factor) {
    const gpr refresh_rate_addr = gpr(int32_t(refresh_rate));
    const gpr tempo_factor_addr = gpr(int32_t(tempo_factor));
    MEM_W(0, refresh_rate_addr) = refresh_rate_ntsc;
    MEM_W(0, tempo_factor_addr) = ntsc_tempo_factor;
}
