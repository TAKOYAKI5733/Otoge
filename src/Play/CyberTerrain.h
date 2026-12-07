#pragma once

// =====================================================================
//  CyberTerrain.h — プレイ画面の背景を流れていく「点と線の地形」
//
//  ■ 見た目
//    背景の色（PlayBackground の藍色を含んだ灰色・ジャケットのぼかし）はそのまま。その上に、
//    格子の点（交点）と、それをつなぐ線だけでできた地形（ワイヤーフレーム）を重ねる。
//    レーンの左右の外側に広がり、レーンから離れるほど山が高くなる（レーンの近くはほぼ平ら）。奥ほど霧で薄くなる。
//    光る線にするため、色は「足す」混ぜ方（SDL_BLENDMODE_ADD）で重ねる（背景の色は変えず、明るい線が乗るだけ）
//
//  ■ レーンの角度に沿わせる
//    地形の地面は「レーンの面を左右へ広げた面」。レーンを奥へ倒すと（LaneTilt）、地形も同じ角度で倒れ、
//    同じ地平線・同じ消える点へ向かって流れていく。式はレーンと同じ（Play/TiltProjection.h の map）：
//      判定ラインからの高さ d、真ん中からの横のずれ X、山の高さ h の点は
//        上への量   U = d·cosθ + h·sinθ
//        奥への量   Z = d·sinθ − h·cosθ        （山は、レーンの面に垂直に、手前・上へ盛り上がる）
//        s = C ÷ (C + Z)、画面の x = 960 + X·s·zoom、画面の y = 判定ライン − U·s·zoom
//      C（視点の距離）・zoom（傾けるほど全体を大きくする）は LaneTilt と同じ値。
//      傾けていないとき（θ = 0）は、レーンと同じ平らな面を、ノーツと同じ向き（上 → 下）に流れる
//    ・レーンの左右の傾き（ロングで傾く roll）には合わせない（背景なので、まっすぐのまま）
//
//  ■ 動き
//    いつも同じ速さ（TERRAIN_SPEED px/ms）で、奥から判定ラインの方へ流れる。譜面の速さ（A・B）には左右されない。
//    曲の時刻で進めるので、ポーズ中は止まる（時刻が戻った・大きく飛んだときは、その分は動かさない）
//    曲の終わりの演出（Cube へ近づく）のときだけ、setSpeedScale で一時的に速くする
//
//  ■ 視点の高さ（camLift）
//    ふだんは 0（レーンの式そのまま）。曲の終わりにレーンを 90 度まで倒すと、レーンの面が目の高さになって
//    地面が地平線の 1 本の線につぶれるので、そのときは視点を camLift だけ面から浮かせる
//    （山の高さ h の代わりに h − camLift を使う。地面が地平線より下に広がって見える）
//
//  ■ レーンと重なる所（setLaneMask・setLaneHide）
//    地形はレーンより奥。開いている（黒い背景のある）レーンと重なる所の点と線は、どちらも描かない（レーンの中は真っ黒のまま）。
//    閉じているレーン（背景が無く、後ろの色が見えている所）では、地形がそのまま見える。
//    横の線がレーンの端をまたぐ所は、レーンの端で切る（setLaneMask で、開いているレーンの範囲を毎フレーム渡す）。
//    始まりにレーンが出てくるとき・曲の終わりにレーンが消えていくときは、hide を 0 ↔ 1 にして、だんだん出す・消す
// =====================================================================

#include "GameCommon.h"
#include "Play/LaneTilt.h"
#include <algorithm>
#include <cmath>
#include <climits>
#include <cstdint>
#include <vector>

