#pragma once

// =====================================================================
//  SpeedEasing.h — A_SpeedEvent・B_SpeedEvent のイージング（プレイとエディタで共通）   src/Play/SpeedEasing.h
//
//  ■ イージングの番号（譜面の "easing"）
//      0           ：すぐ切り替え（変化にかける時間 0 のときも、これと同じ）
//      1 〜 3      ：今までのイージング（Straight・easeOutCubic・easeInCubic）。番号も式も前と同じ
//      4 〜 31     ：増やしたプリセット（Sine・Quad・Cubic・Quart・Quint・Expo・Circ・Back・Elastic・Bounce）
//      100         ：自分で作った曲線（EASE_CUSTOM）。点の並びは譜面の "easeCurve" に入る
//    前のゲームは 1〜3 以外を「すぐ切り替え」として読むので、新しい番号の譜面は新しいゲームで遊ぶこと
//
//  ■ 自分で作った曲線（EaseCurve）
//    ・点 (x, y) を x の順に並べたもの。x = 時間の進み（0〜1）、y = 変化の進み（0 = 始めの速さ、1 = 目標の速さ）
//      最初の点は (0, 0)、最後の点は (1, 1) に固定（イベントの終わりで、必ず目標の速さになるように）
//    ・点と点の間は 3 次エルミート曲線でつなぐ。点の傾きは、両どなりの点を結んだ線の傾き（Catmull-Rom）
//      corner（角）の点は、その点の両側の傾きを「となりの点へまっすぐ向かう傾き」にする
//      → 両はしが角の区間はまっすぐな線になる（段々・途中で止まる形も作れる）
//    ・y は 0〜1 の外にも出せる（行き過ぎて戻る形）
//
//  ■ 積分（B_SpeedEvent のスクロール位置 S(t) に使う。Play/BSpeedEvent.h）
//    ・1〜3 と自分で作った曲線：式をそのまま積分した値（エルミート曲線は区間ごとに 4 次式の積分）
//    ・4〜31 のプリセット：最初に 1 回だけ 0〜1 を EASE_LUT_N 個に分けて足し合わせた表を作り、
//      表の値 ＋ その区間の台形（今の位置の値を使う）で出す（ずれは画面の 0.01px より小さい）
// =====================================================================

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

inline constexpr int EASE_INSTANT    = 0;
inline constexpr int EASE_PRESET_MAX = 31;    // プリセットの番号は 1 〜 これ
inline constexpr int EASE_CUSTOM     = 100;   // 自分で作った曲線

struct EasePoint{
    double x = 0.0, y = 0.0;
    bool   corner = false;   // 角（この点の両側をまっすぐにする）
};

struct EaseCurve{
    std::vector<EasePoint> pts;   // x の順。最初 (0, 0)、最後 (1, 1)

    bool operator==(const EaseCurve& o) const{
        if(pts.size() != o.pts.size()) return false;
        for(size_t i = 0; i < pts.size(); i++){
            if(std::fabs(pts[i].x - o.pts[i].x) > 1e-9 || std::fabs(pts[i].y - o.pts[i].y) > 1e-9 || pts[i].corner != o.pts[i].corner) return false;
        }
        return true;
    }
};

