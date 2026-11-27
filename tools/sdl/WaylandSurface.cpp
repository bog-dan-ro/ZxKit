// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#include "WaylandSurface.h"
#include "Display.h"

#include <wayland-client.h>

#include <algorithm>
#include <bit>
#include <cerrno>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <system_error>

#include <sys/mman.h>
#include <unistd.h>

namespace zxkit::sdlui {
namespace {

[[noreturn]] void systemError(const char *operation)
{
    throw std::system_error(errno, std::generic_category(), operation);
}

struct MemoryFile
{
    int fd = memfd_create("zxkit-backbuffer", MFD_CLOEXEC);
    ~MemoryFile()
    {
        if (fd >= 0)
            close(fd);
    }
};

struct Unmap
{
    int size;
    void operator()(void *pixels) const
    {
        munmap(pixels, size);
    }
};

int bufferSize(int width, int height)
{
    if (width <= 0 || height <= 0 || width > std::numeric_limits<int>::max() / 4 / height)
        throw std::runtime_error("Wayland backbuffer is too large");
    return width * height * 4;
}

} // namespace

struct WaylandSurface::Buffer
{
    std::unique_ptr<void, Unmap> memory;
    std::unique_ptr<wl_buffer, decltype(&wl_buffer_destroy)> handle{ nullptr, wl_buffer_destroy };
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface{ nullptr,
                                                                         SDL_DestroySurface };
    WaylandSurface &owner;
    bool busy = false;

    Buffer(WaylandSurface &owner, int width, int height)
        : memory(nullptr, Unmap{ bufferSize(width, height) }), owner(owner)
    {
        const int size = memory.get_deleter().size;
        const MemoryFile file;
        if (file.fd < 0 || ftruncate(file.fd, size) < 0)
            systemError("Allocate Wayland shared memory");
        auto *mapping = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, file.fd, 0);
        if (mapping == MAP_FAILED)
            systemError("Map Wayland shared memory");
        memory.reset(mapping);

        const std::unique_ptr<wl_shm_pool, decltype(&wl_shm_pool_destroy)> pool{
            wl_shm_create_pool(owner.m_shm.get(), file.fd, size), wl_shm_pool_destroy
        };
        if (!pool)
            throw std::runtime_error("Create Wayland shared memory pool");
        const int pitch = width * 4;
        // The wire format is B, G, R, X bytes regardless of host endianness.
        constexpr auto format = std::endian::native == std::endian::little
                ? SDL_PIXELFORMAT_XRGB8888
                : SDL_PIXELFORMAT_BGRX8888;
        surface.reset(SDL_CreateSurfaceFrom(width, height, format, memory.get(), pitch));
        checkSdl(bool(surface), "Wrap Wayland backbuffer");
        handle.reset(wl_shm_pool_create_buffer(pool.get(), 0, width, height, pitch,
                                               WL_SHM_FORMAT_XRGB8888));
        if (!handle)
            throw std::runtime_error("Create Wayland backbuffer");
        static constexpr wl_buffer_listener listener{
            [](void *data, wl_buffer *) {
                auto &buffer = *static_cast<Buffer *>(data);
                buffer.owner.released(buffer);
            },
        };
        if (wl_buffer_add_listener(handle.get(), &listener, this) < 0)
            throw std::runtime_error("Listen for Wayland backbuffer release");
    }
};

WaylandSurface::WaylandSurface(SDL_Window *window)
    : m_display(static_cast<wl_display *>(SDL_GetPointerProperty(
              SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr))),
      m_surface(static_cast<wl_surface *>(SDL_GetPointerProperty(
              SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr))),
      m_shm(nullptr, wl_shm_destroy),
      m_retryEvent(SDL_RegisterEvents(1))
{
    if (!m_display || !m_surface)
        throw std::runtime_error("Get SDL's Wayland window");
    checkSdl(m_retryEvent != 0, "Register Wayland backbuffer event");

    const std::unique_ptr<wl_registry, decltype(&wl_registry_destroy)> registry{
        wl_display_get_registry(m_display), wl_registry_destroy
    };
    if (!registry)
        throw std::runtime_error("Get Wayland registry");

    static constexpr wl_registry_listener listener{
        [](void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t) {
            auto &presenter = *static_cast<WaylandSurface *>(data);
            if (std::strcmp(interface, wl_shm_interface.name) == 0 && !presenter.m_shm)
                presenter.m_shm.reset(static_cast<wl_shm *>(
                        wl_registry_bind(registry, name, &wl_shm_interface, 1)));
        },
        [](void *, wl_registry *, uint32_t) {},
    };
    if (wl_registry_add_listener(registry.get(), &listener, this) < 0
        || wl_display_roundtrip(m_display) < 0 || !m_shm)
        throw std::runtime_error("Connect to Wayland shared memory");
}

WaylandSurface::~WaylandSurface() = default;

SDL_Surface *WaylandSurface::acquire(int width, int height)
{
    const auto slot = std::ranges::find_if(
            m_buffers, [](const auto &buffer) { return !buffer || !buffer->busy; });
    m_waiting = slot == m_buffers.end();
    if (m_waiting)
        return nullptr;
    if (!*slot || (*slot)->surface->w != width || (*slot)->surface->h != height)
        *slot = std::make_unique<Buffer>(*this, width, height);
    m_acquired = slot->get();
    return m_acquired->surface.get();
}

void WaylandSurface::commit()
{
    m_acquired->busy = true;
    wl_surface_attach(m_surface, m_acquired->handle.get(), 0, 0);
    if (wl_surface_get_version(m_surface) >= WL_SURFACE_DAMAGE_BUFFER_SINCE_VERSION)
        wl_surface_damage_buffer(m_surface, 0, 0, m_acquired->surface->w, m_acquired->surface->h);
    else
        wl_surface_damage(m_surface, 0, 0, INT32_MAX, INT32_MAX);
    wl_surface_commit(m_surface);
    m_acquired = nullptr;
    if (wl_display_flush(m_display) < 0 && errno != EAGAIN)
        systemError("Commit Wayland frame");
}

void WaylandSurface::released(Buffer &buffer)
{
    buffer.busy = false;
    if (m_waiting) {
        m_waiting = false;
        SDL_Event event{};
        event.type = m_retryEvent;
        SDL_PushEvent(&event);
    }
}

} // namespace zxkit::sdlui