class CyberTerrain{
public:
    // ----- 調整用 -----
    static constexpr int    MAX_ROWS      = 64;       // 描く行の数の上限（奥行き）
    static constexpr int    SIDE_COLS     = 25;       // 片側の縦の線の本数（レーンの後ろの 3 本を含む）
    static constexpr float  X_START       = 30.0f;    // 一番内側の線の、真ん中からの距離（レーンの中の格子と同じ位置）
    static constexpr float  X_STEP        = 130.0f;   // 縦の線の間隔
    //   レーンの後ろ（真ん中の 3 本ずつ）にも地形があるが、ふだんはレーンの背景（不透明）に隠れて見えない。
    //   曲の終わりにレーンが消えたあと、地面が真ん中までつながって見える
    static constexpr float  DZ            = 120.0f;   // 行の間隔（レーンの縦の px）
    static constexpr float  MOUNT_H       = 280.0f;   // 山の一番高い所（レーンの面からの高さ px）
    static constexpr float  MOUNT_START   = 520.0f;   // ここ（真ん中からの距離）から山が上がり始める
    static constexpr float  MOUNT_FULL    = 1400.0f;  // ここで山の高さが最大になる
    static constexpr float  NOISE_SCALE   = 420.0f;   // 山の大きさ（大きいほどなだらか）
    static constexpr double TERRAIN_SPEED = 2.6;      // 流れる速さ（レーンの縦の px / ms）。2.6 = 1 秒に 2600px（ふつうのノーツより速め）
    static constexpr float  FAR_SCALE     = 0.16f;    // 遠近でこの大きさ（s × zoom）より小さくなる所で霧が濃くなりきる
    static constexpr float  LINE_W        = 1.3f;     // 線の太さ(px)
    static constexpr float  POINT_MIN     = 1.6f;     // 点の大きさ（奥, px）
    static constexpr float  POINT_MAX     = 4.6f;     // 点の大きさ（手前, px）
    static constexpr SDL_Color LINE_COLOR  = {60, 190, 245, 255};   // 線の色（足すので、暗めでも光って見える）
    static constexpr SDL_Color POINT_COLOR = {150, 235, 255, 255};  // 点の色
    static constexpr Uint8  LINE_ALPHA    = 90;       // 線の濃さ（霧のない所で）
    static constexpr Uint8  POINT_ALPHA   = 200;      // 点の濃さ

    static constexpr int COLS = SIDE_COLS * 2;

    // 曲の時刻 timeMs で進める（いつも同じ速さ × setSpeedScale の倍率）
    void update(double timeMs){
        if(hasPrev_){
            const double dt = timeMs - prevTime_;
            if(dt > 0.0 && dt < 250.0) offset_ += TERRAIN_SPEED * speedScale_ * dt;
        }
        prevTime_ = timeMs;
        hasPrev_ = true;
    }

    void   setSpeedScale(double k){ speedScale_ = k; }
    void   setLineScale(float k){ lineScale_ = k; }   // 線・点の太さの倍率（小さな絵に描いてぼかすとき、リザルト画面）
    void   setBrightness(float k){ bright_ = k; }     // 明るさの倍率（0 = 見えない。リザルト画面で、ぼかした絵と入れ替えるとき）
    void   setLaneHide(float k){ laneHide_ = std::clamp(k, 0.0f, 1.0f); }   // レーンと重なる所を消す強さ（1 = 消す、0 = 描く）
    // 開いているレーンの範囲（地形を描かない所）。laneLeft：1 レーン目の左端の x、laneW：レーンの幅、active：開いているか
    //   隣どうしの開いているレーンは 1 つの範囲にまとめる。範囲は、真ん中（SCREEN_W / 2）からの横のずれで持つ
    void   setLaneMask(const bool* active, float laneLeft, float laneW){
        maskN_ = 0;
        if(!active) return;
        for(int i = 0; i < 6; i++){
            if(!active[i]) continue;
            const float l = laneLeft + laneW * i - SCREEN_W * 0.5f, rr = l + laneW;
            if(maskN_ > 0 && std::fabs(maskR_[maskN_ - 1] - l) < 0.5f) maskR_[maskN_ - 1] = rr;
            else{ maskL_[maskN_] = l; maskR_[maskN_] = rr; maskN_++; }
        }
    }
    void   clearLaneMask(){ maskN_ = 0; }
    double offset() const{ return offset_; }
    void   setOffset(double o){ offset_ = o; }

