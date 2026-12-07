#pragma once

// =====================================================================
//  CubeWindow.h — 持っている Cube の総数のウィンドウ  src/CubeWindow.h
//  （前は SelectScene.cpp の中にあったもの。メニュー画面でも使うので分けた）
// =====================================================================

#include "GameCommon.h"
#include "Play/PlaySceneManager.h"   // drawThickLine・drawCubeMark・HOLO_*（renderGame.h / drawFrame.h）
#include "Play/GlitchLayer.h"        // drawGlitchTexture
#include "Play/CubeWallet.h"         // loadCubeWallet（cubes.json）
#include "HoloWindow.h"              // drawHoloWindow・HOLO_WINDOW_COLOR
#include "QuarryReveal.h"            // Cube から作り出す出方
#include "CubeShowcase.h"            // g_showcase（開いているか・回り具合）
#include <algorithm>
#include <cmath>
#include <string>

// =====================================================================
//  Cube の数のウィンドウ（真ん中の立方体をクリックすると開く／閉じる）
//
//  ・立方体の右斜め上に置き、立方体の中心とウィンドウの左下の角を、ウィンドウの枠と同じ色の直線で結ぶ
//  ・中身は持っている Cube の総数（cubes.json）。開いた瞬間に読み直すので、プレイで増えた分も入る
//  ・出るときは Cube から作り出す（QuarryReveal.h）：立方体から左下の角へ光の線が伸び（その線がそのまま結ぶ線になる）、
//    枠が縦 → 横に広がって、上から中身ができる
//  ・消えるときは、曲の一覧と同じグリッチ（Play/GlitchLayer.h の drawGlitchTexture）。線も一緒にグリッチする
//  ・開いてから CUBE_WIN_AUTO_CLOSE_MS たつと、自動で閉じる（できあがるまでの時間は数えない）
//  ・選曲画面（SelectScene.cpp）とメニュー画面（MenuScene.cpp）で同じものを使う
// =====================================================================
inline constexpr float  CUBE_WIN_DX    = 110.0f;   // 立方体の中心から、ウィンドウの左下の角までの横のずれ(px)
inline constexpr float  CUBE_WIN_DY    = -120.0f;  //   縦のずれ(px)（マイナス = 上）
inline constexpr int    CUBE_WIN_W     = 320;
inline constexpr int    CUBE_WIN_H     = 130;
inline constexpr float  CUBE_WIN_ICON_RATIO = 0.6f;   // 数の右の立方体の大きさ（数のフォントの高さの何倍か。0.6 ≒ 数字の高さ）
inline constexpr SDL_Color CUBE_WIN_COLOR = HOLO_WINDOW_COLOR;   // 線の色（ウィンドウの枠と同じ Cube の色）
inline constexpr double CUBE_WIN_IN_MS  = QuarryReveal::TOTAL_MS;
inline constexpr double CUBE_WIN_OUT_MS = 160.0;
inline constexpr double CUBE_WIN_AUTO_CLOSE_MS = 3500.0;   // できあがってから、自動で閉じるまで

inline SDL_Texture* g_cubeLayer = nullptr;
inline double    g_cubeAppear = 0.0;
inline Uint32    g_cubeLastTick = 0;
inline long long g_cubeTotal = 0;
inline double    g_cubeShownMs = 0.0;   // できあがってからの時間（自動で閉じるため）

inline void destroyCubeWindow(){
    if(g_cubeLayer){ SDL_DestroyTexture(g_cubeLayer); g_cubeLayer = nullptr; }
    g_cubeAppear = 0.0;
    g_cubeLastTick = 0;
    g_cubeShownMs = 0.0;
}

