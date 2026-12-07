#pragma once

// =====================================================================
//  SphereBackdrop.h — メニュー・選曲画面の背景の「球の中にいるような線」  src/SphereBackdrop.h
//
//  ■ どう見せているか（VR のように、球の真ん中から見回す）
//    ・自分（カメラ）が半径 1 の球の真ん中にいて、球の内側に引いた線（経線と緯線）を見ている
//    ・写し方は「魚眼（等距離射影）」：見ている向きからの角度 θ に比例した距離だけ、画面の真ん中から離す
//        画面の位置 = 中心 + f × θ × (x, −y) ÷ √(x² + y²)    （x, y, z はカメラから見た点の向き。θ = acos(z)）
//      ふつうの透視投影（x/z, y/z）だと、経線（大円）がまっすぐな線に写るので、平らな壁や円柱に見えてしまう。
//      魚眼にすると、大円も画面の端に向かって丸く曲がり、横を向いた所まで写るので、球に包まれているように見える
//    ・θ が SPHERE_THETA_MAX を越える所（真後ろの方）は描かない。端ほど線を薄くする（奥行き）
//
//  ■ ドラッグで見回す（VR のように）
//    ・何も無い所を左ボタンでつかんで動かすと、つかんだ線が指に付いてくるように向きが変わる
//        横：yaw −= dx × SPHERE_DRAG_RAD_PER_PX　縦：pitch += dy × SPHERE_DRAG_RAD_PER_PX
//    ・離すと、離す直前の速さで回り続け、だんだん止まる（慣性。速さ × e^(−経過 / SPHERE_INERTIA_TAU)）
//    ・縦は ±SPHERE_PITCH_LIMIT（90°）まで：線が 1 点に集まる所（北極・南極）が画面の真ん中に来るまで向ける。それ以上は裏返るので止める
//    ・触っていないときは、ゆっくり横に回り続ける（SPHERE_IDLE_YAW_SPEED）
//    ・向きはこのファイルの中の 1 つの値（g_sphereCam）なので、メニューと選曲画面を行き来しても続いている
//
//  ■ ホログラムの見た目（Cube の色 {200, 250, 255}）
//    ・本体の線：Cube の色を薄く（SPHERE_ALPHA）。赤道だけ少し濃く
//    ・色のにじみ：赤っぽい線と水色の線を左右に SPHERE_FRINGE_PX ずらして、足し算（ADD）で重ねる
//    ・走査線：画面の縦の位置で明るさを波のように変え、ゆっくり下へ流す（SPHERE_SCAN_*）
//    ・グリッチ：ときどき（SPHERE_GLITCH_EVERY_MS ごとに SPHERE_GLITCH_MS の間）、横の帯の中の線が左右にずれる
//
//  ■ グリッチで出てくる（メニューの台座と立方体・ウィンドウと同じ Play/GlitchLayer.h）
//    ・sphereStartReveal(待ち時間) で始まる。SPHERE_GLITCH_IN_MS の間に、横の帯がばらばらに現れ、
//      帯のずれと赤・青の色ずれがだんだん落ち着いて、最後に全部そろう
//    ・そのために、出てくる途中だけ、線を画面と同じ大きさの透明な絵（g_sphereLayer）に描いてから貼る
//    ・出終わったら g_sphereReveal.done = true のまま（メニューと選曲画面を行き来しても出し直さない）
//
//  ■ Cube の見え方（CubeShowcase.h）
//    ・Cube を球の真ん中に置き、自分は球の上から Cube を見ている、と考える
//    ・球の上下の軸（線が 1 点に集まる所を通る軸）に、台座を垂直に置き、Cube の中心も軸の上に置く
//    ・球を回すと、台座と Cube も軸のまわりを回り、見上げるほど上から見る形になる（showcaseWorldMatrix）
//
//  ■ 使い方（SelectScene.cpp・MenuScene.cpp）
//    ・イベントのたびに sphereHandleEvent(e)：つかんでいる間の動き・離したときを受け取る
//    ・左ボタンを押した所に UI が何も無いとき sphereDragBegin(x, y)：つかみ始める
//    ・描くのは drawSphereBackdrop(renderer, 濃さ)：ぼかしより手前の、一番奥のレイヤー
// =====================================================================

#include "GameCommon.h"
#include "Play/GlitchLayer.h"   // drawGlitchTexture：透明な絵をグリッチさせながら貼る
#include <algorithm>
#include <cmath>
#include <vector>