    // tiltDeg：レーンを奥へ倒している角度（PlayScene の laneTiltDeg）、judgeY：判定ラインの画面の y
    // camLift：視点をレーンの面から浮かせる高さ（上の ■ 視点の高さ。ふだんは 0）
    void draw(SDL_Renderer* r, double tiltDeg, double judgeY, double camLift = 0.0){
        verts_.clear();
        idx_.clear();

        // レーンと同じ傾け方（LaneTilt・TiltProjection と同じ数）
        const bool   tilted = LaneTilt::active(tiltDeg);
        const double th   = tilted ? tiltDeg * 3.14159265358979 / 180.0 : 0.0;
        const double C    = lanetilt::CAMERA_DIST;
        const double sinT = std::sin(th), cosT = std::cos(th);
        const double zoom = tilted ? LaneTilt::zoomFor(tiltDeg) : 1.0;
        const double cx   = SCREEN_W * 0.5;

        // 画面の y → レーンの面の d（TiltProjection::unmapY と同じ式）。地平線より上なら −1
        auto dOfScreenY = [&](double Y) -> double{
            const double Yr = (judgeY - Y) / zoom;
            const double den = C * cosT - Yr * sinT;
            if(den <= 1e-6) return -1.0;
            return Yr * C / den;
        };
        double dNear = dOfScreenY(SCREEN_H + 60.0);         // 画面の下の端より少し手前まで
        if(sinT > 1e-6) dNear = std::max(dNear, -0.6 * C / sinT);   // 視点の後ろに回り込まない所まで
        double dFar = dOfScreenY(-60.0 - camLift * 1.5);    // 画面の上の端より少し奥まで（視点を浮かせると地面が下がる分も）
        if(dFar < 0.0) dFar = 1e9;                          // 上の端が地平線より上（どこまでも奥が見える）
        if(sinT > 1e-6) dFar = std::min(dFar, C * (1.0 / FAR_SCALE * zoom - 1.0) / sinT);   // 霧で消えきる所まで
        dFar = std::min(dFar, dNear + DZ * (MAX_ROWS - 1));
        if(dFar <= dNear) return;

        // 見えている範囲の行（世界の行番号 k の行は、d = k·DZ − offset_ にある）
        const long long k0 = static_cast<long long>(std::ceil((dNear + offset_) / DZ));
        const long long k1 = static_cast<long long>(std::floor((dFar + offset_) / DZ));
        const int rows = static_cast<int>(std::clamp<long long>(k1 - k0 + 1, 0, MAX_ROWS));
        if(rows < 2) return;

        for(int i = 0; i < rows; i++){
            const long long k = k0 + i;
            const double d = k * DZ - offset_;
            const float* hs = rowHeights(k);
            // 霧：奥の端（描く範囲の一番奥）の手前でだんだん消える。手前の端は消さない（画面の外なので）
            const float far = static_cast<float>((d - dNear) / (dFar - dNear));
            const float fogRow = 1.0f - smooth(0.7f, 1.0f, far);
            for(int j = 0; j < COLS; j++){
                const double X = xOf(j);
                const double h = hs[j] - camLift;
                const double U = d * cosT + h * sinT;
                const double Z = std::max(d * sinT - h * cosT, -0.7 * C);
                const double s = C / (C + Z) * zoom;
                P& p = pts_[i][j];
                p.x = static_cast<float>(cx + X * s);
                p.y = static_cast<float>(judgeY - U * s);
                // 霧：遠近で小さくなるほど薄く（地平線の近く）＋ 描く範囲の奥の端
                const float fogS = smooth(FAR_SCALE, FAR_SCALE * 2.8f, static_cast<float>(s));
                p.fog = fogRow * fogS;
                p.inLane = masked(static_cast<float>(X));
                if(p.inLane) p.fog *= 1.0f - laneHide_;   // レーンと重なる所（レーンが開いている間は描かない）
                p.size = POINT_MIN + (POINT_MAX - POINT_MIN) * std::clamp(static_cast<float>(s) - 0.2f, 0.0f, 1.0f);
            }
        }

        // 線：横（同じ行の隣どうし）と奥行き（同じ列の隣どうし）
        for(int i = 0; i < rows; i++){
            for(int j = 0; j < COLS; j++){
                const P& a = pts_[i][j];
                if(j + 1 < COLS){
                    const P& b = pts_[i][j + 1];
                    if(laneHide_ >= 0.999f && maskN_ > 0) addLineMasked(a, b, static_cast<float>(xOf(j)), static_cast<float>(xOf(j + 1)));
                    else addLine(a, b);   // 消えていく途中は切らずに、そのまま薄く描く
                }
                if(i + 1 < rows) addLine(a, pts_[i + 1][j]);
            }
        }
        // 点
        for(int i = 0; i < rows; i++){
            for(int j = 0; j < COLS; j++) addPoint(pts_[i][j]);
        }

        if(idx_.empty()) return;
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
        SDL_RenderGeometry(r, nullptr, verts_.data(), static_cast<int>(verts_.size()), idx_.data(), static_cast<int>(idx_.size()));
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    }

private:
    struct P{ float x = 0, y = 0, fog = 0, size = 0; bool inLane = false; };
    P pts_[MAX_ROWS][COLS];
    std::vector<SDL_Vertex> verts_;
    std::vector<int> idx_;
    double offset_ = 0.0;      // 流れた距離（レーンの縦の px）
    double speedScale_ = 1.0;  // 流れる速さの倍率
    float  lineScale_ = 1.0f;  // 線・点の太さの倍率
    float  bright_ = 1.0f;     // 明るさの倍率
    float  laneHide_ = 1.0f;   // レーンと重なる所を消す強さ
    float  maskL_[6] = {}, maskR_[6] = {};   // 開いているレーンの範囲（真ん中からの横のずれ）
    int    maskN_ = 0;

