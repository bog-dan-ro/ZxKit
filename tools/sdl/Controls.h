// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <memory>
#include <unordered_map>

namespace zxkit::sdlui {

enum Control : uint8_t {
    Right = 0x01,
    Left = 0x02,
    Down = 0x04,
    Up = 0x08,
    Accept = 0x10,
    Back = 0x20,
    MenuButton = 0x40,
    Extra = 0x80
};
inline constexpr uint8_t directions = Right | Left | Up | Down;

class Controls
{
public:
    struct Press
    {
        uint8_t buttons = 0;
        bool rawJoystick = false;
        bool changed = false;
    };

    Press update(const SDL_Event &event);
    uint8_t held() const;
    void blockHeld();

private:
    struct Device
    {
        std::unique_ptr<SDL_Gamepad, decltype(&SDL_CloseGamepad)> gamepad{ nullptr,
                                                                           SDL_CloseGamepad };
        std::unique_ptr<SDL_Joystick, decltype(&SDL_CloseJoystick)> joystick{ nullptr,
                                                                              SDL_CloseJoystick };
        uint8_t buttons = 0;
        uint8_t axes = 0;
        uint8_t hat = 0;
        uint8_t blocked = 0;
        uint8_t state() const
        {
            return buttons | axes | hat;
        }
        uint8_t active() const
        {
            return state() & ~blocked;
        }
    };

    void add(SDL_JoystickID id);
    std::unordered_map<SDL_JoystickID, Device> m_devices;
};

} // namespace zxkit::sdlui