inline constexpr int    SPHERE_MERIDIANS     = 24;      // 経線（縦の線）の本数（15° ごと）
inline constexpr int    SPHERE_PARALLELS     = 11;      // 緯線（横の線）の本数（−75°〜+75° を 15° ごと）
inline constexpr int    SPHERE_SEGS          = 72;      // 1 本の線を何個に分けて曲げるか
inline constexpr float  SPHERE_FOCAL         = 0.60f;   // 魚眼の f（画面の高さの何倍か）。小さいほど広く見える
inline constexpr double SPHERE_THETA_MAX     = 1.75;    // 見ている向きからこの角度（ラジアン、約 100°）までを描く
inline constexpr float  SPHERE_EDGE_POW      = 1.2f;    // 端ほど薄くする強さ
inline constexpr float  SPHERE_THICK         = 1.6f;    // 線の太さ(px)
inline constexpr Uint8  SPHERE_ALPHA         = 95;      // 本体の線の濃さ
inline constexpr float  SPHERE_EQUATOR_BOOST = 1.6f;    // 赤道（緯度 0）の線の濃さ（何倍か）
inline constexpr Uint8  SPHERE_FRINGE_ALPHA  = 40;      // にじみの線の濃さ
inline constexpr float  SPHERE_FRINGE_PX     = 2.0f;    // にじみのずれ(px)
inline constexpr float  SPHERE_SCAN_PERIOD   = 6.0f;    // 走査線の間隔(px)
inline constexpr float  SPHERE_SCAN_DEPTH    = 0.35f;   // 走査線で暗くなる量（0〜1）
inline constexpr float  SPHERE_SCAN_SPEED    = 30.0f;   // 走査線が下へ流れる速さ(px/秒)
inline constexpr double SPHERE_GLITCH_EVERY_MS = 2600.0;  // グリッチが起きる間隔
inline constexpr double SPHERE_GLITCH_MS       = 140.0;   // グリッチが続く時間
inline constexpr float  SPHERE_GLITCH_SHIFT_PX = 18.0f;   // グリッチで線がずれる大きさ(px)
inline constexpr SDL_Color SPHERE_COLOR        = {200, 250, 255, 255};   // Cube の色
inline constexpr SDL_Color SPHERE_FRINGE_L     = {255, 90, 150, 255};    // にじみ（左）：赤っぽい
inline constexpr SDL_Color SPHERE_FRINGE_R     = {90, 255, 255, 255};    // にじみ（右）：水色

// 見回す動き
inline constexpr double SPHERE_START_PITCH     = 0.35;     // 最初の縦の向き（ラジアン。+ = 上を向く）
inline constexpr double SPHERE_IDLE_YAW_SPEED  = 0.035;    // 触っていないときに横に回る速さ（ラジアン/秒）
inline constexpr double SPHERE_DRAG_RAD_PER_PX = 0.0016;   // ドラッグ 1px で回る角度（ラジアン）
inline constexpr double SPHERE_INERTIA_TAU     = 0.55;     // 慣性が弱まる速さ（秒。大きいほど長く回り続ける）
inline constexpr double SPHERE_VEL_SMOOTH      = 0.08;     // ドラッグの速さをならす時間（秒）。離す直前の速さが慣性になる
inline constexpr double SPHERE_MAX_VEL         = 6.0;      // 慣性の速さの上限（ラジアン/秒）
inline constexpr double SPHERE_PITCH_LIMIT     = 1.5707963267948966;   // 縦に向ける上限（90°：線が 1 点に集まる所＝北極・南極が画面の真ん中に来るまで）

// ===== 見ている向き（メニューと選曲画面で共通）=====
struct SphereCam{
    double yaw = 0.0, pitch = SPHERE_START_PITCH;
    double vYaw = 0.0, vPitch = 0.0;          // 慣性の速さ（ラジアン/秒）
    bool   dragging = false;
    int    lastX = 0, lastY = 0;              // つかんでいる間の、前のマウスの位置
    Uint32 lastMoveTick = 0;                  // 前に動かした時刻（速さを測る）
    Uint32 lastUpdate = 0;                    // 前に向きを進めた時刻
};
inline SphereCam g_sphereCam;

// ===== 球の中のウィンドウ（パネル）：吸い付く向き =====
//   画面ごとに、ウィンドウ（パネル）を球のまわりの向きに置く（spherePanelAdd）。パネルを正面に向ける向きが「吸い付く先」
//   ・手を離して、慣性の速さが SPHERE_SNAP_SPEED より遅くなったら、一番近い吸い付く先を探す
//   ・その先との角度が SPHERE_SNAP_RANGE 以内なら、なめらかにその向きへ合わせる（SPHERE_SNAP_TAU）
//   ・それより離れていたら、その場に留まる（吸い付かない。勝手に回ることもしない）
//   ・sphereFocus：キー操作などで、決まった向きへ向ける（範囲に関係なく合わせる。つかむと取り消す）
inline constexpr double SPHERE_SNAP_RANGE = 0.45;   // 吸い付く範囲（ラジアン、約 26°）
inline constexpr double SPHERE_SNAP_SPEED = 0.6;    // この速さ（ラジアン/秒）より遅くなったら吸い付き始める
inline constexpr double SPHERE_SNAP_TAU   = 0.16;   // 吸い付く速さ（秒。小さいほど速い）

struct SphereSnap{ double yaw, pitch; };
inline std::vector<SphereSnap> g_sphereSnaps;       // 今の画面の吸い付く先（毎フレーム、画面が作り直す）
inline bool       g_sphereSnapping = false;         // 吸い付いている途中か
inline SphereSnap g_sphereSnapTarget{0.0, 0.0};
inline bool       g_sphereFocusing = false;         // sphereFocus で向けている途中か

inline void sphereFocus(double yaw, double pitch){
    g_sphereFocusing = true;
    g_sphereSnapTarget = {yaw, pitch};
}


// ===== Cube からレーザーで作る =====
inline constexpr double SPHERE_GLITCH_IN_MS = 650.0;   // グリッチで出てくる長さ

