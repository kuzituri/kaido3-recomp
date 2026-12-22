#pragma once
// Live keyboard and gamepad input (used when --input-script is not given). Mapping: native/docs/DESIGN.md.
#include <SDL3/SDL.h>

#include <cstdint>

#include "input/pad_state.h"

class LiveInput {
public:
    ~LiveInput();

    // Opens the gamepad subsystem and the first connected gamepad. Missing gamepads are not an error.
    void init();
    void shutdown();

    // Feeds SDL_EVENT_GAMEPAD_ADDED / SDL_EVENT_GAMEPAD_REMOVED (hotplug). Other events are ignored.
    void handle_event(const SDL_Event& event);

    // Pad state from the keyboard and the active gamepad, sampled now.
    PadInput sample() const;

    // Large motor of the active gamepad, 0 (off) .. 255. Called once per logic tick; the motor stops by itself when the calls stop.
    void set_vibration(uint8_t large);

private:
    void open_first_available();

    SDL_Gamepad* gamepad_ = nullptr;
    bool gamepad_subsystem_ = false;
    uint8_t vibration_ = 0;      // last value sent to the pad
    int vibration_age_ = 0;      // ticks since then
};