inline void draw_CubeWindow(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, float cubeX, float cubeY){
    const Uint32 now = SDL_GetTicks();
    const double dt = (g_cubeLastTick == 0) ? 0.0 : std::min<double>(now - g_cubeLastTick, 100.0);
    g_cubeLastTick = now;
    const double before = g_cubeAppear;
    if(g_showcase.windowOpen) g_cubeAppear = std::min(1.0, g_cubeAppear + dt / CUBE_WIN_IN_MS);
    else                      g_cubeAppear = std::max(0.0, g_cubeAppear - dt / CUBE_WIN_OUT_MS);
    if(g_cubeAppear <= 0.0){ g_cubeShownMs = 0.0; return; }
    if(before <= 0.0) g_cubeTotal = loadCubeWallet();   // 開き始めた瞬間に読み直す
    // 自動で閉じる：できあがってから CUBE_WIN_AUTO_CLOSE_MS たったら閉じる（閉じ方はクリックで閉じたときと同じ）
    if(g_showcase.windowOpen && g_cubeAppear >= 1.0){
        g_cubeShownMs += dt;
        if(g_cubeShownMs >= CUBE_WIN_AUTO_CLOSE_MS) g_showcase.windowOpen = false;
    }
    else if(g_showcase.windowOpen){
        g_cubeShownMs = 0.0;
    }

    // 数の文字の大きさを先に測る（数の右に置く立方体の大きさと、ウィンドウの幅を決めるため）
    const std::string numText = std::to_string(g_cubeTotal);
    int numW = 0, numH = 0;
    if(font) TTF_SizeUTF8(font, numText.c_str(), &numW, &numH);
    //   立方体の大きさ：数字の高さ（だいたいフォントの高さの 0.6 倍）に合わせる。回っても数字と同じくらいに見える
    const float iconSize = std::max(12.0f, numH * CUBE_WIN_ICON_RATIO);
    const int   iconGap  = 18;                                       // 数と立方体のすき間
    const int   contentW = 24 + numW + iconGap + static_cast<int>(iconSize * 1.5f) + 24;   // 回ると 1 辺の約 1.5 倍の幅になる

    const int winW = std::max(CUBE_WIN_W, contentW);                  // 数が大きくなったらウィンドウも広げる
    const int winX = static_cast<int>(cubeX + CUBE_WIN_DX);
    const int winY = static_cast<int>(cubeY + CUBE_WIN_DY) - CUBE_WIN_H;   // 左下の角が (cubeX + DX, cubeY + DY)
    const SDL_Rect win = {winX, winY, winW, CUBE_WIN_H};

    auto drawWindow = [&](bool withLine){
        // 線：立方体の中心 → ウィンドウの左下の角（作り出している途中は、光の線が代わりになる）
        if(withLine) drawThickLine(renderer, cubeX, cubeY, static_cast<float>(win.x), static_cast<float>(win.y + win.h), 2.5f, CUBE_WIN_COLOR);
        // ウィンドウ
        drawHoloWindow(renderer, win, 1.0, true, 3, 0xC0BEu);
        // 文字：上に小さく「TOTAL CUBE」、その下に大きく数
        auto text = [&](TTF_Font* f, const std::string& str, SDL_Color c, int x, int cy){
            if(!f) return;
            SDL_Surface* surf = TTF_RenderUTF8_Blended(f, str.c_str(), c);
            if(!surf) return;
            if(SDL_Texture* t = SDL_CreateTextureFromSurface(renderer, surf)){
                SDL_Rect dst = {x, cy - surf->h / 2, surf->w, surf->h};
                SDL_RenderCopy(renderer, t, nullptr, &dst);
                SDL_DestroyTexture(t);
            }
            SDL_FreeSurface(surf);
        };
        text(labelFont, "TOTAL CUBE", SDL_Color{150, 220, 255, 255}, win.x + 24, win.y + 30);
        const int numY = win.y + 84;
        text(font, numText, SDL_Color{255, 255, 255, 255}, win.x + 24, numY);
        // 数の右で回る立方体（真ん中の立方体と同じ回り方。クリックで速くなるのも同じ）
        const float t = static_cast<float>(std::fmod(g_showcase.cubeT, 2000.0 * 3.14159265358979));
        const float iconX = win.x + 24 + numW + iconGap + iconSize * 0.75f;
        drawCubeMark(renderer, iconX, static_cast<float>(numY), iconSize, t, 1.0f);
    };

    // 範囲：線の始まり（立方体の中心）からウィンドウの右上まで
    const SDL_Rect area = {static_cast<int>(cubeX) - 4, win.y - 4,
                           win.x + win.w + 4 - (static_cast<int>(cubeX) - 4), static_cast<int>(cubeY) + 4 - (win.y - 4)};

    if(g_cubeAppear >= 1.0){
        drawWindow(true);
        return;
    }
    if(!g_cubeLayer){
        g_cubeLayer = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, SCREEN_W, SCREEN_H);
        if(g_cubeLayer){
            const SDL_BlendMode pm = SDL_ComposeCustomBlendMode(
                SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
            if(SDL_SetTextureBlendMode(g_cubeLayer, pm) != 0) SDL_SetTextureBlendMode(g_cubeLayer, SDL_BLENDMODE_BLEND);
        }
    }
    if(!g_cubeLayer){
        drawWindow(true);
        return;
    }
    const bool appearing = g_showcase.windowOpen;   // 出てくる途中は Cube から作り出す、消える途中はグリッチ
    SDL_Texture* prevTarget = SDL_GetRenderTarget(renderer);
    SDL_SetRenderTarget(renderer, g_cubeLayer);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    drawWindow(!appearing);
    SDL_SetRenderTarget(renderer, prevTarget);

    if(appearing){
        // 光の線は消さずに残し、できあがった後の結ぶ線（同じ色・太さ）にそのままつなぐ
        const SDL_Rect winArea = {win.x - 8, win.y - 8, win.w + 16, win.h + 16};
        QuarryReveal::draw(renderer, g_cubeLayer, win, winArea, cubeX, cubeY, g_cubeAppear * QuarryReveal::TOTAL_MS,
                           true, CUBE_WIN_COLOR, 2.5f);
        return;
    }

    SDL_RenderSetClipRect(renderer, &area);
    drawGlitchTexture(renderer, g_cubeLayer, area, g_cubeAppear);
    SDL_RenderSetClipRect(renderer, nullptr);
}