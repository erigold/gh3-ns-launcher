#pragma once
#include "app/core.hpp"
#include "navigation.hpp"
#include "art.hpp"
#include <SDL.h>

namespace ui {
struct Sprite {
    SDL_Texture *image = nullptr;
    int w = 0, h = 0;
};
struct View {
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    std::array<Sprite, static_cast<unsigned>(Art::count)> sprites{};
    bool open();
    bool load(const unsigned char *data, size_t length);
    void draw(const Navigation &nav, app::Key status, bool checking = false);
    void close();
    ~View() { close(); }
    View() = default;
    View(const View &) = delete;
    View &operator=(const View &) = delete;

  private:
    void put(Art, int x, int y, int w = 0, int h = 0, double angle = 0, int color = 0xffffff);
    void label(app::Key, int x, int y, int maxWidth, int color, int height = 0);
};
} // namespace ui
