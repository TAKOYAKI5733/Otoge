#pragma once

// =====================================================================
//  Constellation.h — Cube を中心にした「星座」  src/Constellation.h
//
//  ■ 並べ方（starLayout）
//    ・真ん中の Cube のまわりに、横に長い楕円の輪を何重にも作り、内側の輪から順に並べる
//        輪 k の大きさ：縦の半径 = STAR_RING0 + STAR_RING_GAP × k、横の半径 = 縦 × STAR_ASPECT
//        1 つの輪に入る数：輪のまわりの長さ ÷ STAR_SPACING（入りきらない分は外の輪へ）
//    ・輪ごとに始まりの角度を少しずらし、奥行き（z）も少し波打たせて、星座らしくばらつかせる
//    ・星座の線：一番内側の輪は真ん中の Cube と、外の輪は 1 つ内側の輪の一番近い星（parent）と結ぶ
//  ■ 3D の向き（starProject）
//    ・星座は Cube のまわりの立体の中にあると考え、Cube・背景の球と同じ向き（showcaseWorldMatrix）で回す
//      最初の向きでは、画面に平らに（今の配置のまま）見えるように、最初の向きの回転の逆を先にかけておく
//    ・遠近：奥（z が大きい）ほど小さく、真ん中へ寄る（STAR_PERSPECTIVE）
//  ■ 星（drawStarCube）
//    ・Cube と同じガラスの立方体（GemRender.h）の中に、ジャケット絵を浮かべる
//    ・曲の星は、まわりを 2 つの正方形が逆向きに回って囲む
//  ■ 開く（drawCubeNet）：立方体の 6 つの面が、展開図（十字の形）のように開いて消える（今は使っていない）
//  ■ ビッグバン（drawBigBang）：一瞬の白い光・広がる衝撃の輪・飛び散る光の粒
// =====================================================================

#include "CubeShowcase.h"   // showcaseCubeCenter・SPHERE_START_PITCH・g_sphereCam・drawGemGlass・drawThickLine
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

inline constexpr float STAR_RING0       = 250.0f;   // 一番内側の輪の縦の半径(px)
inline constexpr float STAR_RING_GAP    = 160.0f;   // 輪と輪の間(px)
inline constexpr float STAR_ASPECT      = 1.6f;     // 横に何倍のばすか
inline constexpr float STAR_SPACING     = 175.0f;   // 星と星の間(px)
inline constexpr float STAR_Z_WAVE      = 45.0f;    // 奥行きの波の大きさ(px)
inline constexpr float STAR_PERSPECTIVE = 1700.0f;  // 遠近の強さ（小さいほど強い）
inline constexpr float STAR_SIZE        = 78.0f;    // 星の立方体の 1 辺(px)
inline constexpr SDL_Color STAR_COLOR   = {200, 250, 255, 255};   // Cube の色

// 並べ方の大きさ（ジャンルは STAR_* のまま、曲は STAR_SONG_LAYOUT でもっと広く）
struct StarLayoutParams{
    float ring0 = STAR_RING0, gap = STAR_RING_GAP, aspect = STAR_ASPECT, spacing = STAR_SPACING;
};
inline constexpr StarLayoutParams STAR_SONG_LAYOUT = {340.0f, 240.0f, 1.8f, 215.0f};   // 曲の星座：広く散らばる

struct StarSlot{
    float lx = 0, ly = 0, lz = 0;   // 最初の向きでの位置（Cube の中心から。x が右・y が下・z が奥）
    int   ring = 0;                 // 何番目の輪か
    int   parent = -1;              // 結ぶ相手（−1 = 真ん中の Cube）
    float sizeComp = 1.0f;          // 大きさの補正（starPushDepth で奥へ動かしても、最初の向きでは同じ大きさに見えるように）
};

