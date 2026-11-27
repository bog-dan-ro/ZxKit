// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <memory>

struct wl_buffer;
struct wl_display;
struct wl_shm;
struct wl_surface;

namespace zxkit::sdlui {

class WaylandSurface
{
public:
    explicit WaylandSurface(SDL_Window *window);
    ~WaylandSurface();

    SDL_Surface *acquire(int width, int height);
    void commit();

private:
    struct Buffer;
    void released(Buffer &buffer);

    wl_display *m_display;
    wl_surface *m_surface;
    std::unique_ptr<wl_shm, void (*)(wl_shm *)> m_shm;
    std::array<std::unique_ptr<Buffer>, 2> m_buffers;
    Buffer *m_acquired = nullptr;
    Uint32 m_retryEvent;
    bool m_waiting = false;
};

} // namespace zxkit::sdlui
