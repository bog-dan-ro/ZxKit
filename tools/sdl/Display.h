// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <memory>

namespace zxkit::sdlui {

enum class Backend { Software, OpenGl };
enum class Fill { Fit, Integer, Stretch };

struct Image
{
    // Native-endian words with alpha in the high byte and red in the low byte.
    const uint32_t *pixels;
    int width;
    int height;
    int pitch;
};

SDL_Rect fitImage(int width, int height, int outputWidth, int outputHeight, Fill fill);
void checkSdl(bool success, const char *operation);

class Display
{
public:
    Display(const char *title, int width, int height, Backend backend);
    ~Display();

    SDL_Window *window() const
    {
        return m_window.get();
    }
    SDL_Rect fit(int width, int height, Fill fill) const;
    bool present(Image image, SDL_Rect crop, SDL_Rect destination, bool linear);

private:
    struct Gl;
    struct Software;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> m_window{ nullptr,
                                                                        SDL_DestroyWindow };
    std::unique_ptr<Gl> m_gl;
    std::unique_ptr<Software> m_software;
};

} // namespace zxkit::sdlui
