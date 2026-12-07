#pragma once

// =====================================================================
//  BurstFx.h — ノーツを取ったときの破裂エフェクト（S-PERFECT の色）  src/Play/BurstFx.h
//
//  ■ 破裂の形（renderGame.h のいつもの破裂と同じ）
//    ① 破裂の一瞬だけ、ノーツの周り（レーン幅 × 80px）が白く光る
//    ② ノーツの外形の枠（太さ 4px）が広がる
//    ③ 大きさの違う 3 つの四角（ひし形）が、回りながら広がって消える（BURST_SQ_）
//
//  ■ S-PERFECT の色（renderGradientText と同じ。S-PERFECT の文字と同じ見た目）
//    枠・四角のそれぞれで、上から 30% までは PERFECT の色（黄色）、下から 30% までは GOOD の色（水色）、
//    その間はなめらかに変わる。線を縦に細かく分けて、点ごとに色を決めて描く（drawSPerfectLine）
//
//  ■ 使う所：プレイ画面（renderGame.h：S-PERFECT のときだけ）・SHOP のプレビュー（ShopPreview.h：いつも）
//    レーンを傾けているとき（g_tiltProj）は、点を傾けた位置に変換して描く
// =====================================================================

#include "GameCommon.h"
#include "Play/type.h"             // JUDGE_COLOR_PERFECT・JUDGE_COLOR_GOOD
#include "Play/TiltProjection.h"   // g_tiltProj・tiltApply・tiltRect
#include <algorithm>
#include <cmath>

// ===== 破裂エフェクトの、重なった四角 =====
//   判定ラインで、大きさの違う 3 つの四角（ひし形）が回りながら広がって消える
//     ・大きい四角ほど濃く、小さくなるほど透明になる（BURST_SQ_ALPHA）
//     ・傾けているときは、大きい四角ほど高く浮かせる（BURST_SQ_LIFT_PX だけ奥へずらす）
//       ＋ 一番大きい四角の影をレーンに落とす → 重なった板が浮いているように見える
//   四角はレーンの面に置いた形で描くので、傾けると奥に倒れて見える（レーンやノーツと同じ見え方）
inline constexpr int   BURST_SQ_COUNT = 3;
inline constexpr float BURST_SQ_SIZE[BURST_SQ_COUNT]    = {1.00f, 0.66f, 0.40f};   // 大きさ（一番大きい四角に対する割合）
inline constexpr float BURST_SQ_ALPHA[BURST_SQ_COUNT]   = {1.00f, 0.55f, 0.28f};   // 濃さ（小さいほど透明）
inline constexpr float BURST_SQ_LIFT_PX[BURST_SQ_COUNT] = {26.0f, 13.0f, 4.0f};    // 傾けたときに浮かせる高さ(px、判定ラインで)
inline constexpr float BURST_SQ_SPIN[BURST_SQ_COUNT]    = {0.35f, -0.55f, 0.80f};  // 消えるまでに回る角度(ラジアン)。向きを交互に
inline constexpr float BURST_SQ_THICK[BURST_SQ_COUNT]   = {3.0f, 2.5f, 2.0f};      // 線の太さ(px)
inline constexpr float BURST_SQ_START = 0.50f;   // 出た瞬間の大きさ（ノーツの幅の何倍か）
inline constexpr float BURST_SQ_GROW  = 0.55f;   // 消えるまでに、さらにノーツの幅の何倍ぶん広がるか
inline constexpr Uint8 BURST_SQ_SHADOW_A = 70;   // 一番大きい四角の影の濃さ

inline constexpr int BURST_GRAD_SEGS = 8;        // S-PERFECT の色の線を、何個に分けて色を変えるか

// S-PERFECT の色：v = 形の上の端からの割合（0 = 上の端、1 = 下の端）
inline SDL_Color sPerfectColorAt(float v, Uint8 a){
    const SDL_Color top = JUDGE_COLOR_PERFECT, bot = JUDGE_COLOR_GOOD;
    const float k = std::clamp((v - 0.3f) / 0.4f, 0.0f, 1.0f);
    return SDL_Color{static_cast<Uint8>(top.r + (bot.r - top.r) * k), static_cast<Uint8>(top.g + (bot.g - top.g) * k),
                     static_cast<Uint8>(top.b + (bot.b - top.b) * k), a};
}

// 太さのある線を、y の位置で S-PERFECT の色にして描く（yTop〜yBot が形の上の端〜下の端）
inline void drawSPerfectLine(SDL_Renderer* r, float x1, float y1, float x2, float y2, float thickness,
                             float yTop, float yBot, Uint8 a){
    const float dx = x2 - x1, dy = y2 - y1;
    const float len = std::sqrt(dx * dx + dy * dy);
    if(len < 0.5f || a == 0) return;
    const float nx = -dy / len * thickness * 0.5f;
    const float ny =  dx / len * thickness * 0.5f;
    const float span = std::max(1.0f, yBot - yTop);
    SDL_Vertex v[(BURST_GRAD_SEGS + 1) * 2];
    int idx[BURST_GRAD_SEGS * 6];
    for(int i = 0; i <= BURST_GRAD_SEGS; i++){
        const float t = static_cast<float>(i) / BURST_GRAD_SEGS;
        const float px = x1 + dx * t, py = y1 + dy * t;
        const SDL_Color c = sPerfectColorAt((py - yTop) / span, a);
        v[i * 2]     = {{px + nx, py + ny}, c, {0.0f, 0.0f}};
        v[i * 2 + 1] = {{px - nx, py - ny}, c, {0.0f, 0.0f}};
    }
    for(int i = 0; i < BURST_GRAD_SEGS; i++){
        const int b = i * 2;
        int* q = &idx[i * 6];
        q[0] = b; q[1] = b + 2; q[2] = b + 3; q[3] = b; q[4] = b + 3; q[5] = b + 1;
    }
    tiltApply(v, (BURST_GRAD_SEGS + 1) * 2);   // レーンを傾けているときは、傾けた位置へ（傾けていなければ何もしない）
    SDL_RenderGeometry(r, nullptr, v, (BURST_GRAD_SEGS + 1) * 2, idx, BURST_GRAD_SEGS * 6);
}

