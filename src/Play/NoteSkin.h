#pragma once

// =====================================================================
//  NoteSkin.h — ノーツスキン（SHOP で買って装備する、ノーツの見た目）  src/Play/NoteSkin.h
//
//  ■ スキンの名前（shop.json の "skin" の id。装備した物は ShopData.h の shopEquippedSkin()）
//    ""         ：いつもの見た目
//    "hologram" ：ノーツをブラウン管に通したような、Cube の色のホログラム
//
//  ■ hologram のしくみ
//    1. ノーツ（false ノーツも）を、ふつうに描く代わりに、今の描き先と同じ大きさの透明な絵に描く（beginNoteSkin）
//    2. その絵を、今の描き先に次のように貼る（endNoteSkin）
//       ・色：Cube の色（HOLO_FRONT_COLOR {200, 250, 255}）を「白」とした色にする。
//             絵の色に Cube の色を掛けるので、白いノーツは Cube の色に、黄色・赤・水色のノーツも、
//             それぞれ「白に対する色味」をそのまま保った色になる（例：ドラッグ {250,250,150} → {196,245,147}）
//       ・にじみ：左に赤・右に青を、足し算でうすく重ねる
//       ・走査線：NOTE_SKIN_LINE_GAP 行ごとに NOTE_SKIN_LINE_ROWS 行を薄くする。線はゆっくり下へ流れ、全体の明るさが少しゆらぐ
//       ・ときどき（NOTE_SKIN_GLITCH_SLOT_MS ごとに NOTE_SKIN_GLITCH_CHANCE の確率で）、横の帯が左右にずれて色がずれる
//    走査線は、細い横の帯を 1 回の SDL_RenderGeometry でまとめて貼る（帯の数だけ描く命令を出さないので軽い）
//    ※ 高さ 1px の帯は、SDL のソフトウェアの描画方式だと絵ではなく色で塗られてしまうので、帯はどれも 2px 以上にする
//
//  ■ 透明な絵に半透明の物を重ねると、色が「透明度を掛けた値」で入る（premultiplied）ので、貼るときもその前提の混ぜ方にする
//    （PlayScene.cpp の laneLayerTex と同じ）
// =====================================================================

#include "GameCommon.h"
#include "Play/drawFrame.h"     // HOLO_FRONT_COLOR
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

inline constexpr const char* NOTE_SKIN_HOLOGRAM = "hologram";

inline constexpr int    NOTE_SKIN_LINE_GAP          = 4;      // 走査線の間隔(px)。この行数ごとに、後ろの NOTE_SKIN_LINE_ROWS 行が線
inline constexpr int    NOTE_SKIN_LINE_ROWS         = 2;      // 線の太さ(px)。1 にしないこと（下の ※）
inline constexpr float  NOTE_SKIN_LINE_DIM          = 0.55f;  // 線の行の濃さ（ほかの行を 1 として）
inline constexpr double NOTE_SKIN_LINE_SPEED        = 6.0;    // 走査線が流れる速さ(px/秒)
inline constexpr float  NOTE_SKIN_FRINGE_PX         = 2.0f;   // 赤・青のにじみのずれ(px)
inline constexpr Uint8  NOTE_SKIN_FRINGE_ALPHA      = 70;
inline constexpr Uint32 NOTE_SKIN_GLITCH_SLOT_MS    = 80;
inline constexpr double NOTE_SKIN_GLITCH_CHANCE     = 0.05;   // だいたい 1.6 秒に 1 回、80ms だけ

inline bool noteSkinIsHologram(const std::string& skin){ return skin == NOTE_SKIN_HOLOGRAM; }

