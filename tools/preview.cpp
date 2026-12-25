#include "ui/view.hpp"
#include <fstream>
#include <vector>
int main(int argc, char **argv) {
    if (argc != 3)
        return 1;
    std::ifstream file(argv[1], std::ios::binary);
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), {});
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface || bytes.size() < 9)
        return 4;
    for (auto length : {size_t(7), bytes.size() - 1}) {
        ui::View truncated;
        truncated.renderer = SDL_CreateSoftwareRenderer(surface);
        if (!truncated.renderer || truncated.load(bytes.data(), length))
            return 5;
        truncated.close();
        for (const auto &sprite : truncated.sprites)
            if (sprite.image)
                return 6;
    }
    ui::View v;
    v.renderer = SDL_CreateSoftwareRenderer(surface);
    if (!v.renderer || !v.load(bytes.data(), bytes.size()))
        return 2;
    ui::Navigation nav;
    nav.connected = true;
    for (int i = 0; i < 17; i++) {
        nav.selected = i % 8;
        nav.detail = i >= 8 && i < 16;
        v.draw(nav, i == 16 ? app::Key::badNro : app::Key::ready);
        SDL_RenderPresent(v.renderer);
        if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/" + std::to_string(i) + ".bmp").c_str()))
            return 3;
    }
    v.close();
    SDL_FreeSurface(surface);
}