struct SphereReveal{
    bool   done = false;     // 作り終わっている（作り直さない）
    bool   active = false;   // 作っている途中
    Uint32 start = 0;        // 始まる時刻（SDL_GetTicks）
};
inline SphereReveal g_sphereReveal;

// 作り始める（delayMs 後から）。もう作り終わっていても、作り直す
inline void sphereStartReveal(double delayMs = 0.0){
    g_sphereReveal.done = false;
    g_sphereReveal.active = true;
    g_sphereReveal.start = SDL_GetTicks() + static_cast<Uint32>(std::max(0.0, delayMs));
}

// 見ている向きの回転（球の点 → カメラから見た向き）。y は上がプラス、z は前（奥）がプラス
//   pitchOffset：縦の向きから引く角度（Cube は、最初の向き SPHERE_START_PITCH のときに今までと同じ見え方にするため）
inline void sphereViewMatrix(double R[9], double pitchOffset = 0.0){
    const double yaw = g_sphereCam.yaw, pitch = g_sphereCam.pitch - pitchOffset;
    const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    const double Ry[9] = {cy, 0, -sy, 0, 1, 0, sy, 0, cy};    // 横回りの逆
    const double Rx[9] = {1, 0, 0, 0, cp, -sp, 0, sp, cp};    // 縦回りの逆（上を向くと、上の点が真ん中に来る）
    for(int i = 0; i < 3; i++) for(int j = 0; j < 3; j++)
        R[i * 3 + j] = Rx[i * 3] * Ry[j] + Rx[i * 3 + 1] * Ry[3 + j] + Rx[i * 3 + 2] * Ry[6 + j];
}

// 左ボタンを押した所に UI が無いときに呼ぶ：つかみ始める（慣性は止める）
//   x, y は使わない（ウィンドウの位置に直したマウスの位置が来ることがあるので、画面の本当の位置を取り直す）
inline void sphereDragBegin(int x, int y){
    (void)x; (void)y;
    int rx = 0, ry = 0;
    SDL_GetMouseState(&rx, &ry);
    g_sphereCam.dragging = true;
    g_sphereCam.lastX = rx;
    g_sphereCam.lastY = ry;
    g_sphereCam.lastMoveTick = SDL_GetTicks();
    g_sphereCam.vYaw = g_sphereCam.vPitch = 0.0;
    g_sphereSnapping = g_sphereFocusing = false;
}

// つかんでいる間の動き・離したとき。つかんでいなければ何もしない（ほかの操作の邪魔はしない）
inline void sphereHandleEvent(const SDL_Event& e){
    SphereCam& c = g_sphereCam;
    if(!c.dragging) return;
    if(e.type == SDL_MOUSEMOTION){
        const int dx = e.motion.x - c.lastX, dy = e.motion.y - c.lastY;
        c.lastX = e.motion.x;
        c.lastY = e.motion.y;
        // つかんだ線が指に付いてくる向き：右へ動かす → 景色も右へ（= 左を向く）
        const double dYaw = -dx * SPHERE_DRAG_RAD_PER_PX;
        const double dPitch = dy * SPHERE_DRAG_RAD_PER_PX;
        c.yaw += dYaw;
        c.pitch = std::clamp(c.pitch + dPitch, -SPHERE_PITCH_LIMIT, SPHERE_PITCH_LIMIT);
        // 速さ（ラジアン/秒）：急なゆれを、SPHERE_VEL_SMOOTH の長さでならす
        const Uint32 now = SDL_GetTicks();
        const double dt = std::max(0.001, (now - c.lastMoveTick) / 1000.0);
        c.lastMoveTick = now;
        const double k = std::min(1.0, dt / SPHERE_VEL_SMOOTH);
        c.vYaw   += (std::clamp(dYaw / dt, -SPHERE_MAX_VEL, SPHERE_MAX_VEL) - c.vYaw) * k;
        c.vPitch += (std::clamp(dPitch / dt, -SPHERE_MAX_VEL, SPHERE_MAX_VEL) - c.vPitch) * k;
    }
    else if(e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT){
        c.dragging = false;
        // 離す前にしばらく止めていたら、慣性は付けない
        if(SDL_GetTicks() - c.lastMoveTick > 80) c.vYaw = c.vPitch = 0.0;
    }
}

namespace sphere_detail{
    struct P{ float x, y, a; bool ok; };   // 画面の位置・濃さ（端ほど薄い）・写せたか

    // 球の上の点（経度 lon・緯度 lat）を、カメラの向きに回してから、魚眼で画面へ
    inline P project(double lon, double lat, const double R[9]){
        const double cx = std::cos(lat) * std::sin(lon);
        const double cy = std::sin(lat);
        const double cz = std::cos(lat) * std::cos(lon);
        const double x = R[0] * cx + R[1] * cy + R[2] * cz;
        const double y = R[3] * cx + R[4] * cy + R[5] * cz;
        const double z = R[6] * cx + R[7] * cy + R[8] * cz;
        const double theta = std::acos(std::clamp(z, -1.0, 1.0));   // 見ている向きからの角度
        if(theta > SPHERE_THETA_MAX) return {0, 0, 0, false};
        const double rho = std::sqrt(x * x + y * y);
        const float f = SPHERE_FOCAL * SCREEN_H;
        const float rr = f * static_cast<float>(theta);
        const float ux = rho > 1e-9 ? static_cast<float>(x / rho) : 0.0f;
        const float uy = rho > 1e-9 ? static_cast<float>(y / rho) : 0.0f;
        const float a = std::pow(std::max(0.0f, 1.0f - static_cast<float>(theta / SPHERE_THETA_MAX)), SPHERE_EDGE_POW);
        return {SCREEN_W * 0.5f + rr * ux, SCREEN_H * 0.5f - rr * uy, a, true};
    }

