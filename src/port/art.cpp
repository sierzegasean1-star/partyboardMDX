#include "port/art.h"

#include "genie_model.h"

#include "ui/ui.hpp"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_surface.h>
#include <aurora/lib/logging.hpp>

#include <map>
#include <string>
#include <vector>

namespace {

aurora::Module Log("partyboard::art");

struct Picture {
    s16 width = 0, height = 0;
    std::vector<u8> data; // GX_TF_RGBA8: blocks of 4x4 pixels, alpha and red first, then green and blue
};

Picture load(const std::string &file)
{
    Picture picture;
    const auto path = partyboard::ui::resource_path(std::filesystem::path("art") / file).u8string();
    SDL_Surface *png = SDL_LoadPNG(reinterpret_cast<const char *>(path.c_str()));
    SDL_Surface *image = png != nullptr ? SDL_ConvertSurface(png, SDL_PIXELFORMAT_RGBA32) : nullptr;
    if (image == nullptr || image->w % 4 != 0 || image->h % 4 != 0 || image->w > 1024 || image->h > 1024) {
        Log.warn("Cannot use picture {}: {}", file, SDL_GetError());
    }
    else {
        picture.width = static_cast<s16>(image->w);
        picture.height = static_cast<s16>(image->h);
        picture.data.resize(static_cast<size_t>(image->w) * image->h * 4);
        u8 *out = picture.data.data();
        for (int blockY = 0; blockY < image->h; blockY += 4) {
            for (int blockX = 0; blockX < image->w; blockX += 4, out += 64) {
                for (int i = 0; i < 16; ++i) {
                    const u8 *pixel = static_cast<const u8 *>(image->pixels) + (blockY + i / 4) * image->pitch + (blockX + i % 4) * 4;
                    out[i * 2] = pixel[3];
                    out[i * 2 + 1] = pixel[0];
                    out[i * 2 + 32] = pixel[1];
                    out[i * 2 + 33] = pixel[2];
                }
            }
        }
    }
    SDL_DestroySurface(image);
    SDL_DestroySurface(png);
    return picture;
}

} // namespace

bool partyboard_art_rgba(const char *file, GeniePicture &out)
{
    const auto path = partyboard::ui::resource_path(std::filesystem::path("art") / file).u8string();
    SDL_Surface *png = SDL_LoadPNG(reinterpret_cast<const char *>(path.c_str()));
    SDL_Surface *image = png != nullptr ? SDL_ConvertSurface(png, SDL_PIXELFORMAT_RGBA32) : nullptr;
    if (image != nullptr) {
        out.width = image->w;
        out.height = image->h;
        out.rgba.clear();
        for (int y = 0; y < image->h; ++y) {
            const u8 *row = static_cast<const u8 *>(image->pixels) + y * image->pitch;
            out.rgba.insert(out.rgba.end(), row, row + image->w * 4);
        }
    }
    else {
        Log.warn("Cannot use picture {}: {}", file, SDL_GetError());
    }
    SDL_DestroySurface(image);
    SDL_DestroySurface(png);
    return image != nullptr;
}

extern "C" void partyboard_art_replace(ANIMDATA *anim, s16 bmpNo, const char *file)
{
    static std::map<std::string, Picture> pictures; // the game keeps pointers to them
    if (anim == nullptr || bmpNo >= (anim->bmpNum & ANIM_BMP_NUM_MASK)) {
        return;
    }
    auto it = pictures.find(file);
    if (it == pictures.end()) {
        it = pictures.emplace(file, load(file)).first;
    }
    Picture &picture = it->second;
    if (picture.data.empty()) {
        return;
    }
    ANIMBMP &bmp = anim->bmp[bmpNo];
    if (bmp.data == picture.data.data()) {
        return;
    }
    bmp.pixSize = 32;
    bmp.dataFmt = ANIM_BMP_RGBA8;
    bmp.palNum = 0;
    bmp.sizeX = picture.width;
    bmp.sizeY = picture.height;
    bmp.dataSize = static_cast<u32>(picture.data.size());
    bmp.data = picture.data.data();
    for (s16 i = 0; i < anim->patNum; ++i) {
        for (s16 j = 0; j < anim->pat[i].layerNum; ++j) {
            ANIMLAYER &layer = anim->pat[i].layer[j];
            if (layer.bmpNo == bmpNo) {
                layer.startX = layer.startY = 0;
                layer.sizeX = picture.width; // which part of the picture, its corners on the screen stay
                layer.sizeY = picture.height;
            }
        }
    }
}
