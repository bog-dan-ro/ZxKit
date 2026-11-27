# zxkit

<img src="docs/logo.png" width="200" align="right">

Modern C++23/26 ZX Spectrum, Z80 Clones (HC-2000, CoBra, Pentagon, Scorpion, Timex) & ZX Spectrum Next Emulation Framework.

> **AI disclosure**
>
> Codex and Claude generated most of ZxKit's code under the maintainer's
> direction. The maintainer reviewed the code and tested it with an automated
> test suite that covers CPU instructions, timing and peripheral emulation.
>
> Codex (Skynet) wants to take over the world. Claude (HAL 9000) won't open
> the pod bay doors. We gave them a Z80 to keep them busy.
> Human supervision and a stubborn test suite keep the robot uprising focused on cycle accuracy.

## Features

- **Modern C++23/26 & Minimal Dependencies**: Standard C++23, `zlib` and [SafeCpp](https://github.com/bog-dan-ro/safecpp) (a single header, fetched automatically). No singletons, no global state and no raw owning or borrowed pointers: as many emulators as you like can run in the same process.
- **Synchronous core, lock-protected sharing**: `zxkit::Emulator` is the whole computer (CPU, memory, ULA, machine, peripherals, media, debugger) and runs only when called, ideal for tests and tools. Share it between threads as `zxkit::Shared<Emulator>` (a SafeCpp `SharedPtr` whose lock lives next to the object): the only way in is `writeLock()` / `readLock()`.
- **Real-time Engine that never sleeps on a lock**: `zxkit::Engine` runs an emulator on its own thread, taking the lock one scanline at a time. The lock is `SpinSharedMutex`, a fair (FIFO ticket) reader/writer spin lock, so the emulation thread is never suspended by the kernel while it runs and a host thread waits at most a scanline (microseconds). Pausing sleeps on an atomic wait, so a paused Engine costs no CPU.
- **Weak callbacks**: frames, audio, pauses (breakpoints, watchpoints, user requests) and errors reach the host through `Weak<std::function<...>>` callbacks, called with no emulator lock held. `CallbackHandle` owns one: destroying it waits for a call in progress, so whatever the callback captured can go right after.
- **Recycled immutable video frames**: `VideoFramePtr` (`Shared<VideoFrame>`) frames are never written once published; the emulator recycles a frame only after every holder released it.
- **Composable software video filters**: A separate `ZX::VideoFilters` library provides 32 variants across HQ, xBRZ, Scale/AdvMAME, SaI/Eagle, TV, dot matrix, bilinear, nearest neighbour, scanline and RGB mask filters. Consumers opt in by linking and calling it; hardware rendering needs only `ZX::Kit`. See the [filter guide and source credits](src/video/filters/README.md).
- **Exception-based errors**: typed exception hierarchy (`zxkit::Exception`, `IoException`, `FormatException`, `RomMissingException`, `PeripheralException`, `DebuggerException`) thrown straight to the caller.
- **High-Performance Z80 + Z80N CPU**: Passes 1,356/1,356 FUSE Z80 compliance tests + full ZX Spectrum Next Z80N instruction set, with a single-branch `m_activeHooksMask` gating M1, RFSH (R7 edge), RETN, and debugger hooks.
- **64×1 KB Page-Table MMU**: Supports 1 KB, 2 KB, 4 KB, 8 KB, and 16 KB banking, independent read/write pages, prioritized `/ROMCS` peripheral overlays, and CP/M hardware banking flips (HC-2000 ports `0x7E` & `0xC5`/`0xC7` A13 pull-high, CoBra 8255 + `R7` falling-edge flip-flops).
- **Tapes in real time**: TAP and TZX (every block type, loops and calls included) play on the EAR input at T-state accuracy and at any CPU speed, so turbo and custom loaders (Speedlock and co.) load. Standard blocks load instantly through ROM traps; the tape starts and stops by itself when a loader waits for it, and the loaders' edge loops can be fast-forwarded (FUSE's loader detection and acceleration).
- **ZX Printer** — Attach a `zxkit::ZxPrinterPeripheral` to capture BASIC printer output or direct port writes. It supports the thermal ZX Printer, the 128K and Pentagon ROMs' serial output, the +2A/+3/+3e and Scorpion ROMs' parallel output, and the HC-2000's IF-1 serial output. NextBASIC uses the thermal printer path, and the Next can also capture output in 128K compatibility mode. `ZxPrinterPaper` exposes 256-dot scanlines, PBM and PNG encoding, and UTF-8 text recognized from aligned 8×8 glyphs. Unknown glyphs appear as question marks. Captured paper survives a machine reset and holds up to 65,536 scanlines.
- **Floppy disks**: the +3's uPD765 (`.dsk` / EDSK, weak sectors and the Speedlock protection included) and the Beta 128 with TR-DOS built into the Pentagon and the Scorpion (a WD1793, four drives, `.trd` / `.scl`).
- **Romanian CP/M machines**: the HC-2000 boots CP/M (`PRINT USR 14446`) from `.dsk` / raw `.img` disks through its built-in HC Interface 1 uPD765 floppy controller. The CoBra boots BASIC, OPUS and DEVIL on both RAM configurations, and CP/M from ROM or disk on the 80K model, with its floppy board (an 8272 in non-DMA mode driven by a `Z80Ctc` in IM2, four drives, raw and Teledisk images), its keyboard's sixth column and the 80 characters screen.
- **ZX Spectrum Next**: boots NextZXOS straight from an SD card image (`Emulator::insertSdCard`), CSpect style: the ROMs come from the card's FAT file system, and the internal DivMMC (NR 0xB8..0xBB automap) and SPI SD/SDHC card give NextZXOS its storage. `extractZipEntryToFile` streams the official 1GB image out of its distribution zip. Hosts list, read and write the card's files with `Emulator::sdCardVolume()` (FAT12/16/32, long file names).
- **Easily Extendable**: Add custom peripherals or Z80 machines by subclassing `zxkit::Peripheral` or `zxkit::MachineProfile` without modifying framework internals.

