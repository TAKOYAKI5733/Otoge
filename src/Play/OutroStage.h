#pragma once

// =====================================================================
//  OutroStage.h — 曲の終わりの演出（プレイ画面）と、リザルト画面の始まりをつなぐ値
//
//  ■ 曲の終わりの流れ（PlayScene.cpp）
//    0. 消す（LANE_OUT_MS）：レーンを今の傾きのまま、グリッチで消す。消しきったあとはレーンを描かない
//    1. 倒す（TILT_MS）：レーンが消えてから、地形を今の傾きから 90 度まで倒していく
//         視点は少しずつ面から浮かせる（LIFT。地面が地平線の下に広がって見える）
//         地平線は倒すほど下りてきて、その向こうにある Cube（元から地形の世界にある。下の ■）が見えてくる
//    2. 近づく（APPROACH_MS）：地形が速く流れ（あとで落ち着く）、地平線が HORIZON_Y まで上がり、
//         Cube までの距離が縮まって大きく見えてきて、最後に CUBE_SIZE の大きさで (CUBE_X, CUBE_FINAL_Y) に止まる
//    3. リザルト画面へ。リザルト画面は、この最後の形（地形の 90 度・HORIZON_Y・LIFT、Cube の位置と大きさ）から始めて、
//       地形はぼかして流し続け、Cube から光の線で情報を出す
//    地形の流れた距離と Cube の回り方は g_outroHandoff で渡す（つなぎ目で地形が飛ばないように）
// =====================================================================

#include "Play/LaneTilt.h"   // lanetilt::CAMERA_DIST・LaneTilt::zoomFor
#include <cmath>
#include <string>

namespace outrostage{
    inline constexpr double TILT_MS      = 1600.0;  // 90 度まで倒す時間
    inline constexpr double APPROACH_MS  = 1900.0;  // Cube へ近づく時間
    inline constexpr double HUD_OUT_MS   = 400.0;   // 右のウィンドウ・左下右下の文字をグリッチで消す時間（倒し始めてから）
    inline constexpr double LANE_OUT_MS  = 550.0;   // レーンをグリッチで消す時間（消しきってから倒し始める）
    inline constexpr double LIFT         = 320.0;   // 視点を面から浮かせる高さ（90 度のとき）
    inline constexpr double HORIZON_Y    = 700.0;   // 近づき終わったときの地平線の画面の y
    inline constexpr float  CUBE_X       = 960.0f;
    inline constexpr float  CUBE_SIZE    = 300.0f;  // 近づき終わったときの Cube の大きさ(px)
    inline constexpr float  CUBE_FINAL_Y = 514.0f;  // 近づき終わったときの Cube の真ん中の画面の y
    inline constexpr double APPROACH_SPEED = 7.0;   // 近づく途中で、地形がいつもの何倍まで速く流れるか

    // ----- 地形の世界にある Cube（いつも地平線の向こうにある） -----
    //   Cube は地形と同じ世界の、ずっと奥（CUBE_FAR_D）の、面から浮いた所にある。地形と同じ式で画面に置くので、
    //   地平線が見えていれば、プレイ中もずっと小さく見えている（曲の終わりにぱっと出てくるのではなく、元からある）。
    //   近づくときは、Cube までの距離を CUBE_FAR_D → cubeNearD() に縮める。近づき終わった所で、
    //   画面の (CUBE_X, CUBE_FINAL_Y) に CUBE_SIZE の大きさで見える（リザルト画面はこの形から始める）
    inline constexpr double CUBE_WORLD   = 600.0;    // Cube の世界での大きさ（1 辺）
    inline constexpr double CUBE_FAR_D   = 40000.0;  // 近づく前の、Cube までの距離（レーンの縦の px）

    inline constexpr double easeInOutCubic(double t){
        t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
        return t < 0.5 ? 4.0 * t * t * t : 1.0 - (-2.0 * t + 2.0) * (-2.0 * t + 2.0) * (-2.0 * t + 2.0) / 2.0;
    }

    // 近づき終わったとき（90 度・地平線 HORIZON_Y・視点の高さ LIFT）の、Cube の大きさの倍率 s = CUBE_SIZE ÷ CUBE_WORLD から逆算した値
    inline double cubeFinalScale(){ return CUBE_SIZE / CUBE_WORLD; }
    //   Cube までの距離：s = C ÷ (C + d) × zoom(90°) より d = C·zoom ÷ s − C
    inline double cubeNearD(){ return lanetilt::CAMERA_DIST * LaneTilt::zoomFor(90.0) / cubeFinalScale() - lanetilt::CAMERA_DIST; }
    //   Cube の真ん中の、面からの高さ：画面の y = 地平線 − (h − LIFT)·s より h = (地平線 − y) ÷ s + LIFT
    inline double cubeHeight(){ return (HORIZON_Y - CUBE_FINAL_Y) / cubeFinalScale() + LIFT; }

    // Cube の画面の位置と大きさ（地形と同じ式。CyberTerrain.h の ■ レーンの角度に沿わせる・■ 視点の高さ）
    //   tiltDeg：地形の角度、pivotY：地形の基準の y、lift：視点の高さ、d：Cube までの距離。見えないときは false
    inline bool cubeOnScreen(double tiltDeg, double pivotY, double lift, double d, float& x, float& y, float& size){
        const double C = lanetilt::CAMERA_DIST;
        const double th = tiltDeg * 3.14159265358979 / 180.0;
        const double sinT = std::sin(th), cosT = std::cos(th);
        const double zoom = LaneTilt::zoomFor(tiltDeg);
        const double h = cubeHeight() - lift;
        const double U = d * cosT + h * sinT;
        const double Z = d * sinT - h * cosT;
        if(C + Z < 0.1 * C) return false;                 // 視点の後ろ
        const double s = C / (C + Z) * zoom;
        x = CUBE_X;
        y = static_cast<float>(pivotY - U * s);
        size = static_cast<float>(CUBE_WORLD * s);
        return size > 1.0f && y > -size && y < 1080.0f + size;
    }

}

// プレイ画面 → リザルト画面へ渡すもの
struct OutroHandoff{
    bool   valid = false;        // プレイ画面の終わりの演出から来たか（false：リザルト画面だけで始める）
    double terrainOffset = 0.0;  // 地形の流れた距離（CyberTerrain::offset）
    double cubeT = 0.0;          // Cube の回り方の時刻（drawCubeMark の t）
};
inline OutroHandoff g_outroHandoff;

// プレイ画面 → リザルト画面へ渡す、ResultData に無い値（曲の終わり方に関係なく、毎回プレイ画面の最後で入れる）
struct ResultExtra{
    bool        valid = false;
    int         sPerfectCount = 0;   // S-PERFECT の数（PERFECT の数に含まれている）
    double      percent = 0.0;       // パーセント表記（scoreTracker の getPercent。プレイ中の右のウィンドウと同じ）
    std::string scorePath;           // 譜面のパス（リザルト画面でジャケット絵を探すため）
    int         perfectFast = 0;     // S-PERFECT を除いた PERFECT のうち、早かった数
    int         perfectLate = 0;     //                                     遅かった数
};
inline ResultExtra g_resultExtra;