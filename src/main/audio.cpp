// Audio output: the game's AI samples are resampled with SDL_AudioStream and
// queued on an SDL audio device.

#include <cstdio>
#include <mutex>
#include <vector>

#include <SDL2/SDL.h>

#include "oot_platform.h"

namespace {
    constexpr int channels = 2;
    constexpr int output_rate = 48000;
    // Drop incoming audio if more than this much is already queued, so latency can't build up.
    constexpr uint32_t max_queued_ms = 100;

    SDL_AudioDeviceID device = 0;
    SDL_AudioStream* stream = nullptr;
    uint32_t input_rate = 32000;
    std::mutex stream_mutex;

    void recreate_stream() {
        if (stream != nullptr) {
            SDL_FreeAudioStream(stream);
        }
        stream = SDL_NewAudioStream(AUDIO_S16SYS, channels, input_rate, AUDIO_S16SYS, channels, output_rate);
        if (stream == nullptr) {
            fprintf(stderr, "Failed to create audio stream: %s\n", SDL_GetError());
        }
    }

    uint32_t queued_ms() {
        return SDL_GetQueuedAudioSize(device) / (channels * sizeof(int16_t)) * 1000 / output_rate;
    }
}

bool oot::audio::init() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        fprintf(stderr, "Failed to initialise SDL audio: %s\n", SDL_GetError());
        return false;
    }

    SDL_AudioSpec desired{};
    desired.freq = output_rate;
    desired.format = AUDIO_S16SYS;
    desired.channels = channels;
    desired.samples = 0x100; // Small device buffer to keep latency low.

    device = SDL_OpenAudioDevice(nullptr, 0, &desired, nullptr, 0);
    if (device == 0) {
        fprintf(stderr, "Failed to open audio device: %s\n", SDL_GetError());
        return false;
    }

    std::lock_guard lock{ stream_mutex };
    recreate_stream();
    SDL_PauseAudioDevice(device, 0);
    return true;
}

void oot::audio::queue_samples(int16_t* samples, size_t sample_count) {
    if (device == 0) {
        return;
    }

    // The RDRAM word byteswap leaves each stereo pair as (R, L): swap back.
    thread_local std::vector<int16_t> swapped;
    swapped.resize(sample_count);
    for (size_t i = 0; i + 1 < sample_count; i += 2) {
        swapped[i + 0] = samples[i + 1];
        swapped[i + 1] = samples[i + 0];
    }

    thread_local std::vector<uint8_t> converted;
    std::lock_guard lock{ stream_mutex };
    if (stream == nullptr) {
        return;
    }
    SDL_AudioStreamPut(stream, swapped.data(), int(sample_count * sizeof(int16_t)));
    int available = SDL_AudioStreamAvailable(stream);
    if (available <= 0) {
        return;
    }
    converted.resize(size_t(available));
    int got = SDL_AudioStreamGet(stream, converted.data(), available);
    if (got > 0 && queued_ms() < max_queued_ms) {
        SDL_QueueAudio(device, converted.data(), uint32_t(got));
    }
}

// Frames still to be played, in the game's sample rate. Reported one VI short
// so the game always generates a little ahead, which avoids underruns.
size_t oot::audio::get_frames_remaining() {
    if (device == 0) {
        return 0;
    }
    uint64_t queued_frames = SDL_GetQueuedAudioSize(device) / (channels * sizeof(int16_t));
    uint64_t frames = queued_frames * input_rate / output_rate;
    uint64_t frames_per_vi = input_rate / 60;
    return frames > frames_per_vi ? size_t(frames - frames_per_vi) : 0;
}

void oot::audio::set_frequency(uint32_t freq) {
    std::lock_guard lock{ stream_mutex };
    input_rate = freq;
    recreate_stream();
}