    bool masked(float X) const{
        for(int m = 0; m < maskN_; m++) if(X > maskL_[m] && X < maskR_[m]) return true;
        return false;
    }
    // 横の線 a（横の位置 xa）→ b（xb）を、開いているレーンの範囲で切って、外の所だけ描く
    //   画面の位置・霧は、横の位置の割合で a と b の間を割って求める（線は短いので、遠近のゆがみは気にならない）
    void addLineMasked(const P& a, const P& b, float xa, float xb){
        float cuts[16];
        int n = 0;
        cuts[n++] = 0.0f;
        for(int m = 0; m < maskN_ && n < 14; m++){
            for(float e : {maskL_[m], maskR_[m]}){
                const float t = (e - xa) / (xb - xa);
                if(t > 0.0f && t < 1.0f) cuts[n++] = t;
            }
        }
        cuts[n++] = 1.0f;
        std::sort(cuts, cuts + n);
        auto at = [&](float t){
            P q = a;
            q.x = a.x + (b.x - a.x) * t;
            q.y = a.y + (b.y - a.y) * t;
            q.fog = (a.inLane ? b.fog : a.fog);   // 外側の点の霧（中の点は 0 にしてあるので）
            if(!a.inLane && !b.inLane) q.fog = a.fog + (b.fog - a.fog) * t;
            return q;
        };
        for(int k = 0; k + 1 < n; k++){
            const float t0 = cuts[k], t1 = cuts[k + 1];
            if(t1 - t0 < 1e-4f) continue;
            if(masked(xa + (xb - xa) * (t0 + t1) * 0.5f)) continue;   // この区間はレーンの中
            addLine(at(t0), at(t1));
        }
    }
    double prevTime_ = 0.0;
    bool   hasPrev_ = false;
    // 行ごとの高さの覚え（世界の行番号 → その行の高さ）。新しく見えてきた行だけ計算する
    float     heights_[MAX_ROWS + 2][COLS] = {};
    long long rowKey_[MAX_ROWS + 2];
    bool      keyInit_ = false;

    // j 本目の縦の線の、真ん中からの横のずれ（0〜SIDE_COLS−1 が左側、それ以降が右側）
    static double xOf(int j){
        if(j < SIDE_COLS) return -(X_START + X_STEP * (SIDE_COLS - 1 - j));
        return X_START + X_STEP * (j - SIDE_COLS);
    }
    const float* rowHeights(long long k){
        constexpr int N = MAX_ROWS + 2;
        if(!keyInit_){
            for(long long& key : rowKey_) key = LLONG_MIN;
            keyInit_ = true;
        }
        const int slot = static_cast<int>(((k % N) + N) % N);
        if(rowKey_[slot] != k){
            for(int j = 0; j < COLS; j++) heights_[slot][j] = heightAt(static_cast<float>(xOf(j)), k);
            rowKey_[slot] = k;
        }
        return heights_[slot];
    }

