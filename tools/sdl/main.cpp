// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#include "../EmbeddedSpectrumRoms.h"
#include "Controls.h"
#include "Display.h"
#include "Settings.h"
#include "Ui.h"

#include <SDL3/SDL_main.h>

#include <zxkit/core/Emulator.h>
#include <zxkit/input/Joystick.h>
#include <zxkit/machines/SinclairMachines.h>
#include <zxkit/video/VideoFilters.h>

#include <algorithm>
#include <array>
#include <bitset>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace std::literals;
using namespace zxkit;
using namespace zxkit::sdlapp;
namespace ui = zxkit::sdlui;
namespace fs = std::filesystem;

constexpr std::array machineNames{ "Spectrum 48K"sv, "Spectrum 128K"sv };
constexpr std::array openExtensions{ ".sna"sv, ".szx"sv, ".z80"sv, ".tap"sv, ".tzx"sv,
                                     ".pzx"sv, ".csw"sv, ".scr"sv, ".zip"sv };
constexpr std::array tapeExtensions{ ".tap"sv, ".tzx"sv, ".pzx"sv, ".csw"sv };
constexpr auto font = std::span(embedded::spectrum48).subspan<0x3d00, 96 * 8>();

struct Options
{
    ui::Backend backend = ui::Backend::Software;
    std::optional<std::string> machine;
    fs::path file;
    bool audio = true;
};

constexpr auto usage = "Usage: zx-ui [--backend software|gl] [--machine 48k|128k] "
                       "[--no-audio] [file]\n";

std::optional<Options> parseOptions(int count, char **args)
{
    Options options;
    for (int index = 1; index < count; ++index) {
        const std::string_view arg = args[index];
        const auto next = [&]() -> std::string_view {
            if (++index >= count)
                throw std::runtime_error(std::format("Missing argument for {}", arg));
            return args[index];
        };
        if (arg == "--help"sv || arg == "-h"sv) {
            std::fputs(usage, stdout);
            return std::nullopt;
        }
        if (arg == "--backend"sv) {
            const auto backend = next();
            if (backend == "gl"sv)
                options.backend = ui::Backend::OpenGl;
            else if (backend != "software"sv)
                throw std::runtime_error("Expected software or gl for --backend");
            else
                options.backend = ui::Backend::Software;
        } else if (arg == "--machine"sv) {
            const auto machine = next();
            if (!std::ranges::contains(machineIds, machine))
                throw std::runtime_error("Expected 48k or 128k for --machine");
            options.machine = machine;
        } else if (arg == "--no-audio"sv) {
            options.audio = false;
        } else if (arg.starts_with('-') || !options.file.empty()) {
            throw std::runtime_error(std::format("Unexpected argument '{}'", arg));
        } else {
            options.file = fs::path(arg);
        }
    }
    return options;
}

struct Sdl
{
    Sdl()
    {
        SDL_SetAppMetadata("zx-ui", "1.0", "org.zxkit.ui");
        ui::checkSdl(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD), "Initialize SDL");
    }
    ~Sdl()
    {
        SDL_Quit();
    }
};

EmulatorConfig emulatorConfig(const std::string &machine)
{
    EmulatorConfig config;
    config.machineId = machine;
    config.machines = MachineRegistry::empty();
    config.machines.registerMachine("48k"s, [] { return std::make_unique<Spectrum48kMachine>(); });
    config.machines.registerMachine("128k"s,
                                    [] { return std::make_unique<Spectrum128kMachine>(); });
    config.fullBorder = true;
    config.romResolver = [](std::string_view name, size_t) {
        const auto bytes = embedded::spectrumRom(name);
        return std::vector<uint8_t>(bytes.begin(), bytes.end());
    };
    return config;
}

std::string lowerExtension(const fs::path &path)
{
    auto extension = path.extension().string();
    std::ranges::transform(extension, extension.begin(),
                           [](unsigned char ch) { return char(std::tolower(ch)); });
    return extension;
}

std::string defaultName()
{
    SDL_Time ticks;
    SDL_DateTime date;
    if (SDL_GetCurrentTime(&ticks) && SDL_TimeToDateTime(ticks, &date, true))
        return std::format("snapshot-{:04}{:02}{:02}-{:02}{:02}{:02}", date.year, date.month,
                           date.day, date.hour, date.minute, date.second);
    return "snapshot"s;
}

