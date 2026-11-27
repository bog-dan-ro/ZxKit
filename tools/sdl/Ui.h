// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Display.h"

#include <array>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace zxkit::sdlui {

enum class Action { Up, Down, Left, Right, Accept, Back };

class Canvas
{
public:
    static constexpr int width = 384;
    static constexpr int height = 288;
    using Font = std::span<const uint8_t, 96 * 8>; // ASCII 32–127, one byte per row

    explicit Canvas(Font font);

    Image image() const
    {
        return { m_pixels.data(), width, height, width * int(sizeof(uint32_t)) };
    }
    void fill(SDL_Rect rect, uint32_t color);
    void text(int x, int y, std::string_view value, uint32_t color, int scale = 1,
              int columns = 42);
    void frame(std::string_view title, std::string_view subtitle, std::string_view hints,
               std::string_view back);

private:
    Font m_font;
    std::array<uint32_t, width * height> m_pixels;
};

struct Row
{
    std::string text;
    std::function<void()> activate;
    std::function<std::string()> value = {};
    std::function<void(int)> adjust = {};
};

class Page
{
public:
    virtual ~Page() = default;
    virtual void draw(Canvas &canvas, std::string_view back) const = 0;
    virtual bool handle(Action action) = 0;
    virtual bool click(int, int)
    {
        return false;
    }
    virtual bool scroll(int)
    {
        return false;
    }
    virtual bool acceptsText() const
    {
        return false;
    }
    virtual bool text(std::string_view)
    {
        return false;
    }
    virtual bool erase()
    {
        return false;
    }
    virtual void submit() { }
};

class Menu : public Page
{
public:
    Menu(std::string title, std::string subtitle, std::vector<Row> rows);
    void draw(Canvas &canvas, std::string_view back) const override;
    bool handle(Action action) override;
    bool click(int x, int y) override;
    bool scroll(int rows) override;

private:
    std::string m_title;
    std::string m_subtitle;
    std::vector<Row> m_rows;
    int m_selection = 0;
    int m_first = 0;
};

class TextEntry : public Page
{
public:
    TextEntry(std::string title, std::string initial, std::function<void(std::string_view)> submit);
    void draw(Canvas &canvas, std::string_view back) const override;
    bool handle(Action action) override;
    bool click(int x, int y) override;
    bool acceptsText() const override
    {
        return true;
    }
    bool text(std::string_view text) override;
    bool erase() override;
    void submit() override;

private:
    bool activate();

    std::string m_title;
    std::string m_value;
    std::function<void(std::string_view)> m_submit;
    static constexpr int lastRow = 4;
    int m_column = 0;
    int m_row = lastRow;
};

class Pages
{
public:
    void push(std::shared_ptr<Page> page);
    void replace(std::shared_ptr<Page> page);
    void pop();
    void close();
    bool visible() const
    {
        return !m_pages.empty();
    }
    bool acceptsText() const
    {
        return visible() && m_pages.back()->acceptsText();
    }
    uint64_t revision() const
    {
        return m_revision;
    }

    void draw(Canvas &canvas) const;
    void handle(Action action);
    void click(int x, int y);
    void scroll(int rows);
    void text(std::string_view text);
    void erase();
    void submit();

private:
    std::vector<std::shared_ptr<Page>> m_pages;
    uint64_t m_revision = 0;
};

} // namespace zxkit::sdlui