// count 個の星の並び
inline std::vector<StarSlot> starLayout(int count, const StarLayoutParams& P = StarLayoutParams{}){
    std::vector<StarSlot> out;
    if(count <= 0) return out;
    const float PI = 3.14159265f;
    int placed = 0, ring = 0;
    int prevStart = -1, prevCount = 0;
    while(placed < count){
        const float b = P.ring0 + P.gap * ring;
        const float a = b * P.aspect;
        const float perim = 2.0f * PI * std::sqrt((a * a + b * b) * 0.5f);
        const int cap = std::max(4, static_cast<int>(perim / P.spacing));
        const int n = std::min(cap, count - placed);
        const float start = -PI * 0.5f + ring * 0.37f;
        const int ringStart = static_cast<int>(out.size());
        for(int i = 0; i < n; i++){
            const float ang = start + 2.0f * PI * i / n;
            StarSlot s;
            s.lx = std::cos(ang) * a;
            s.ly = std::sin(ang) * b;
            s.lz = std::sin(ang * 3.0f + ring * 1.7f) * STAR_Z_WAVE;
            s.ring = ring;
            // 1 つ内側の輪の、一番近い星と結ぶ
            if(prevCount > 0){
                float best = 1e30f;
                for(int k = prevStart; k < prevStart + prevCount; k++){
                    const float dx = out[k].lx - s.lx, dy = out[k].ly - s.ly;
                    if(dx * dx + dy * dy < best){ best = dx * dx + dy * dy; s.parent = k; }
                }
            }
            out.push_back(s);
        }
        prevStart = ringStart;
        prevCount = n;
        placed += n;
        ring++;
    }
    return out;
}

// ===== まとまりごとの星座（ALL：フォルダごとに集める）=====
//   group[i]：i 番目の星のまとまりの番号（0〜groupCount−1）
//   ・まとまりごとに、先頭の星を真ん中に置き、ほかの星はそのまわりの小さな輪に並べる（内側から順に）
//   ・まとまりの中心は、Cube のまわりの大きな楕円の上に、まとまりの大きさに合わせた間隔で並べる
//   ・線：先頭の星は真ん中の Cube と、ほかの星は 1 つ内側の小さな輪（または先頭）の一番近い星と結ぶ
struct StarGroup{ float lx, ly, lz, radius; };   // まとまりの中心と大きさ（名前を出す位置に使う）
inline std::vector<StarSlot> starLayoutGrouped(const std::vector<int>& group, int groupCount, std::vector<StarGroup>* outGroups = nullptr){
    const float PI = 3.14159265f;
    const int n = static_cast<int>(group.size());
    std::vector<StarSlot> out(n);
    if(n == 0 || groupCount <= 0) return out;
    std::vector<std::vector<int>> members(groupCount);
    for(int i = 0; i < n; i++) members[std::clamp(group[i], 0, groupCount - 1)].push_back(i);

    // まとまりの中での並び（中心からの位置）と、まとまりの半径
    struct Local{ float x, y; int ring; };
    std::vector<std::vector<Local>> local(groupCount);
    std::vector<float> radius(groupCount, 90.0f);
    for(int g = 0; g < groupCount; g++){
        const int m = static_cast<int>(members[g].size());
        if(m == 0) continue;
        local[g].push_back({0.0f, 0.0f, 0});
        int placed = 1, ring = 1;
        while(placed < m){
            const float rr = 135.0f + 130.0f * (ring - 1);
            const int cap = std::max(5, static_cast<int>(2.0f * PI * rr * 1.15f / 185.0f));
            const int k = std::min(cap, m - placed);
            for(int i = 0; i < k; i++){
                const float ang = -PI * 0.5f + ring * 0.5f + 2.0f * PI * i / k;
                local[g].push_back({std::cos(ang) * rr * 1.3f, std::sin(ang) * rr, ring});
            }
            radius[g] = rr * 1.3f + 90.0f;
            placed += k;
            ring++;
        }
    }
    // まとまりの中心：大きな楕円の上に、まとまりの大きさに合わせて並べる
    float need = 0.0f;
    for(int g = 0; g < groupCount; g++) if(!members[g].empty()) need += radius[g] * 2.0f + 50.0f;
    const float aspect = 1.6f;
    const float b = std::max(420.0f, need / (2.0f * PI * std::sqrt((aspect * aspect + 1.0f) * 0.5f)));
    float acc = 0.0f;
    std::vector<StarGroup> groups(groupCount, StarGroup{0, 0, 0, 0});
    for(int g = 0; g < groupCount; g++){
        if(members[g].empty()) continue;
        const float span = radius[g] * 2.0f + 50.0f;
        const float ang = -PI * 0.5f + 2.0f * PI * (acc + span * 0.5f) / std::max(1.0f, need);
        acc += span;
        const float gx = std::cos(ang) * b * aspect, gy = std::sin(ang) * b;
        const float gz = std::sin(ang * 3.0f) * STAR_Z_WAVE;
        groups[g] = {gx, gy, gz, radius[g]};
        const auto& mem = members[g];
        for(size_t k = 0; k < mem.size(); k++){
            StarSlot& s = out[mem[k]];
            s.lx = gx + local[g][k].x;
            s.ly = gy + local[g][k].y;
            s.lz = gz + std::sin(k * 1.9f) * STAR_Z_WAVE * 0.5f;
            s.ring = local[g][k].ring;
            if(k == 0){ s.parent = -1; continue; }
            // 1 つ内側の小さな輪（ring − 1）の、一番近い星
            float best = 1e30f;
            for(size_t q = 0; q < k; q++){
                if(local[g][q].ring != local[g][k].ring - 1) continue;
                const float dx = local[g][q].x - local[g][k].x, dy = local[g][q].y - local[g][k].y;
                if(dx * dx + dy * dy < best){ best = dx * dx + dy * dy; s.parent = mem[q]; }
            }
        }
    }
    if(outGroups) *outGroups = groups;
    return out;
}