// ----- プリセットの名前・説明・並び（エディタのカードに使う）-----
struct EasePresetInfo{ int id; const char* name; const char* desc; const char* family; };
inline constexpr EasePresetInfo EASE_PRESETS[] = {
    { 1, "Straight",         "一定の速さで変わる",                       "基本"},
    { 2, "easeOutCubic",     "はじめ速く、だんだんゆっくり",             "基本"},
    { 3, "easeInCubic",      "はじめゆっくり、だんだん速く",             "基本"},
    { 4, "easeInOutCubic",   "ゆっくり → 速く → ゆっくり",               "Cubic"},
    { 5, "easeInSine",       "少しずつ速くなる（弱め）",                 "Sine"},
    { 6, "easeOutSine",      "少しずつゆっくりになる（弱め）",           "Sine"},
    { 7, "easeInOutSine",    "なめらかに始まって終わる（弱め）",         "Sine"},
    { 8, "easeInQuad",       "だんだん速く（2 次）",                     "Quad"},
    { 9, "easeOutQuad",      "だんだんゆっくり（2 次）",                 "Quad"},
    {10, "easeInOutQuad",    "ゆっくり → 速く → ゆっくり（2 次）",       "Quad"},
    {11, "easeInQuart",      "だんだん速く（4 次・強め）",               "Quart"},
    {12, "easeOutQuart",     "だんだんゆっくり（4 次・強め）",           "Quart"},
    {13, "easeInOutQuart",   "ゆっくり → 速く → ゆっくり（4 次）",       "Quart"},
    {14, "easeInQuint",      "だんだん速く（5 次・もっと強め）",         "Quint"},
    {15, "easeOutQuint",     "だんだんゆっくり（5 次・もっと強め）",     "Quint"},
    {16, "easeInOutQuint",   "ゆっくり → 速く → ゆっくり（5 次）",       "Quint"},
    {17, "easeInExpo",       "ほとんど変わらず、最後に一気に",           "Expo"},
    {18, "easeOutExpo",      "最初に一気に変わって、あとはほぼそのまま", "Expo"},
    {19, "easeInOutExpo",    "真ん中で一気に変わる",                     "Expo"},
    {20, "easeInCirc",       "円の形：最後に急に変わる",                 "Circ"},
    {21, "easeOutCirc",      "円の形：最初に急に変わる",                 "Circ"},
    {22, "easeInOutCirc",    "円の形：真ん中で急に変わる",               "Circ"},
    {23, "easeInBack",       "いったん逆へ少し戻ってから変わる",         "Back"},
    {24, "easeOutBack",      "少し行き過ぎてから戻る",                   "Back"},
    {25, "easeInOutBack",    "逆へ戻る → 変わる → 行き過ぎて戻る",       "Back"},
    {26, "easeInElastic",    "ゆれが大きくなってから変わる（ばね）",     "Elastic"},
    {27, "easeOutElastic",   "変わってから、ばねのようにゆれる",         "Elastic"},
    {28, "easeInOutElastic", "ゆれ → 変わる → ゆれ（ばね）",             "Elastic"},
    {29, "easeInBounce",     "小さく跳ねてから変わる",                   "Bounce"},
    {30, "easeOutBounce",    "変わってから、ボールのように跳ねる",       "Bounce"},
    {31, "easeInOutBounce",  "跳ねる → 変わる → 跳ねる",                 "Bounce"},
};
inline constexpr int EASE_PRESET_COUNT = static_cast<int>(sizeof(EASE_PRESETS) / sizeof(EASE_PRESETS[0]));

inline const EasePresetInfo* easePresetInfo(int id){
    for(const auto& p : EASE_PRESETS) if(p.id == id) return &p;
    return nullptr;
}

