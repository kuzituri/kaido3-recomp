#pragma once
// Live keyboard and gamepad input (used when --input-script is not given). Mapping: native/docs/DESIGN.md.
#include <SDL3/SDL.h>

#include <cstdint>

#include "input/pad_state.h"

class LiveInput {
public:
    ~LiveInput();

    // Opens the gamepad subsystem and the first two connected gamepads. Missing gamepads are not an error.
    void init();
    void shutdown();

    // Feeds SDL_EVENT_GAMEPAD_ADDED / SDL_EVENT_GAMEPAD_REMOVED (hotplug). Other events are ignored.
    void handle_event(const SDL_Event& event);

    // Pad state from the keyboard and the active gamepad, sampled now.
    PadInput sample() const;
    // Pad state of the second gamepad (the second player of VS BATTLE).
    PadInput sample_second() const;
    bool second_connected() const { return gamepad2_ != nullptr; }

    // Large motor of the active gamepad, 0 (off) .. 255. Called once per logic tick; the motor stops by itself when the calls stop.
    void set_vibration(uint8_t large);
    void set_vibration_second(uint8_t large);

private:
    struct Motor {
        uint8_t value = 0;       // last value sent to the pad
        int age = 0;             // ticks since then
    };
    void open_first_available();
    static void drive_motor(SDL_Gamepad* gamepad, Motor& motor, uint8_t large);
    static void read_gamepad(SDL_Gamepad* gamepad, PadInput& out, uint16_t& mask);

    SDL_Gamepad* gamepad_ = nullptr;
    SDL_Gamepad* gamepad2_ = nullptr;
    bool gamepad_subsystem_ = false;
    Motor motor_, motor2_;
};