// 星座の回転：今の向きの回転 × 最初の向きの回転の逆（最初の向きでは何も回さない）
inline void starMatrix(double M[9]){
    auto worldAt = [](double yaw, double pitch, double W[9]){
        yaw = -yaw; pitch = -pitch;
        const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        const double Ry[9] = {cy, 0, -sy, 0, 1, 0, sy, 0, cy};
        const double Rx[9] = {1, 0, 0, 0, cp, -sp, 0, sp, cp};
        double R[9];
        showcaseMul(Rx, Ry, R);
        const double C[3] = {1.0, -1.0, 1.0};
        for(int i = 0; i < 3; i++) for(int j = 0; j < 3; j++) W[i * 3 + j] = R[i * 3 + j] * C[i] * C[j];
    };
    double W[9], W0[9], W0t[9];
    worldAt(g_sphereCam.yaw, g_sphereCam.pitch, W);
    worldAt(0.0, SPHERE_START_PITCH, W0);
    for(int i = 0; i < 3; i++) for(int j = 0; j < 3; j++) W0t[i * 3 + j] = W0[j * 3 + i];
    showcaseMul(W, W0t, M);
}

struct StarScreen{ float x, y, z, s; };   // 画面の位置・奥行き・大きさの倍率

inline StarScreen starProject(const double M[9], float lx, float ly, float lz){
    float cx, cy;
    showcaseCubeCenter(cx, cy);
    const float x = static_cast<float>(M[0] * lx + M[1] * ly + M[2] * lz);
    const float y = static_cast<float>(M[3] * lx + M[4] * ly + M[5] * lz);
    const float z = static_cast<float>(M[6] * lx + M[7] * ly + M[8] * lz);
    const float p = STAR_PERSPECTIVE / std::max(200.0f, STAR_PERSPECTIVE + z);
    return {cx + x * p, cy + y * p, z, p};
}

// ===== 奥行き（本物の星座のように）=====
//   星を dz だけ奥（負なら手前）へ動かす。最初の向きでは、画面の位置も大きさも動かす前と同じに見えるように、
//   奥へ動かした星ほど外へ・大きく置き直す（遠近で縮む分を、先に広げておく）
//   → 開いた瞬間は平らに並んで見えるが、ドラッグで見回すと、星ごとに奥行きが違うことが分かる
inline constexpr float STAR_DEPTH = 650.0f;   // 奥行きのばらつき(px)：−この値〜＋この値
inline void starPushDepth(StarSlot& s, float dz){
    const float z = std::max(-STAR_PERSPECTIVE * 0.55f, s.lz + dz);
    const float k = (STAR_PERSPECTIVE + z) / (STAR_PERSPECTIVE + s.lz);
    s.lx *= k;
    s.ly *= k;
    s.lz = z;
    s.sizeComp *= k;
}

// 番号から決まる 0〜1 の値（毎フレーム同じ番号なら同じ値）
inline float starHash01(unsigned n){
    n = n * 2654435761u + 0x9E3779B9u;
    n ^= n >> 15; n *= 2246822519u; n ^= n >> 13; n *= 3266489917u; n ^= n >> 16;
    return (n & 0xFFFFFF) / 16777216.0f;
}

