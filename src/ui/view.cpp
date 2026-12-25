#include "view.hpp"
#include <algorithm>
#include <cstring>
#include <zlib.h>

namespace ui {
using K = app::Key;
using A = Art;
constexpr int paper = 0xf6ecd7, ink = 0x211d19, red = 0x9d201d;
constexpr K labels[] = {K::launch,  K::status, K::settings, K::songs,
                        K::updates, K::awards, K::backup,   K::about};
constexpr K hints[] = {K::openGame, K::verify,   K::tune,    K::manage,
                       K::release,  K::progress, K::protect, K::credits};

bool View::open() {
    if (SDL_Init(SDL_INIT_VIDEO))
        return false;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    window = SDL_CreateWindow(app::text(K::title), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280,
                              720, 0);
    if (!window)
        return false;
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    return renderer && SDL_RenderSetLogicalSize(renderer, 1280, 720) == 0;
}
bool View::load(const unsigned char *data, size_t length) {
    for (auto &s : sprites) {
        if (length < 8)
            return false;
        unsigned short w, h;
        uint32_t n;
        memcpy(&w, data, 2);
        memcpy(&h, data + 2, 2);
        memcpy(&n, data + 4, 4);
        data += 8;
        length -= 8;
        if (!w || !h || w > 2048 || h > 1024 || n > length)
            return false;
        uLongf bytes = w * h * 4;
        auto *pixels = static_cast<Bytef *>(SDL_malloc(bytes));
        if (!pixels)
            return false;
        bool ok = uncompress(pixels, &bytes, data, n) == Z_OK && bytes == unsigned(w * h * 4);
        if (ok) {
            s = {SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h), w,
                 h};
            ok = s.image && !SDL_UpdateTexture(s.image, nullptr, pixels, w * 4) &&
                 !SDL_SetTextureBlendMode(s.image, SDL_BLENDMODE_BLEND);
        }
        SDL_free(pixels);
        if (!ok)
            return false;
        data += n;
        length -= n;
    }
    return length == 0;
}
void View::close() {
    for (auto &s : sprites)
        if (s.image) {
            SDL_DestroyTexture(s.image);
            s = {};
        }
    if (renderer)
        SDL_DestroyRenderer(renderer);
    if (window)
        SDL_DestroyWindow(window);
    renderer = nullptr;
    window = nullptr;
    if (SDL_WasInit(0))
        SDL_Quit();
}
void View::put(A id, int x, int y, int w, int h, double angle, int color) {
    auto s = sprites[unsigned(id)];
    SDL_Rect rect{x, y, w ? w : s.w, h ? h : s.h};
    SDL_SetTextureColorMod(s.image, color >> 16, color >> 8, color);
    SDL_RenderCopyEx(renderer, s.image, nullptr, &rect, angle, nullptr, SDL_FLIP_NONE);
}
void View::label(K key, int x, int y, int maxWidth, int color, int height) {
    auto id = static_cast<A>(unsigned(key));
    auto s = sprites[unsigned(id)];
    int h = height ? height : s.h;
    int w = s.w * h / s.h;
    if (w > maxWidth) {
        h = h * maxWidth / w;
        w = maxWidth;
    }
    put(id, x, y - h / 2, w, h, 0, color);
}
void View::draw(const Navigation &nav, K status, bool checking) {
    SDL_SetRenderDrawColor(renderer, 22, 21, 20, 255);
    SDL_RenderClear(renderer);
    put(A::bg, 0, 0);
    put(A::logo, 47, 9);
    put(A::strip, 127, 125, 397, 48, -1);
    label(K::subtitle, 174, 148, 346, ink);
    for (int i = 0; i < 8; i++) {
        int y = 220 + 56 * i;
        if (nav.selected == i) {
            put(A::selected, 84, y - 30, 500, 60, -1);
            put(A::tape, 535, y - 46, 61, 61, 90);
            put(A::pick, 45, y - 22, 43, 43, 6);
        }
        label(labels[i], 122, y, 420, paper);
    }
    put(A::panel, 683, 68, 534, 536, 1);
    put(A::hero, 712, 97, 476, 218, 1);
    put(A::tape, 653, 49);
    put(A::tape, 1139, 49, 108, 108, 90);
    put(A::tape, 1148, 531, 89, 89);
    bool valid = status == K::ready;
    bool soon = nav.selected >= 2 && nav.selected <= 6;
    auto badge = soon ? A::update_yellow : valid ? A::ready_green : A::error_red;
    put(badge, 726, 351, 29, 29);
    label(soon ? K::pending : valid ? K::verified : K::checkFailed, 769, 363, 412, ink);
    put(A::rule, 726, 400, 435, 7);
    label(labels[nav.selected], 726, 444, 433, red);
    label(hints[nav.selected], 726, 488, 438, ink);
    label(valid ? K::detected : status, 726, 548, 438, ink);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    auto shade = [&](SDL_Rect r, int alpha) {
        SDL_SetRenderDrawColor(renderer, 10, 9, 8, alpha);
        SDL_RenderFillRect(renderer, &r);
    };
    shade({0, 650, 1280, 70}, 203);
    put(A::strip, -50, 650, 351, 82, 1);
    label(K::version, 46, 685, 222, ink);
    auto hint = [&](A button, K key, int x, int width) {
        put(button, x, 669);
        label(key, x + 43, 685, width, paper);
    };
    if (!nav.detail || (nav.selected == 0 && valid))
        hint(A::button_a, nav.detail && nav.selected == 0 && valid ? K::confirm : K::select, 401, 131);
    hint(A::button_b, K::back, 589, 100);
    hint(A::button_x, K::refresh, 739, 125);
    hint(A::button_y, K::metrics, 909, 128);
    hint(A::button_plus, K::quit, 1110, 94);
    if (nav.detail || !nav.connected || checking) {
        shade({0, 0, 1280, 650}, 178);
        put(A::panel, 284, 83, 712, 488, -1);
        put(A::tape, 265, 57);
        put(A::tape, 902, 492);
        K heading = checking            ? K::waiting
                    : !nav.connected    ? K::reconnect
                    : nav.selected == 0 ? (valid ? K::confirmTitle : K::noLaunch)
                                        : labels[nav.selected];
        label(heading, 366, 182, 554, ink, 45);
        put(A::rule, 366, 220, 539, 9);
        int y = 268;
        auto line = [&](K key, int color = ink) {
            label(key, 366, y, 548, color);
            y += 41;
        };
        if (checking || !nav.connected)
            put(A::frets, 534, 305);
        else if (nav.selected == 7) {
            line(K::launcher, red);
            line(K::creator);
            line(K::original);
            line(K::gameCredit);
            line(K::libraries);
            line(K::fonts);
            line(K::project, red);
        } else if (soon) {
            line(K::pending, red);
            line(hints[nav.selected]);
            line(K::prototype);
            line(K::unchanged);
            put(A::frets, 365, 453);
        } else if (!valid) {
            line(status, red);
            line(K::unchanged);
        } else if (nav.selected == 1) {
            line(K::detected, red);
            line(K::hash);
            line(K::supported);
            line(K::directory);
            line(K::verified, red);
        } else {
            line(K::detected, red);
            line(K::confirmHint);
            put(A::button_a, 365, 385, 42, 42, 0, ink);
            label(K::confirm, 424, 406, 204, ink);
            put(A::button_b, 644, 385, 42, 42, 0, ink);
            label(K::back, 701, 406, 164, ink);
        }
    }
}
} // namespace ui
