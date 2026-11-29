/*
    Copyright (c) 2026, BogDan Vatra <bogdan@kde.org>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program. If not, see <http://www.gnu.org/licenses/>.
*/

#include <zxkit/zxkit.h>
#include <algorithm>
#include <array>
#include <vector>
#include <cassert>
#include <print>
#include <string>

using namespace zxkit;

void rasterCrops()
{
    Mmu mmu;
    const auto bank = mmu.registerBank("ram", 16384, true);
    auto bytes = mmu.bank(bank).bytes();
    for (std::size_t n = 0; n < bytes.size(); ++n)
        bytes[n] = uint8_t(n * 17 + n / 7);
    UlaRenderer ula;
    ula.setVramSource(bank, 0);
    ula.setBorderColor(3);
    ula.setBorderMargins({48, 56, 48, 56});
    VideoFrame full;
    ula.renderFullFrame(mmu, full);

    for (const auto margins : {BorderMargins{0, 0, 0, 0}, BorderMargins{1, 3, 7, 5},
                               BorderMargins{48, 56, 48, 56}, BorderMargins{32, 32, 32, 32}}) {
        ula.setBorderMargins(margins);
        ula.beginRasterFrame(kTimings48k);
        ula.renderUntil(kTimings48k.tstatesPerFrame(), mmu);
        VideoFrame frame;
        for (uint32_t y = 0; y < ula.outputHeight(); ++y)
            ula.copyRasterScanline(y, frame);
        assert(frame.width() == margins.left + 256u + margins.right);
        assert(frame.height() == margins.top + 192u + margins.bottom);
        for (uint32_t y = 0; y < frame.height(); ++y)
            for (uint32_t x = 0; x < frame.width(); ++x)
                assert(frame.pixel(x, y) == full.pixel(x + 48 - margins.left, y + 56 - margins.top));
    }

    // A colour transition in a region the old 32-line crop never captured.
    ula.setBorderMargins({48, 56, 48, 56});
    ula.setBorderColor(2);
    ula.beginRasterFrame(kTimings48k);
    const uint32_t first = kTimings48k.firstScreenTstate() - 56 * 224 - 24;
    ula.renderUntil(first + 10, mmu);
    ula.setBorderColor(1);
    ula.renderUntil(first + 176, mmu);
    VideoFrame frame;
    ula.copyRasterScanline(0, frame);
    for (unsigned x = 0; x < 352; ++x)
        assert(frame.pixel(x, 0) == kStandardZxPalette[x < 20 ? 2 : 1]);
}

// Bulk raster spans must match stopping at every clock, including writes at
// non-character boundaries and odd/zero crops that straddle the first fetch.
void rasterChunking()
{
    Mmu mmu;
    const auto bank = mmu.registerBank("ram", 16384, true);
    auto bytes = mmu.bank(bank).bytes();
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = uint8_t(i * 37);
    for (const auto timings : {kTimings48k, kTimings128k}) {
        for (const auto margins : {BorderMargins{0, 0, 0, 0}, BorderMargins{1, 3, 7, 5},
                                   BorderMargins{32, 32, 32, 32}, BorderMargins{48, 56, 48, 56}}) {
            UlaRenderer bulk, tick;
            for (auto *ula : {&bulk, &tick}) {
                ula->setVramSource(bank, 0);
                ula->setBorderMargins(margins);
                ula->beginRasterFrame(timings);
            }
            uint32_t cursor = 0;
            for (uint32_t end = 113; cursor < timings.tstatesPerFrame(); end += 113) {
                end = std::min(end, timings.tstatesPerFrame());
                bulk.renderUntil(end, mmu);
                while (cursor < end) tick.renderUntil(++cursor, mmu);
                const uint8_t colour = uint8_t((end / 113) & 7);
                bulk.setBorderColor(colour);
                tick.setBorderColor(colour);
                bytes[(end * 17) & 0x1fff] ^= uint8_t(end);
            }
            VideoFrame a, b;
            for (uint32_t y = 0; y < bulk.outputHeight(); ++y) {
                bulk.copyRasterScanline(y, a);
                tick.copyRasterScanline(y, b);
            }
            assert(std::ranges::equal(a.pixels(), b.pixels()));
        }
    }
}