    // グリッチ：今グリッチ中なら、帯（y0〜y1）の中の点を shift だけ横にずらす
    struct Glitch{ bool on = false; float y0 = 0, y1 = 0, shift = 0; };
    inline Glitch glitchAt(double ms){
        Glitch g;
        const double cyc = std::fmod(ms, SPHERE_GLITCH_EVERY_MS);
        if(cyc >= SPHERE_GLITCH_MS) return g;
        const unsigned n = static_cast<unsigned>(ms / SPHERE_GLITCH_EVERY_MS);
        unsigned h = n * 2654435761u + static_cast<unsigned>(cyc / 35.0) * 40503u;   // 35ms ごとに帯が変わる
        auto rnd = [&h](){ h ^= h << 13; h ^= h >> 17; h ^= h << 5; return (h % 10000) / 10000.0f; };
        g.on = true;
        g.y0 = rnd() * SCREEN_H;
        g.y1 = g.y0 + 40.0f + rnd() * 160.0f;
        g.shift = (rnd() * 2.0f - 1.0f) * SPHERE_GLITCH_SHIFT_PX;
        return g;
    }

    // 2 点の間に太さのある線を足す（色は点ごと：濃さ × 走査線の明るさ）
    inline void addSeg(std::vector<SDL_Vertex>& v, std::vector<int>& idx, const P& p0, const P& p1,
                       SDL_Color c, float alpha, float dx, float scanOff, const Glitch& g){
        float x0 = p0.x + dx, y0 = p0.y, x1 = p1.x + dx, y1 = p1.y;
        if(g.on){
            if(y0 >= g.y0 && y0 < g.y1) x0 += g.shift;
            if(y1 >= g.y0 && y1 < g.y1) x1 += g.shift;
        }
        if((x0 < -50 && x1 < -50) || (x0 > SCREEN_W + 50 && x1 > SCREEN_W + 50) ||
           (y0 < -50 && y1 < -50) || (y0 > SCREEN_H + 50 && y1 > SCREEN_H + 50)) return;
        const float ddx = x1 - x0, ddy = y1 - y0;
        const float len = std::sqrt(ddx * ddx + ddy * ddy);
        if(len < 0.01f || len > SCREEN_H * 0.5f) return;   // 長すぎる線（真後ろを回り込んだ線）は描かない
        const float nx = -ddy / len * SPHERE_THICK * 0.5f, ny = ddx / len * SPHERE_THICK * 0.5f;
        auto col = [&](float y, float a){
            const float s = 0.5f + 0.5f * std::sin((y + scanOff) * 6.2831853f / SPHERE_SCAN_PERIOD);
            const float k = a * (1.0f - SPHERE_SCAN_DEPTH * s);
            return SDL_Color{c.r, c.g, c.b, static_cast<Uint8>(std::clamp(alpha * k, 0.0f, 255.0f))};
        };
        const SDL_Color c0 = col(y0, p0.a), c1 = col(y1, p1.a);
        const int b = static_cast<int>(v.size());
        v.push_back({{x0 + nx, y0 + ny}, c0, {0, 0}});
        v.push_back({{x0 - nx, y0 - ny}, c0, {0, 0}});
        v.push_back({{x1 + nx, y1 + ny}, c1, {0, 0}});
        v.push_back({{x1 - nx, y1 - ny}, c1, {0, 0}});
        idx.insert(idx.end(), {b, b + 2, b + 3, b, b + 3, b + 1});
    }

