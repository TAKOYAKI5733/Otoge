#pragma once

// =====================================================================
//  ShopPreview.h — SHOP の購入のウィンドウの、ノーツスキン・レーンのプレビュー  src/ShopPreview.h
//
//  ■ 流れてくるもの（PREVIEW_LOOP_MS ごとにくり返す。4 レーン）
//    通常 → ロング → ドラッグ → ドラッグロング → レーン の順に 1 つずつ
//    ・色はプレイ画面と同じ（renderGame.h）：通常 白・ドラッグ 淡い黄色・レーン 赤。ロングはヘッドの種類の色の帯と、暗い芯
//    ・判定ラインに来たら：判定の箱が光り、プレイ画面の S-PERFECT と同じ破裂が出る（白い光・広がる枠・回る 3 つの四角。
//      色は上が黄色・下が水色。Play/BurstFx.h）。ロングは終点まで判定ラインで押したまま、芯が脈打つ
//    ・レーンのノーツを取ると、そのレーンが隠れる（プレイ画面と同じく、レーンの ON / OFF が切り替わる）。次のくり返しで戻る
//
//  ■ 見た目の種類（shop.json の品物の id。知らない id は、いつもの見た目）
//    ノーツスキン：プレイ画面と同じ Play/NoteSkin.h で描く（hologram：ノーツを透明な絵に描いてから、Cube の色・ブラウン管の見た目で貼る）
//    レーン      ：lane_standard いつもの / lane_grid 方眼の線が流れる / lane_galaxy 星が流れる
//    ※ プレビューの見た目だけ。プレイ画面には、まだ使っていない
// =====================================================================