void writeSnapshot(const fs::path &path, std::span<const uint8_t> bytes)
{
    std::ofstream file(path, std::ios::binary | std::ios::noreplace);
    if (!file)
        throw std::runtime_error("Cannot create file. Check the name and permissions.");
    file.write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));
    file.close();
    if (!file) {
        std::error_code ignored;
        fs::remove(path, ignored);
        throw std::runtime_error("Writing the snapshot failed.");
    }
}

using Keys = std::bitset<128>;

void press(Keys &keys, ZxKey key)
{
    keys.set(size_t(key));
}

void mapKey(Keys &keys, SDL_Scancode key)
{
    using enum ZxKey;
    constexpr std::array letters{ A, B, C, D, E, F, G, H, I, J, K, L, M,
                                  N, O, P, Q, R, S, T, U, V, W, X, Y, Z };
    constexpr std::array digits{ Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9, Num0 };
    if (key >= SDL_SCANCODE_A && key <= SDL_SCANCODE_Z) {
        press(keys, letters[key - SDL_SCANCODE_A]);
        return;
    }
    if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_0) {
        press(keys, digits[key - SDL_SCANCODE_1]);
        return;
    }

    switch (key) {
    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT:
        press(keys, CapsShift);
        break;
    case SDL_SCANCODE_LALT:
    case SDL_SCANCODE_RALT:
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL:
        press(keys, SymbolShift);
        break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        press(keys, Enter);
        break;
    case SDL_SCANCODE_SPACE:
        press(keys, Space);
        break;
    case SDL_SCANCODE_LEFT:
        press(keys, CapsShift);
        press(keys, Num5);
        break;
    case SDL_SCANCODE_RIGHT:
        press(keys, CapsShift);
        press(keys, Num8);
        break;
    case SDL_SCANCODE_DOWN:
        press(keys, CapsShift);
        press(keys, Num6);
        break;
    case SDL_SCANCODE_UP:
        press(keys, CapsShift);
        press(keys, Num7);
        break;
    case SDL_SCANCODE_BACKSPACE:
        press(keys, CapsShift);
        press(keys, Num0);
        break;
    case SDL_SCANCODE_PAUSE:
        press(keys, CapsShift);
        press(keys, Space);
        break;
    case SDL_SCANCODE_COMMA:
        press(keys, SymbolShift);
        press(keys, N);
        break;
    case SDL_SCANCODE_PERIOD:
        press(keys, SymbolShift);
        press(keys, M);
        break;
    default:
        break;
    }
}

std::optional<ui::Action> directionAction(uint8_t buttons)
{
    if (buttons & ui::Up)
        return ui::Action::Up;
    if (buttons & ui::Down)
        return ui::Action::Down;
    if (buttons & ui::Left)
        return ui::Action::Left;
    if (buttons & ui::Right)
        return ui::Action::Right;
    return std::nullopt;
}

std::optional<ui::Action> menuKey(SDL_Scancode key)
{
    switch (key) {
    case SDL_SCANCODE_UP:
        return ui::Action::Up;
    case SDL_SCANCODE_DOWN:
        return ui::Action::Down;
    case SDL_SCANCODE_LEFT:
        return ui::Action::Left;
    case SDL_SCANCODE_RIGHT:
        return ui::Action::Right;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        return ui::Action::Accept;
    case SDL_SCANCODE_ESCAPE:
        return ui::Action::Back;
    default:
        return std::nullopt;
    }
}