namespace star_detail{
    inline SDL_Color withA(SDL_Color c, float a){
        c.a = static_cast<Uint8>(std::clamp(a, 0.0f, 255.0f));
        return c;
    }
    // 中心が明るく、外へ透明になる円（足し算で重ねる）
    inline void glowDisc(SDL_Renderer* r, float x, float y, float rad, SDL_Color c, float a){
        if(a <= 0.0f || rad <= 1.0f) return;
        const int SEG = 32;
        SDL_Vertex v[SEG + 2];
        int idx[SEG * 3];
        v[0] = {{x, y}, withA(c, a), {0, 0}};
        for(int k = 0; k <= SEG; k++){
            const float t = 6.2831853f * k / SEG;
            v[k + 1] = {{x + std::cos(t) * rad, y + std::sin(t) * rad}, withA(c, 0.0f), {0, 0}};
        }
        for(int k = 0; k < SEG; k++){ idx[k * 3] = 0; idx[k * 3 + 1] = k + 1; idx[k * 3 + 2] = k + 2; }
        SDL_BlendMode prev;
        SDL_GetRenderDrawBlendMode(r, &prev);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
        SDL_RenderGeometry(r, nullptr, v, SEG + 2, idx, SEG * 3);
        SDL_SetRenderDrawBlendMode(r, prev);
    }
    inline void squareFrame(SDL_Renderer* r, float x, float y, float size, float ang, float thick, SDL_Color c){
        const float h = size * 0.5f, cs = std::cos(ang), sn = std::sin(ang);
        const float lx[4] = {-h, h, h, -h}, ly[4] = {-h, -h, h, h};
        float px[4], py[4];
        for(int k = 0; k < 4; k++){ px[k] = x + lx[k] * cs - ly[k] * sn; py[k] = y + lx[k] * sn + ly[k] * cs; }
        for(int k = 0; k < 4; k++) drawThickLine(r, px[k], py[k], px[(k + 1) % 4], py[(k + 1) % 4], thick, c);
    }
}

// 星座の線（a → b）。grow：伸びた割合（0〜1。a から b へ伸びる）
inline void drawStarLine(SDL_Renderer* r, float ax, float ay, float bx, float by, float alpha, float grow = 1.0f){
    using namespace star_detail;
    if(alpha <= 0.0f || grow <= 0.0f) return;
    const float ex = ax + (bx - ax) * grow, ey = ay + (by - ay) * grow;
    SDL_BlendMode prev;
    SDL_GetRenderDrawBlendMode(r, &prev);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
    drawThickLine(r, ax, ay, ex, ey, 5.0f, withA(STAR_COLOR, 22.0f * alpha));
    drawThickLine(r, ax, ay, ex, ey, 1.6f, withA(STAR_COLOR, 120.0f * alpha));
    SDL_SetRenderDrawBlendMode(r, prev);
    if(grow < 1.0f) glowDisc(r, ex, ey, 14.0f, STAR_COLOR, 200.0f * alpha);   // 伸びている先端の光
}

