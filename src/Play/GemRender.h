#pragma once

// =====================================================================
//  GemRender.h — Cube（立方体・十二面体）を CG のように描く  src/Play/GemRender.h
//
//  ■ 外の形（ガラスのような立方体）drawGemGlass
//    ① 奥の面（裏側）：ガラスの内側の面として、ごく薄く塗る。奥の辺も細く薄く描く（透けて見える）
//    ② 中身（中の小さな立方体など）：引数 inner で、奥の面と手前の面の間に描く
//    ③ 手前の面：半透明の色 ＋ 光の当たり具合（拡散）＋ 縁ほど濃くする（フレネル：面を斜めに見るほど反射して見える）
//    ④ 面の反射（少しだけ）：空のような上が明るいグラデーションと、四角い照明（ソフトボックス）の映り込みを、
//       面の角ごとに計算して足し算（ADD）で重ねる。角ごとに見る向きを少し変えて（近くにカメラがあるとして）、
//       1 つの面の中でも映り込みがなめらかに変わるようにする（GEM_REFLECT）
//    ⑤ 辺の発光：太い・中くらい・細い線を足し算で重ねて、淡くにじむ光にする（GEM_GLOW_*）。
//       輪郭の辺（片側の面が奥を向いている辺）ほど明るい
//    ⑥ 角のきらめき：光が反射して目に入る向きの角に、小さな十字の光を足し算で置く
//
//  ■ 中の形（光る立方体）drawGemCore
//    ・まわりに淡い光（中心が明るく、外へ行くほど透明な円）を足し算で広げる
//    ・面は完全に塗りつぶす（不透明）。色は Cube の色で、光の向きで少しだけ明るさを変える
//    ・外のガラスの手前の面を描いた後に、もう一度足し算で重ねる（ガラス越しでも光って見える。GEM_CORE_BLEED）
//    ・辺は白く細く光らせる
//
//  ■ 大きさに合わせて、光の線の太さ・にじみ・きらめきも大きくする（HUD の小さなマークでもつぶれない）
//  ■ 座標：x が右・y が下・z が奥（drawCube と同じ）。回し方も drawCube と同じ（X 軸 → Y 軸 → Z 軸）
// =====================================================================

#include "GameCommon.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

inline constexpr SDL_Color GEM_GLASS_COLOR = {40, 60, 95, 255};      // ガラスの面の色（暗い青）
inline constexpr SDL_Color GEM_CUBE_COLOR  = {200, 250, 255, 255};   // Cube の色（辺の光・中の立方体）
inline constexpr SDL_Color GEM_CORE_EDGE   = {255, 255, 255, 255};   // 中の立方体の辺
inline constexpr float GEM_FACE_ALPHA    = 60.0f;    // 手前の面の濃さ（正面から見たとき）
inline constexpr float GEM_FRESNEL_ALPHA = 90.0f;    // 縁（斜めから見る面）で足す濃さ
inline constexpr float GEM_BACK_ALPHA    = 22.0f;    // 奥の面の濃さ
inline constexpr float GEM_REFLECT       = 0.42f;    // 面の映り込みの強さ（少しだけ）
inline constexpr float GEM_EYE_DIST      = 3.2f;     // 映り込みの計算に使う、カメラまでの距離（形の半径の何倍か）
inline constexpr float GEM_GLOW_W[3]     = {0.11f, 0.055f, 0.018f};   // 辺の光の太さ（形の半径の何倍か。外・中・芯）
inline constexpr float GEM_GLOW_A[3]     = {26.0f, 60.0f, 235.0f};    // 辺の光の濃さ（外・中・芯）
inline constexpr float GEM_BACK_EDGE_A   = 55.0f;    // 奥の辺の濃さ
inline constexpr float GEM_GLINT_SIZE    = 0.22f;    // 角のきらめきの大きさ（形の半径の何倍か）
inline constexpr float GEM_CORE_GLOW_R   = 2.4f;     // 中の立方体のまわりの光の半径（中の立方体の半径の何倍か）
inline constexpr float GEM_CORE_GLOW_A   = 80.0f;    // その光の中心の濃さ
inline constexpr float GEM_CORE_BLEED    = 0.28f;    // ガラス越しに足し算で重ねる、中の形の明るさ