    // 向きを進める：つかんでいないときは、慣性で回り（だんだん弱まる）、それとは別にゆっくり横に回る
    inline void updateCam(){
        SphereCam& c = g_sphereCam;
        const Uint32 now = SDL_GetTicks();
        if(c.lastUpdate == 0) c.lastUpdate = now;
        const double dt = std::min(0.1, (now - c.lastUpdate) / 1000.0);   // 止まっていた後に飛ばないように
        c.lastUpdate = now;
        if(c.dragging){ g_sphereSnapping = g_sphereFocusing = false; return; }
        const bool panels = !g_sphereSnaps.empty();   // ウィンドウがある画面では、勝手に回らない
        // 吸い付く：慣性が弱まったら、範囲の中の一番近い向きへ（範囲の外ならその場に留まる）
        if(panels && !g_sphereFocusing && !g_sphereSnapping && std::hypot(c.vYaw, c.vPitch) < SPHERE_SNAP_SPEED){
            double best = 1e9;
            for(const auto& t : g_sphereSnaps){
                // 2 つの向きの間の角度（球の上の距離）
                const double ax = std::cos(c.pitch) * std::sin(c.yaw), ay = std::sin(c.pitch), az = std::cos(c.pitch) * std::cos(c.yaw);
                const double bx = std::cos(t.pitch) * std::sin(t.yaw), by = std::sin(t.pitch), bz = std::cos(t.pitch) * std::cos(t.yaw);
                const double d = std::acos(std::clamp(ax * bx + ay * by + az * bz, -1.0, 1.0));
                if(d < best){ best = d; g_sphereSnapTarget = t; }
            }
            if(best < SPHERE_SNAP_RANGE && best > 1e-4) g_sphereSnapping = true;
        }
        if(g_sphereSnapping || g_sphereFocusing){
            const double k = 1.0 - std::exp(-dt / SPHERE_SNAP_TAU);
            const double dy = std::remainder(g_sphereSnapTarget.yaw - c.yaw, 6.283185307179586);   // 近い方へ回る
            const double dp = g_sphereSnapTarget.pitch - c.pitch;
            c.yaw += dy * k;
            c.pitch += dp * k;
            c.vYaw = c.vPitch = 0.0;
            if(std::abs(dy) < 1e-4 && std::abs(dp) < 1e-4){
                c.yaw = g_sphereSnapTarget.yaw;
                c.pitch = g_sphereSnapTarget.pitch;
                g_sphereSnapping = g_sphereFocusing = false;
            }
            c.yaw = std::remainder(c.yaw, 6.283185307179586);
            return;
        }
        c.yaw += (c.vYaw + (panels ? 0.0 : SPHERE_IDLE_YAW_SPEED)) * dt;
        c.pitch += c.vPitch * dt;
        if(c.pitch > SPHERE_PITCH_LIMIT || c.pitch < -SPHERE_PITCH_LIMIT){
            c.pitch = std::clamp(c.pitch, -SPHERE_PITCH_LIMIT, SPHERE_PITCH_LIMIT);
            c.vPitch = 0.0;   // 端に着いたら縦の慣性は止める
        }
        const double decay = std::exp(-dt / SPHERE_INERTIA_TAU);
        c.vYaw *= decay;
        c.vPitch *= decay;
        c.yaw = std::remainder(c.yaw, 6.283185307179586);   // 大きくなりすぎないように
    }
}

namespace sphere_detail{
// 線を今の描き先に描く（出てくる途中かどうかは、外の drawSphereBackdrop が決める）
inline void drawLines(SDL_Renderer* r, float alphaMul){
    const double ms = static_cast<double>(SDL_GetTicks());
    const double sec = ms / 1000.0;

    // カメラの向き：横（yaw）に回してから、縦（pitch）に向ける。点にはその逆の回転をかける
    double R[9];
    sphereViewMatrix(R);

    // 点を全部写しておく
    std::vector<std::vector<P>> mer(SPHERE_MERIDIANS), par(SPHERE_PARALLELS);
    const double PI = 3.14159265358979;
    for(int m = 0; m < SPHERE_MERIDIANS; m++){
        const double lon = 2.0 * PI * m / SPHERE_MERIDIANS;
        mer[m].resize(SPHERE_SEGS + 1);
        for(int k = 0; k <= SPHERE_SEGS; k++){
            const double lat = -PI * 0.5 + PI * k / SPHERE_SEGS;
            mer[m][k] = project(lon, lat, R);
        }
    }
    for(int q = 0; q < SPHERE_PARALLELS; q++){
        const double lat = (-75.0 + 15.0 * q) * PI / 180.0;
        par[q].resize(SPHERE_SEGS + 1);
        for(int k = 0; k <= SPHERE_SEGS; k++){
            const double lon = 2.0 * PI * k / SPHERE_SEGS;
            par[q][k] = project(lon, lat, R);
        }
    }
    const int equator = SPHERE_PARALLELS / 2;


    const Glitch g = glitchAt(ms);
    const float scanOff = -static_cast<float>(sec * SPHERE_SCAN_SPEED);
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    v.reserve(30000);
    idx.reserve(45000);
    auto build = [&](SDL_Color c, float alpha, float dx){
        v.clear();
        idx.clear();
        for(int m = 0; m < SPHERE_MERIDIANS; m++){
            const auto& line = mer[m];
            for(size_t k = 0; k + 1 < line.size(); k++){
                if(line[k].ok && line[k + 1].ok) addSeg(v, idx, line[k], line[k + 1], c, alpha, dx, scanOff, g);
            }
        }
        for(int q = 0; q < SPHERE_PARALLELS; q++){
            const float a = (q == equator) ? alpha * SPHERE_EQUATOR_BOOST : alpha;
            const auto& line = par[q];
            for(size_t k = 0; k + 1 < line.size(); k++){
                if(line[k].ok && line[k + 1].ok) addSeg(v, idx, line[k], line[k + 1], c, a, dx, scanOff, g);
            }
        }
        if(!idx.empty()) SDL_RenderGeometry(r, nullptr, v.data(), static_cast<int>(v.size()), idx.data(), static_cast<int>(idx.size()));
    };

    SDL_BlendMode prevMode;
    SDL_GetRenderDrawBlendMode(r, &prevMode);
    // 色のにじみ（足し算で重ねる）→ 本体
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
    const float fa = SPHERE_FRINGE_ALPHA * alphaMul;
    const float fx = SPHERE_FRINGE_PX * (g.on ? 2.5f : 1.0f);   // グリッチ中はにじみも大きく
    build(SPHERE_FRINGE_L, fa, -fx);
    build(SPHERE_FRINGE_R, fa, fx);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    build(SPHERE_COLOR, SPHERE_ALPHA * alphaMul, 0.0f);

    SDL_SetRenderDrawBlendMode(r, prevMode);
}
}   // namespace sphere_detail