// 星の立方体（中にジャケット絵）
//   size：1 辺(px)　t：回転の時間（秒）　img：中に浮かべる絵（nullptr なら無し）
//   orbit：まわりを 2 つの正方形が逆向きに回る（曲の星）　highlight：選んでいる・指している強さ（0〜1）
//   glitch：グリッチの強さ（0〜1）。中の絵を赤・水色にずらした写しを重ね、横にずれる
inline void drawStarCube(SDL_Renderer* r, float x, float y, float size, float t, SDL_Texture* img,
                         float alpha, bool orbit, float highlight, float glitch = 0.0f){
    using namespace star_detail;
    if(alpha <= 0.0f || size <= 1.0f) return;
    if(glitch > 0.0f){
        const unsigned slot = SDL_GetTicks() / 45u;
        x += (starHash01(slot * 7u + static_cast<unsigned>(size)) - 0.5f) * 14.0f * glitch;   // 横にがたつく
    }
    if(highlight > 0.0f) glowDisc(r, x, y, size * 1.25f, STAR_COLOR, 70.0f * highlight * alpha);
    const float s = size * 0.5f;
    drawGemGlass(r, gemCube(), x, y, s, 0.45f + t * 0.35f, t * 0.8f, 0.25f, alpha, STAR_COLOR, 0.55f, [&](bool bleed){
        if(bleed || !img) return;
        // 中の絵：立方体の大きさの 0.62 倍の正方形（いつも正面を向く）
        const float w = size * 0.62f;
        const SDL_FRect dst = {x - w * 0.5f, y - w * 0.5f, w, w};
        SDL_SetTextureAlphaMod(img, static_cast<Uint8>(255.0f * std::clamp(alpha, 0.0f, 1.0f)));
        SDL_RenderCopyF(r, img, nullptr, &dst);
        if(glitch > 0.0f){
            // 色ずれの写し（赤を左・水色を右へ。足し算で重ねる）
            SDL_BlendMode bm;
            SDL_GetTextureBlendMode(img, &bm);
            SDL_SetTextureBlendMode(img, SDL_BLENDMODE_ADD);
            const Uint8 ga = static_cast<Uint8>(180.0f * std::clamp(alpha * glitch, 0.0f, 1.0f));
            SDL_SetTextureAlphaMod(img, ga);
            const float off = 3.0f + 7.0f * glitch;
            SDL_SetTextureColorMod(img, 255, 40, 90);
            SDL_FRect d1 = {dst.x - off, dst.y, dst.w, dst.h};
            SDL_RenderCopyF(r, img, nullptr, &d1);
            SDL_SetTextureColorMod(img, 40, 230, 255);
            SDL_FRect d2 = {dst.x + off, dst.y, dst.w, dst.h};
            SDL_RenderCopyF(r, img, nullptr, &d2);
            SDL_SetTextureColorMod(img, 255, 255, 255);
            SDL_SetTextureBlendMode(img, bm);
        }
        SDL_SetTextureAlphaMod(img, 255);
    });
    if(orbit){
        const SDL_Color c = withA(STAR_COLOR, (130.0f + 100.0f * highlight) * alpha);
        squareFrame(r, x, y, size * 1.38f, t * 0.9f, 2.0f, c);
        squareFrame(r, x, y, size * 1.62f, -t * 0.65f + 0.4f, 1.6f, withA(c, c.a * 0.75f));
    }
}

// 立方体が展開図のように開く（p：0〜1）。中の面に img を描く
//   6 つの面：真ん中・上・下・左・右・下の下（十字の形）。真ん中から外へ動きながら、ちょうつがいで起き上がるように細い所から広がる
inline void drawCubeNet(SDL_Renderer* r, float x, float y, float size, double p, SDL_Texture* img){
    using namespace star_detail;
    if(p <= 0.0 || p >= 1.0) return;
    const float e = static_cast<float>(1.0 - std::pow(1.0 - p, 3.0));
    const float fade = static_cast<float>(p < 0.65 ? 1.0 : 1.0 - (p - 0.65) / 0.35);
    const float off[6][2] = {{0, 0}, {0, -1}, {0, 1}, {-1, 0}, {1, 0}, {0, 2}};   // 展開図での位置（面の大きさの何個ぶんか）
    glowDisc(r, x, y, size * 2.2f * e + 10.0f, STAR_COLOR, 90.0f * fade);
    for(int f = 0; f < 6; f++){
        const float ox = off[f][0], oy = off[f][1];
        const float cx = x + ox * size * 1.04f * e;   // 展開図での位置へ動く（下の下は 2 つぶん下）
        const float cy = y + oy * size * 1.04f * e;
        // 起き上がる途中：動く向きに細い（ちょうつがいで倒れてくる）
        const float k = (f == 0) ? 1.0f : 0.25f + 0.75f * e;
        const float w = size * (ox != 0 ? k : 1.0f), h = size * (oy != 0 ? k : 1.0f);
        const SDL_FRect rc = {cx - w * 0.5f, cy - h * 0.5f, w, h};
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, 40, 60, 95, static_cast<Uint8>(150 * fade));
        SDL_RenderFillRectF(r, &rc);
        if(f == 0 && img){
            const SDL_FRect d = {rc.x + w * 0.08f, rc.y + h * 0.08f, w * 0.84f, h * 0.84f};
            SDL_SetTextureAlphaMod(img, static_cast<Uint8>(255 * fade));
            SDL_RenderCopyF(r, img, nullptr, &d);
            SDL_SetTextureAlphaMod(img, 255);
        }
        const SDL_Color c = withA(STAR_COLOR, 230.0f * fade);
        drawThickLine(r, rc.x, rc.y, rc.x + w, rc.y, 2.0f, c);
        drawThickLine(r, rc.x + w, rc.y, rc.x + w, rc.y + h, 2.0f, c);
        drawThickLine(r, rc.x + w, rc.y + h, rc.x, rc.y + h, 2.0f, c);
        drawThickLine(r, rc.x, rc.y + h, rc.x, rc.y, 2.0f, c);
    }
}

