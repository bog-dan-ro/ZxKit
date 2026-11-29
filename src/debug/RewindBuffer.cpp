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

#include "zxkit/debug/RewindBuffer.h"

#include "zxkit/core/Exception.h"

#include <algorithm>
#include <utility>

namespace zxkit {

void RewindBuffer::setCapacity(std::size_t maxFrames)
{
    m_maxFrames = maxFrames;
    if (!maxFrames)
        std::vector<uint8_t>{}.swap(m_spareBuffer);
    evict();
}

void RewindBuffer::setMemoryBudget(std::size_t bytes)
{
    m_maxBytes = bytes;
    if (m_spareBuffer.capacity() > bytes)
        std::vector<uint8_t>{}.swap(m_spareBuffer);
    evict();
}

void RewindBuffer::clear() noexcept
{
    m_frames.clear();
    m_totalBytes = 0;
    std::vector<uint8_t>{}.swap(m_spareBuffer);
}

void RewindBuffer::evict()
{
    while (!m_frames.empty() && (m_frames.size() > m_maxFrames || m_totalBytes > m_maxBytes)) {
        auto &discarded = m_frames.front().state;
        m_totalBytes -= discarded.size();
        if (m_maxFrames && discarded.capacity() <= m_maxBytes
            && discarded.capacity() > m_spareBuffer.capacity()) {
            m_spareBuffer = std::move(discarded);
            m_spareBuffer.clear();
        }
        const auto nexFile = std::move(m_frames.front().nexFile);
        m_frames.pop_front();
        if (nexFile && !containsNexFile(nexFile))
            m_totalBytes -= nexFile->size();
    }
}

std::vector<uint8_t> RewindBuffer::takeSpareBuffer() noexcept
{
    return std::exchange(m_spareBuffer, {});
}

void RewindBuffer::pushSnapshot(std::vector<uint8_t> stateBytes)
{
    pushSnapshot(Snapshot{ std::move(stateBytes), {} });
}

bool RewindBuffer::containsNexFile(
        const std::shared_ptr<const std::vector<uint8_t>> &file) const noexcept
{
    return std::ranges::any_of(
            m_frames, [&file](const Snapshot &snapshot) { return snapshot.nexFile == file; });
}

void RewindBuffer::pushSnapshot(Snapshot snapshot)
{
    const auto stateSize = snapshot.state.size();
    const auto &file = snapshot.nexFile;
    if (!m_maxFrames || stateSize > m_maxBytes || (file && file->size() > m_maxBytes - stateSize))
        return;
    const auto sharedSize = file && !containsNexFile(file) ? file->size() : 0;
    m_frames.push_back(std::move(snapshot));
    m_totalBytes += stateSize + sharedSize;
    evict();
}

std::vector<uint8_t> RewindBuffer::popStepsBack(std::size_t steps)
{
    return popSnapshot(steps).state;
}

RewindBuffer::Snapshot RewindBuffer::popSnapshot(std::size_t steps)
{
    if (m_frames.empty())
        throw DebuggerException("Rewind buffer is empty");

    Snapshot chosen;
    const std::size_t count = std::min(steps, m_frames.size());
    for (std::size_t i = 0; i < count; ++i) {
        chosen = std::move(m_frames.back());
        m_frames.pop_back();
        m_totalBytes -= chosen.state.size();
        if (chosen.nexFile && !containsNexFile(chosen.nexFile))
            m_totalBytes -= chosen.nexFile->size();
    }
    return chosen;
}

} // namespace zxkit
