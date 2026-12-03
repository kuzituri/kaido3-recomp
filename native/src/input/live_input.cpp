#include "input/live_input.h"

#include "input/pad_state.h"
#include "platform/log.h"

namespace {

// Stick and trigger thresholds: the stick counts as a d-pad direction past half deflection, a trigger as
// L2/R2 past half travel.
constexpr float kStickThreshold = 0.5f;
constexpr int kTriggerThreshold = 16384;  // half of SDL's 0..32767 trigger range

}  // namespace

LiveInput::~LiveInput() { shutdown(); }

void LiveInput::init() {
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        log_error("input: gamepad subsystem unavailable (%s); keyboard only", SDL_GetError());
        return;
    }
    gamepad_subsystem_ = true;
    open_first_available();
}

void LiveInput::shutdown() {
    if (gamepad_) {
        SDL_CloseGamepad(gamepad_);
        gamepad_ = nullptr;
    }
    if (gamepad_subsystem_) {
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        gamepad_subsystem_ = false;
    }
}

void LiveInput::open_first_available() {
    if (gamepad_) return;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (ids) {
        for (int i = 0; i < count && !gamepad_; ++i) gamepad_ = SDL_OpenGamepad(ids[i]);
        SDL_free(ids);
    }
    if (gamepad_) {
        const char* name = SDL_GetGamepadName(gamepad_);
        log_info("input: gamepad \"%s\" connected", name ? name : "unnamed");
    }
}

void LiveInput::handle_event(const SDL_Event& event) {
    if (!gamepad_subsystem_) return;
    if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
        open_first_available();
    } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
        if (gamepad_ && SDL_GetGamepadID(gamepad_) == event.gdevice.which) {
            log_info("input: gamepad removed");
            SDL_CloseGamepad(gamepad_);
            gamepad_ = nullptr;
            open_first_available();  // another pad may still be connected
        }
    }
}

uint16_t LiveInput::sample() const {
    uint16_t m = 0;
    auto on = [&m](bool down, uint16_t bit) {
        if (down) m |= bit;
    };

    // Keyboard. Scancodes, so the keys sit in the same place on any layout.
    const bool* k = SDL_GetKeyboardState(nullptr);
    if (k) {
        on(k[SDL_SCANCODE_UP], pad::kUp);
        on(k[SDL_SCANCODE_DOWN], pad::kDown);
        on(k[SDL_SCANCODE_LEFT], pad::kLeft);
        on(k[SDL_SCANCODE_RIGHT], pad::kRight);
        on(k[SDL_SCANCODE_RETURN], pad::kStart);
        on(k[SDL_SCANCODE_BACKSPACE], pad::kSelect);
        on(k[SDL_SCANCODE_Z], pad::kCross);
        on(k[SDL_SCANCODE_X], pad::kCircle);
        on(k[SDL_SCANCODE_A], pad::kSquare);
        on(k[SDL_SCANCODE_S], pad::kTriangle);
        on(k[SDL_SCANCODE_Q], pad::kL1);
        on(k[SDL_SCANCODE_W], pad::kR1);
        on(k[SDL_SCANCODE_1], pad::kL2);
        on(k[SDL_SCANCODE_2], pad::kR2);
    }

    // Gamepad (SDL's layout: south/east/west/north are the bottom/right/left/top face buttons).
    if (gamepad_) {
        auto btn = [this](SDL_GamepadButton b) { return SDL_GetGamepadButton(gamepad_, b); };
        auto axis = [this](SDL_GamepadAxis a) { return SDL_GetGamepadAxis(gamepad_, a); };
        const float lx = axis(SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
        const float ly = axis(SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
        on(btn(SDL_GAMEPAD_BUTTON_DPAD_UP) || ly < -kStickThreshold, pad::kUp);
        on(btn(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || ly > kStickThreshold, pad::kDown);
        on(btn(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || lx < -kStickThreshold, pad::kLeft);
        on(btn(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || lx > kStickThreshold, pad::kRight);
        on(btn(SDL_GAMEPAD_BUTTON_SOUTH), pad::kCross);
        on(btn(SDL_GAMEPAD_BUTTON_EAST), pad::kCircle);
        on(btn(SDL_GAMEPAD_BUTTON_WEST), pad::kSquare);
        on(btn(SDL_GAMEPAD_BUTTON_NORTH), pad::kTriangle);
        on(btn(SDL_GAMEPAD_BUTTON_START), pad::kStart);
        on(btn(SDL_GAMEPAD_BUTTON_BACK), pad::kSelect);
        on(btn(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), pad::kL1);
        on(btn(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER), pad::kR1);
        on(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > kTriggerThreshold, pad::kL2);
        on(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > kTriggerThreshold, pad::kR2);
    }
    return m;
}
