// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#include "Controls.h"

#include <array>

namespace zxkit::sdlui {
namespace {

uint8_t mappedButton(uint8_t button)
{
    switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return Right;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return Left;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        return Down;
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        return Up;
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return Accept;
    case SDL_GAMEPAD_BUTTON_EAST:
        return Back;
    case SDL_GAMEPAD_BUTTON_START:
        return MenuButton;
    case SDL_GAMEPAD_BUTTON_WEST:
        return Extra;
    default:
        return 0;
    }
}

uint8_t rawButton(uint8_t button)
{
    constexpr std::array<uint8_t, 4> buttons{ Accept, MenuButton, Back, Extra };
    return button < buttons.size() ? buttons[button] : 0;
}

uint8_t hatButtons(uint8_t hat)
{
    uint8_t buttons = 0;
    if (hat & SDL_HAT_RIGHT)
        buttons |= Right;
    if (hat & SDL_HAT_LEFT)
        buttons |= Left;
    if (hat & SDL_HAT_DOWN)
        buttons |= Down;
    if (hat & SDL_HAT_UP)
        buttons |= Up;
    return buttons;
}

void setButton(uint8_t &state, uint8_t button, bool down)
{
    state = down ? state | button : state & ~button;
}

void setAxis(uint8_t &axes, uint8_t axis, int value)
{
    constexpr int engage = 16'000;
    constexpr int release = 11'000;
    const uint8_t negative = axis == 0 ? Left : Up;
    const uint8_t positive = axis == 0 ? Right : Down;
    setButton(axes, negative, value <= -((axes & negative) ? release : engage));
    setButton(axes, positive, value >= ((axes & positive) ? release : engage));
}

} // namespace

void Controls::add(SDL_JoystickID id)
{
    const bool mapped = SDL_IsGamepad(id);
    if (auto device = m_devices.find(id); device != m_devices.end()) {
        if (bool(device->second.gamepad) == mapped)
            return;
        m_devices.erase(device);
    }
    Device device;
    if (mapped)
        device.gamepad.reset(SDL_OpenGamepad(id));
    else
        device.joystick.reset(SDL_OpenJoystick(id));
    if (device.gamepad || device.joystick)
        m_devices.emplace(id, std::move(device));
    else
        SDL_Log("Open controller %u: %s", id, SDL_GetError());
}

Controls::Press Controls::update(const SDL_Event &event)
{
    SDL_JoystickID id;
    bool raw;
    switch (event.type) {
    case SDL_EVENT_JOYSTICK_ADDED:
        add(event.jdevice.which);
        return {};
    case SDL_EVENT_GAMEPAD_ADDED:
        add(event.gdevice.which);
        return {};
    case SDL_EVENT_JOYSTICK_REMOVED:
        return { 0, false, m_devices.erase(event.jdevice.which) != 0 };
    case SDL_EVENT_GAMEPAD_REMOVED:
        if (auto device = m_devices.find(event.gdevice.which); device != m_devices.end()) {
            const bool connected =
                    device->second.gamepad && SDL_GamepadConnected(device->second.gamepad.get());
            m_devices.erase(device);
            if (connected)
                add(event.gdevice.which);
            return { 0, false, true };
        }
        return {};
    case SDL_EVENT_GAMEPAD_REMAPPED: {
        if (auto device = m_devices.find(event.gdevice.which); device != m_devices.end()) {
            device->second.buttons = 0;
            device->second.axes = 0;
            device->second.blocked = 0;
            return { 0, false, true };
        }
        return {};
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        id = event.gbutton.which;
        raw = false;
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        id = event.gaxis.which;
        raw = false;
        break;
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_UP:
        id = event.jbutton.which;
        raw = true;
        break;
    case SDL_EVENT_JOYSTICK_AXIS_MOTION:
        id = event.jaxis.which;
        raw = true;
        break;
    case SDL_EVENT_JOYSTICK_HAT_MOTION:
        id = event.jhat.which;
        raw = true;
        break;
    default:
        return {};
    }
    const auto device = m_devices.find(id);
    if (device == m_devices.end() || raw != bool(device->second.joystick))
        return {};
    auto &state = device->second;
    const uint8_t previous = state.active();
    switch (event.type) {
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        setButton(state.buttons, mappedButton(event.gbutton.button), event.gbutton.down);
        break;
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_UP:
        setButton(state.buttons, rawButton(event.jbutton.button), event.jbutton.down);
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX
            || event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY)
            setAxis(state.axes, event.gaxis.axis, event.gaxis.value);
        break;
    case SDL_EVENT_JOYSTICK_AXIS_MOTION:
        if (event.jaxis.axis < 2)
            setAxis(state.axes, event.jaxis.axis, event.jaxis.value);
        break;
    case SDL_EVENT_JOYSTICK_HAT_MOTION:
        if (event.jhat.hat == 0)
            state.hat = hatButtons(event.jhat.value);
        break;
    }
    state.blocked &= state.state();
    return { uint8_t(state.active() & ~previous), raw, state.active() != previous };
}

uint8_t Controls::held() const
{
    uint8_t buttons = 0;
    for (const auto &entry : m_devices)
        buttons |= entry.second.active();
    return buttons;
}

void Controls::blockHeld()
{
    for (auto &entry : m_devices)
        entry.second.blocked = entry.second.state();
}

} // namespace zxkit::sdlui
