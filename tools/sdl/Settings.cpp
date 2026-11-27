// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#include "Settings.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <iomanip>
#include <memory>
#include <system_error>
#include <utility>

namespace zxkit::sdlapp {

using namespace std::literals;
namespace fs = std::filesystem;

const std::array<std::string_view, 2> machineIds{ "48k"sv, "128k"sv };
const std::array<Choice, 3> fillModes{
    Choice{ "fit"sv, "Fit"sv },
    Choice{ "integer"sv, "Integer scale"sv },
    Choice{ "stretch"sv, "Stretch"sv },
};
const std::array<Choice, 4> joystickModes{
    Choice{ "cursor"sv, "Cursor keys"sv },
    Choice{ "kempston"sv, "Kempston"sv },
    Choice{ "sinclair1"sv, "Sinclair 1"sv },
    Choice{ "sinclair2"sv, "Sinclair 2"sv },
};
const std::array<FilterOption, 6> filterOptions{
    FilterOption{ "nearest"sv, "Nearest"sv },
    FilterOption{ "linear"sv, "Linear"sv, {}, true },
    FilterOption{ "scanlines"sv, "Scanlines"sv, VideoFilterStage{ VideoFilter::Scanlines, 1 } },
    FilterOption{ "scale2x"sv, "Scale2x"sv, VideoFilterStage{ VideoFilter::Scale, 2 } },
    FilterOption{ "hq2x"sv, "HQ2x"sv, VideoFilterStage{ VideoFilter::Hq, 2 } },
    FilterOption{ "xbrz2x"sv, "xBRZ 2x"sv, VideoFilterStage{ VideoFilter::Xbrz, 2 } },
};

namespace {

fs::path fromUtf8(std::string_view value)
{
    return fs::path(std::u8string(value.begin(), value.end()));
}

std::string asUtf8(const fs::path &path)
{
    const auto value = path.u8string();
    return { reinterpret_cast<const char *>(value.data()), value.size() };
}

template <typename Number>
void readNumber(std::string_view text, Number &setting, int minimum, int maximum)
{
    int value = 0;
    const char *end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec == std::errc{} && result.ptr == end && value >= minimum && value <= maximum)
        setting = Number(value);
}

template <typename Value, typename Option, std::size_t Count>
void readChoice(std::string_view id, Value &setting, const std::array<Option, Count> &options)
{
    const auto choice = std::ranges::find(options, id, &Option::id);
    if (choice != options.end())
        setting = Value(choice - options.begin());
}

void readFolder(std::string_view value, fs::path &folder)
{
    if (value.find('\0') != std::string_view::npos)
        return;
    try {
        auto candidate = fromUtf8(value);
        std::error_code error;
        if (candidate.is_absolute() && fs::is_directory(candidate, error))
            folder = std::move(candidate);
    } catch (const fs::filesystem_error &) {
        // Ignore paths that cannot be represented on this system.
    }
}

} // namespace

fs::path settingsFile()
{
    const std::unique_ptr<char, decltype(&SDL_free)> directory{ SDL_GetPrefPath("zxkit", "zx-ui"),
                                                                SDL_free };
    if (!directory) {
        SDL_Log("Settings directory unavailable: %s", SDL_GetError());
        return {};
    }
    return fromUtf8(directory.get()) / "settings.conf";
}

Settings loadSettings(const fs::path &path)
{
    Settings settings;
    if (path.empty())
        return settings;

    std::ifstream input(path, std::ios::binary);
    for (std::string key, value; input >> key >> std::quoted(value);) {
        if (key == "machine"sv) {
            if (std::ranges::contains(machineIds, value))
                settings.machine = value;
        } else if (key == "filter"sv) {
            readChoice(value, settings.filterIndex, filterOptions);
        } else if (key == "fill"sv) {
            readChoice(value, settings.fill, fillModes);
        } else if (key == "joystick"sv) {
            readChoice(value, settings.joystick, joystickModes);
        } else if (key == "border_left"sv) {
            readNumber(value, settings.borders.left, 0, 128);
        } else if (key == "border_top"sv) {
            readNumber(value, settings.borders.top, 0, 128);
        } else if (key == "border_right"sv) {
            readNumber(value, settings.borders.right, 0, 128);
        } else if (key == "border_bottom"sv) {
            readNumber(value, settings.borders.bottom, 0, 128);
        } else if (key == "width"sv) {
            readNumber(value, settings.width, 384, 16'384);
        } else if (key == "height"sv) {
            readNumber(value, settings.height, 288, 16'384);
        } else if (key == "fullscreen"sv) {
            readNumber(value, settings.fullscreen, 0, 1);
        } else if (key == "folder"sv) {
            readFolder(value, settings.folder);
        }
    }
    return settings;
}

bool saveSettings(const fs::path &path, const Settings &settings)
{
    const auto folder = asUtf8(settings.folder);
    // Stage each write next to its destination so replacing the file takes one rename.
    auto temporary = path;
    temporary += std::format(".{}.tmp", SDL_GetPerformanceCounter());
    std::ofstream output(temporary, std::ios::binary | std::ios::noreplace);
    if (!output) {
        SDL_Log("Could not create temporary settings file.");
        return false;
    }

    output << "machine " << settings.machine << '\n'
           << "filter " << filterOptions[settings.filterIndex].id << '\n'
           << "fill " << fillModes[std::size_t(settings.fill)].id << '\n'
           << "joystick " << joystickModes[std::size_t(settings.joystick)].id << '\n'
           << "border_left " << settings.borders.left << '\n'
           << "border_top " << settings.borders.top << '\n'
           << "border_right " << settings.borders.right << '\n'
           << "border_bottom " << settings.borders.bottom << '\n'
           << "width " << settings.width << '\n'
           << "height " << settings.height << '\n'
           << "fullscreen " << int(settings.fullscreen) << '\n'
           << "folder " << std::quoted(folder) << '\n';
    output.close();
    std::error_code error;
    if (output) {
        fs::rename(temporary, path, error);
        if (!error)
            return true;
        SDL_Log("Could not replace settings file: %s", error.message().c_str());
    } else {
        SDL_Log("Could not write settings file.");
    }
    fs::remove(temporary, error);
    return false;
}

} // namespace zxkit::sdlapp