namespace speedease{

constexpr double PI = 3.14159265358979323846;

// ----- プリセットの式（easings.net と同じ）-----
inline double bounceOut(double x){
    const double n1 = 7.5625, d1 = 2.75;
    if(x < 1.0 / d1) return n1 * x * x;
    if(x < 2.0 / d1){ x -= 1.5 / d1;   return n1 * x * x + 0.75; }
    if(x < 2.5 / d1){ x -= 2.25 / d1;  return n1 * x * x + 0.9375; }
    x -= 2.625 / d1;
    return n1 * x * x + 0.984375;
}

inline double preset(int id, double x){
    x = std::clamp(x, 0.0, 1.0);
    const double c1 = 1.70158, c2 = c1 * 1.525, c3 = c1 + 1.0;
    const double c4 = 2.0 * PI / 3.0, c5 = 2.0 * PI / 4.5;
    switch(id){
        case  1: return x;
        case  2: return 1.0 - std::pow(1.0 - x, 3.0);
        case  3: return x * x * x;
        case  4: return x < 0.5 ? 4.0 * x * x * x : 1.0 - std::pow(-2.0 * x + 2.0, 3.0) / 2.0;
        case  5: return 1.0 - std::cos(x * PI / 2.0);
        case  6: return std::sin(x * PI / 2.0);
        case  7: return -(std::cos(PI * x) - 1.0) / 2.0;
        case  8: return x * x;
        case  9: return 1.0 - (1.0 - x) * (1.0 - x);
        case 10: return x < 0.5 ? 2.0 * x * x : 1.0 - std::pow(-2.0 * x + 2.0, 2.0) / 2.0;
        case 11: return x * x * x * x;
        case 12: return 1.0 - std::pow(1.0 - x, 4.0);
        case 13: return x < 0.5 ? 8.0 * std::pow(x, 4.0) : 1.0 - std::pow(-2.0 * x + 2.0, 4.0) / 2.0;
        case 14: return std::pow(x, 5.0);
        case 15: return 1.0 - std::pow(1.0 - x, 5.0);
        case 16: return x < 0.5 ? 16.0 * std::pow(x, 5.0) : 1.0 - std::pow(-2.0 * x + 2.0, 5.0) / 2.0;
        case 17: return x <= 0.0 ? 0.0 : std::pow(2.0, 10.0 * x - 10.0);
        case 18: return x >= 1.0 ? 1.0 : 1.0 - std::pow(2.0, -10.0 * x);
        case 19:
            if(x <= 0.0) return 0.0;
            if(x >= 1.0) return 1.0;
            return x < 0.5 ? std::pow(2.0, 20.0 * x - 10.0) / 2.0 : (2.0 - std::pow(2.0, -20.0 * x + 10.0)) / 2.0;
        case 20: return 1.0 - std::sqrt(std::max(0.0, 1.0 - x * x));
        case 21: return std::sqrt(std::max(0.0, 1.0 - (x - 1.0) * (x - 1.0)));
        case 22: return x < 0.5 ? (1.0 - std::sqrt(std::max(0.0, 1.0 - 4.0 * x * x))) / 2.0
                                : (std::sqrt(std::max(0.0, 1.0 - std::pow(-2.0 * x + 2.0, 2.0))) + 1.0) / 2.0;
        case 23: return c3 * x * x * x - c1 * x * x;
        case 24: return 1.0 + c3 * std::pow(x - 1.0, 3.0) + c1 * std::pow(x - 1.0, 2.0);
        case 25: return x < 0.5 ? (std::pow(2.0 * x, 2.0) * ((c2 + 1.0) * 2.0 * x - c2)) / 2.0
                                : (std::pow(2.0 * x - 2.0, 2.0) * ((c2 + 1.0) * (x * 2.0 - 2.0) + c2) + 2.0) / 2.0;
        case 26:
            if(x <= 0.0) return 0.0;
            if(x >= 1.0) return 1.0;
            return -std::pow(2.0, 10.0 * x - 10.0) * std::sin((x * 10.0 - 10.75) * c4);
        case 27:
            if(x <= 0.0) return 0.0;
            if(x >= 1.0) return 1.0;
            return std::pow(2.0, -10.0 * x) * std::sin((x * 10.0 - 0.75) * c4) + 1.0;
        case 28:
            if(x <= 0.0) return 0.0;
            if(x >= 1.0) return 1.0;
            return x < 0.5 ? -(std::pow(2.0, 20.0 * x - 10.0) * std::sin((20.0 * x - 11.125) * c5)) / 2.0
                           : (std::pow(2.0, -20.0 * x + 10.0) * std::sin((20.0 * x - 11.125) * c5)) / 2.0 + 1.0;
        case 29: return 1.0 - bounceOut(1.0 - x);
        case 30: return bounceOut(x);
        case 31: return x < 0.5 ? (1.0 - bounceOut(1.0 - 2.0 * x)) / 2.0 : (1.0 + bounceOut(2.0 * x - 1.0)) / 2.0;
        default: return 1.0;
    }
}

// ----- 4〜31 の積分の表（最初に使ったときに 1 回だけ作る）-----
inline constexpr int EASE_LUT_N = 512;
inline const std::array<double, EASE_LUT_N + 1>& presetLut(int id){
    static std::array<std::array<double, EASE_LUT_N + 1>, EASE_PRESET_MAX + 1> tables{};
    static std::array<bool, EASE_PRESET_MAX + 1> made{};
    auto& t = tables[id];
    if(!made[id]){
        t[0] = 0.0;
        const double h = 1.0 / EASE_LUT_N;
        for(int k = 0; k < EASE_LUT_N; k++){
            // シンプソンの公式で 1 マスぶんを足す
            const double a = k * h, m = a + h * 0.5, b = a + h;
            t[k + 1] = t[k] + h / 6.0 * (preset(id, a) + 4.0 * preset(id, m) + preset(id, b));
        }
        made[id] = true;
    }
    return t;
}

// ----- 自分で作った曲線 -----
// 点 k のなめらかな傾き（両どなりを結んだ線の傾き。はしは 1 つとなりへの傾き）
inline double smoothSlope(const std::vector<EasePoint>& p, size_t k){
    const size_t n = p.size();
    const size_t a = (k == 0) ? 0 : k - 1;
    const size_t b = (k + 1 >= n) ? n - 1 : k + 1;
    const double dx = p[b].x - p[a].x;
    return dx > 1e-9 ? (p[b].y - p[a].y) / dx : 0.0;
}
// 区間 i（点 i 〜 点 i+1）の両はしの傾き
inline void segSlopes(const std::vector<EasePoint>& p, size_t i, double& m0, double& m1){
    const double w = p[i + 1].x - p[i].x;
    const double sec = w > 1e-9 ? (p[i + 1].y - p[i].y) / w : 0.0;
    m0 = p[i].corner     ? sec : smoothSlope(p, i);
    m1 = p[i + 1].corner ? sec : smoothSlope(p, i + 1);
}
inline double hermite(double y0, double y1, double m0, double m1, double w, double t){
    const double t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * y0 + (t3 - 2 * t2 + t) * w * m0 + (-2 * t3 + 3 * t2) * y1 + (t3 - t2) * w * m1;
}
// ∫₀ᵗ hermite dt'（× 区間の幅 w で x の積分になる）
inline double hermiteInt(double y0, double y1, double m0, double m1, double w, double t){
    const double t2 = t * t, t3 = t2 * t, t4 = t3 * t;
    const double H00 = t - t3 + t4 * 0.5;
    const double H10 = t2 * 0.5 - t3 * 2.0 / 3.0 + t4 * 0.25;
    const double H01 = t3 - t4 * 0.5;
    const double H11 = t4 * 0.25 - t3 / 3.0;
    return y0 * H00 + w * m0 * H10 + y1 * H01 + w * m1 * H11;
}

inline double curveValue(const EaseCurve& c, double x){
    const auto& p = c.pts;
    if(p.size() < 2) return std::clamp(x, 0.0, 1.0);
    x = std::clamp(x, 0.0, 1.0);
    for(size_t i = 0; i + 1 < p.size(); i++){
        const double w = p[i + 1].x - p[i].x;
        if(x > p[i + 1].x && i + 2 < p.size()) continue;
        if(w <= 1e-9) continue;   // 同じ x の 2 点（段）：次の区間へ
        double m0, m1;
        segSlopes(p, i, m0, m1);
        return hermite(p[i].y, p[i + 1].y, m0, m1, w, std::clamp((x - p[i].x) / w, 0.0, 1.0));
    }
    return p.back().y;
}

inline double curveIntegral(const EaseCurve& c, double x){
    const auto& p = c.pts;
    if(p.size() < 2){ x = std::clamp(x, 0.0, 1.0); return x * x * 0.5; }
    x = std::clamp(x, 0.0, 1.0);
    double sum = 0.0;
    for(size_t i = 0; i + 1 < p.size(); i++){
        const double w = p[i + 1].x - p[i].x;
        if(w <= 1e-9) continue;
        if(x <= p[i].x) break;
        double m0, m1;
        segSlopes(p, i, m0, m1);
        const double t = std::clamp((x - p[i].x) / w, 0.0, 1.0);
        sum += w * hermiteInt(p[i].y, p[i + 1].y, m0, m1, w, t);
        if(x <= p[i + 1].x) break;
    }
    return sum;
}

// ----- まとめ：番号（＋ 自分で作った曲線）から値・積分 -----
// 使えるイージングか（使えないものは「すぐ切り替え」になる）
inline bool usable(int easing, const EaseCurve* curve){
    if(easing >= 1 && easing <= EASE_PRESET_MAX) return true;
    return easing == EASE_CUSTOM && curve && curve->pts.size() >= 2;
}

// 進み u（0〜1）でのイージングの値
inline double value(int easing, const EaseCurve* curve, double u){
    u = std::clamp(u, 0.0, 1.0);
    if(easing == EASE_CUSTOM) return curve ? curveValue(*curve, u) : u;
    if(easing >= 1 && easing <= EASE_PRESET_MAX) return preset(easing, u);
    return 1.0;
}

// ∫₀ᵘ value dτ
inline double integral(int easing, const EaseCurve* curve, double u){
    u = std::clamp(u, 0.0, 1.0);
    switch(easing){
        case 1: return u * u * 0.5;
        case 2: return u - (1.0 - std::pow(1.0 - u, 4.0)) * 0.25;
        case 3: return u * u * u * u * 0.25;
        default: break;
    }
    if(easing == EASE_CUSTOM) return curve ? curveIntegral(*curve, u) : u * u * 0.5;
    if(easing >= 4 && easing <= EASE_PRESET_MAX){
        const auto& t = presetLut(easing);
        const double f = u * EASE_LUT_N;
        const int k = std::clamp(static_cast<int>(f), 0, EASE_LUT_N - 1);
        const double uk = static_cast<double>(k) / EASE_LUT_N;
        return t[k] + (u - uk) * (preset(easing, uk) + preset(easing, u)) * 0.5;
    }
    return u;
}

// ----- 曲線の整え方・JSON -----
// x の順に並べ、x を 0〜1 に収め、最初 (0, 0)・最後 (1, 1) を必ず入れる
inline void normalize(EaseCurve& c){
    for(auto& p : c.pts){ p.x = std::clamp(p.x, 0.0, 1.0); if(!std::isfinite(p.y)) p.y = 0.0; }
    std::stable_sort(c.pts.begin(), c.pts.end(), [](const EasePoint& a, const EasePoint& b){ return a.x < b.x; });
    if(c.pts.empty() || c.pts.front().x > 1e-9) c.pts.insert(c.pts.begin(), EasePoint{0.0, 0.0, false});
    if(c.pts.back().x < 1.0 - 1e-9) c.pts.push_back(EasePoint{1.0, 1.0, false});
    c.pts.front().x = 0.0; c.pts.front().y = 0.0;
    c.pts.back().x  = 1.0; c.pts.back().y  = 1.0;
}

// [[x, y, 角なら 1], ...]
inline nlohmann::json toJson(const EaseCurve& c){
    nlohmann::json a = nlohmann::json::array();
    for(const auto& p : c.pts){
        nlohmann::json q = nlohmann::json::array();
        q.push_back(std::round(p.x * 1e6) / 1e6);
        q.push_back(std::round(p.y * 1e6) / 1e6);
        q.push_back(p.corner ? 1 : 0);
        a.push_back(q);
    }
    return a;
}
inline bool fromJson(const nlohmann::json& a, EaseCurve& out){
    out.pts.clear();
    if(!a.is_array()) return false;
    for(const auto& q : a){
        if(!q.is_array() || q.size() < 2 || !q[0].is_number() || !q[1].is_number()) continue;
        EasePoint p;
        p.x = q[0].get<double>();
        p.y = q[1].get<double>();
        p.corner = (q.size() >= 3 && q[2].is_number() && q[2].get<int>() != 0);
        out.pts.push_back(p);
    }
    normalize(out);
    return out.pts.size() >= 2;
}

// 譜面のイベント 1 つ（item）から、自分で作った曲線を読む（easing が 100 でなければ nullptr）
inline std::shared_ptr<const EaseCurve> curveOf(const nlohmann::json& item, int easing){
    if(easing != EASE_CUSTOM || !item.contains("easeCurve")) return nullptr;
    auto c = std::make_shared<EaseCurve>();
    if(!fromJson(item.at("easeCurve"), *c)) return nullptr;
    return c;
}

// プリセットを点の並びに直す（エディタで「この形から作る」）
inline EaseCurve presetToCurve(int id){
    EaseCurve c;
    if(id == 1 || id < 1 || id > EASE_PRESET_MAX){
        c.pts = {{0.0, 0.0, true}, {1.0, 1.0, true}};
        return c;
    }
    const bool wavy = (id >= 26);   // Elastic・Bounce は細かく
    const int n = wavy ? 24 : 8;
    c.pts.push_back({0.0, 0.0, false});
    for(int k = 1; k < n; k++){
        const double x = static_cast<double>(k) / n;
        c.pts.push_back({x, preset(id, x), false});
    }
    c.pts.push_back({1.0, 1.0, false});
    return c;
}

}   // namespace speedease