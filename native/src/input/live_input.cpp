#include "input/live_input.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "input/pad_state.h"
#include "platform/log.h"

namespace {

// Menus only: the stick counts as a d-pad direction past half deflection, a trigger as
// L2/R2 past half travel.
constexpr float kStickThreshold = 0.5f;
constexpr int kTriggerThreshold = 16384;  // half of SDL's 0..32767 trigger range

// The stick of a PC pad does not reach the corners of the DualShock 2 range, so it is scaled up (the default of PCSX2).
constexpr float kStickScale = 1.33f;

// SDL axis value -> DualShock 2 stick byte (0x7F = centre).
uint8_t stick_byte(Sint16 v) {
    const float f = std::min(std::fabs(v / 32767.0f) * kStickScale, 1.0f);
    const int m = static_cast<int>(f * 255.0f);
    return static_cast<uint8_t>(v > 0 && m > 0 ? 127 + (m + 1) / 2 : 127 - m / 2);
}

uint8_t trigger_byte(Sint16 v) { return static_cast<uint8_t>(std::clamp(v, Sint16{0}, Sint16{32767}) * 255 / 32767); }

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
        set_vibration(0);
        SDL_CloseGamepad(gamepad_);
        gamepad_ = nullptr;
    }
    if (gamepad2_) {
        set_vibration_second(0);
        SDL_CloseGamepad(gamepad2_);
        gamepad2_ = nullptr;
    }
    if (gamepad_subsystem_) {
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        gamepad_subsystem_ = false;
    }
}

void LiveInput::open_first_available() {
    if (gamepad_ && gamepad2_) return;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (!ids) return;
    for (int i = 0; i < count; ++i) {
        if (gamepad_ && SDL_GetGamepadID(gamepad_) == ids[i]) continue;
        if (gamepad2_ && SDL_GetGamepadID(gamepad2_) == ids[i]) continue;
        SDL_Gamepad*& slot = !gamepad_ ? gamepad_ : gamepad2_;
        if (slot) break;
        slot = SDL_OpenGamepad(ids[i]);
        if (!slot) continue;
        const char* name = SDL_GetGamepadName(slot);
        log_info("input: gamepad \"%s\" connected (player %d)", name ? name : "unnamed", &slot == &gamepad_ ? 1 : 2);
    }
    SDL_free(ids);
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
            std::swap(gamepad_, gamepad2_);  // the other pad takes the first place
            open_first_available();
        } else if (gamepad2_ && SDL_GetGamepadID(gamepad2_) == event.gdevice.which) {
            log_info("input: gamepad of player 2 removed");
            SDL_CloseGamepad(gamepad2_);
            gamepad2_ = nullptr;
            open_first_available();
        }
    }
}

void LiveInput::set_vibration(uint8_t large) { drive_motor(gamepad_, motor_, large); }
void LiveInput::set_vibration_second(uint8_t large) { drive_motor(gamepad2_, motor2_, large); }

void LiveInput::drive_motor(SDL_Gamepad* gamepad, Motor& motor, uint8_t large) {
    constexpr int kRefreshTicks = 15;       // a constant value is sent again before kDurationMs ends
    constexpr Uint32 kDurationMs = 500;
    if (!gamepad) {
        motor.value = 0;
        return;
    }
    if (large == motor.value && (large == 0 || ++motor.age < kRefreshTicks)) return;
    motor.value = large;
    motor.age = 0;
    SDL_RumbleGamepad(gamepad, static_cast<Uint16>(large * 257), 0, large ? kDurationMs : 0);
}

PadInput LiveInput::sample() const {
    constexpr uint16_t kDpad = pad::kUp | pad::kDown | pad::kLeft | pad::kRight;
    PadInput out;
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
        on(k[SDL_SCANCODE_RETURN] && !k[SDL_SCANCODE_LALT] && !k[SDL_SCANCODE_RALT], pad::kStart);   // Alt+Enter: fullscreen
        on(k[SDL_SCANCODE_BACKSPACE], pad::kSelect);
        on(k[SDL_SCANCODE_Z], pad::kCross);
        on(k[SDL_SCANCODE_X], pad::kCircle);
        on(k[SDL_SCANCODE_A], pad::kSquare);
        on(k[SDL_SCANCODE_S], pad::kTriangle);
        on(k[SDL_SCANCODE_Q], pad::kL1);
        on(k[SDL_SCANCODE_W], pad::kR1);
        on(k[SDL_SCANCODE_1], pad::kL2);
        on(k[SDL_SCANCODE_2], pad::kR2);
        on(k[SDL_SCANCODE_C], pad::kR3);
    }
    out.dpad = m & kDpad;
    if (m & pad::kL2) out.l2 = 0xFF;
    if (m & pad::kR2) out.r2 = 0xFF;

    if (gamepad_) read_gamepad(gamepad_, out, m);
    out.pressed = m;
    return out;
}

PadInput LiveInput::sample_second() const {
    PadInput out;
    uint16_t m = 0;
    if (gamepad2_) read_gamepad(gamepad2_, out, m);
    out.pressed = m;
    return out;
}

// Gamepad (SDL's layout: south/east/west/north are the bottom/right/left/top face buttons).
void LiveInput::read_gamepad(SDL_Gamepad* gamepad, PadInput& out, uint16_t& m) {
    auto on = [&m](bool down, uint16_t bit) {
        if (down) m |= bit;
    };
    auto btn = [gamepad](SDL_GamepadButton b) { return SDL_GetGamepadButton(gamepad, b); };
    auto axis = [gamepad](SDL_GamepadAxis a) { return SDL_GetGamepadAxis(gamepad, a); };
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
    on(btn(SDL_GAMEPAD_BUTTON_LEFT_STICK), pad::kL3);
    on(btn(SDL_GAMEPAD_BUTTON_RIGHT_STICK), pad::kR3);
    on(btn(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), pad::kL1);
    on(btn(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER), pad::kR1);
    on(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > kTriggerThreshold, pad::kL2);
    on(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > kTriggerThreshold, pad::kR2);

    if (btn(SDL_GAMEPAD_BUTTON_DPAD_LEFT)) out.dpad |= pad::kLeft;
    if (btn(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) out.dpad |= pad::kRight;
    out.lx = stick_byte(axis(SDL_GAMEPAD_AXIS_LEFTX));
    out.rx = stick_byte(axis(SDL_GAMEPAD_AXIS_RIGHTX));
    out.ry = stick_byte(axis(SDL_GAMEPAD_AXIS_RIGHTY));
    out.l2 = std::max(out.l2, trigger_byte(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER)));
    out.r2 = std::max(out.r2, trigger_byte(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)));
}
