#ifndef OOT_PLATFORM_H
#define OOT_PLATFORM_H

// Host-side services the runtime calls back into: audio output and input.

#include <cstddef>
#include <cstdint>

#include "recomp.h"
#include "ultramodern/input.hpp"

union SDL_Event;

namespace oot::audio {
    bool init();
    void queue_samples(int16_t* samples, size_t sample_count);
    size_t get_frames_remaining();
    void set_frequency(uint32_t freq);
}

namespace oot::input {
    // Main thread: feed SDL events (controller hotplug).
    void handle_event(const SDL_Event& event);

    void poll();
    bool get_input(int controller_num, uint16_t* buttons, float* x, float* y);
    void set_rumble(int controller_num, bool rumble);
    ultramodern::input::connected_device_info_t get_connected_device_info(int controller_num);
}

namespace oot {
    void register_overlays();
    // GameEntry::on_init_callback: register code sections at their real addresses.
    void load_code_sections(uint8_t* rdram, recomp_context* ctx);
}

#endif
