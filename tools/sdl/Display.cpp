// Copyright (c) 2026, BogDan Vatra. SPDX-License-Identifier: GPL-3.0-or-later
#include "Display.h"

#ifdef ZXKIT_SDL_WAYLAND
#include "WaylandSurface.h"
#endif

#include <SDL3/SDL_opengl.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <stdexcept>
#include <string_view>

namespace zxkit::sdlui {

void checkSdl(bool success, const char *operation)
{
    if (!success)
        throw std::runtime_error(std::format("{}: {}", operation, SDL_GetError()));
}

SDL_Rect fitImage(int width, int height, int outputWidth, int outputHeight, Fill fill)
{
    if (fill == Fill::Stretch)
        return { 0, 0, outputWidth, outputHeight };
    double scale = std::min(double(outputWidth) / width, double(outputHeight) / height);
    if (fill == Fill::Integer)
        scale = scale >= 1.0 ? std::floor(scale) : 1.0 / std::ceil(1.0 / scale);
    const int displayWidth = std::max(1, int(std::round(width * scale)));
    const int displayHeight = std::max(1, int(std::round(height * scale)));
    return { (outputWidth - displayWidth) / 2, (outputHeight - displayHeight) / 2, displayWidth,
             displayHeight };
}

namespace {

template <typename Function> Function glProc(const char *name)
{
    const auto proc = reinterpret_cast<Function>(SDL_GL_GetProcAddress(name));
    checkSdl(proc != nullptr, name);
    return proc;
}

constexpr uint8_t backdrop = 16;

} // namespace

struct Display::Gl
{
    struct Context
    {
        explicit Context(SDL_Window *window) : id(SDL_GL_CreateContext(window))
        {
            checkSdl(id != nullptr, "Create OpenGL 1.3 context");
        }
        ~Context()
        {
            SDL_GL_DestroyContext(id);
        }

        SDL_GLContext id;
    } context;

    decltype(&glViewport) viewport = glProc<decltype(&glViewport)>("glViewport");
    decltype(&glClearColor) clearColor = glProc<decltype(&glClearColor)>("glClearColor");
    decltype(&glClear) clear = glProc<decltype(&glClear)>("glClear");
    decltype(&glEnable) enable = glProc<decltype(&glEnable)>("glEnable");
    decltype(&glGenTextures) genTextures = glProc<decltype(&glGenTextures)>("glGenTextures");
    decltype(&glBindTexture) bindTexture = glProc<decltype(&glBindTexture)>("glBindTexture");
    decltype(&glTexImage2D) texImage = glProc<decltype(&glTexImage2D)>("glTexImage2D");
    decltype(&glTexSubImage2D) texSubImage = glProc<decltype(&glTexSubImage2D)>("glTexSubImage2D");
    decltype(&glTexParameteri) texParameter = glProc<decltype(&glTexParameteri)>("glTexParameteri");
    decltype(&glPixelStorei) pixelStore = glProc<decltype(&glPixelStorei)>("glPixelStorei");
    decltype(&glBegin) begin = glProc<decltype(&glBegin)>("glBegin");
    decltype(&glEnd) end = glProc<decltype(&glEnd)>("glEnd");
    decltype(&glTexCoord2f) texCoord = glProc<decltype(&glTexCoord2f)>("glTexCoord2f");
    decltype(&glVertex2i) vertex = glProc<decltype(&glVertex2i)>("glVertex2i");
    decltype(&glGetString) getString = glProc<decltype(&glGetString)>("glGetString");
    decltype(&glGetError) getError = glProc<decltype(&glGetError)>("glGetError");

    int textureWidth = 0;
    int textureHeight = 0;
    bool linear = false;