// 画面と同じ大きさの透明な絵（グリッチで出てくる途中だけ使う）。描き方（renderer）が変わったら作り直す
inline SDL_Texture*  g_sphereLayer = nullptr;
inline SDL_Renderer* g_sphereLayerOwner = nullptr;

// 背景の球の線を描く
//   alphaMul：全体の濃さ（0〜1）　originX, originY：今は使わない（前の版との互換のため）
inline void drawSphereBackdrop(SDL_Renderer* r, float alphaMul = 1.0f,
                               float originX = SCREEN_W * 0.5f, float originY = SCREEN_H * 0.5f){
    (void)originX; (void)originY;
    sphere_detail::updateCam();
    if(alphaMul <= 0.0f) return;

    // 出てくる途中か：始まる前は何も描かない
    SphereReveal& rv = g_sphereReveal;
    double p = 1.0;
    if(rv.active && !rv.done){
        const double el = static_cast<double>(static_cast<Sint32>(SDL_GetTicks() - rv.start));
        if(el < 0.0) return;
        p = el / SPHERE_GLITCH_IN_MS;
        if(p >= 1.0){ rv.done = true; rv.active = false; p = 1.0; }
    }
    if(p >= 1.0){
        sphere_detail::drawLines(r, alphaMul);
        return;
    }

    // 透明な絵に描いてから、グリッチさせて貼る（中身は premultiplied で入るので、その混ぜ方で貼る）
    if(g_sphereLayerOwner != r){
        if(g_sphereLayer) SDL_DestroyTexture(g_sphereLayer);
        g_sphereLayer = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, SCREEN_W, SCREEN_H);
        g_sphereLayerOwner = r;
        if(g_sphereLayer){
            const SDL_BlendMode pm = SDL_ComposeCustomBlendMode(
                SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
            if(SDL_SetTextureBlendMode(g_sphereLayer, pm) != 0) SDL_SetTextureBlendMode(g_sphereLayer, SDL_BLENDMODE_BLEND);
        }
    }
    if(!g_sphereLayer){   // 絵が作れない環境：だんだん濃くするだけ
        sphere_detail::drawLines(r, alphaMul * static_cast<float>(p));
        return;
    }
    SDL_Texture* prev = SDL_GetRenderTarget(r);
    SDL_SetRenderTarget(r, g_sphereLayer);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
    SDL_RenderClear(r);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    sphere_detail::drawLines(r, alphaMul);
    SDL_SetRenderTarget(r, prev);
    drawGlitchTexture(r, g_sphereLayer, SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, std::max(0.0, p));
}

// =====================================================================
//  球の中のウィンドウ（パネル）
//
//  ■ 考え方（平らな板が、球のまわりの向きに浮いている）
//    ・画面は今までどおりの並び（ふだんの配置）で、ウィンドウを透明な絵（画面と同じ大きさ）に描く
//    ・その絵から、パネルの四角（src）を切り出して、パネルの向きが画面に写る所へ貼る（spherePanelsComposite）
//        貼る位置：横 = パネルの向きを魚眼で写した x、縦 = 写した y ＋ ふだんの縦の位置のずれ × 大きさ
//        大きさ：見ている向きから離れるほど小さく（cos(θ × SPHERE_PANEL_SHRINK)）、裏へ回るほど薄く
//    ・パネルの向きは、ふだんの配置の横の位置から決める：真ん中からのずれ ÷ 魚眼の f × 広げる倍率（spread）
//      → 最初の向き（真正面・少し見上げた向き）では、今までとほぼ同じ所に並び、spread が大きいほどまわりに散らばる
//    ・パネルを正面に向けた向きが、吸い付く先になる（ほかに、最初の向きも吸い付く先）
//  ■ マウス：貼った場所でクリックすると、ふだんの配置の位置に直して画面に渡す（sphereMapEvent・sphereMouseState）
//    ・どのパネルの上でもなく、ふだんの配置ではパネルがある所なら、どこでもない所（−10000）にする（見えていない物を押さない）
//    ・つかんで見回すとき（sphereDragBegin）は、本当の画面の位置を使う
// =====================================================================

inline constexpr double SPHERE_PANEL_SHRINK  = 0.6;    // 正面から離れたパネルの小さくなり方
inline constexpr double SPHERE_PANEL_MIN     = 0.3;    // 一番小さくなったときの大きさ
inline constexpr double SPHERE_PANEL_HIDE    = 1.75;   // この角度（ラジアン、約 100°）より後ろのパネルは描かない
inline constexpr double SPHERE_PANEL_FADE    = 0.45;   // 消える手前の、薄くなっていく角度の幅

struct SpherePanel{
    SDL_Rect src;        // ふだんの配置での四角
    double   dir[3];     // 球の上の向き（y が上・z が前）
};
struct SpherePlaced{
    SDL_Rect  src;
    SDL_FRect dst;       // 貼った場所
    float     scale;
};
inline std::vector<SpherePanel>  g_spherePanels;   // 今のフレームのパネル
inline std::vector<SpherePlaced> g_spherePlaced;   // 前に貼った場所（マウスの位置を直すのに使う）
inline bool g_spherePanelsOn = false;              // パネルを使っている画面か（マウスの位置を直すか）