// ===== 形（頂点・面・面の向き・辺）=====
struct GemPoly{
    std::vector<std::array<float, 3>> v;        // 頂点（中心が 0）
    std::vector<std::vector<int>>     faces;    // 面ごとの頂点の番号（一周の順）
    std::vector<std::array<float, 3>> normals;  // 面の外向きの向き（長さ 1）
    struct Edge{ int a, b, f1, f2; };            // 辺の両端と、となりの 2 つの面
    std::vector<Edge> edges;
    float radius = 1.0f;                         // 中心から一番遠い頂点までの距離

    // 面から辺ととなりの面を作る（2 つの面が同じ 2 頂点を持てば、それが辺）
    void build(){
        edges.clear();
        for(int f = 0; f < static_cast<int>(faces.size()); f++){
            const auto& F = faces[f];
            for(size_t k = 0; k < F.size(); k++){
                const int a = F[k], b = F[(k + 1) % F.size()];
                bool found = false;
                for(auto& e : edges){
                    if((e.a == a && e.b == b) || (e.a == b && e.b == a)){ e.f2 = f; found = true; break; }
                }
                if(!found) edges.push_back({a, b, f, -1});
            }
        }
        radius = 0.0f;
        for(const auto& p : v) radius = std::max(radius, std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]));
    }
};

inline const GemPoly& gemCube(){
    static const GemPoly P = []{
        GemPoly p;
        for(int i = 0; i < 8; i++) p.v.push_back({(i & 1) ? 1.f : -1.f, (i & 2) ? 1.f : -1.f, (i & 4) ? 1.f : -1.f});
        p.faces = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};
        p.normals = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
        p.build();
        return p;
    }();
    return P;
}

// 正十二面体：頂点 20 個 (±1, ±1, ±1)、(0, ±1/φ, ±φ)、(±1/φ, ±φ, 0)、(±φ, 0, ±1/φ)。面は (0, ±φ, ±1) などの 12 方向
inline const GemPoly& gemDodeca(){
    static const GemPoly P = []{
        GemPoly p;
        const float ph = 1.6180340f, q = 1.0f / ph;
        for(int i = 0; i < 8; i++) p.v.push_back({(i & 1) ? 1.f : -1.f, (i & 2) ? 1.f : -1.f, (i & 4) ? 1.f : -1.f});
        for(int i = 0; i < 4; i++){
            const float a = (i & 1) ? q : -q, b = (i & 2) ? ph : -ph;
            p.v.push_back({0, a, b});
            p.v.push_back({a, b, 0});
            p.v.push_back({b, 0, a});
        }
        for(int i = 0; i < 4; i++){
            const float a = (i & 1) ? 1.f : -1.f, b = (i & 2) ? ph : -ph;
            const float ns[3][3] = {{0, b, a}, {b, a, 0}, {a, 0, b}};
            for(const auto& nm : ns){
                float best = -1e9f;
                for(const auto& w : p.v) best = std::max(best, w[0] * nm[0] + w[1] * nm[1] + w[2] * nm[2]);
                std::vector<int> ids;
                for(int k = 0; k < 20; k++){
                    const auto& w = p.v[k];
                    if(w[0] * nm[0] + w[1] * nm[1] + w[2] * nm[2] > best - 1e-3f) ids.push_back(k);
                }
                const float len = std::sqrt(nm[0] * nm[0] + nm[1] * nm[1] + nm[2] * nm[2]);
                const float N[3] = {nm[0] / len, nm[1] / len, nm[2] / len};
                float c[3] = {0, 0, 0};
                for(int id : ids) for(int d = 0; d < 3; d++) c[d] += p.v[id][d] / ids.size();
                const float U[3] = {p.v[ids[0]][0] - c[0], p.v[ids[0]][1] - c[1], p.v[ids[0]][2] - c[2]};
                const float W[3] = {N[1] * U[2] - N[2] * U[1], N[2] * U[0] - N[0] * U[2], N[0] * U[1] - N[1] * U[0]};
                std::vector<std::pair<float, int>> ang;
                for(int id : ids){
                    const float d[3] = {p.v[id][0] - c[0], p.v[id][1] - c[1], p.v[id][2] - c[2]};
                    ang.push_back({std::atan2(d[0] * W[0] + d[1] * W[1] + d[2] * W[2], d[0] * U[0] + d[1] * U[1] + d[2] * U[2]), id});
                }
                std::sort(ang.begin(), ang.end());
                std::vector<int> f;
                for(const auto& a2 : ang) f.push_back(a2.second);
                p.faces.push_back(f);
                p.normals.push_back({N[0], N[1], N[2]});
            }
        }
        p.build();
        return p;
    }();
    return P;
}