// =====================================================================
//  ビッグバン（el：はじけてからの時間 ms）
//    ① 一瞬の光：画面全体を白く光らせ、BANG_FLASH_MS で消える。真ん中には大きな光の玉
//    ② 衝撃の輪：描かない（波動の線は無し。放射状に伸びる光の粒の線 ③ は残す）
//    ③ 光の粒：BANG_SPARKS 個の粒が、ばらばらの向き・速さで飛び出し、だんだん遅くなって消える
//    ④ データモッシュ：横長の四角いかたまり（ブロック）が、45ms ごとに場所を飛びながら、横へ引きずられた跡を残す
//       （同じブロックを少しずつずらして薄く重ねる）。色は Cube の色・マゼンタ・水色・白
//    ⑤ 走査線の乱れ：画面の横いっぱいの細い帯が、ちらつきながら走る ＋ 細かい走査線を重ねる
//    mini = true：画面全体の光をやめ、粒・輪・ブロックを少なく小さくした「小さなビッグバン」（星が出てくるときに使う）
//    （向き・速さ・場所は番号と時刻の区切りから決めるので、同じ時刻なら同じ形になる）
// =====================================================================
inline constexpr double BANG_FLASH_MS = 260.0;
inline constexpr double BANG_RING_MS  = 800.0;   // （衝撃の輪は今は描かない）
inline constexpr double BANG_SPARK_MS = 1000.0;
inline constexpr int    BANG_SPARKS   = 140;
inline constexpr double BANG_MOSH_MS  = 650.0;   // データモッシュが続く時間
inline constexpr int    BANG_BLOCKS   = 70;      // ブロックの数
inline constexpr double BANG_TEAR_MS  = 450.0;   // 走査線の乱れが続く時間

namespace star_detail{
    inline SDL_Color moshColor(float h, float a){
        const SDL_Color pal[5] = {{200, 250, 255, 255}, {255, 60, 200, 255}, {60, 255, 255, 255}, {255, 255, 255, 255}, {90, 120, 255, 255}};
        return withA(pal[static_cast<int>(h * 5.0f) % 5], a);
    }
    // 横へ引きずられたブロック（同じ四角を dir の向きへ少しずつずらして薄く重ねる）
    inline void moshBlock(SDL_Renderer* r, float x, float y, float w, float h, float dir, SDL_Color c){
        for(int k = 0; k < 5; k++){
            const SDL_FRect rc = {x + dir * w * 0.22f * k, y, w, h};
            SDL_SetRenderDrawColor(r, c.r, c.g, c.b, static_cast<Uint8>(c.a * (1.0f - k * 0.19f)));
            SDL_RenderFillRectF(r, &rc);
        }
    }
}

// データモッシュのブロック：reach の範囲に count 個。slot が変わるたびに場所が飛ぶ（45ms ごとなど）
inline void drawMoshBlocks(SDL_Renderer* r, float cx, float cy, float reach, int count, float alphaMul, float scale, unsigned slot){
    using namespace star_detail;
    if(alphaMul <= 0.0f || count <= 0) return;
    SDL_BlendMode prev;
    SDL_GetRenderDrawBlendMode(r, &prev);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
    for(int i = 0; i < count; i++){
        const unsigned h = slot * 131u + static_cast<unsigned>(i) * 17u;
        if(starHash01(h) < 0.35f) continue;   // ちらつき（出たり消えたり）
        const float ang = 6.2831853f * starHash01(h + 1);
        const float d = reach * std::sqrt(starHash01(h + 2));
        const float w = (20.0f + 220.0f * starHash01(h + 3) * starHash01(h + 3)) * scale;
        const float hh = (4.0f + 46.0f * starHash01(h + 4) * starHash01(h + 4)) * scale;
        const float x = cx + std::cos(ang) * d * STAR_ASPECT - w * 0.5f, y = cy + std::sin(ang) * d - hh * 0.5f;
        const float a = (40.0f + 130.0f * starHash01(h + 5)) * alphaMul;
        moshBlock(r, x, y, w, hh, starHash01(h + 6) < 0.5f ? -1.0f : 1.0f, moshColor(starHash01(h + 7), a));
    }
    SDL_SetRenderDrawBlendMode(r, prev);
}