    static float smooth(float e0, float e1, float x){
        const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }
    static float hash2(long long x, long long y){
        uint64_t h = static_cast<uint64_t>(x) * 0x9E3779B97F4A7C15ULL ^ static_cast<uint64_t>(y) * 0xC2B2AE3D27D4EB4FULL;
        h ^= h >> 29; h *= 0xBF58476D1CE4E5B9ULL; h ^= h >> 32;
        return static_cast<float>(h & 0xFFFFFF) / 16777215.0f;
    }
    // なめらかな値ノイズ（0〜1）
    static float valueNoise(float x, float y){
        const float fx = std::floor(x), fy = std::floor(y);
        const long long ix = static_cast<long long>(fx), iy = static_cast<long long>(fy);
        const float tx = x - fx, ty = y - fy;
        const float sx = tx * tx * (3.0f - 2.0f * tx), sy = ty * ty * (3.0f - 2.0f * ty);
        const float a = hash2(ix, iy), b = hash2(ix + 1, iy), c = hash2(ix, iy + 1), d = hash2(ix + 1, iy + 1);
        return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy;
    }
    // 横の位置 X・世界の行番号 k の高さ。レーンの近くは低く、離れるほど山
    static float heightAt(float X, long long k){
        const float side = smooth(MOUNT_START, MOUNT_FULL, std::fabs(X));
        const float nx = X / NOISE_SCALE, nz = static_cast<float>(k) * DZ / NOISE_SCALE;
        const float n = valueNoise(nx, nz) * 0.65f + valueNoise(nx * 2.3f + 17.0f, nz * 2.3f) * 0.35f;
        return (0.08f + 0.92f * side) * MOUNT_H * n;
    }
    static bool offScreen(float x0, float y0, float x1, float y1){
        return (x0 < -20 && x1 < -20) || (x0 > SCREEN_W + 20 && x1 > SCREEN_W + 20) ||
               (y0 < -20 && y1 < -20) || (y0 > SCREEN_H + 20 && y1 > SCREEN_H + 20);
    }
    void quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, SDL_Color c0, SDL_Color c1){
        const int b = static_cast<int>(verts_.size());
        verts_.push_back({{x0, y0}, c0, {0, 0}});
        verts_.push_back({{x1, y1}, c0, {0, 0}});
        verts_.push_back({{x2, y2}, c1, {0, 0}});
        verts_.push_back({{x3, y3}, c1, {0, 0}});
        idx_.insert(idx_.end(), {b, b + 1, b + 2, b, b + 2, b + 3});
    }
    // 足す混ぜ方（足す量 = 色 × アルファ）なので、濃さと霧は色の明るさだけで付ける（アルファは 255 のまま。
    //   アルファも下げると、色 × アルファで 2 回暗くなってしまう）
    static SDL_Color fade(SDL_Color c, Uint8 alpha, float k){
        k = std::clamp(k, 0.0f, 1.0f) * alpha / 255.0f;
        return SDL_Color{static_cast<Uint8>(c.r * k), static_cast<Uint8>(c.g * k), static_cast<Uint8>(c.b * k), 255};
    }
    void addLine(const P& a, const P& b){
        if((a.fog <= 0.04f && b.fog <= 0.04f) || bright_ <= 0.01f) return;   // 霧でほぼ見えない線は足さない
        if(offScreen(a.x, a.y, b.x, b.y)) return;
        const float dx = b.x - a.x, dy = b.y - a.y, len = std::sqrt(dx * dx + dy * dy);
        if(len < 0.5f) return;
        const float w = LINE_W * lineScale_;
        const float nx = -dy / len * w * 0.5f, ny = dx / len * w * 0.5f;   // 線に垂直な向き（太さの半分）
        quad(a.x + nx, a.y + ny, a.x - nx, a.y - ny, b.x - nx, b.y - ny, b.x + nx, b.y + ny,
             fade(LINE_COLOR, LINE_ALPHA, std::sqrt(a.fog) * bright_), fade(LINE_COLOR, LINE_ALPHA, std::sqrt(b.fog) * bright_));   // 線は点より霧を弱く（細くて消えやすいので）
    }
    void addPoint(const P& p){
        if(p.fog <= 0.04f || bright_ <= 0.01f) return;   // 霧でほぼ見えない点は足さない
        if(p.x < -10 || p.x > SCREEN_W + 10 || p.y < -10 || p.y > SCREEN_H + 10) return;
        // 点はひし形（45° 回した四角）。軸にそろった四角だと、ソフトウェア描画のときだけ「足す」が効かない近道を通るため
        const float s = p.size * 0.7f * lineScale_;
        const SDL_Color c = fade(POINT_COLOR, POINT_ALPHA, p.fog * bright_);
        quad(p.x, p.y - s, p.x + s, p.y, p.x, p.y + s, p.x - s, p.y, c, c);
    }
};