namespace gem_detail{
    struct Xf{
        float cxs, sxs, cys, sys, czs, szs;
        Xf(float ax, float ay, float az) : cxs(std::cos(ax)), sxs(std::sin(ax)), cys(std::cos(ay)), sys(std::sin(ay)), czs(std::cos(az)), szs(std::sin(az)){}
        void rot(float x, float y, float z, float& ox, float& oy, float& oz) const {
            const float y1 = y * cxs - z * sxs, z1 = y * sxs + z * cxs;
            const float x2 = x * cys + z1 * sys, z2 = -x * sys + z1 * cys;
            ox = x2 * czs - y1 * szs; oy = x2 * szs + y1 * czs; oz = z2;
        }
    };

    // 光（左・上・手前から）
    inline void lightDir(float L[3]){
        const float l[3] = {-0.45f, -0.70f, -0.55f};
        const float n = 1.0f / std::sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
        for(int i = 0; i < 3; i++) L[i] = l[i] * n;
    }

    // 映り込む景色の明るさ（d = 反射した向き。y が下・z が奥）：上が明るい空 ＋ 左上の四角い照明
    inline float envAt(const float d[3]){
        const float up = -d[1];
        const float sky = 0.10f + 0.55f * std::clamp((up + 0.2f) / 1.2f, 0.0f, 1.0f);
        const float bx = d[0] + 0.35f, by = up - 0.55f;
        const float box = std::exp(-(bx * bx * 9.0f + by * by * 22.0f)) * 1.3f;   // 横長の照明
        return sky + box;
    }

    inline SDL_Color withA(SDL_Color c, float a){
        c.a = static_cast<Uint8>(std::clamp(a, 0.0f, 255.0f));
        return c;
    }

    // 太さのある線を、頂点の並びに足す
    inline void addLine(std::vector<SDL_Vertex>& v, std::vector<int>& idx, float x0, float y0, float x1, float y1, float w, SDL_Color c){
        const float dx = x1 - x0, dy = y1 - y0;
        const float len = std::sqrt(dx * dx + dy * dy);
        if(len < 0.01f || c.a == 0) return;
        const float nx = -dy / len * w * 0.5f, ny = dx / len * w * 0.5f;
        // 端も少し伸ばして、角がつながって見えるように
        const float ex = dx / len * w * 0.35f, ey = dy / len * w * 0.35f;
        const int b = static_cast<int>(v.size());
        v.push_back({{x0 - ex + nx, y0 - ey + ny}, c, {0, 0}});
        v.push_back({{x0 - ex - nx, y0 - ey - ny}, c, {0, 0}});
        v.push_back({{x1 + ex + nx, y1 + ey + ny}, c, {0, 0}});
        v.push_back({{x1 + ex - nx, y1 + ey - ny}, c, {0, 0}});
        idx.insert(idx.end(), {b, b + 2, b + 3, b, b + 3, b + 1});
    }

    inline void flush(SDL_Renderer* r, std::vector<SDL_Vertex>& v, std::vector<int>& idx, SDL_BlendMode mode){
        if(idx.empty()) return;
        SDL_SetRenderDrawBlendMode(r, mode);
        SDL_RenderGeometry(r, nullptr, v.data(), static_cast<int>(v.size()), idx.data(), static_cast<int>(idx.size()));
        v.clear();
        idx.clear();
    }