inline void drawBigBang(SDL_Renderer* r, float cx, float cy, double el, bool mini = false){
    using namespace star_detail;
    if(el < 0.0 || el > std::max({BANG_FLASH_MS, BANG_SPARK_MS, BANG_MOSH_MS})) return;
    const float scale = mini ? 0.45f : 1.0f;
    SDL_BlendMode prev;
    SDL_GetRenderDrawBlendMode(r, &prev);
    // ① 一瞬の光
    if(el < BANG_FLASH_MS){
        const float k = static_cast<float>(1.0 - el / BANG_FLASH_MS);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
        if(!mini){
            SDL_SetRenderDrawColor(r, 200, 240, 255, static_cast<Uint8>(110.0f * k * k));
            const SDL_Rect full = {0, 0, SCREEN_W, SCREEN_H};
            SDL_RenderFillRect(r, &full);
        }
        glowDisc(r, cx, cy, (120.0f + 380.0f * static_cast<float>(el / BANG_FLASH_MS)) * scale, SDL_Color{255, 255, 255, 255}, 255.0f * k);
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
    // ② 衝撃の輪（波動の線）は描かない
    // ③ 光の粒
    const int sparks = mini ? BANG_SPARKS / 3 : BANG_SPARKS;
    for(int i = 0; i < sparks; i++){
        const double life = BANG_SPARK_MS * (0.55 + 0.45 * starHash01(i * 7 + 3)) * (mini ? 0.7 : 1.0);
        const double t = el / life;
        if(t >= 1.0) continue;
        const float ang = 6.2831853f * starHash01(i * 7 + 1);
        const float spd = (300.0f + 1100.0f * starHash01(i * 7 + 2)) * scale;
        const float e = static_cast<float>(1.0 - std::pow(1.0 - t, 2.5));   // だんだん遅くなる
        const float d = spd * e;
        const float x = cx + std::cos(ang) * d * STAR_ASPECT * 0.8f, y = cy + std::sin(ang) * d * 0.8f;
        const float tail = spd * 0.06f * static_cast<float>(1.0 - t);       // 速いうちは尾を長く
        const float a = static_cast<float>(255.0 * (1.0 - t));
        drawThickLine(r, x - std::cos(ang) * tail * STAR_ASPECT, y - std::sin(ang) * tail, x, y, 2.0f, withA(STAR_COLOR, a));
        if(i % 4 == 0) glowDisc(r, x, y, 10.0f, SDL_Color{255, 255, 255, 255}, a * 0.6f);
    }
    // ④ データモッシュのブロック（45ms ごとに場所が飛ぶ）
    if(el < BANG_MOSH_MS){
        const double t = el / BANG_MOSH_MS;
        drawMoshBlocks(r, cx, cy, (180.0f + 900.0f * static_cast<float>(std::sqrt(t))) * scale, mini ? BANG_BLOCKS / 4 : BANG_BLOCKS,
                       static_cast<float>(1.0 - t), scale, static_cast<unsigned>(el / 45.0));
    }
    // ⑤ 走査線の乱れ（横いっぱいの帯 ＋ 細かい走査線）
    if(!mini && el < BANG_TEAR_MS){
        const double t = el / BANG_TEAR_MS;
        const unsigned slot = static_cast<unsigned>(el / 30.0);
        for(int i = 0; i < 9; i++){
            const unsigned h = slot * 977u + static_cast<unsigned>(i) * 13u;
            if(starHash01(h) < 0.4f) continue;
            const float y = starHash01(h + 1) * SCREEN_H;
            const float hh = 2.0f + 10.0f * starHash01(h + 2);
            const SDL_Color c = moshColor(starHash01(h + 3), static_cast<float>(110.0 * (1.0 - t)));
            SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
            const SDL_FRect bar = {0.0f, y, static_cast<float>(SCREEN_W), hh};
            SDL_RenderFillRectF(r, &bar);
        }
        // 細かい走査線（暗い線を 4px ごと。BLEND で重ねる）
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        std::vector<SDL_FRect> lines;
        lines.reserve(SCREEN_H / 4 + 1);
        for(int y = static_cast<int>(el / 8.0) % 4; y < SCREEN_H; y += 4) lines.push_back({0.0f, static_cast<float>(y), static_cast<float>(SCREEN_W), 1.0f});
        SDL_SetRenderDrawColor(r, 0, 0, 0, static_cast<Uint8>(70.0 * (1.0 - t)));
        SDL_RenderFillRectsF(r, lines.data(), static_cast<int>(lines.size()));
    }
    SDL_SetRenderDrawBlendMode(r, prev);
}

// =====================================================================
//  分解して Cube に吸い込まれる（消えるとき）
//    q：進み具合（0〜1）。星を BREAK_SHARDS 個のかけら（ガラスの小さな四角）に分け、
//    はじめは少し外へふくらみ（sin(πq)）、だんだん速く（q の 2 乗）真ん中の Cube へ吸い込まれる。
//    かけらは回りながら小さくなり、Cube へ向かう尾を引く。元の星は q の前半で、色ずれしながら消える
// =====================================================================
inline constexpr int BREAK_SHARDS = 7;

inline void drawStarBreak(SDL_Renderer* r, float x, float y, float size, double q, float alpha, unsigned seed, float cx, float cy){
    using namespace star_detail;
    if(q <= 0.0 || q >= 1.0 || alpha <= 0.0f) return;
    const float e = static_cast<float>(q * q);                       // だんだん速く吸い込まれる
    const float bulge = static_cast<float>(std::sin(3.14159265 * q)) * size * 0.6f;   // はじめは外へふくらむ
    SDL_BlendMode prev;
    SDL_GetRenderDrawBlendMode(r, &prev);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
    for(int k = 0; k < BREAK_SHARDS; k++){
        const float ang = 6.2831853f * starHash01(seed * 31u + k);
        const float sx = x + std::cos(ang) * bulge, sy = y + std::sin(ang) * bulge;
        const float px = sx + (cx - sx) * e, py = sy + (cy - sy) * e;
        const float sz = size * (0.16f + 0.12f * starHash01(seed * 31u + k + 9)) * (1.0f - 0.6f * e);
        const float rot = static_cast<float>(q) * 9.0f * (starHash01(seed * 31u + k + 3) - 0.5f);
        const float a = alpha * static_cast<float>(1.0 - q * q);
        // 尾（少し前の位置から）
        const float e0 = static_cast<float>(std::max(0.0, q - 0.1) * std::max(0.0, q - 0.1));
        const float b0 = static_cast<float>(std::sin(3.14159265 * std::max(0.0, q - 0.1))) * size * 0.6f;
        const float tx = x + std::cos(ang) * b0, ty = y + std::sin(ang) * b0;
        drawThickLine(r, tx + (cx - tx) * e0, ty + (cy - ty) * e0, px, py, 1.5f, withA(STAR_COLOR, 120.0f * a));
        squareFrame(r, px, py, sz, rot, 1.5f, withA(STAR_COLOR, 230.0f * a));
        SDL_SetRenderDrawColor(r, 120, 170, 220, static_cast<Uint8>(60.0f * a));
        const SDL_FRect f = {px - sz * 0.3f, py - sz * 0.3f, sz * 0.6f, sz * 0.6f};
        SDL_RenderFillRectF(r, &f);
    }
    SDL_SetRenderDrawBlendMode(r, prev);
}

// Cube が吸い込んで光る（q：吸い込みの進み具合 0〜1。終わりほど強く光る）
inline void drawCubeAbsorb(SDL_Renderer* r, float cx, float cy, double q){
    if(q <= 0.0 || q >= 1.2) return;
    const float k = static_cast<float>(q < 1.0 ? q * q : (1.2 - q) / 0.2);
    star_detail::glowDisc(r, cx, cy, 90.0f + 120.0f * k, SDL_Color{255, 255, 255, 255}, 200.0f * k);
}