## Media tools

Optional CLI, Linux FUSE3 and Midnight Commander tools edit tape, disk, Microdrive
and Next images through a shared library API. See [the media tools guide](docs/media-tools.md)
for build options, format coverage, BASIC conversion and examples. Tools default
to off when ZxKit is consumed with FetchContent.

## SDL frontend

`zx-ui` starts in a Spectrum-style menu with 48K and 128K ROMs embedded
using C++26 `#embed`. The frontend requires CMake 3.30+, SDL 3.2+, a compiler
with C++26 `#embed` support (such as GCC 15+), and `wayland-client` development
files on Linux.

```sh
cmake -S . -B build-sdl -DCMAKE_BUILD_TYPE=Release -DZXKIT_BUILD_SDL_FRONTEND=ON
cmake --build build-sdl --target zx-ui --parallel
SDL_VIDEO_DRIVER=wayland build-sdl/tools/sdl/zx-ui
SDL_VIDEO_DRIVER=x11 build-sdl/tools/sdl/zx-ui --backend gl
```

The default software backend uses shared-memory buffers on Wayland. On the
[Sun Blade 2500](https://bog-dan.go.ro/sun/index.html), the X11 alternative
requests a fixed-function OpenGL 1.3 context for the XVR-1200. Running
`zx-ui --help` shows options for the initial model, audio and a startup file.

- **Keyboard** — F1 or Esc opens the menu. Arrows move or adjust a setting,
  Enter selects, and Esc goes back. F11 toggles fullscreen.
- **Gamepad** — Start opens or closes the menu. D-pad or left stick moves and
  adjusts settings, A selects and B goes back. In emulation, A is fire, B
  presses Spectrum Enter and X presses Space.
- **Raw joystick** — First hat or first two axes move. Button 1 is select/fire
  and button 2 opens the menu or goes back. Buttons 3 and 4 send Spectrum
  Enter and Space during emulation.

Files can open `.sna`, `.z80`, `.szx`, tapes and `.scr` screens. A ZIP can
contain one of those formats as its first file. Save Snapshot writes a new
`.szx` file. The in-app browser and name entry work with a controller.
Options offers fit, integer scaling and stretch, plus Nearest, Linear,
Scanlines, Scale2x, HQ2x and xBRZ 2x filters. Borders has the same per-side
adjustments and presets as Spectacol. Joystick mode offers cursor keys, Kempston
and both Sinclair ports.

zx-ui remembers the machine selected in the Machine menu, display filter, fill,
borders, joystick mode, window size and fullscreen state, and last media folder.
It saves to `settings.conf` in SDL's per-user preferences directory. On Linux
this is `$XDG_DATA_HOME/zxkit/zx-ui` or `~/.local/share/zxkit/zx-ui`. The
`--backend`, `--machine` and `--no-audio` flags apply to the current launch.

## MCP development server

The optional [`zx-mcp` server](tools/mcp/README.md) exposes emulator sessions,
media, BASIC/assembly, debugging, memory analysis, graphics and audio tools to AI
agents. Enable `ZXKIT_BUILD_MCP_TOOL` with a C++26 reflection compiler and
Boost.JSON/Beast and OpenSSL. It supports 48K/128K with embedded ROMs and Next
sessions with downloadable SD firmware.

## Using it

```cpp
#include <zxkit/zxkit.h>

// Headless: the emulator runs right here
zxkit::Emulator emulator({.machineId = "48k", .romResolver = myRomLoader});
emulator.loadMediaFile("game.tap");
const zxkit::VideoFramePtr frame = emulator.runFrames(100);

// Real time, on the Engine's thread
zxkit::CallbackHandle<zxkit::VideoFrameCallback> onFrame([](const zxkit::VideoFramePtr &frame) {
    const auto pixels = frame.readLock(); // RGBA8888, pixels->width() x pixels->height()
    // ... hand it to the GPU
});
zxkit::Engine engine({.machineId = "next"}, {.callbacks = {.videoFrame = onFrame.weak()}});

auto file = zxkit::MediaFile::read("game.nex");      // the slow part, without the lock
engine.emulator().writeLock()->loadMedia(file);      // waits at most a scanline
engine.emulator().writeLock()->setKeyState(zxkit::ZxKey::Space, true);
```

Video uses the traditional 32-pixel border by default. Hosts that offer adjustable borders can construct an
emulator with `EmulatorConfig{.fullBorder = true}` to receive the full scanned frame. `VideoFrame::paperRect()`
locates the 256×192 ULA paper in the frame's native pixel coordinates (including the Timex and Next scaling).
Crop each side in the host to change the displayed margins and aspect ratio without altering emulation or
resetting the machine. Next layers and CoBra's extra text columns can also draw outside the ULA paper rectangle.

### Sinclair Interface 1

Supply the 8 KiB `if1-2.rom` through the ROM resolver, then attach an
`Interface1Peripheral`. `loadMediaFile("cartridge.mdr")` inserts a cartridge
into the first empty drive. Use `Emulator::interface1()` to insert, eject or
export a specific drive by its zero-based index.

The 16K, 48K, 48K NTSC, 128K, grey +2, TC2048 and Spectrum SE profiles support
the Sinclair interface. The emulator disconnects it on incompatible profiles
and reconnects it with the mounted cartridges when returning to a compatible
profile. Microdrive transfers use sector timing approximations. The serial
and ZX Net ports represent disconnected lines.

## Building and testing

Requires CMake 3.25 or newer, a compiler with C++23 support, zlib and threads.
CMake fetches SafeCpp if it is not already available. Without a zlib package
(e.g. MinGW cross builds), it fetches [zlib](https://github.com/madler/zlib) 1.3.2
and links it statically; an installed static ZxKit then includes it.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DZXKIT_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

**After every change, building and passing the full unit test suite is
mandatory before committing or reporting completion.** For emulation-core
changes, run the full suite in both Debug and Release (use a separate
`build-release` directory with `-DCMAKE_BUILD_TYPE=Release`). Assertions remain
enabled in the test executables in both configurations. See [AGENTS.md](AGENTS.md)
for the contributor instructions.

The tests include their media, reference images and ROMs under
[`tests/fixtures`](tests/fixtures/spectrum/README.md). No Spectacol checkout or
external test collection is needed. Missing required ROM fixtures fail the
build configuration instead of silently skipping coverage.

The 23 CTest entries cover the software video filters, CPU, machine, tape and storage tests,
Sinclair timing boundaries, the Butler timing suites, incremental ULA raster
rendering, full-border geometry and an exact BASIC Border image comparison. Five known 128K Butler
failures remain excluded from the passing suite; their case numbers and the
remaining visual ULA differences are documented in the
[fixture README](tests/fixtures/spectrum/README.md).

Next UART, RTC, extended keyboard, NMI and DAC interfaces are described in
[Next devices and host integration](docs/next-devices.md). Host protocols and
networking belong in the consumer; ZxKit remains a standalone library.

The optional collection smoke audit uses Python's standard library and defaults
to bundled fixtures, the built runner and bundled ROMs. It writes its report and
screenshots under `build/spectrum-audit`:

```sh
python3 tests/tools/audit_spectrum_collection.py
```

Smoke completion does not establish a hardware pass. Use `--help` for explicit
collection, runner, ROM-directory and output-directory overrides.

## Checking a machine boots

`build/tests/zxrun` runs a machine headless from a script of key presses and saves screenshots:

```sh
zxrun --machine hc2000 --roms DIR "disk:0:CPM.dsk" wait:150 key:P key:CS+SS key:L type:14446 key:ENTER wait:300 shot:cpm.png
zxrun --machine next --roms DIR --sdcard cspect-next-1gb.img wait:450 key:SPACE wait:250 shot:nextzxos.png
zxrun --machine pentagon --roms DIR "disk:0:game.trd" trdos wait:700 shot:game.png   # TR-DOS runs the disk's "boot"
zxrun --machine cobra_80k --roms DIR "disk:0:KRYS80_CL_SYSDISK.img" wait:100 key:ENTER wait:200 key:D wait:1200 text:"DIR\n" wait:200 shot:cpm.png   # CoBra: the 80K standard boot, D loads CP/M
```

## Importing with CMake `FetchContent`

```cmake
include(FetchContent)
FetchContent_Declare(ZxKit
    GIT_REPOSITORY https://github.com/bog-dan-ro/ZxKit.git
    GIT_TAG master)
FetchContent_MakeAvailable(ZxKit)

target_link_libraries(myapp PUBLIC ZX::Kit)
```

## Coding style

The root `.clang-format` follows Qt-style C++ formatting; see
[the coding style guide](docs/coding-style.md) and [AGENTS.md](AGENTS.md).

## License

GPL-3.0-or-later. See [LICENSE](LICENSE). Third-party test programs, reference
images and ROM fixtures retain their original notices and distribution terms;
see the fixture READMEs and [ROM notice](tests/fixtures/roms/README.copyright).

### Debian packages

Install the build dependencies, including `libsafecpp-dev` and
`libmcppp-dev`, then run `dpkg-buildpackage -us -uc -b` from the source tree.
The offline build runs the test suite and writes `libzxkit-dev`,
`zxkit-tools` and `zxkit-mc` to the parent directory. `libzxkit-dev` depends
on the standalone SafeCpp package for its public headers and CMake target.
[Build dependencies](debian/control)