// 決まった向き（yaw・pitch）を正面にしたときの回転
inline void sphereViewMatrixAt(double yaw, double pitch, double R[9]){
    const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    const double Ry[9] = {cy, 0, -sy, 0, 1, 0, sy, 0, cy};
    const double Rx[9] = {1, 0, 0, 0, cp, -sp, 0, sp, cp};
    for(int i = 0; i < 3; i++) for(int j = 0; j < 3; j++)
        R[i * 3 + j] = Rx[i * 3] * Ry[j] + Rx[i * 3 + 1] * Ry[3 + j] + Rx[i * 3 + 2] * Ry[6 + j];
}

// 毎フレームの始めに呼ぶ：パネルと吸い付く先を空にして、最初の向き（真正面）を吸い付く先に入れる
inline void spherePanelsBegin(){
    g_spherePanels.clear();
    g_sphereSnaps.clear();
    g_sphereSnaps.push_back({0.0, SPHERE_START_PITCH});
    g_spherePanelsOn = true;
}

// 画面を離れるときに呼ぶ：パネルも吸い付く先も無くす（ほかの画面では、今までどおりゆっくり回る）
inline void spherePanelsEnd(){
    g_spherePanels.clear();
    g_spherePlaced.clear();
    g_sphereSnaps.clear();
    g_spherePanelsOn = false;
    g_sphereSnapping = g_sphereFocusing = false;
}

// パネルを足す。src：ふだんの配置の四角　spread：まわりへ広げる倍率　snap：正面に向けた向きを吸い付く先にするか
//   戻り値：そのパネルを正面に向ける向き（sphereFocus に渡せる）
inline SphereSnap spherePanelAdd(const SDL_Rect& src, double spread, bool snap = true){
    const double f = SPHERE_FOCAL * SCREEN_H;
    const double th = (src.x + src.w * 0.5 - SCREEN_W * 0.5) / f * spread;   // 最初の向きから見た、横の角度
    const double c[3] = {std::sin(th), 0.0, std::cos(th)};                    // 最初の向きのカメラから見た向き
    double R0[9];
    sphereViewMatrixAt(0.0, SPHERE_START_PITCH, R0);
    SpherePanel p{src, {0, 0, 0}};
    for(int i = 0; i < 3; i++) p.dir[i] = R0[0 * 3 + i] * c[0] + R0[1 * 3 + i] * c[1] + R0[2 * 3 + i] * c[2];   // R0 の転置をかける
    g_spherePanels.push_back(p);
    const SphereSnap t{std::atan2(p.dir[0], p.dir[2]), std::asin(std::clamp(p.dir[1], -1.0, 1.0))};
    if(snap) g_sphereSnaps.push_back(t);
    return t;
}

// layer（ふだんの配置で描いた透明な絵。premultiplied）から、パネルを球の上の場所へ貼る
inline void spherePanelsComposite(SDL_Renderer* r, SDL_Texture* layer){
    g_spherePlaced.clear();
    if(!layer) return;
    double R[9];
    sphereViewMatrix(R);
    const float f = SPHERE_FOCAL * SCREEN_H;
    // 奥のパネルから順に（手前が上に重なる）
    std::vector<std::pair<double, size_t>> order;
    for(size_t i = 0; i < g_spherePanels.size(); i++){
        const double* d = g_spherePanels[i].dir;
        const double z = R[6] * d[0] + R[7] * d[1] + R[8] * d[2];
        order.push_back({z, i});
    }
    std::sort(order.begin(), order.end());
    for(const auto& [zz, i] : order){
        const SpherePanel& p = g_spherePanels[i];
        const double x = R[0] * p.dir[0] + R[1] * p.dir[1] + R[2] * p.dir[2];
        const double y = R[3] * p.dir[0] + R[4] * p.dir[1] + R[5] * p.dir[2];
        const double theta = std::acos(std::clamp(zz, -1.0, 1.0));
        if(theta > SPHERE_PANEL_HIDE) continue;
        const double rho = std::sqrt(x * x + y * y);
        const float px = SCREEN_W * 0.5f + (rho > 1e-9 ? static_cast<float>(f * theta * x / rho) : 0.0f);
        const float py = SCREEN_H * 0.5f - (rho > 1e-9 ? static_cast<float>(f * theta * y / rho) : 0.0f);
        const float s = static_cast<float>(std::max(SPHERE_PANEL_MIN, std::cos(theta * SPHERE_PANEL_SHRINK)));
        const float a = static_cast<float>(std::clamp((SPHERE_PANEL_HIDE - theta) / SPHERE_PANEL_FADE, 0.0, 1.0));
        const float cy = py + (p.src.y + p.src.h * 0.5f - SCREEN_H * 0.5f) * s;
        const SDL_FRect dst = {px - p.src.w * s * 0.5f, cy - p.src.h * s * 0.5f, p.src.w * s, p.src.h * s};
        const Uint8 a8 = static_cast<Uint8>(255.0f * a);
        SDL_SetTextureColorMod(layer, a8, a8, a8);   // premultiplied なので、色も同じだけ下げる
        SDL_SetTextureAlphaMod(layer, a8);
        SDL_RenderCopyF(r, layer, &p.src, &dst);
        g_spherePlaced.push_back({p.src, dst, s});
    }
    SDL_SetTextureColorMod(layer, 255, 255, 255);
    SDL_SetTextureAlphaMod(layer, 255);
}