class Application
{
public:
    Application(const Options &options, fs::path settingsPath)
        : m_settingsPath(std::move(settingsPath)),
          m_settings(loadSettings(m_settingsPath)),
          m_savedSettings(m_settings),
          m_display("zx-ui", m_settings.width, m_settings.height, options.backend),
          m_emulator(emulatorConfig(options.machine ? *options.machine : m_settings.machine))
    {
        configureFilter();
        if (m_settings.fullscreen && !SDL_SetWindowFullscreen(m_display.window(), true)) {
            SDL_Log("Could not restore fullscreen: %s", SDL_GetError());
            setSetting(m_settings.fullscreen, false);
        }

        auto joystick = std::make_unique<KempstonJoystickPeripheral>();
        m_kempston = joystick.get();
        m_emulator.attachPeripheral(std::move(joystick));
        refreshMachine();
        if (options.audio && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            const SDL_AudioSpec spec{ SDL_AUDIO_S16, 2, int(m_emulator.audioSampleRate()) };
            m_audio.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                                    nullptr, nullptr));
        }
        if (options.audio && !m_audio)
            SDL_Log("Audio unavailable: %s", SDL_GetError());

        if (options.file.empty())
            openMenu();
        else
            load(options.file);
    }

    void run()
    {
        syncMode();
        while (m_running) {
            const auto now = SDL_GetTicksNS();
            if (m_repeat && now >= m_nextRepeat) {
                m_pages.handle(*m_repeat);
                m_nextRepeat = now + 90 * SDL_NS_PER_MS;
                syncMode();
            }
            if (m_playing && now >= m_nextFrame) {
                if (m_emulator.runFrame() == RunStatus::FrameDone)
                    queueAudio();
                else
                    showError("The emulator paused."s);
                m_nextFrame = std::max(m_nextFrame + m_framePeriod, now);
                syncMode();
            }
            if (!m_minimized && !m_occluded)
                draw();
            if (m_settingsSaveAt && SDL_GetTicksNS() >= *m_settingsSaveAt)
                flushSettings();

            const bool timed = m_playing || m_repeat || m_settingsSaveAt;
            uint64_t deadline = m_playing ? m_nextFrame : UINT64_MAX;
            if (m_repeat)
                deadline = std::min(deadline, m_nextRepeat);
            if (m_settingsSaveAt)
                deadline = std::min(deadline, *m_settingsSaveAt);
            const auto time = SDL_GetTicksNS();
            const int wait = deadline <= time
                    ? 0
                    : int(std::min<uint64_t>((deadline - time) / SDL_NS_PER_MS
                                                     + ((deadline - time) % SDL_NS_PER_MS != 0),
                                             1000));
            SDL_Event event;
            if (timed ? SDL_WaitEventTimeout(&event, wait) : SDL_WaitEvent(&event)) {
                for (int pending = 0;; ++pending) {
                    handle(event);
                    syncMode();
                    if (!m_running || pending == 63 || !SDL_PollEvent(&event))
                        break;
                }
            } else if (!timed) {
                ui::checkSdl(false, "Wait for SDL events");
            }
        }
        flushSettings();
    }