namespace noteskin{

inline double hash01(uint32_t x){
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return (x & 0xFFFFFF) / static_cast<double>(0x1000000);
}

inline SDL_BlendMode premultiplied(){
    static const SDL_BlendMode m = SDL_ComposeCustomBlendMode(
        SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
        SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    return m;
}

// 今の描き先の大きさ（画面なら論理サイズ）
inline bool targetSize(SDL_Renderer* r, int& w, int& h){
    if(SDL_Texture* t = SDL_GetRenderTarget(r)) return SDL_QueryTexture(t, nullptr, nullptr, &w, &h) == 0;
    SDL_RenderGetLogicalSize(r, &w, &h);
    if(w > 0 && h > 0) return true;
    return SDL_GetRendererOutputSize(r, &w, &h) == 0;
}

// 大きさごとに 1 枚ずつ作って使い回す透明な絵（画面・レーンの絵など、描き先の大きさは数種類だけ）
struct LayerCache{
    SDL_Renderer* renderer = nullptr;
    int w = 0, h = 0;
    SDL_Texture* tex = nullptr;
};
inline SDL_Texture* layerFor(SDL_Renderer* r, int w, int h){
    static std::vector<LayerCache> cache;
    for(LayerCache& c : cache){
        if(c.renderer == r && c.w == w && c.h == h) return c.tex;
    }
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, w, h);
    if(!t) return nullptr;
    SDL_SetTextureBlendMode(t, premultiplied());
    cache.push_back(LayerCache{r, w, h, t});
    return t;
}

} // namespace noteskin

// スキンの絵に描き始める。使わないスキン・作れないときは nullptr（そのときは、ふつうに今の描き先へ描けばよい）
//   prev には、元の描き先が入る（endNoteSkin に渡す）
inline SDL_Texture* beginNoteSkin(SDL_Renderer* r, const std::string& skin, SDL_Texture*& prev){
    prev = SDL_GetRenderTarget(r);
    if(!noteSkinIsHologram(skin)) return nullptr;
    int w = 0, h = 0;
    if(!noteskin::targetSize(r, w, h) || w <= 0 || h <= 0) return nullptr;
    SDL_Texture* layer = noteskin::layerFor(r, w, h);
    if(!layer || SDL_SetRenderTarget(r, layer) != 0) return nullptr;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
    SDL_RenderClear(r);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    return layer;
}