void frameBoundaries()
{
    Emulator full({.fullBorder = true}), reference;
    full.runScanline();
    reference.runScanline();
    const auto time = full.clock().totalTstates();
    const auto pc = full.cpu().registers().PC;
    const auto refreshed = full.refreshFrame();
    assert(refreshed.readLock()->width() == 352 && refreshed.readLock()->height() == 311);
    assert(full.clock().totalTstates() == time && full.cpu().registers().PC == pc);
    full.runFrames(2);
    reference.runFrames(2);
    assert(full.clock().totalTstates() == reference.clock().totalTstates());
    assert(full.cpu().registers().PC == reference.cpu().registers().PC);
    assert(full.saveSnapshot() == reference.saveSnapshot());
    const auto paper = full.lastFrame().readLock()->paperRect();
    assert((paper == VideoFrame::PaperRect{48, 63, 256, 192}));
    const auto saved = full.saveSnapshot();
    full.loadSnapshot(saved, ".szx");
    assert(full.refreshFrame().readLock()->paperRect() == paper);
    assert(reference.lastFrame().readLock()->width() == 320);
}

void rasterCacheTransitions()
{
    using namespace std::literals;
    Mmu mmu;
    const auto bank = mmu.registerBank("ram"s, 16384, true);
    auto bytes = mmu.bank(bank).bytes();
    for (std::size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = uint8_t(i * 37 + i / 11);

    UlaRenderer cached;
    cached.setVramSource(bank, 0);
    for (unsigned frame = 0; frame < 40; ++frame) {
        // Include equal-size crops with different paper origins, FLASH changes,
        // reset, and reconnecting VRAM after border pixels replaced the paper.
        if (frame == 1)
            cached.setBorderMargins({ 1, 3, 7, 5 });
        if (frame == 2)
            cached.setBorderMargins({ 7, 5, 1, 3 });
        if (frame == 3)
            cached.setBorderMargins({ 128, 32, 64, 32 });
        if (frame == 4)
            cached.setBorderMargins({ 0, 0, 0, 0 });
        if (frame == 5)
            cached.setBorderMargins({ 48, 56, 48, 56 });
        if (frame == 10)
            cached.setVramSource(0, 0);
        if (frame == 11)
            cached.setVramSource(bank, 0);
        if (frame == 20) {
            cached.reset();
            cached.setVramSource(bank, 0);
        }
        bytes[(frame * 17) % 0x1800] ^= uint8_t(frame + 1);
        bytes[0x1800 + frame] ^= 0xc7;

        StateWriter saved;
        cached.saveState(saved);
        UlaRenderer reference;
        StateReader reader(saved.data());
        reference.loadState(reader);
        reference.setBorderMargins(cached.borderMargins());

        cached.beginRasterFrame(kTimings48k);
        cached.renderUntil(kTimings48k.tstatesPerFrame(), mmu);
        VideoFrame actual;
        VideoFrame expected;
        for (uint32_t y = 0; y < cached.outputHeight(); ++y) {
            cached.copyRasterScanline(y, actual);
            reference.renderScanline(y, mmu, expected);
        }
        assert(std::ranges::equal(actual.pixels(), expected.pixels()));
        cached.advanceFlashCounter();
    }
}

void machineCrops()
{
    for (const char *id :
         { "48k", "128k", "plus3", "pentagon", "tc2048", "ts2068", "se", "cobra_80k", "next" }) {
        Emulator normal({.machineId = id}), full({.machineId = id, .fullBorder = true});
        for (const bool hires : {false, true}) {
            if (hires && std::string_view(id) != "tc2048")
                continue;
            if (hires) {
                normal.ioBus().write(0xFF, 6);
                full.ioBus().write(0xFF, 6);
            }
            const auto native = normal.refreshFrame();
            const auto original = native.readLock();
            const auto enlarged = full.refreshFrame();
            const auto image = enlarged.readLock();
            const auto paper = image->paperRect();
            const uint32_t scaleX = paper.width / 256;
            const uint32_t scaleY = paper.height / 192;
            assert(image->width() >= original->width() && image->height() >= original->height());
            for (uint32_t y = 0; y < original->height(); ++y)
                for (uint32_t x = 0; x < original->width(); ++x)
                    assert(image->pixel(x + paper.x - 32 * scaleX, y + paper.y - 32 * scaleY) == original->pixel(x, y));
        }
        const auto running = full.runFrames();
        const auto paused = full.refreshFrame();
        assert(running.readLock()->width() == paused.readLock()->width());
        assert(running.readLock()->height() == paused.readLock()->height());
        assert(running.readLock()->paperRect() == paused.readLock()->paperRect());
    }
}

void hiddenCopper()
{
    for (const bool fullBorder : {false, true}) {
        Emulator e({.machineId = "next", .fullBorder = fullBorder});
        auto &next = dynamic_cast<ZxNextMachine &>(e.machine());
        auto &copper = next.copper();
        for (uint8_t byte : { 0x81, 44, 0x4A, 0xA5, 0xFF, 0xFF }) // WAIT 300
            copper.writeData8(byte);
        copper.setControlHi(0x40);
        const auto &timings = e.clock().timings();
        const auto line = timings.topBorderLines + 300 - timings.linesPerFrame;
        for (int n = 0; n < line; ++n)
            e.runScanline();
        assert(next.nextReg().peek(0x4A) != 0xA5);
        e.runScanline();
        assert(next.nextReg().peek(0x4A) == 0xA5);
    }
}

void framePublication()
{
    using namespace std::literals;
    Emulator frames({ .fullBorder = true });
    Emulator scanlines({ .fullBorder = true });
    for (auto *emulator : { &frames, &scanlines }) {
        auto &mmu = emulator->mmu();
        auto bytes = mmu.bank(mmu.findBank("ram"sv)).bytes();
        for (std::size_t index = 0; index < 0x1b00; ++index)
            bytes[index] = uint8_t(index * 37 + index / 11);
        // Change the border and speaker throughout the visible raster.
        constexpr std::array<uint8_t, 9> program{
            0x3e, 0, 0xd3, 0xfe, 0x3c, 0xe6, 0x1f, 0x18, 0xf9
        };
        for (std::size_t index = 0; index < program.size(); ++index)
            mmu.poke(uint16_t(0x8000 + index), program[index]);
        emulator->cpu().registers().PC = 0x8000;
    }

    VideoFramePtr retained;
    std::vector<uint32_t> retainedPixels;
    for (unsigned frameNumber = 0; frameNumber < 4; ++frameNumber) {
        unsigned line = 0;
        for (;;) {
            // A paused preview must preserve the partially completed raster.
            if (frameNumber == 1 && line == 100)
                scanlines.refreshFrame();
            const auto published = scanlines.lastFrame();
            const auto status = scanlines.runScanline();
            if (status == RunStatus::FrameDone)
                break;
            assert(status == RunStatus::LineDone);
            assert(scanlines.lastFrame().owner() == published.owner());
            ++line;
        }
        assert(frames.runFrame() == RunStatus::FrameDone);
        const auto complete = frames.lastFrame().readLock();
        const auto stepped = scanlines.lastFrame().readLock();
        assert(std::ranges::equal(complete->pixels(), stepped->pixels()));
        assert(std::ranges::equal(frames.audioSamples(), scanlines.audioSamples()));
        assert(frames.saveSnapshot() == scanlines.saveSnapshot());
        if (frameNumber == 0) {
            retained = frames.lastFrame();
            retainedPixels.assign(complete->pixels().begin(), complete->pixels().end());
        } else {
            const auto previous = retained.readLock();
            assert(std::ranges::equal(previous->pixels(), retainedPixels));
        }
    }
}

int main()
{
    rasterCrops();
    rasterChunking();
    rasterCacheTransitions();
    frameBoundaries();
    machineCrops();
    hiddenCopper();
    framePublication();
    std::println("Full border frames: raster effects, paper metadata, machine state and Copper passed");
}