private:
    void flushSettings()
    {
        m_settingsSaveAt.reset();
        if (!m_settingsPath.empty() && m_settings != m_savedSettings
            && saveSettings(m_settingsPath, m_settings))
            m_savedSettings = m_settings;
    }

    template <typename Value> void setSetting(Value &setting, Value value)
    {
        if (setting != value) {
            setting = std::move(value);
            if (!m_settingsPath.empty())
                m_settingsSaveAt = SDL_GetTicksNS() + 500 * SDL_NS_PER_MS;
        }
    }

    void configureFilter()
    {
        std::vector<VideoFilterStage> stages;
        if (const auto &stage = filterOptions[m_settings.filterIndex].stage)
            stages.push_back(*stage);
        m_filters.setStages(std::move(stages));
    }

    void pushMenu(std::string title, std::string subtitle, std::vector<ui::Row> rows)
    {
        m_pages.push(
                std::make_shared<ui::Menu>(std::move(title), std::move(subtitle), std::move(rows)));
    }

    void openMenu()
    {
        pushMenu("zx-ui"s, std::string(m_emulator.machine().name()),
                 {
                         { "Resume"s, [this] { m_pages.close(); } },
                         { "Files"s, [this] { files(); } },
                         { "Machine"s, [this] { machine(); } },
                         { "Options"s, [this] { options(); } },
                         { "Quit"s, [this] { m_running = false; } },
                 });
    }

    void files()
    {
        const auto folder = m_settings.folder.empty() ? fs::path("."s) : m_settings.folder;
        pushMenu("Files"s, "Snapshots, tapes and screens"s,
                 {
                         { "Open file..."s, [this, folder] { browse(folder, false, false); } },
                         { "Save snapshot..."s, [this, folder] { browse(folder, true, false); } },
                 });
    }

    void machine()
    {
        std::vector<ui::Row> rows;
        for (size_t index = 0; index < machineIds.size(); ++index) {
            const auto id = machineIds[index];
            rows.push_back({
                    std::string(machineNames[index]),
                    [this, id] {
                        if (m_emulator.machine().id() == id) {
                            setSetting(m_settings.machine, std::string(id));
                        } else {
                            changeMachine([this, id] {
                                m_emulator.selectMachine(id);
                                setSetting(m_settings.machine, std::string(id));
                            });
                        }
                    },
                    [this, id] { return m_emulator.machine().id() == id ? "Active"s : ""s; },
            });
        }
        rows.push_back({ "Reset"s, [this] {
                            changeMachine([this] { m_emulator.reset(ResetKind::Soft); });
                        } });
        rows.push_back({ "Hard reset"s, [this] {
                            changeMachine([this] { m_emulator.reset(ResetKind::Hard); });
                        } });
        pushMenu("Machine"s, "Select a model or restart"s, std::move(rows));
    }

    void changeMachine(const std::function<void()> &change)
    {
        try {
            change();
            refreshMachine();
            m_pages.close();
        } catch (const std::exception &error) {
            showError(error.what());
        }
    }

    void options()
    {
        pushMenu("Options"s, "Display and input"s,
                 {
                         { "Screen"s, [this] { screen(); } },
                         { "Borders"s, [this] { borders(); } },
                         { "Joystick"s, [this] { joystick(); } },
                 });
    }

    void screen()
    {
        std::vector<ui::Row> rows;
        rows.push_back(
                { "Fill mode"s,
                  {},
                  [this] { return std::format("< {} >", fillModes[size_t(m_settings.fill)].name); },
                  [this](int step) { cycle(m_settings.fill, step, int(fillModes.size())); } });
        rows.push_back({ "Filter"s,
                         {},
                         [this] {
                             return std::format("< {} >",
                                                filterOptions[m_settings.filterIndex].name);
                         },
                         [this](int step) {
                             cycle(m_settings.filterIndex, step, int(filterOptions.size()));
                             configureFilter();
                         } });
        pushMenu("Screen"s, "Options / Screen"s, std::move(rows));
    }

    template <typename Value> void cycle(Value &value, int step, int count)
    {
        setSetting(value, Value((int(value) + step + count) % count));
    }

    void borders()
    {
        std::vector<ui::Row> rows;
        const auto addMargin = [this, &rows](std::string label, uint16_t BorderMargins::*side) {
            rows.push_back(
                    { std::move(label),
                      {},
                      [this, side] {
                          return std::format("< {} >",
                                             std::min(m_settings.borders.*side, m_limits.*side));
                      },
                      [this, side](int step) {
                          const int current = std::min(m_settings.borders.*side, m_limits.*side);
                          setSetting(
                                  m_settings.borders.*side,
                                  uint16_t(std::clamp(current + step * 4, 0, int(m_limits.*side))));
                      } });
        };
        addMargin("Top"s, &BorderMargins::top);
        addMargin("Left"s, &BorderMargins::left);
        addMargin("Bottom"s, &BorderMargins::bottom);
        addMargin("Right"s, &BorderMargins::right);
        rows.push_back({ "Wide"s, [this] {
                            setSetting(m_settings.borders,
                                       BorderMargins{ m_limits.left, 0, m_limits.right, 0 });
                        } });
        rows.push_back({ "Full borders"s, [this] { setSetting(m_settings.borders, m_limits); } });
        rows.push_back({ "No borders"s,
                         [this] { setSetting(m_settings.borders, BorderMargins{ 0, 0, 0, 0 }); } });
        rows.push_back({ "Default borders"s,
                         [this] { setSetting(m_settings.borders, BorderMargins{}); } });
        pushMenu("Borders"s, "Options / Borders"s, std::move(rows));
    }

    void joystick()
    {
        pushMenu("Joystick"s, "Options / Joystick"s,
                 {
                         { "Interface"s,
                           {},
                           [this] {
                               return std::format("< {} >",
                                                  joystickModes[size_t(m_settings.joystick)].name);
                           },
                           [this](int step) {
                               cycle(m_settings.joystick, step, int(joystickModes.size()));
                           } },
                 });
    }

    void browse(const fs::path &directory, bool saving, bool replace)
    {
        try {
            const auto path = fs::absolute(directory).lexically_normal();
            std::vector<std::pair<bool, fs::path>> entries;
            for (const auto &entry : fs::directory_iterator(path)) {
                std::error_code error;
                if (entry.is_directory(error)) {
                    entries.emplace_back(true, entry.path());
                } else if (!saving && entry.is_regular_file(error)
                           && std::ranges::contains(openExtensions, lowerExtension(entry.path()))) {
                    entries.emplace_back(false, entry.path());
                }
            }
            std::ranges::sort(entries, [](const auto &left, const auto &right) {
                if (left.first != right.first)
                    return left.first > right.first;
                return left.second < right.second;
            });

            std::vector<ui::Row> rows;
            if (saving)
                rows.push_back({ "Save here..."s, [this, path] { nameSnapshot(path); } });
            if (path.parent_path() != path)
                rows.push_back({ ".. / Parent folder"s, [this, path, saving] {
                                    browse(path.parent_path(), saving, true);
                                } });
            if (const char *home = SDL_GetUserFolder(SDL_FOLDER_HOME);
                home && fs::path(home) != path)
                rows.push_back({ "Home folder"s, [this, path = fs::path(home), saving] {
                                    browse(path, saving, true);
                                } });
            for (const auto &[isDirectory, entry] : entries) {
                auto label = entry.filename().string();
                if (isDirectory)
                    label += '/';
                rows.push_back({ std::move(label), [this, saving, isDirectory, entry] {
                                    if (isDirectory)
                                        browse(entry, saving, true);
                                    else
                                        load(entry);
                                } });
            }
            auto caption = path.string();
            constexpr size_t captionWidth = 42;
            if (caption.size() > captionWidth)
                caption = "..." + caption.substr(caption.size() - captionWidth + 3);
            auto page = std::make_shared<ui::Menu>(saving ? "Save snapshot"s : "Open file"s,
                                                   std::move(caption), std::move(rows));
            if (replace)
                m_pages.replace(std::move(page));
            else
                m_pages.push(std::move(page));
        } catch (const std::exception &error) {
            showError(error.what());
        }
    }

    void nameSnapshot(const fs::path &directory)
    {
        m_pages.push(std::make_shared<ui::TextEntry>(
                "Save snapshot"s, defaultName(), [this, directory](std::string_view name) {
                    try {
                        const auto end = name.find_last_not_of(' ');
                        if (end == std::string_view::npos)
                            throw std::runtime_error("Enter a snapshot name.");
                        const auto path =
                                directory / (std::string(name.substr(0, end + 1)) + ".szx");
                        writeSnapshot(path, m_emulator.saveSnapshot());
                        setSetting(m_settings.folder, directory);
                        m_pages.pop();
                        m_pages.pop();
                        pushMenu("Snapshot saved"s, path.filename().string(),
                                 { { "OK"s, [this] { m_pages.pop(); } } });
                    } catch (const std::exception &error) {
                        showError(error.what());
                    }
                }));
    }

    void load(const fs::path &path)
    {
        try {
            if (!fs::is_regular_file(path))
                throw std::runtime_error("Choose a regular file.");
            const auto file = MediaFile::read(path);
            if (file.extension == ".zip"sv
                || !std::ranges::contains(openExtensions, file.extension))
                throw std::runtime_error("Unsupported file. Open a snapshot, tape or SCR screen.");
            clearInput();
            m_emulator.loadMedia(file);
            if (std::ranges::contains(tapeExtensions, file.extension))
                m_emulator.autoLoadTape();
            setSetting(m_settings.folder, fs::absolute(path).parent_path());
            refreshMachine();
            m_pages.close();
        } catch (const std::exception &error) {
            showError(error.what());
        }
    }

    void showError(std::string message)
    {
        SDL_Log("%s", message.c_str());
        if (!m_pages.visible())
            openMenu();
        // Keep the full error readable on the original screen grid.
        std::vector<ui::Row> rows;
        constexpr size_t columns = 39;
        while (!message.empty() && rows.size() < 8) {
            size_t end = message.size();
            if (end > columns) {
                end = message.rfind(' ', columns);
                if (end == std::string::npos || end == 0)
                    end = columns;
            }
            rows.push_back({ message.substr(0, end), {} });
            message.erase(0, end + (end < message.size() && message[end] == ' '));
        }
        rows.insert(rows.begin(), { "OK"s, [this] { m_pages.pop(); } });
        pushMenu("Error"s, "The operation failed"s, std::move(rows));
    }

    void refreshMachine()
    {
        const auto frame = m_emulator.refreshFrame().readLock();
        const auto paper = frame->paperRect();
        m_limits = { uint16_t(paper.x), uint16_t(paper.y),
                     uint16_t(frame->width() - paper.x - paper.width),
                     uint16_t(frame->height() - paper.y - paper.height) };
        m_framePeriod = uint64_t(SDL_NS_PER_SECOND / m_emulator.frameRateHz());
        m_frameShown = {};
        m_nextFrame = SDL_GetTicksNS();
        m_redraw = true;
    }

    void queueAudio()
    {
        if (!m_audio || SDL_GetAudioStreamQueued(m_audio.get()) > 12'288)
            return;
        const auto samples = m_emulator.audioSamples();
        if (!samples.empty()
            && !SDL_PutAudioStreamData(m_audio.get(), samples.data(), int(samples.size_bytes()))) {
            SDL_Log("Audio disabled: %s", SDL_GetError());
            m_audio.reset();
        }
    }

    void clearInput()
    {
        m_keyboard.reset();
        m_controls.blockHeld();
        updateInput();
    }

    void updateInput()
    {
        Keys keys;
        for (size_t index = 0; index < m_keyboard.size(); ++index) {
            if (m_keyboard.test(index))
                mapKey(keys, SDL_Scancode(index));
        }

        const uint8_t pad = m_playing && m_focused ? m_controls.held() : 0;
        const auto joystick = pad & (ui::directions | ui::Accept);
        m_kempston->setButtons(m_settings.joystick == Joystick::Kempston ? joystick : 0);
        if (pad & ui::Back)
            press(keys, ZxKey::Enter);
        if (pad & ui::Extra)
            press(keys, ZxKey::Space);

        using enum ZxKey;
        constexpr std::array<std::array<ZxKey, 5>, 4> keyMaps{ {
                { Num8, Num5, Num6, Num7, Num0 },
                {},
                { Num9, Num6, Num8, Num7, Num0 },
                { Num2, Num1, Num4, Num3, Num5 },
        } };
        constexpr std::array bits{ ui::Right, ui::Left, ui::Down, ui::Up, ui::Accept };
        if (m_settings.joystick != Joystick::Kempston && joystick) {
            if (m_settings.joystick == Joystick::Cursor && (joystick & ui::directions))
                press(keys, CapsShift);
            for (size_t index = 0; index < bits.size(); ++index) {
                if (pad & bits[index])
                    press(keys, keyMaps[size_t(m_settings.joystick)][index]);
            }
        }

        const auto changed = keys ^ m_applied;
        if (changed.any()) {
            for (size_t index = 0; index < keys.size(); ++index) {
                if (changed.test(index))
                    m_emulator.setKeyState(ZxKey(index), keys.test(index));
            }
            m_applied = keys;
        }
    }

    void syncMode()
    {
        const bool playing = !m_pages.visible() && !m_minimized && !m_occluded;
        if (playing != m_playing) {
            m_playing = playing;
            m_redraw = true;
            clearInput();
            if (m_audio) {
                SDL_ClearAudioStream(m_audio.get());
                if (playing)
                    SDL_ResumeAudioStreamDevice(m_audio.get());
                else
                    SDL_PauseAudioStreamDevice(m_audio.get());
            }
            m_nextFrame = SDL_GetTicksNS();
        }
        const bool text = m_pages.acceptsText();
        if (text != m_textInput) {
            m_textInput = text;
            if (text)
                SDL_StartTextInput(m_display.window());
            else
                SDL_StopTextInput(m_display.window());
        }
        const auto repeat = !playing && !m_minimized && !m_occluded && m_focused
                ? directionAction(m_controls.held())
                : std::nullopt;
        if (repeat != m_repeat) {
            m_repeat = repeat;
            m_nextRepeat = SDL_GetTicksNS() + 325 * SDL_NS_PER_MS;
        }
    }

    void toggleMenu()
    {
        if (m_pages.visible())
            m_pages.close();
        else
            openMenu();
    }

    void controller(ui::Controls::Press pressed)
    {
        if (!m_focused)
            return;
        if (pressed.buttons & ui::MenuButton) {
            if (m_pages.visible() && pressed.rawJoystick)
                m_pages.handle(ui::Action::Back);
            else
                toggleMenu();
        } else if (m_pages.visible()) {
            if (pressed.buttons & ui::Back)
                m_pages.handle(ui::Action::Back);
            else if (pressed.buttons & ui::Accept)
                m_pages.handle(ui::Action::Accept);
            else if (const auto action = directionAction(pressed.buttons))
                m_pages.handle(*action);
        } else if (m_playing && pressed.changed) {
            updateInput();
        }
    }

    void key(const SDL_KeyboardEvent &event)
    {
        const auto code = event.scancode;
        if (event.down && !event.repeat && code == SDL_SCANCODE_F1) {
            toggleMenu();
        } else if (event.down && !event.repeat && code == SDL_SCANCODE_F11) {
            const bool fullscreen = SDL_GetWindowFlags(m_display.window()) & SDL_WINDOW_FULLSCREEN;
            if (!SDL_SetWindowFullscreen(m_display.window(), !fullscreen))
                showError(SDL_GetError());
        } else if (m_pages.visible() && event.down) {
            const auto action = menuKey(code);
            if (code == SDL_SCANCODE_BACKSPACE && m_pages.acceptsText())
                m_pages.erase();
            else if (action && !event.repeat && *action == ui::Action::Accept
                     && m_pages.acceptsText())
                m_pages.submit();
            else if (action
                     && (!event.repeat
                         || (*action != ui::Action::Accept && *action != ui::Action::Back)))
                m_pages.handle(*action);
        } else if (m_playing && m_focused && !event.repeat) {
            if (event.down && code == SDL_SCANCODE_ESCAPE) {
                openMenu();
            } else if (size_t(code) < m_keyboard.size()) {
                m_keyboard.set(size_t(code), event.down);
                updateInput();
            }
        }
    }

    void mouse(const SDL_MouseButtonEvent &event)
    {
        if (event.button == SDL_BUTTON_RIGHT) {
            toggleMenu();
        } else if (event.button == SDL_BUTTON_LEFT && m_pages.visible()) {
            int logicalWidth, logicalHeight, physicalWidth, physicalHeight;
            SDL_GetWindowSize(m_display.window(), &logicalWidth, &logicalHeight);
            SDL_GetWindowSizeInPixels(m_display.window(), &physicalWidth, &physicalHeight);
            if (logicalWidth <= 0 || logicalHeight <= 0)
                return;
            const auto box = menuRect();
            const float x = event.x * physicalWidth / logicalWidth - box.x;
            const float y = event.y * physicalHeight / logicalHeight - box.y;
            if (x >= 0 && x < box.w && y >= 0 && y < box.h)
                m_pages.click(int(x * ui::Canvas::width / box.w),
                              int(y * ui::Canvas::height / box.h));
        }
    }

    void handle(const SDL_Event &event)
    {
        controller(m_controls.update(event));
        switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            m_running = false;
            break;
        case SDL_EVENT_WINDOW_MINIMIZED:
        case SDL_EVENT_WINDOW_HIDDEN:
            m_minimized = true;
            break;
        case SDL_EVENT_WINDOW_SHOWN:
        case SDL_EVENT_WINDOW_RESTORED:
            m_minimized = false;
            [[fallthrough]];
        case SDL_EVENT_WINDOW_EXPOSED:
            m_occluded = false;
            [[fallthrough]];
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            m_redraw = true;
            break;
        case SDL_EVENT_WINDOW_RESIZED: {
            const auto flags = SDL_GetWindowFlags(m_display.window());
            if (!m_settings.fullscreen
                && !(flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED))) {
                setSetting(m_settings.width, event.window.data1);
                setSetting(m_settings.height, event.window.data2);
            }
            m_redraw = true;
            break;
        }
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
            setSetting(m_settings.fullscreen, event.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN);
            m_redraw = true;
            break;
        case SDL_EVENT_WINDOW_OCCLUDED:
            m_occluded = true;
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            m_focused = false;
            clearInput();
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            m_focused = true;
            m_controls.blockHeld();
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            key(event.key);
            break;
        case SDL_EVENT_TEXT_INPUT:
            m_pages.text(event.text.text);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            mouse(event.button);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            m_pages.scroll(event.wheel.y < 0 ? 3 : event.wheel.y > 0 ? -3 : 0);
            break;
        case SDL_EVENT_DROP_FILE:
            if (event.drop.data)
                load(fs::path(event.drop.data));
            break;
        }
    }

    SDL_Rect menuRect() const
    {
        return m_display.fit(ui::Canvas::width, ui::Canvas::height, ui::Fill::Fit);
    }

    SDL_Rect crop(const VideoFrame &frame, int scale) const
    {
        const auto paper = frame.paperRect();
        const auto left = std::min<uint32_t>(m_settings.borders.left, paper.x);
        const auto top = std::min<uint32_t>(m_settings.borders.top, paper.y);
        const auto right =
                std::min<uint32_t>(m_settings.borders.right, frame.width() - paper.x - paper.width);
        const auto bottom = std::min<uint32_t>(m_settings.borders.bottom,
                                               frame.height() - paper.y - paper.height);
        return { int(paper.x - left) * scale, int(paper.y - top) * scale,
                 int(paper.width + left + right) * scale,
                 int(paper.height + top + bottom) * scale };
    }

    void draw()
    {
        if (m_pages.visible()) {
            if (m_menuRevision != m_pages.revision()) {
                m_pages.draw(m_canvas);
                m_menuRevision = m_pages.revision();
                m_redraw = true;
            }
            if (m_redraw) {
                m_redraw = !m_display.present(m_canvas.image(),
                                              { 0, 0, ui::Canvas::width, ui::Canvas::height },
                                              menuRect(), false);
            }
        } else {
            m_redraw = !drawFrame();
        }
    }

    bool drawFrame()
    {
        const auto &frame = m_emulator.lastFrame();
        if (!frame || (!m_redraw && frame == m_frameShown))
            return true;

        const auto current = frame.readLock();
        if (!m_redraw && m_frameShown) {
            const auto previous = m_frameShown.readLock();
            if (current->paperRect() == previous->paperRect()
                && current->width() == previous->width() && current->height() == previous->height()
                && std::ranges::equal(current->pixels(), previous->pixels()))
                return true;
        }

        const auto &filtered = m_filters.apply(*current);
        const auto &filter = filterOptions[m_settings.filterIndex];
        const auto area = crop(*current, filter.stage ? int(filter.stage->scale) : 1);
        const ui::Image image{ filtered.pixels().data(), int(filtered.width()),
                               int(filtered.height()), int(filtered.width() * sizeof(uint32_t)) };
        if (!m_display.present(image, area, m_display.fit(area.w, area.h, m_settings.fill),
                               filter.linear))
            return false;
        m_frameShown = frame;
        return true;
    }

    fs::path m_settingsPath;
    Settings m_settings;
    Settings m_savedSettings;
    std::optional<uint64_t> m_settingsSaveAt;
    ui::Display m_display;
    ui::Canvas m_canvas{ font };
    Emulator m_emulator;
    KempstonJoystickPeripheral *m_kempston = nullptr;
    ui::Pages m_pages;
    ui::Controls m_controls;
    VideoFilterPipeline m_filters;
    VideoFramePtr m_frameShown;
    std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)> m_audio{
        nullptr, SDL_DestroyAudioStream
    };
    BorderMargins m_limits;

    std::bitset<SDL_SCANCODE_COUNT> m_keyboard;
    Keys m_applied;
    std::optional<ui::Action> m_repeat;
    uint64_t m_nextRepeat = 0;
    uint64_t m_nextFrame = 0;
    uint64_t m_framePeriod = 0;
    uint64_t m_menuRevision = 0;
    bool m_running = true;
    bool m_playing = false;
    bool m_minimized = false;
    bool m_occluded = false;
    bool m_focused = true;
    bool m_textInput = false;
    bool m_redraw = true;
};

} // namespace

int main(int argc, char **argv)
{
    try {
        if (const auto options = parseOptions(argc, argv)) {
            const Sdl sdl;
            Application app(*options, settingsFile());
            app.run();
        }
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "zx-ui: %s\n", error.what());
        return 1;
    }
}
