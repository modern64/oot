// libultra functions N64Recomp leaves to the runtime (renamed with a _recomp
// suffix) that N64ModernRuntime doesn't provide. None of them matter on PC.

#include <cstdint>

#include "recomp.h"

namespace {
    constexpr uint32_t sp_status_halt = 0x0001; // SP_STATUS_HALT
}

// RSP status register, used by RcpUtils_Reset() / RcpUtils_PrintRegisterStatus()
// (decomp/src/libu64/rcp_utils.c) when the game shuts down or the scheduler
// decides a graphics task has hung. The recompiled RSP has no state to halt,
// so report it as halted and ignore writes.

// u32 __osSpGetStatus(void)
extern "C" void __osSpGetStatus_recomp(uint8_t*, recomp_context* ctx) {
    ctx->r2 = sp_status_halt;
}

// void __osSpSetStatus(u32 value)
extern "C" void __osSpSetStatus_recomp(uint8_t*, recomp_context*) {}

// 64DD disk drive support (libleo, n64dd segment). The game always loads the
// n64dd segment and asks LeoDriveExist() whether a drive is attached; the port
// doesn't support one, so the answer is always no and the rest is unreachable.

// u32 LeoDriveExist(void)
// Ignored in the N64Recomp config: the original reads the PI registers and
// the 64DD's address space.
extern "C" void LeoDriveExist(uint8_t*, recomp_context* ctx) {
    ctx->r2 = 0;
}

// s32 osEPiWriteIo(OSPiHandle* handle, u32 devAddr, u32 data)
extern "C" void osEPiWriteIo_recomp(uint8_t*, recomp_context* ctx) {
    ctx->r2 = 0;
}

// OSPiHandle* osLeoDiskInit(void)
extern "C" void osLeoDiskInit_recomp(uint8_t*, recomp_context* ctx) {
    ctx->r2 = 0;
}
