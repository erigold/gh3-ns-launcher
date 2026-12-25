#pragma once
#include "app/core.hpp"
#include "art.hpp"
#include "install/manager.hpp"
#include "navigation.hpp"
#include <SDL.h>
#include <string>
#include <string_view>

namespace ui {
struct Sprite {
    SDL_Texture *image = nullptr;
    int w = 0, h = 0;
};

struct StatusViewData {
    install::InstallationReport report;
    install::VerificationProgress progress;
    bool verifying = false;
    bool preLaunchVerifying = false;
    bool hasReport = false;
};

struct View {
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    std::array<Sprite, static_cast<unsigned>(Art::count)> sprites{};
    bool open();
    bool load(const unsigned char *data, size_t length);
    void draw(const Navigation &nav, app::Key status, bool checking = false,
              const StatusViewData *statusData = nullptr);
    void close();
    ~View() { close(); }
    View() = default;
    View(const View &) = delete;
    View &operator=(const View &) = delete;

  private:
    void put(Art, int x, int y, int w = 0, int h = 0, double angle = 0, int color = 0xffffff);
    void label(app::Key, int x, int y, int maxWidth, int color, int height = 0);
    int measureText(std::string_view text, float scale = 1.0f) const;
    void drawText(std::string_view text, int x, int y, int maxWidth, int color, float scale = 1.0f);
    void drawInstallStatusModal(const Navigation &nav, app::Key status,
                                const StatusViewData &data);
};
} // namespace ui
