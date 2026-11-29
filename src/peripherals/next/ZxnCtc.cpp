/*
    Copyright (c) 2026, BogDan Vatra <bogdan@kde.org>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "zxkit/peripherals/next/ZxnCtc.h"

#include <algorithm>
#include <limits>

namespace zxkit {
namespace {

constexpr uint16_t prescaler(uint8_t control) noexcept
{
    return (control & 0x20) ? 256 : 16;
}

constexpr uint16_t countValue(uint8_t counter) noexcept
{
    return counter ? counter : 256;
}

} // namespace

void ZxnCtc::reset() noexcept
{
    for (auto &ch : m_channels)
        ch = Channel{};
    m_intVectorBase = 0;
}

uint8_t ZxnCtc::readChannel(uint8_t idx) const noexcept
{
    if (idx >= 4)
        return 0xFF;
    return m_channels[idx].downCounter;
}

void ZxnCtc::writeChannel(uint8_t idx, uint8_t val) noexcept
{
    if (idx >= 4)
        return;
    auto &ch = m_channels[idx];
    if (ch.waitingTimeConstant) {
        ch.timeConstant = val;
        if (ch.control & 2)
            ch.downCounter = val;
        ch.waitingTimeConstant = false;
        ch.control &= ~0x02;
        return;
    }

    if ((val & 0x01) == 0) {
        if (idx == 0)
            m_intVectorBase = val & 0xF8;
        return;
    }

    ch.control = val | (ch.control & 2);
    if (ch.control & 2) {
        ch.downCounter = ch.timeConstant;
        ch.prescalerCount = 0;
    } else {
        ch.prescalerCount %= prescaler(ch.control);
    }
    ch.waitingTimeConstant = val & 4;
}

uint8_t ZxnCtc::interruptMask() const noexcept
{
    uint8_t mask = 0;
    for (uint8_t i = 0; i < m_channels.size(); ++i)
        mask |= ((m_channels[i].control >> 7) & 1) << i;
    return mask;
}

void ZxnCtc::setInterruptMask(uint8_t mask) noexcept
{
    for (uint8_t i = 0; i < m_channels.size(); ++i)
        m_channels[i].control = (m_channels[i].control & 0x7F) | (((mask >> i) & 1) << 7);
}

uint32_t ZxnCtc::clocksUntilExpiry() const noexcept
{
    uint32_t earliest = std::numeric_limits<uint32_t>::max();
    for (const auto &ch : m_channels) {
        if (ch.control & 0x42) // Reset or clocked externally in counter mode.
            continue;
        const uint32_t divider = prescaler(ch.control);
        earliest = std::min(earliest,
                            countValue(ch.downCounter) * divider - ch.prescalerCount % divider);
    }
    return earliest == std::numeric_limits<uint32_t>::max() ? 0 : earliest;
}

bool ZxnCtc::tickTstates(uint64_t tstates, Im2Controller &im2) noexcept
{
    bool interrupted = false;
    for (uint8_t i = 0; i < 4; ++i) {
        auto &ch = m_channels[i];
        if (ch.control & 0x42)
            continue;
        const auto divider = prescaler(ch.control);
        const auto total = ch.prescalerCount % divider + tstates;
        const auto steps = total / divider;
        ch.prescalerCount = static_cast<uint16_t>(total % divider);
        const auto remaining = countValue(ch.downCounter);
        if (steps < remaining) {
            ch.downCounter = static_cast<uint8_t>(remaining - steps);
        } else {
            const auto period = countValue(ch.timeConstant);
            ch.downCounter = static_cast<uint8_t>(period - (steps - remaining) % period);
            if (ch.control & 0x80) {
                if (im2.isHardwareIm2Enabled())
                    im2.raiseVector(static_cast<uint8_t>(3 + i));
                interrupted = true;
            }
        }
    }
    return interrupted;
}

void ZxnCtc::saveState(StateWriter &w) const
{
    w.write(m_intVectorBase);
    for (const auto &ch : m_channels) {
        w.write(ch.control);
        w.write(ch.timeConstant);
        w.write(ch.downCounter);
        w.write(ch.prescalerCount);
        w.writeBool(ch.waitingTimeConstant);
    }
}

void ZxnCtc::loadState(StateReader &r)
{
    m_intVectorBase = r.read<uint8_t>();
    for (auto &ch : m_channels) {
        ch.control             = r.read<uint8_t>();
        ch.timeConstant        = r.read<uint8_t>();
        ch.downCounter         = r.read<uint8_t>();
        ch.prescalerCount      = r.read<uint16_t>();
        ch.waitingTimeConstant = r.readBool();
    }
}

} // namespace zxkit
