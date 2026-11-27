// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Display.h"

#include <zxkit/video/VideoFilters.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace zxkit::sdlapp {

struct Choice
{
    std::string_view id;
    std::string_view name;
};

struct FilterOption
{
    std::string_view id;
    std::string_view name;
    std::optional<VideoFilterStage> stage = {};
    bool linear = false;
};

extern const std::array<std::string_view, 2> machineIds;
extern const std::array<Choice, 3> fillModes;
extern const std::array<Choice, 4> joystickModes;
extern const std::array<FilterOption, 6> filterOptions;

enum class Joystick { Cursor, Kempston, Sinclair1, Sinclair2 };

struct Settings
{
    std::string machine{ machineIds.back() };
    sdlui::Fill fill = sdlui::Fill::Fit;
    Joystick joystick = Joystick::Cursor;
    std::size_t filterIndex = 0;
    BorderMargins borders;
    std::filesystem::path folder;
    int width = 768;
    int height = 576;
    bool fullscreen = false;

    bool operator==(const Settings &) const = default;
};

std::filesystem::path settingsFile();
Settings loadSettings(const std::filesystem::path &path);
bool saveSettings(const std::filesystem::path &path, const Settings &settings);

} // namespace zxkit::sdlapp