    explicit Gl(SDL_Window *window) : context(window)
    {
        SDL_GL_SetSwapInterval(0);
        // EGL can leave GL_INVALID_ENUM after querying GL_MAJOR_VERSION on a 1.x context.
        getError();
        SDL_Log("OpenGL %s (%s)", reinterpret_cast<const char *>(getString(GL_VERSION)),
                reinterpret_cast<const char *>(getString(GL_RENDERER)));
        GLuint texture = 0;
        genTextures(1, &texture);
        bindTexture(GL_TEXTURE_2D, texture);
        texParameter(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        texParameter(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        texParameter(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        texParameter(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        enable(GL_TEXTURE_2D);
        constexpr float shade = backdrop / 255.0f;
        clearColor(shade, shade, shade, 1);
        if (const auto error = getError(); error != GL_NO_ERROR)
            throw std::runtime_error(std::format("Initialize OpenGL 1.3: 0x{:x}", error));
    }

    void present(SDL_Window *window, Image image, SDL_Rect crop, SDL_Rect destination,
                 int outputWidth, int outputHeight, bool useLinear)
    {
        const int width = int(std::bit_ceil(unsigned(crop.w)));
        const int height = int(std::bit_ceil(unsigned(crop.h)));
        // GL's packed type reads the native uint32_t value, including on big-endian SPARC.
        constexpr GLenum pixelType = GL_UNSIGNED_INT_8_8_8_8_REV;
        if (width != textureWidth || height != textureHeight) {
            texImage(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, pixelType, nullptr);
            if (const auto error = getError(); error != GL_NO_ERROR)
                throw std::runtime_error(std::format("Allocate OpenGL texture: 0x{:x}", error));
            textureWidth = width;
            textureHeight = height;
        }
        if (linear != useLinear) {
            linear = useLinear;
            const GLint filter = linear ? GL_LINEAR : GL_NEAREST;
            texParameter(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
            texParameter(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        }
        const int stride = image.pitch / int(sizeof(uint32_t));
        const auto *pixels = image.pixels + crop.y * stride + crop.x;
        pixelStore(GL_UNPACK_ROW_LENGTH, stride);
        texSubImage(GL_TEXTURE_2D, 0, 0, 0, crop.w, crop.h, GL_RGBA, pixelType, pixels);
        // Give linear sampling a copy of the edge where there is power-of-two padding.
        if (linear && crop.w < width)
            texSubImage(GL_TEXTURE_2D, 0, crop.w, 0, 1, crop.h, GL_RGBA, pixelType,
                        pixels + crop.w - 1);
        if (linear && crop.h < height) {
            const auto *bottom = pixels + (crop.h - 1) * stride;
            texSubImage(GL_TEXTURE_2D, 0, 0, crop.h, crop.w, 1, GL_RGBA, pixelType, bottom);
            if (crop.w < width)
                texSubImage(GL_TEXTURE_2D, 0, crop.w, crop.h, 1, 1, GL_RGBA, pixelType,
                            bottom + crop.w - 1);
        }

        if (destination.w < outputWidth || destination.h < outputHeight)
            clear(GL_COLOR_BUFFER_BIT);
        viewport(destination.x, outputHeight - destination.y - destination.h, destination.w,
                 destination.h);
        const float right = float(crop.w) / textureWidth;
        const float bottom = float(crop.h) / textureHeight;
        begin(GL_QUADS);
        texCoord(0, 0);
        vertex(-1, 1);
        texCoord(0, bottom);
        vertex(-1, -1);
        texCoord(right, bottom);
        vertex(1, -1);
        texCoord(right, 0);
        vertex(1, 1);
        end();
        checkSdl(SDL_GL_SwapWindow(window), "Present OpenGL frame");
    }
};

struct Display::Software
{
#ifdef ZXKIT_SDL_WAYLAND
    std::unique_ptr<WaylandSurface> wayland;
#endif

    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> converted{ nullptr,
                                                                           SDL_DestroySurface };

    explicit Software(SDL_Window *window)
    {
#ifdef ZXKIT_SDL_WAYLAND
        if (std::string_view(SDL_GetCurrentVideoDriver()) == "wayland") {
            wayland = std::make_unique<WaylandSurface>(window);
            return;
        }
#endif
        checkSdl(SDL_GetWindowSurface(window) != nullptr, "Create software window surface");
    }

    SDL_Surface *acquire(SDL_Window *window, [[maybe_unused]] int width,
                         [[maybe_unused]] int height)
    {
#ifdef ZXKIT_SDL_WAYLAND
        if (wayland)
            return wayland->acquire(width, height);
#endif
        auto *target = SDL_GetWindowSurface(window);
        checkSdl(target != nullptr, "Get software window surface");
        return target;
    }

    void blit(Image image, SDL_Rect crop, SDL_Surface *target, SDL_Rect destination, bool linear)
    {
        constexpr auto nativeFormat = SDL_PIXELFORMAT_ABGR8888;
        const auto filter = linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST;
        if (target->format != nativeFormat && SDL_BYTESPERPIXEL(target->format) == 4
            && target->format != SDL_PIXELFORMAT_ARGB2101010) {
            // Convert at source resolution so SDL can scale directly into the backbuffer.
            if (!converted || converted->w != crop.w || converted->h != crop.h
                || converted->format != target->format) {
                converted.reset(SDL_CreateSurface(crop.w, crop.h, target->format));
                checkSdl(bool(converted), "Create conversion surface");
                checkSdl(SDL_SetSurfaceBlendMode(converted.get(), SDL_BLENDMODE_NONE),
                         "Set opaque blit");
            }
            const auto *pixels =
                    image.pixels + crop.y * (image.pitch / int(sizeof(uint32_t))) + crop.x;
            checkSdl(SDL_ConvertPixels(crop.w, crop.h, nativeFormat, pixels, image.pitch,
                                       converted->format, converted->pixels, converted->pitch),
                     "Convert frame");
            checkSdl(SDL_BlitSurfaceScaled(converted.get(), nullptr, target, &destination, filter),
                     "Blit frame");
        } else {
            const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> source{
                SDL_CreateSurfaceFrom(image.width, image.height, nativeFormat,
                                      const_cast<uint32_t *>(image.pixels), image.pitch),
                SDL_DestroySurface
            };
            checkSdl(bool(source), "Wrap source pixels");
            checkSdl(SDL_SetSurfaceBlendMode(source.get(), SDL_BLENDMODE_NONE), "Set opaque blit");
            checkSdl(SDL_BlitSurfaceScaled(source.get(), &crop, target, &destination, filter),
                     "Blit frame");
        }
    }

    void commit(SDL_Window *window)
    {
#ifdef ZXKIT_SDL_WAYLAND
        if (wayland) {
            wayland->commit();
            return;
        }
#endif
        checkSdl(SDL_UpdateWindowSurface(window), "Present software frame");
    }
};

Display::Display(const char *title, int width, int height, Backend backend)
{
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (backend == Backend::OpenGl) {
        checkSdl(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 1), "Set OpenGL major version");
        checkSdl(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3), "Set OpenGL minor version");
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
        flags |= SDL_WINDOW_OPENGL;
    } else {
        SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    }
    m_window.reset(SDL_CreateWindow(title, width, height, flags));
    checkSdl(bool(m_window), "Create window");
    checkSdl(SDL_SetWindowMinimumSize(window(), 384, 288), "Set minimum window size");
    if (backend == Backend::OpenGl)
        m_gl = std::make_unique<Gl>(window());
    else
        m_software = std::make_unique<Software>(window());
    SDL_Log("Video driver: %s, presentation: %s", SDL_GetCurrentVideoDriver(),
            m_gl ? "OpenGL" : "software");
}

Display::~Display() = default;

SDL_Rect Display::fit(int width, int height, Fill fill) const
{
    int outputWidth = 0;
    int outputHeight = 0;
    checkSdl(SDL_GetWindowSizeInPixels(window(), &outputWidth, &outputHeight), "Get window size");
    if (outputWidth <= 0 || outputHeight <= 0)
        return {};
    return fitImage(width, height, outputWidth, outputHeight, fill);
}

bool Display::present(Image image, SDL_Rect crop, SDL_Rect destination, bool linear)
{
    if (destination.w <= 0 || destination.h <= 0)
        return false;
    int width = 0;
    int height = 0;
    checkSdl(SDL_GetWindowSizeInPixels(window(), &width, &height), "Get window size");
    if (m_gl) {
        m_gl->present(window(), image, crop, destination, width, height, linear);
        return true;
    }

    auto *target = m_software->acquire(window(), width, height);
    if (!target)
        return false;
    const auto background = SDL_MapSurfaceRGB(target, backdrop, backdrop, backdrop);
    const int right = destination.x + destination.w;
    const int bottom = destination.y + destination.h;
    const SDL_Rect margins[] = {
        { 0, 0, width, destination.y },
        { 0, bottom, width, height - bottom },
        { 0, destination.y, destination.x, destination.h },
        { right, destination.y, width - right, destination.h },
    };
    checkSdl(SDL_FillSurfaceRects(target, margins, 4, background), "Clear window margins");
    m_software->blit(image, crop, target, destination, linear);
    m_software->commit(window());
    return true;
}

} // namespace zxkit::sdlui
