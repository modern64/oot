// Controller input: SDL game controllers and the keyboard, mapped onto an
// N64 controller in port 1.
//
// SDL state is updated by the event pump on the main thread
// (oot::input::handle_event); the game thread only reads it.

#include <cmath>
#include <mutex>
#include <vector>

#include <SDL2/SDL.h>

#include "ultramodern/input.hpp"
#include "oot_platform.h"

namespace {
    // N64 controller button bits (libultra cont.h).
    enum N64Button : uint16_t {
        CONT_A = 0x8000,
        CONT_B = 0x4000,
        CONT_G = 0x2000, // Z trigger
        CONT_START = 0x1000,
        CONT_UP = 0x0800,
        CONT_DOWN = 0x0400,
        CONT_LEFT = 0x0200,
        CONT_RIGHT = 0x0100,
        CONT_L = 0x0020,
        CONT_R = 0x0010,
        CONT_E = 0x0008, // C-up
        CONT_D = 0x0004, // C-down
        CONT_C = 0x0002, // C-left
        CONT_F = 0x0001, // C-right
    };

    constexpr float stick_deadzone = 0.15f;
    constexpr float trigger_threshold = 0.5f;
    constexpr float c_button_threshold = 0.5f;

    std::mutex controllers_mutex;
    std::vector<SDL_GameController*> controllers;

    float axis(SDL_GameController* pad, SDL_GameControllerAxis a) {
        return SDL_GameControllerGetAxis(pad, a) / 32767.0f;
    }

    bool button(SDL_GameController* pad, SDL_GameControllerButton b) {
        return SDL_GameControllerGetButton(pad, b) != 0;
    }

    void read_controller(SDL_GameController* pad, uint16_t& buttons, float& x, float& y) {
        // Face buttons follow the N64 layout: A bottom, B left.
        if (button(pad, SDL_CONTROLLER_BUTTON_A)) buttons |= CONT_A;
        if (button(pad, SDL_CONTROLLER_BUTTON_X)) buttons |= CONT_B;
        if (button(pad, SDL_CONTROLLER_BUTTON_B)) buttons |= CONT_B;
        if (button(pad, SDL_CONTROLLER_BUTTON_START)) buttons |= CONT_START;
        if (button(pad, SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) buttons |= CONT_L;
        if (button(pad, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) buttons |= CONT_R;
        if (button(pad, SDL_CONTROLLER_BUTTON_DPAD_UP)) buttons |= CONT_UP;
        if (button(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) buttons |= CONT_DOWN;
        if (button(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) buttons |= CONT_LEFT;
        if (button(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) buttons |= CONT_RIGHT;
        if (axis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > trigger_threshold) buttons |= CONT_G;
        if (axis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > trigger_threshold) buttons |= CONT_R;

        // Right stick drives the C buttons.
        float cx = axis(pad, SDL_CONTROLLER_AXIS_RIGHTX);
        float cy = axis(pad, SDL_CONTROLLER_AXIS_RIGHTY);
        if (cx < -c_button_threshold) buttons |= CONT_C;
        if (cx > c_button_threshold) buttons |= CONT_F;
        if (cy < -c_button_threshold) buttons |= CONT_E;
        if (cy > c_button_threshold) buttons |= CONT_D;

        float lx = axis(pad, SDL_CONTROLLER_AXIS_LEFTX);
        float ly = -axis(pad, SDL_CONTROLLER_AXIS_LEFTY); // SDL's Y axis points down.
        if (std::hypot(lx, ly) > stick_deadzone && std::hypot(lx, ly) > std::hypot(x, y)) {
            x = lx;
            y = ly;
        }
    }

    void read_keyboard(uint16_t& buttons, float& x, float& y) {
        const Uint8* keys = SDL_GetKeyboardState(nullptr);
        auto down = [&](SDL_Scancode s) { return keys[s] != 0; };

        if (down(SDL_SCANCODE_X) || down(SDL_SCANCODE_SPACE)) buttons |= CONT_A;
        if (down(SDL_SCANCODE_C) || down(SDL_SCANCODE_LCTRL)) buttons |= CONT_B;
        if (down(SDL_SCANCODE_Z) || down(SDL_SCANCODE_LSHIFT)) buttons |= CONT_G;
        if (down(SDL_SCANCODE_RETURN)) buttons |= CONT_START;
        if (down(SDL_SCANCODE_Q)) buttons |= CONT_L;
        if (down(SDL_SCANCODE_E)) buttons |= CONT_R;
        if (down(SDL_SCANCODE_I)) buttons |= CONT_E;
        if (down(SDL_SCANCODE_K)) buttons |= CONT_D;
        if (down(SDL_SCANCODE_J)) buttons |= CONT_C;
        if (down(SDL_SCANCODE_L)) buttons |= CONT_F;

        float kx = 0.0f, ky = 0.0f;
        if (down(SDL_SCANCODE_A) || down(SDL_SCANCODE_LEFT)) kx -= 1.0f;
        if (down(SDL_SCANCODE_D) || down(SDL_SCANCODE_RIGHT)) kx += 1.0f;
        if (down(SDL_SCANCODE_W) || down(SDL_SCANCODE_UP)) ky += 1.0f;
        if (down(SDL_SCANCODE_S) || down(SDL_SCANCODE_DOWN)) ky -= 1.0f;
        if (kx != 0.0f || ky != 0.0f) {
            float len = std::hypot(kx, ky);
            x = kx / len;
            y = ky / len;
        }
    }
}

void oot::input::handle_event(const SDL_Event& event) {
    std::lock_guard lock{ controllers_mutex };
    switch (event.type) {
        case SDL_CONTROLLERDEVICEADDED:
            if (SDL_GameController* pad = SDL_GameControllerOpen(event.cdevice.which)) {
                controllers.push_back(pad);
            }
            break;
        case SDL_CONTROLLERDEVICEREMOVED: {
            SDL_GameController* pad = SDL_GameControllerFromInstanceID(event.cdevice.which);
            if (pad != nullptr) {
                std::erase(controllers, pad);
                SDL_GameControllerClose(pad);
            }
            break;
        }
    }
}

void oot::input::poll() {
    // State is kept current by the main-thread event pump.
}

bool oot::input::get_input(int controller_num, uint16_t* buttons, float* x, float* y) {
    if (controller_num != 0) {
        return false;
    }

    uint16_t b = 0;
    float sx = 0.0f, sy = 0.0f;
    read_keyboard(b, sx, sy);
    {
        std::lock_guard lock{ controllers_mutex };
        for (SDL_GameController* pad : controllers) {
            read_controller(pad, b, sx, sy);
        }
    }

    *buttons = b;
    *x = sx;
    *y = sy;
    return true;
}

void oot::input::set_rumble(int controller_num, bool rumble) {
    if (controller_num != 0) {
        return;
    }
    std::lock_guard lock{ controllers_mutex };
    for (SDL_GameController* pad : controllers) {
        SDL_GameControllerRumble(pad, rumble ? 0xFFFF : 0, rumble ? 0xFFFF : 0, rumble ? 1000 : 0);
    }
}

ultramodern::input::connected_device_info_t oot::input::get_connected_device_info(int controller_num) {
    if (controller_num == 0) {
        // The US release has no Rumble Pak support.
        return { ultramodern::input::Device::Controller, ultramodern::input::Pak::None };
    }
    return { ultramodern::input::Device::None, ultramodern::input::Pak::None };
}