#include "GameCommon.h"
#include "Play/roundedRect.h"
#include "HoloWindow.h"
#include "Play/NoteSkin.h"   // ノーツスキン（プレイ画面と同じ描き方）
#include "Play/BurstFx.h"    // 取ったときの破裂（プレイ画面の S-PERFECT と同じ）
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace shoppreview{

inline constexpr int    PREVIEW_LANES   = 4;
inline constexpr double PREVIEW_LOOP_MS = 5600.0;   // くり返しの長さ
inline constexpr double PREVIEW_SPEED   = 0.42;     // ノーツが流れる速さ(px/ms)
inline constexpr double PREVIEW_HIT_MS  = 300.0;    // 取ったときの破裂が消えるまで（プレイ画面の破裂と同じ長さ）

enum class PNote{ Normal, Long, Drag, DragLong, Lane };

struct PEvent{
    PNote  type;
    int    lane;
    double time;       // 判定ラインに来る時刻（くり返しの中の ms）
    double duration;   // ロングの長さ
};

// 通常 → ロング → ドラッグ → ドラッグロング → レーン
inline constexpr PEvent PREVIEW_EVENTS[] = {
    {PNote::Normal,   0, 1300.0,   0.0},
    {PNote::Long,     1, 2000.0, 600.0},
    {PNote::Drag,     2, 3050.0,   0.0},
    {PNote::DragLong, 3, 3700.0, 600.0},
    {PNote::Lane,     1, 4750.0,   0.0},
};

inline double hash01(uint32_t x){
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return (x & 0xFFFFFF) / static_cast<double>(0x1000000);
}

inline SDL_Color noteColor(PNote t){
    switch(t){
        case PNote::Drag:
        case PNote::DragLong: return SDL_Color{250, 250, 150, 255};
        case PNote::Lane:     return SDL_Color{255,  50,  50, 255};
        default:              return SDL_Color{255, 255, 255, 255};
    }
}

inline SDL_Color mulColor(SDL_Color c, float k, Uint8 a){
    return SDL_Color{static_cast<Uint8>(std::min(255.0f, c.r * k)), static_cast<Uint8>(std::min(255.0f, c.g * k)),
                     static_cast<Uint8>(std::min(255.0f, c.b * k)), a};
}

// ----- ノーツ：角の丸い四角 1 つ（ヘッド・ロングの帯）を描く -----
//   core：ロングの芯（帯の内側の細い四角）か
//   形はどのスキンも同じ（スキンの見た目は、描いた後に NoteSkin.h の endNoteSkin で付ける）
inline void addSkinRect(RoundedRectBatch& b, const std::string& skin, float x, float y, float w, float h, SDL_Color col, bool core){
    (void)skin;
    if(w <= 0.0f || h <= 0.0f) return;
    b.add(x, y, w, h, core ? std::min(4.0f, w * 0.5f) : 4.0f, col);
}

// ----- レーンの見た目 -----
inline void drawLaneBack(SDL_Renderer* r, const std::string& lane, float left, float top, float laneW, float h, double ms){
    const float W = laneW * PREVIEW_LANES;
    RoundedRectBatch b;
    if(lane == "lane_galaxy"){
        // 深い紺から紫へ：上から下へ 8 段に分けて塗る
        for(int i = 0; i < 8; i++){
            const float k = i / 7.0f;
            b.add(left, top + h * i / 8.0f, W, h / 8.0f + 1.0f, 0.0f,
                  SDL_Color{static_cast<Uint8>(10 + 26 * k), static_cast<Uint8>(8 + 6 * k), static_cast<Uint8>(30 + 30 * k), 235}, 1, false);
        }
        b.flush(r);
        // 星：決まった場所から、ノーツの半分の速さで下へ流れる。少しまたたく
        const double scroll = ms * PREVIEW_SPEED * 0.5;
        for(int i = 0; i < 70; i++){
            const float sx = left + static_cast<float>(hash01(i * 7u + 1u)) * W;
            const float sy = top + static_cast<float>(std::fmod(hash01(i * 7u + 2u) * h + scroll * (0.6 + hash01(i * 7u + 3u) * 0.8), static_cast<double>(h)));
            const float tw = 0.5f + 0.5f * static_cast<float>(std::sin(ms / 1000.0 * (2.0 + hash01(i * 7u + 4u) * 4.0) + i));
            const float sz = (hash01(i * 7u + 5u) < 0.15) ? 3.0f : 2.0f;
            b.add(sx, sy, sz, sz, 0.0f, SDL_Color{220, 225, 255, static_cast<Uint8>(90 + 150 * tw)}, 1, false);
        }
        b.flush(r);
    }
    else{
        b.add(left, top, W, h, 0.0f, SDL_Color{14, 14, 24, 225}, 1, false);
        b.flush(r);
        if(lane == "lane_grid"){
            // 方眼：横の線がノーツと同じ速さで下へ流れる。縦は各レーンを 2 つに分ける線
            const float step = 48.0f;
            const float off = static_cast<float>(std::fmod(ms * PREVIEW_SPEED, static_cast<double>(step)));
            for(float y = top + off - step; y < top + h; y += step){
                if(y >= top) b.add(left, y, W, 1.5f, 0.0f, SDL_Color{0, 200, 255, 55}, 1, false);
            }
            for(int i = 0; i < PREVIEW_LANES; i++){
                b.add(left + laneW * (i + 0.5f), top, 1.0f, h, 0.0f, SDL_Color{0, 200, 255, 35}, 1, false);
            }
            b.flush(r);
        }
    }
    // レーンの区切りの線（ホログラムの色）
    const SDL_Color line = HOLO_WINDOW_COLOR;
    for(int i = 0; i <= PREVIEW_LANES; i++){
        b.add(left + laneW * i - 1.0f, top, 2.0f, h, 0.0f, SDL_Color{line.r, line.g, line.b, static_cast<Uint8>((i == 0 || i == PREVIEW_LANES) ? 200 : 110)}, 1, false);
    }
    b.flush(r);
}

// 角度 a だけ回した正方形の枠（取ったときの四角）
inline void addSpinSquare(SDL_Renderer* r, float cx, float cy, float size, float a, float thick, SDL_Color c){
    SDL_Vertex v[8];
    int idx[24];
    const float cs = std::cos(a), sn = std::sin(a);
    const float lx[4] = {-1.0f, 1.0f, 1.0f, -1.0f}, ly[4] = {-1.0f, -1.0f, 1.0f, 1.0f};
    const float ro = size * 0.5f + thick * 0.5f, ri = size * 0.5f - thick * 0.5f;
    for(int k = 0; k < 4; k++){
        v[k * 2]     = {{cx + (lx[k] * cs - ly[k] * sn) * ro, cy + (lx[k] * sn + ly[k] * cs) * ro}, c, {0, 0}};
        v[k * 2 + 1] = {{cx + (lx[k] * cs - ly[k] * sn) * ri, cy + (lx[k] * sn + ly[k] * cs) * ri}, c, {0, 0}};
    }
    int n = 0;
    for(int k = 0; k < 4; k++){
        const int o0 = k * 2, i0 = o0 + 1, o1 = ((k + 1) % 4) * 2, i1 = o1 + 1;
        idx[n++] = o0; idx[n++] = o1; idx[n++] = i1;
        idx[n++] = o0; idx[n++] = i1; idx[n++] = i0;
    }
    SDL_RenderGeometry(r, nullptr, v, 8, idx, 24);
}

// プレビューを area の中に描く（ms：プレビューを始めてからの時間）
inline void drawNotePreview(SDL_Renderer* r, const SDL_Rect& area, const std::string& skin, const std::string& lane, double ms){
    const float laneW = std::min(110.0f, (area.w - 40.0f) / PREVIEW_LANES);
    const float left = area.x + (area.w - laneW * PREVIEW_LANES) * 0.5f;
    const float top = static_cast<float>(area.y);
    const float h = static_cast<float>(area.h);
    const float judgeY = top + h - 80.0f;
    const double t = std::fmod(std::max(0.0, ms), PREVIEW_LOOP_MS);
    const float noteH = 30.0f, margin = 8.0f;

    SDL_Rect prevClip{};
    const bool hadClip = SDL_RenderIsClipEnabled(r) == SDL_TRUE;
    if(hadClip) SDL_RenderGetClipRect(r, &prevClip);
    SDL_RenderSetClipRect(r, &area);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

    drawLaneBack(r, lane, left, top, laneW, h, ms);

    // レーンのノーツを取った後は、そのレーンが隠れる（くり返しの最後まで）
    bool laneHidden[PREVIEW_LANES] = {};
    for(const PEvent& e : PREVIEW_EVENTS) if(e.type == PNote::Lane && t >= e.time) laneHidden[e.lane] = !laneHidden[e.lane];

    // 判定の箱（ノーツが来た瞬間・ロングを押している間は光る）
    RoundedRectBatch b;
    for(int i = 0; i < PREVIEW_LANES; i++){
        double glow = 0.0;
        for(const PEvent& e : PREVIEW_EVENTS){
            if(e.lane != i) continue;
            const double end = e.time + e.duration;
            if(t >= e.time && t <= end && e.duration > 0.0) glow = std::max(glow, 0.85);
            if(t >= end && t < end + 150.0) glow = std::max(glow, 1.0 - (t - end) / 150.0);
            else if(t >= e.time && t < e.time + 150.0) glow = std::max(glow, 1.0 - (t - e.time) / 150.0);
        }
        const float bx = left + laneW * i + 2.0f, bw = laneW - 4.0f;
        if(glow > 0.0) b.add(bx, judgeY - noteH * 0.5f - 4.0f, bw, noteH + 8.0f, 6.0f, SDL_Color{255, 255, 255, static_cast<Uint8>(110 * glow)});
        b.addOutline(bx, judgeY - noteH * 0.5f - 4.0f, bw, noteH + 8.0f, 6.0f, 3.0f, SDL_Color{255, 255, 255, 230});
    }
    b.flush(r);

    // ノーツ（奥から：ロング → ほか。後に来るノーツが手前）。スキンを使うときは、スキンの絵に描いてから貼る
    SDL_Texture* skinPrev = nullptr;
    SDL_Texture* skinLayer = beginNoteSkin(r, skin, skinPrev);
    auto yOf = [&](double at){ return judgeY - static_cast<float>((at - t) * PREVIEW_SPEED); };
    for(int pass = 0; pass < 2; pass++){
        for(const PEvent& e : PREVIEW_EVENTS){
            const bool isLong = (e.type == PNote::Long || e.type == PNote::DragLong);
            if((pass == 0) != isLong) continue;
            const double end = e.time + e.duration;
            if(t > end) continue;                           // 取り終わった
            SDL_Color col = noteColor(e.type);
            // 隠れているレーンのノーツは薄く（レーンのノーツは、いつも見える）
            if(laneHidden[e.lane] && e.type != PNote::Lane) col.a = 110;
            const float x = left + laneW * e.lane + margin;
            const float w = laneW - margin * 2.0f;
            const float headY = (t >= e.time) ? judgeY : yOf(e.time);
            if(headY < top - 60.0f) continue;
            if(isLong){
                const float tailY = std::min(yOf(end), headY);
                const float bandTop = tailY - noteH * 0.5f;
                addSkinRect(b, skin, x, bandTop, w, headY - bandTop, col, false);
                // 芯：叩く前は暗い色、押している間はシアンで脈打つ
                const bool holding = (t >= e.time);
                const float pulse = static_cast<float>(0.5 - 0.5 * std::cos(std::fmod(t, 420.0) / 420.0 * 6.2831853));
                const SDL_Color coreCol = holding ? SDL_Color{static_cast<Uint8>(120 * pulse), 255, 255, 255}
                                                  : mulColor(col, 0.6f, 200);
                const float cw = w * 0.2f;
                const float coreTop = bandTop + 14.0f, coreBot = headY - noteH * 0.5f - 8.0f;
                if(coreBot - coreTop > 1.0f) addSkinRect(b, skin, x + (w - cw) * 0.5f, coreTop, cw, coreBot - coreTop, coreCol, true);
            }
            if(t < e.time || isLong) addSkinRect(b, skin, x, headY - noteH * 0.5f, w, noteH, col, false);
        }
        b.flush(r);
    }
    if(skinLayer){
        endNoteSkin(r, skinLayer, skinPrev);
        SDL_RenderSetClipRect(r, &area);   // 描き先を切り替えると切り抜きが外れるので、付け直す
    }

    // 取ったときの破裂：どのノーツも、プレイ画面の S-PERFECT と同じ（ロングは終点で）
    for(const PEvent& e : PREVIEW_EVENTS){
        const double end = e.time + e.duration;
        const double since = t - end;
        if(since < 0.0 || since >= PREVIEW_HIT_MS) continue;
        const float laneL = left + laneW * e.lane;
        drawSPerfectBurst(r, laneL + laneW * 0.5f, judgeY, laneL, laneW, laneW - margin * 2.0f, noteH, since / PREVIEW_HIT_MS,
                          1.0f, 0.0f, [](float, float, float, float, float, SDL_Color){});
    }

    // 隠れているレーン：暗くかぶせる
    for(int i = 0; i < PREVIEW_LANES; i++){
        if(laneHidden[i]) b.add(left + laneW * i + 1.0f, top, laneW - 2.0f, h, 0.0f, SDL_Color{0, 0, 0, 120}, 1, false);
    }
    b.flush(r);

    SDL_RenderSetClipRect(r, hadClip ? &prevClip : nullptr);
}

} // namespace shoppreview