// 回った正方形の枠を S-PERFECT の色で（色の上下は、その四角の一番上〜一番下）
inline void drawSPerfectSquareFrame(SDL_Renderer* r, float cx, float cy, float size, float angle, float thickness, Uint8 a){
    const float h = size * 0.5f;
    const float cs = std::cos(angle), sn = std::sin(angle);
    const float lx[4] = {-h,  h, h, -h};
    const float ly[4] = {-h, -h, h,  h};
    float px[4], py[4];
    float yTop = cy, yBot = cy;
    for(int k = 0; k < 4; k++){
        px[k] = cx + lx[k] * cs - ly[k] * sn;
        py[k] = cy + lx[k] * sn + ly[k] * cs;
        yTop = std::min(yTop, py[k]);
        yBot = std::max(yBot, py[k]);
    }
    for(int k = 0; k < 4; k++){
        const int n = (k + 1) % 4;
        drawSPerfectLine(r, px[k], py[k], px[n], py[n], thickness, yTop, yBot, a);
    }
}

// 四角の枠（左上 L, T・大きさ W, H・太さ b）を S-PERFECT の色で
inline void drawSPerfectRectFrame(SDL_Renderer* r, float L, float T, float W, float H, float b, Uint8 a){
    const float hb = b * 0.5f;
    drawSPerfectLine(r, L, T + hb, L + W, T + hb, b, T, T + H, a);                 // 上
    drawSPerfectLine(r, L, T + H - hb, L + W, T + H - hb, b, T, T + H, a);         // 下
    drawSPerfectLine(r, L + hb, T + b, L + hb, T + H - b, b, T, T + H, a);         // 左
    drawSPerfectLine(r, L + W - hb, T + b, L + W - hb, T + H - b, b, T, T + H, a); // 右
}

// S-PERFECT の破裂を 1 つ描く
//   cx, cy：ノーツの真ん中　laneLeft・laneSpan：ノーツがまたぐレーンの左端と幅　noteW：ノーツの幅　headH：ノーツの高さ
//   p：破裂の進み具合（0〜1）　scaleY：縦をどれだけ伸ばしているか（レーンを傾けたとき）
//   tilt3D：立体感の強さ（0 = 傾けていない）。四角を浮かせて影を落とす
//   shadowFrame：影を描く関数（傾けたときだけ使う。renderGame.h の drawRotatedSquareFrame）
template<class ShadowFn>
inline void drawSPerfectBurst(SDL_Renderer* r, float cx, float cy, float laneLeft, float laneSpan, float noteW, float headH,
                              double p, float scaleY, float tilt3D, ShadowFn shadowFrame){
    if(p < 0.0 || p >= 1.0) return;
    const double ease = 1.0 - (1.0 - p) * (1.0 - p);   // 最初に速く広がる

    // ① 破裂の一瞬だけ、ノーツの周り（レーン幅 × 80px）を白く光らせる
    if(p < 0.15){
        const Uint8 fa = static_cast<Uint8>(200 * (1.0 - p / 0.15));
        const float flashH = 80.0f * scaleY;
        if(g_tiltProj){
            tiltRect(r, laneLeft, cy - flashH * 0.5f, laneSpan, flashH, SDL_Color{255, 255, 255, fa}, nullptr, 2);
        }
        else{
            SDL_SetRenderDrawColor(r, 255, 255, 255, fa);
            const SDL_FRect flash = {laneLeft, cy - flashH * 0.5f, laneSpan, flashH};
            SDL_RenderFillRectF(r, &flash);
        }
    }

    // ② 広がる枠（太さ 4px）
    const Uint8 a = static_cast<Uint8>(255 * (1.0 - p));
    const float w = noteW * static_cast<float>(1.0 + ease * 0.8);
    const float h = (headH + static_cast<float>(ease) * 80.0f) * scaleY;
    drawSPerfectRectFrame(r, cx - w * 0.5f, cy - h * 0.5f, w, h, 4.0f, a);

    // ③ 重なった四角（ひし形）：小さい四角から順に描き、大きい（高い）四角が手前に重なるようにする
    const float fade = static_cast<float>(1.0 - p);
    const float big  = noteW * (BURST_SQ_START + BURST_SQ_GROW * static_cast<float>(ease));
    const float liftScale = tilt3D * scaleY;
    if(tilt3D > 0.0f){
        shadowFrame(cx, cy, big, 0.785398f + BURST_SQ_SPIN[0] * static_cast<float>(ease), BURST_SQ_THICK[0] + 1.0f,
                    SDL_Color{0, 0, 0, static_cast<Uint8>(BURST_SQ_SHADOW_A * tilt3D * fade)});
    }
    for(int k = BURST_SQ_COUNT - 1; k >= 0; k--){
        const float size  = big * BURST_SQ_SIZE[k];
        const float angle = 0.785398f + BURST_SQ_SPIN[k] * static_cast<float>(ease);   // 45° から回し始める（ひし形）
        const float lift  = BURST_SQ_LIFT_PX[k] * liftScale;
        drawSPerfectSquareFrame(r, cx, cy - lift, size, angle, BURST_SQ_THICK[k], static_cast<Uint8>(255.0f * BURST_SQ_ALPHA[k] * fade));
    }
}