// 画面の位置 → ふだんの配置の位置（手前のパネルから調べる）
inline void sphereMapPoint(int& x, int& y){
    if(!g_spherePanelsOn || g_spherePlaced.empty()) return;   // まだ貼っていない（絵が作れない環境も）ときは、そのまま
    for(auto it = g_spherePlaced.rbegin(); it != g_spherePlaced.rend(); ++it){
        const SDL_FRect& d = it->dst;
        if(x >= d.x && x < d.x + d.w && y >= d.y && y < d.y + d.h){
            x = it->src.x + static_cast<int>((x - d.x) / it->scale);
            y = it->src.y + static_cast<int>((y - d.y) / it->scale);
            return;
        }
    }
    for(const auto& p : g_spherePanels){
        if(x >= p.src.x && x < p.src.x + p.src.w && y >= p.src.y && y < p.src.y + p.src.h){ x = y = -10000; return; }
    }
}

// 直す前の、本当の画面の位置（最後にクリックした所。真ん中の立方体など、球の上に貼っていない物を押すときに使う）
inline int g_sphereRawX = 0, g_sphereRawY = 0;

// マウスの出来事の位置を、ふだんの配置の位置に直す
inline void sphereMapEvent(SDL_Event& e){
    if(e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP){ g_sphereRawX = e.button.x; g_sphereRawY = e.button.y; }
    if(!g_spherePanelsOn) return;
    if(e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) sphereMapPoint(e.button.x, e.button.y);
    else if(e.type == SDL_MOUSEMOTION) sphereMapPoint(e.motion.x, e.motion.y);
}

// SDL_GetMouseState の代わり（位置をふだんの配置に直す）
inline Uint32 sphereMouseState(int* x, int* y){
    int mx = 0, my = 0;
    const Uint32 b = SDL_GetMouseState(&mx, &my);
    sphereMapPoint(mx, my);
    if(x) *x = mx;
    if(y) *y = my;
    return b;
}

// 本当の画面の位置が、どれかのパネルの上か（真ん中の立方体を押せるか・つかんで見回すかを決める）
inline bool sphereOverPanel(int x, int y){
    if(!g_spherePanelsOn) return false;
    for(const auto& p : g_spherePlaced){
        if(x >= p.dst.x && x < p.dst.x + p.dst.w && y >= p.dst.y && y < p.dst.y + p.dst.h) return true;
    }
    return false;
}

// ふだんの配置の四角 → 今、画面に貼られている場所（どのパネルにも入っていなければそのまま）
inline SDL_FRect sphereRectToScreen(const SDL_FRect& rc){
    for(const auto& p : g_spherePlaced){
        if(rc.x >= p.src.x && rc.y >= p.src.y && rc.x + rc.w <= p.src.x + p.src.w && rc.y + rc.h <= p.src.y + p.src.h){
            return SDL_FRect{p.dst.x + (rc.x - p.src.x) * p.scale, p.dst.y + (rc.y - p.src.y) * p.scale, rc.w * p.scale, rc.h * p.scale};
        }
    }
    return rc;
}

// パネル用の透明な絵（画面と同じ大きさ）。描き方（renderer）が変わったら作り直す
inline SDL_Texture*  g_spherePanelLayer = nullptr;
inline SDL_Renderer* g_spherePanelOwner = nullptr;
inline SDL_Texture* spherePanelLayer(SDL_Renderer* r){
    if(g_spherePanelOwner != r){
        if(g_spherePanelLayer) SDL_DestroyTexture(g_spherePanelLayer);
        g_spherePanelLayer = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, SCREEN_W, SCREEN_H);
        g_spherePanelOwner = r;
        if(g_spherePanelLayer){
            const SDL_BlendMode pm = SDL_ComposeCustomBlendMode(
                SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
            if(SDL_SetTextureBlendMode(g_spherePanelLayer, pm) != 0) SDL_SetTextureBlendMode(g_spherePanelLayer, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(g_spherePanelLayer, SDL_ScaleModeLinear);
        }
    }
    return g_spherePanelLayer;
}

// パネルの絵を描き始める（今の描き先を返す。描き終わったら spherePanelsFinish に渡す）
inline SDL_Texture* spherePanelsBeginDraw(SDL_Renderer* r){
    SDL_Texture* prev = SDL_GetRenderTarget(r);
    SDL_Texture* layer = spherePanelLayer(r);
    if(!layer) return prev;
    SDL_SetRenderTarget(r, layer);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
    SDL_RenderClear(r);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    return prev;
}
inline void spherePanelsFinish(SDL_Renderer* r, SDL_Texture* prev){
    SDL_Texture* layer = spherePanelLayer(r);
    if(!layer) return;   // 絵が作れない環境では、ふだんの配置のまま直接描かれている
    SDL_SetRenderTarget(r, prev);
    spherePanelsComposite(r, layer);
}