// スキンの絵を、元の描き先へ、スキンの見た目で貼る
inline void endNoteSkin(SDL_Renderer* r, SDL_Texture* layer, SDL_Texture* prev){
    if(!layer) return;
    SDL_SetRenderTarget(r, prev);
    int w = 0, h = 0;
    SDL_QueryTexture(layer, nullptr, nullptr, &w, &h);
    const SDL_Color cube = HOLO_FRONT_COLOR;
    const Uint32 ticks = SDL_GetTicks();
    const float t = ticks / 1000.0f;
    const float flick = 0.9f + 0.1f * std::sin(t * 9.0f) * std::sin(t * 3.1f + 1.0f);

    // ときどきのグリッチ：横の帯 1 本を左右にずらす
    const uint32_t gk = (ticks / NOTE_SKIN_GLITCH_SLOT_MS) * 2654435761u + 0x5157u;
    const bool glitch = noteskin::hash01(gk) < NOTE_SKIN_GLITCH_CHANCE;
    const float gh = 10.0f + static_cast<float>(noteskin::hash01(gk + 1u)) * 36.0f;
    const float gy = static_cast<float>(noteskin::hash01(gk + 2u)) * std::max(0.0f, h - gh);
    const float gs = (noteskin::hash01(gk + 3u) < 0.5 ? -1.0f : 1.0f) * (5.0f + 9.0f * static_cast<float>(noteskin::hash01(gk + 4u)));

    // 1. にじみ（赤を左・青を右に、足し算でうすく）
    SDL_SetTextureBlendMode(layer, SDL_BLENDMODE_ADD);
    SDL_SetTextureAlphaMod(layer, NOTE_SKIN_FRINGE_ALPHA);
    SDL_SetTextureColorMod(layer, 255, 60, 90);
    SDL_FRect d = {-NOTE_SKIN_FRINGE_PX, 0.0f, static_cast<float>(w), static_cast<float>(h)};
    SDL_RenderCopyF(r, layer, nullptr, &d);
    SDL_SetTextureColorMod(layer, 60, 200, 255);
    d.x = NOTE_SKIN_FRINGE_PX;
    SDL_RenderCopyF(r, layer, nullptr, &d);
    if(glitch){
        // グリッチの帯の色ずれ（大きめにずらす）
        const SDL_Rect src = {0, static_cast<int>(gy), w, static_cast<int>(gh)};
        SDL_SetTextureAlphaMod(layer, 150);
        SDL_SetTextureColorMod(layer, 255, 40, 60);
        SDL_FRect b = {gs - 4.0f, gy, static_cast<float>(w), gh};
        SDL_RenderCopyF(r, layer, &src, &b);
        SDL_SetTextureColorMod(layer, 40, 200, 255);
        b.x = gs + 4.0f;
        SDL_RenderCopyF(r, layer, &src, &b);
    }
    SDL_SetTextureColorMod(layer, 255, 255, 255);
    SDL_SetTextureAlphaMod(layer, 255);

    // 2. 本体：横の細い帯ごとに、Cube の色を掛けて貼る（走査線の行は薄く。グリッチの帯の中はずらす）
    //   premultiplied なので、薄くするときは色と透明度を同じだけ下げる（頂点の色 = Cube の色 × k、透明度 = k）
    if(SDL_SetTextureBlendMode(layer, noteskin::premultiplied()) != 0) SDL_SetTextureBlendMode(layer, SDL_BLENDMODE_BLEND);
    static std::vector<SDL_Vertex> v;
    static std::vector<int> idx;
    v.clear();
    idx.clear();
    auto band = [&](float y0, float y1, float k){
        if(y1 <= y0) return;
        const float mid = (y0 + y1) * 0.5f;
        const float x0 = (glitch && mid >= gy && mid < gy + gh) ? gs : 0.0f;
        const SDL_Color c = {static_cast<Uint8>(cube.r * k), static_cast<Uint8>(cube.g * k), static_cast<Uint8>(cube.b * k), static_cast<Uint8>(255.0f * k)};
        const float v0 = y0 / h, v1 = y1 / h;
        const int b = static_cast<int>(v.size());
        v.push_back({{x0,                     y0}, c, {0.0f, v0}});
        v.push_back({{x0 + static_cast<float>(w), y0}, c, {1.0f, v0}});
        v.push_back({{x0 + static_cast<float>(w), y1}, c, {1.0f, v1}});
        v.push_back({{x0,                     y1}, c, {0.0f, v1}});
        const int q[6] = {0, 1, 2, 0, 2, 3};
        for(int i = 0; i < 6; i++) idx.push_back(b + q[i]);
    };
    const int off = static_cast<int>(std::fmod(ticks / 1000.0 * NOTE_SKIN_LINE_SPEED, static_cast<double>(NOTE_SKIN_LINE_GAP)));
    const float kMain = 0.95f * flick, kLine = kMain * NOTE_SKIN_LINE_DIM;
    for(int y = off - NOTE_SKIN_LINE_GAP; y < h; y += NOTE_SKIN_LINE_GAP){
        const int yLine = y + NOTE_SKIN_LINE_GAP - NOTE_SKIN_LINE_ROWS;   // 帯の後ろの NOTE_SKIN_LINE_ROWS 行が線
        band(static_cast<float>(std::max(0, y)), static_cast<float>(std::clamp(yLine, 0, h)), kMain);
        band(static_cast<float>(std::clamp(yLine, 0, h)), static_cast<float>(std::clamp(yLine + NOTE_SKIN_LINE_ROWS, 0, h)), kLine);
    }
    if(!idx.empty()) SDL_RenderGeometry(r, layer, v.data(), static_cast<int>(v.size()), idx.data(), static_cast<int>(idx.size()));
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
}