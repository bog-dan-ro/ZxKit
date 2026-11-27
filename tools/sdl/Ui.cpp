// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#include "Ui.h"

#include <algorithm>
#include <utility>

namespace zxkit::sdlui {
namespace {

using namespace std::literals;

constexpr uint32_t ink = 0xff27221c;
constexpr uint32_t muted = 0xff60554a;
constexpr uint32_t paper = 0xffe6ebf0;
constexpr uint32_t panel = 0xfff1f4f7;
constexpr uint32_t focus = 0xff733720;
constexpr uint32_t onFocus = 0xffffffff;
constexpr uint32_t line = 0xffb1bac6;
constexpr std::array<uint32_t, 4> stripes{ 0xff5351db, 0xff58c9ef, 0xff7eba49, 0xffd1a32b };

constexpr int listX = 18;
constexpr int listY = 68;
constexpr int listWidth = Canvas::width - 2 * listX;
constexpr int rowHeight = 20;
constexpr int visibleRows = 9;
constexpr int footerY = 257;

constexpr int keyX = 24;
constexpr int keyY = 110;
constexpr int keyWidth = 33;
constexpr int keyHeight = 25;
constexpr int keyColumns = 10;
constexpr int keyRows = 5;
constexpr int backspace = 39;
constexpr int saveKey = 40;
constexpr int clearKey = 45;
constexpr int nameLength = 40;
constexpr auto keys = "1234567890qwertyuiopasdfghjkl-zxcvbnm_ <"sv;

} // namespace

Canvas::Canvas(Font font) : m_font(font) { }

void Canvas::fill(SDL_Rect rect, uint32_t color)
{
    const SDL_Rect bounds{ 0, 0, width, height };
    SDL_Rect clipped;
    if (!SDL_GetRectIntersection(&rect, &bounds, &clipped))
        return;
    for (int y = clipped.y; y < clipped.y + clipped.h; ++y)
        std::fill_n(m_pixels.data() + y * width + clipped.x, clipped.w, color);
}

void Canvas::text(int x, int y, std::string_view value, uint32_t color, int scale, int columns)
{
    if (scale <= 0 || scale > height / 8 || x < 0 || x >= width || y < 0 || y > height - 8 * scale)
        return;
    columns = std::min(columns, (width - x) / (8 * scale));
    bool continuation = false;
    for (unsigned char character : value) {
        if (continuation && (character & 0xc0) == 0x80)
            continue;
        continuation = character >= 128;
        if (columns-- <= 0)
            break;
        if (character < 32 || character >= 127)
            character = '?';
        const auto glyph = m_font.subspan(size_t(character - 32) * 8, 8);
        for (int row = 0; row < 8; ++row) {
            for (int bit = 0; bit < 8; ++bit) {
                if (glyph[row] & (0x80 >> bit))
                    for (int line = 0; line < scale; ++line)
                        std::fill_n(m_pixels.data() + (y + row * scale + line) * width + x
                                            + bit * scale,
                                    scale, color);
            }
        }
        x += 8 * scale;
    }
}

void Canvas::frame(std::string_view title, std::string_view subtitle, std::string_view hints,
                   std::string_view back)
{
    fill({ 0, 0, width, height }, paper);
    fill({ 0, 0, width, 5 }, ink);
    fill({ 12, 15, width - 24, footerY - 20 }, panel);
    for (size_t index = 0; index < stripes.size(); ++index)
        fill({ width - 18 - int(stripes.size() - index) * 13, 24, 10, 4 }, stripes[index]);
    text(20, 21, title, ink, 2, 18);
    text(20, 48, subtitle, muted);
    fill({ listX, 61, listWidth, 1 }, line);
    fill({ 12, footerY, width - 24, 1 }, line);
    text(20, 269, hints, muted, 1, 33);
    text(300, 269, back, ink, 1, 8);
}

Menu::Menu(std::string title, std::string subtitle, std::vector<Row> rows)
    : m_title(std::move(title)), m_subtitle(std::move(subtitle)), m_rows(std::move(rows))
{
}

void Menu::draw(Canvas &canvas, std::string_view back) const
{
    const auto hints = m_rows.empty()    ? ""sv
            : m_rows[m_selection].adjust ? "LEFT / RIGHT  Change"sv
                                         : "ENTER / A  Select"sv;
    canvas.frame(m_title, m_subtitle, hints, back);
    for (int index = m_first; index < std::min(int(m_rows.size()), m_first + visibleRows);
         ++index) {
        const auto &row = m_rows[index];
        const bool selected = index == m_selection;
        const int y = listY + (index - m_first) * rowHeight;
        const uint32_t color = selected ? onFocus : ink;
        if (selected) {
            canvas.fill({ listX, y, listWidth, rowHeight - 1 }, focus);
            canvas.text(listX + 5, y + 5, ">"sv, color);
        }
        const std::string value = row.value ? row.value() : std::string{};
        const int columns = std::min(19, int(value.size()));
        canvas.text(listX + 20, y + 5, row.text, color, 1, 39 - columns);
        if (!value.empty())
            canvas.text(listX + listWidth - 10 - columns * 8, y + 5, value,
                        selected ? onFocus : muted, 1, columns);
    }
    if (m_first > 0)
        canvas.text(369, listY, "^"sv, muted);
    if (m_first + visibleRows < int(m_rows.size()))
        canvas.text(369, listY + (visibleRows - 1) * rowHeight + 6, "v"sv, muted);
}

bool Menu::handle(Action action)
{
    if (m_rows.empty())
        return false;
    auto &row = m_rows[m_selection];
    switch (action) {
    case Action::Up:
        return scroll(-1);
    case Action::Down:
        return scroll(1);
    case Action::Accept:
        if (row.activate) {
            row.activate();
            return true;
        }
        [[fallthrough]];
    case Action::Left:
    case Action::Right:
        if (row.adjust) {
            row.adjust(action == Action::Left ? -1 : 1);
            return true;
        }
        break;
    default:
        break;
    }
    return false;
}

bool Menu::click(int x, int y)
{
    if (x < listX || x >= listX + listWidth || y < listY || y >= listY + visibleRows * rowHeight)
        return false;
    const int index = m_first + (y - listY) / rowHeight;
    if (index >= int(m_rows.size()))
        return false;
    m_selection = index;
    if (!m_rows[index].adjust)
        handle(Action::Accept);
    else if (x >= listX + listWidth - 82)
        handle(x < listX + listWidth - 43 ? Action::Left : Action::Right);
    return true;
}

bool Menu::scroll(int rows)
{
    if (m_rows.empty())
        return false;
    const int selection = std::clamp(m_selection + rows, 0, int(m_rows.size()) - 1);
    m_first = std::clamp(m_first, std::max(0, selection - visibleRows + 1), selection);
    return std::exchange(m_selection, selection) != selection;
}

TextEntry::TextEntry(std::string title, std::string initial,
                     std::function<void(std::string_view)> submit)
    : m_title(std::move(title)), m_value(std::move(initial)), m_submit(std::move(submit))
{
}

void TextEntry::draw(Canvas &canvas, std::string_view back) const
{
    canvas.frame(m_title, "Name the snapshot (.szx)"sv, "TYPE or ARROWS + A"sv, back);
    canvas.fill({ listX + 6, 74, listWidth - 12, 23 }, paper);
    canvas.text(31, 81, m_value, ink, 1, nameLength);
    if (m_value.size() < nameLength)
        canvas.fill({ 31 + int(m_value.size()) * 8, 90, 6, 1 }, focus);

    for (int index = 0; index < keyRows * keyColumns; ++index) {
        const int row = index / keyColumns;
        const int column = index % keyColumns;
        const bool command = row == lastRow;
        const bool selected =
                row == m_row && (command ? column / 5 == m_column / 5 : column == m_column);
        if (command && index != saveKey && index != clearKey)
            continue;
        const int x = keyX + column * keyWidth;
        const int y = keyY + row * keyHeight;
        const int width = (command ? keyColumns / 2 : 1) * keyWidth;
        canvas.fill({ x, y, width - 3, keyHeight - 3 }, selected ? focus : paper);
        const uint32_t color = selected ? onFocus : ink;
        if (command)
            canvas.text(x + width / 2 - 20, y + 6, index == saveKey ? "SAVE"sv : "CLEAR"sv, color);
        else if (index == backspace)
            canvas.text(x + 4, y + 6, "DEL"sv, color);
        else if (keys[index] == ' ')
            canvas.text(x + 9, y + 6, "SP"sv, color);
        else
            canvas.text(x + 11, y + 6, keys.substr(index, 1), color);
    }
}

bool TextEntry::activate()
{
    if (m_row == lastRow) {
        if (m_column < keyColumns / 2)
            submit();
        else
            m_value.clear();
        return true;
    }
    const int index = m_row * keyColumns + m_column;
    if (index >= backspace)
        return erase();
    return text(keys.substr(index, 1));
}

bool TextEntry::handle(Action action)
{
    switch (action) {
    case Action::Up:
        m_row = (m_row + keyRows - 1) % keyRows;
        break;
    case Action::Down:
        m_row = (m_row + 1) % keyRows;
        break;
    case Action::Left:
        m_column = (m_column + keyColumns - (m_row == lastRow ? keyColumns / 2 : 1)) % keyColumns;
        break;
    case Action::Right:
        m_column = (m_column + (m_row == lastRow ? keyColumns / 2 : 1)) % keyColumns;
        break;
    case Action::Accept:
        return activate();
    default:
        return false;
    }
    return true;
}

bool TextEntry::click(int x, int y)
{
    if (x < keyX || x >= keyX + keyColumns * keyWidth || y < keyY
        || y >= keyY + keyRows * keyHeight)
        return false;
    m_column = (x - keyX) / keyWidth;
    m_row = (y - keyY) / keyHeight;
    activate();
    return true;
}

bool TextEntry::text(std::string_view input)
{
    const auto start = m_value.size();
    for (const char character : input) {
        if (m_value.size() == nameLength)
            break;
        if ((character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z')
            || (character >= '0' && character <= '9') || character == '-' || character == '_'
            || character == ' ')
            m_value.push_back(character);
    }
    return m_value.size() != start;
}

bool TextEntry::erase()
{
    if (m_value.empty())
        return false;
    m_value.pop_back();
    return true;
}

void TextEntry::submit()
{
    m_submit(m_value);
}

void Pages::push(std::shared_ptr<Page> page)
{
    m_pages.push_back(std::move(page));
    ++m_revision;
}

void Pages::replace(std::shared_ptr<Page> page)
{
    m_pages.back() = std::move(page);
    ++m_revision;
}

void Pages::pop()
{
    if (visible()) {
        m_pages.pop_back();
        ++m_revision;
    }
}

void Pages::close()
{
    if (visible()) {
        m_pages.clear();
        ++m_revision;
    }
}

void Pages::draw(Canvas &canvas) const
{
    m_pages.back()->draw(canvas, m_pages.size() == 1 ? "RESUME"sv : "B / ESC"sv);
}

void Pages::handle(Action action)
{
    if (!visible())
        return;
    const auto page = m_pages.back();
    if (action == Action::Back)
        pop();
    else if (page->handle(action))
        ++m_revision;
}

void Pages::click(int x, int y)
{
    if (!visible())
        return;
    const auto page = m_pages.back();
    if (y >= footerY && x >= 290)
        pop();
    else if (page->click(x, y))
        ++m_revision;
}

void Pages::scroll(int rows)
{
    if (!visible())
        return;
    const auto page = m_pages.back();
    if (page->scroll(rows))
        ++m_revision;
}

void Pages::text(std::string_view text)
{
    if (visible() && m_pages.back()->text(text))
        ++m_revision;
}

void Pages::erase()
{
    if (visible() && m_pages.back()->erase())
        ++m_revision;
}

void Pages::submit()
{
    if (visible()) {
        const auto page = m_pages.back();
        page->submit();
    }
}

} // namespace zxkit::sdlui
