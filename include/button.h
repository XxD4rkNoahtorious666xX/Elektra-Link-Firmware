#pragma once
#include <stdint.h>

enum class ButtonMode { Press, Hold, Both, Momentary };
enum class ButtonEvent { None, Press, Short, Hold, Release };

// Pure state machine: no Arduino dependency. Time differences are rollover-safe.
class Button {
    bool raw_ = false, stable_ = false, armed_ = false, held_ = false;
    uint32_t changed_ = 0, pressed_ = 0;
public:
    void reset(bool down, uint32_t now) {
        raw_ = stable_ = down;
        armed_ = !down; // do not trigger a button already down at boot/configuration
        held_ = false;
        changed_ = pressed_ = now;
    }
    bool down() const { return stable_; }

    ButtonEvent update(bool down, uint32_t now, ButtonMode mode,
                       uint32_t debounce, uint32_t hold) {
        if (down != raw_) {
            raw_ = down;
            changed_ = now;
        }
        if (raw_ != stable_ && uint32_t(now - changed_) >= debounce) {
            stable_ = raw_;
            if (stable_) {
                pressed_ = changed_;
                held_ = false;
                if (armed_ && (mode == ButtonMode::Press || mode == ButtonMode::Momentary)) return ButtonEvent::Press;
            } else {
                if (!armed_) {
                    armed_ = true;
                    return ButtonEvent::None;
                }
                if (mode == ButtonMode::Momentary) return ButtonEvent::Release;
                if (mode != ButtonMode::Press && !held_) {
                    // A release that started before the threshold is a short press.
                    if (uint32_t(changed_ - pressed_) >= hold) {
                        held_ = true;
                        return ButtonEvent::Hold;
                    }
                    if (mode == ButtonMode::Both) return ButtonEvent::Short;
                }
            }
        }
        if (armed_ && stable_ && raw_ && !held_ && (mode == ButtonMode::Hold || mode == ButtonMode::Both)
            && uint32_t(now - pressed_) >= hold) {
            held_ = true;
            return ButtonEvent::Hold;
        }
        return ButtonEvent::None;
    }
};
