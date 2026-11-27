// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#include "Support.h"
#include "../EmbeddedSpectrumRoms.h"

namespace zxkit::mcp_tool {

std::vector<uint8_t> embeddedRom(std::string_view name)
{
    const auto rom = embedded::spectrumRom(name);
    return { rom.begin(), rom.end() };
}

} // namespace zxkit::mcp_tool