    // 形を回して、画面の位置・回した向きを出す
    struct Posed{
        std::vector<float> x, y, z;                 // 画面の位置（z は奥がプラス。中心からの px）
        std::vector<std::array<float, 3>> n;        // 回した面の向き
        std::vector<char> front;                    // 手前を向いている面か
    };
    inline Posed pose(const GemPoly& P, float cx, float cy, float scale, const Xf& X){
        Posed o;
        const size_t nv = P.v.size();
        o.x.resize(nv); o.y.resize(nv); o.z.resize(nv);
        for(size_t i = 0; i < nv; i++){
            float a, b, c;
            X.rot(P.v[i][0], P.v[i][1], P.v[i][2], a, b, c);
            o.x[i] = cx + a * scale; o.y[i] = cy + b * scale; o.z[i] = c * scale;
        }
        o.n.resize(P.faces.size());
        o.front.resize(P.faces.size());
        for(size_t f = 0; f < P.faces.size(); f++){
            X.rot(P.normals[f][0], P.normals[f][1], P.normals[f][2], o.n[f][0], o.n[f][1], o.n[f][2]);
            o.front[f] = o.n[f][2] < -0.02f;
        }
        return o;
    }
}

// 光る中の形（完全に塗りつぶす）。scale = 頂点 (±1…) を何 px にするか
//   bleed = true：外の手前の面の上から、もう一度足し算で重ねる（ガラス越しでも暗くならず、光がにじみ出て見える）
inline void drawGemCore(SDL_Renderer* r, const GemPoly& P, float cx, float cy, float scale,
                        float ax, float ay, float az, float alpha, SDL_Color color = GEM_CUBE_COLOR, bool bleed = false){
    using namespace gem_detail;
    if(alpha <= 0.0f) return;
    const Xf X(ax, ay, az);
    const Posed o = pose(P, cx, cy, scale, X);
    float L[3];
    lightDir(L);
    SDL_BlendMode prev;
    SDL_GetRenderDrawBlendMode(r, &prev);
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;

    // まわりの淡い光（中心が明るく、外へ透明に）
    if(!bleed){
        const float R = P.radius * scale * GEM_CORE_GLOW_R;
        const int SEG = 40;
        const int c0 = static_cast<int>(v.size());
        v.push_back({{cx, cy}, withA(color, GEM_CORE_GLOW_A * alpha), {0, 0}});
        for(int k = 0; k <= SEG; k++){
            const float a = 6.2831853f * k / SEG;
            v.push_back({{cx + std::cos(a) * R, cy + std::sin(a) * R}, withA(color, 0.0f), {0, 0}});
        }
        for(int k = 0; k < SEG; k++) idx.insert(idx.end(), {c0, c0 + 1 + k, c0 + 2 + k});
        flush(r, v, idx, SDL_BLENDMODE_ADD);
    }

    // 面：不透明。光の向きで少しだけ明るさを変える（真っ白につぶれないように、暗い側も Cube の色のまま）
    for(size_t f = 0; f < P.faces.size(); f++){
        if(!o.front[f]) continue;
        const float lit = std::max(0.0f, o.n[f][0] * L[0] + o.n[f][1] * L[1] + o.n[f][2] * L[2]);
        const float k = 0.72f + 0.28f * lit;
        const SDL_Color c = {static_cast<Uint8>(std::min(255.0f, color.r * k + 30.0f * lit)),
                             static_cast<Uint8>(std::min(255.0f, color.g * k + 30.0f * lit)),
                             static_cast<Uint8>(std::min(255.0f, color.b * k + 30.0f * lit)),
                             static_cast<Uint8>(std::clamp(255.0f * alpha * (bleed ? GEM_CORE_BLEED : 1.0f), 0.0f, 255.0f))};
        const auto& F = P.faces[f];
        const int b0 = static_cast<int>(v.size());
        for(int id : F) v.push_back({{o.x[id], o.y[id]}, c, {0, 0}});
        for(size_t k2 = 1; k2 + 1 < F.size(); k2++) idx.insert(idx.end(), {b0, b0 + static_cast<int>(k2), b0 + static_cast<int>(k2) + 1});
    }
    flush(r, v, idx, bleed ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);

    // 辺：白く細く光る
    const float w = std::max(1.0f, P.radius * scale * 0.035f);
    for(const auto& e : P.edges){
        const bool f1 = o.front[e.f1], f2 = (e.f2 >= 0) && o.front[e.f2];
        if(!f1 && !f2) continue;
        addLine(v, idx, o.x[e.a], o.y[e.a], o.x[e.b], o.y[e.b], w * 2.5f, withA(color, 70.0f * alpha));
        addLine(v, idx, o.x[e.a], o.y[e.a], o.x[e.b], o.y[e.b], w, withA(GEM_CORE_EDGE, 200.0f * alpha));
    }
    flush(r, v, idx, SDL_BLENDMODE_ADD);
    SDL_SetRenderDrawBlendMode(r, prev);
}

// ガラスのような外の形。inner(bleed)：中の光る形を描く関数。
//   inner(false) を奥の面と手前の面の間に、inner(true) を手前の面の後（光のにじみ）に呼ぶ
//   edge：辺の光の色（グリッチの色ずれで変える）　faceMul：面の濃さの倍率
template<class InnerFn>
inline void drawGemGlass(SDL_Renderer* r, const GemPoly& P, float cx, float cy, float scale,
                         float ax, float ay, float az, float alpha, SDL_Color edge, float faceMul, InnerFn inner){
    using namespace gem_detail;
    if(alpha <= 0.0f) return;
    const Xf X(ax, ay, az);
    const Posed o = pose(P, cx, cy, scale, X);
    float L[3];
    lightDir(L);
    const float R = P.radius * scale;              // 形の半径(px)
    SDL_BlendMode prev;
    SDL_GetRenderDrawBlendMode(r, &prev);
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;

    auto facePoly = [&](size_t f, auto colorAt){
        const auto& F = P.faces[f];
        const int b0 = static_cast<int>(v.size());
        for(int id : F) v.push_back({{o.x[id], o.y[id]}, colorAt(id), {0, 0}});
        for(size_t k = 1; k + 1 < F.size(); k++) idx.insert(idx.end(), {b0, b0 + static_cast<int>(k), b0 + static_cast<int>(k) + 1});
    };

    // ① 奥の面（ガラスの内側）・奥の辺
    if(faceMul > 0.0f){
        for(size_t f = 0; f < P.faces.size(); f++){
            if(o.front[f]) continue;
            const SDL_Color c = withA(GEM_GLASS_COLOR, GEM_BACK_ALPHA * alpha * faceMul);
            facePoly(f, [&](int){ return c; });
        }
        flush(r, v, idx, SDL_BLENDMODE_BLEND);
    }
    for(const auto& e : P.edges){
        const bool f1 = o.front[e.f1], f2 = (e.f2 >= 0) && o.front[e.f2];
        if(f1 || f2) continue;
        addLine(v, idx, o.x[e.a], o.y[e.a], o.x[e.b], o.y[e.b], std::max(1.0f, R * GEM_GLOW_W[2]), withA(edge, GEM_BACK_EDGE_A * alpha));
    }
    flush(r, v, idx, SDL_BLENDMODE_ADD);

    // ② 中身
    inner(false);

    // ③ 手前の面：色 ＋ 拡散光 ＋ フレネル（斜めの面ほど濃い）
    if(faceMul > 0.0f){
        for(size_t f = 0; f < P.faces.size(); f++){
            if(!o.front[f]) continue;
            const auto& n = o.n[f];
            const float lit = std::max(0.0f, n[0] * L[0] + n[1] * L[1] + n[2] * L[2]);
            const float fres = std::pow(1.0f - std::min(1.0f, std::abs(n[2])), 2.0f);
            const SDL_Color c = {static_cast<Uint8>(std::min(255.0f, GEM_GLASS_COLOR.r + 70.0f * lit)),
                                 static_cast<Uint8>(std::min(255.0f, GEM_GLASS_COLOR.g + 85.0f * lit)),
                                 static_cast<Uint8>(std::min(255.0f, GEM_GLASS_COLOR.b + 110.0f * lit)),
                                 static_cast<Uint8>(std::clamp((GEM_FACE_ALPHA + GEM_FRESNEL_ALPHA * fres) * alpha * faceMul, 0.0f, 255.0f))};
            facePoly(f, [&](int){ return c; });
        }
        flush(r, v, idx, SDL_BLENDMODE_BLEND);

        // ④ 面の映り込み（少しだけ）：角ごとに、近くのカメラから見た向きを面で反射させて、景色の明るさを出す
        const float eyeZ = -R * GEM_EYE_DIST;
        for(size_t f = 0; f < P.faces.size(); f++){
            if(!o.front[f]) continue;
            const auto& n = o.n[f];
            const float fres = 0.35f + 0.65f * std::pow(1.0f - std::min(1.0f, std::abs(n[2])), 1.5f);
            facePoly(f, [&](int id){
                float d[3] = {o.x[id] - cx, o.y[id] - cy, o.z[id] - eyeZ};   // カメラ → 角
                const float dl = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                for(float& k : d) k /= dl;
                const float dn = d[0] * n[0] + d[1] * n[1] + d[2] * n[2];
                const float rf[3] = {d[0] - 2.0f * dn * n[0], d[1] - 2.0f * dn * n[1], d[2] - 2.0f * dn * n[2]};
                const float e = envAt(rf) * GEM_REFLECT * fres;
                return withA(GEM_CUBE_COLOR, 255.0f * std::min(1.0f, e) * alpha * faceMul);
            });
        }
        flush(r, v, idx, SDL_BLENDMODE_ADD);
    }
    inner(true);   // 中の光が、ガラス越しににじみ出る

    // ⑤ 辺の発光：輪郭の辺ほど明るい
    for(int pass = 0; pass < 3; pass++){
        const float w = std::max(pass == 2 ? 1.0f : 1.5f, R * GEM_GLOW_W[pass]);
        for(const auto& e : P.edges){
            const bool f1 = o.front[e.f1], f2 = (e.f2 >= 0) && o.front[e.f2];
            if(!f1 && !f2) continue;
            const float k = (f1 && f2) ? 0.75f : 1.0f;   // 輪郭（片側だけ手前）は明るく
            const SDL_Color c = (pass == 2) ? SDL_Color{static_cast<Uint8>((edge.r + 255) / 2), static_cast<Uint8>((edge.g + 255) / 2),
                                                        static_cast<Uint8>((edge.b + 255) / 2), 255}
                                            : edge;
            addLine(v, idx, o.x[e.a], o.y[e.a], o.x[e.b], o.y[e.b], w, withA(c, GEM_GLOW_A[pass] * k * alpha * (edge.a / 255.0f)));
        }
        flush(r, v, idx, SDL_BLENDMODE_ADD);
    }

    // ⑥ 角のきらめき：角の向き（中心から角）を面の向きの代わりにして、光が目へ反射する角ほど強く
    {
        const float gs = std::max(3.0f, R * GEM_GLINT_SIZE);
        for(size_t i = 0; i < P.v.size(); i++){
            float nn[3] = {o.x[i] - cx, o.y[i] - cy, o.z[i]};
            const float nl = std::sqrt(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
            if(nl < 1e-3f) continue;
            for(float& k : nn) k /= nl;
            if(nn[2] > 0.1f) continue;   // 奥の角は光らない
            // 光の反射（R = 2(N·L)N − L）が、目の向き（0, 0, −1）にどれだけ近いか
            const float nlc = nn[0] * L[0] + nn[1] * L[1] + nn[2] * L[2];
            const float rz = 2.0f * nlc * nn[2] - L[2];
            const float s = std::pow(std::max(0.0f, -rz), 24.0f);
            if(s < 0.03f) continue;
            const SDL_Color c = withA(SDL_Color{255, 255, 255, 255}, 230.0f * s * alpha);
            const SDL_Color c0 = withA(SDL_Color{255, 255, 255, 255}, 0.0f);
            const float x = o.x[i], y = o.y[i], t = gs * 0.12f;
            // 十字（横・縦の細いひし形）
            for(int dir = 0; dir < 2; dir++){
                const float lx = dir == 0 ? gs : t, ly = dir == 0 ? t : gs;
                const int b = static_cast<int>(v.size());
                v.push_back({{x, y}, c, {0, 0}});
                v.push_back({{x - lx, y}, c0, {0, 0}});
                v.push_back({{x, y - ly}, c0, {0, 0}});
                v.push_back({{x + lx, y}, c0, {0, 0}});
                v.push_back({{x, y + ly}, c0, {0, 0}});
                idx.insert(idx.end(), {b, b + 1, b + 2, b, b + 2, b + 3, b, b + 3, b + 4, b, b + 4, b + 1});
            }
        }
        flush(r, v, idx, SDL_BLENDMODE_ADD);
    }
    SDL_SetRenderDrawBlendMode(r, prev);
}