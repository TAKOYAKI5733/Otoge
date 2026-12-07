#pragma once

// =====================================================================
//  ClearFx.h — フルコンボ・ALL PERFECT・S-ALL PERFECT で曲を終えたときの演出  src/Play/ClearFx.h
//
//  ■ 流れ（start してからの時間。PlayScene.cpp が、最後のノーツの判定が決まった瞬間に start する）
//    1. 出現（0 〜 CFX_APPEAR_MS）：すけて見える立方体と、それより大きな白い四角の枠が、グリッチで現れる
//         色：フルコンボ = 青、ALL PERFECT・S-ALL PERFECT = 黄色
//    2. 回転：出てすぐ一瞬だけ高速で回り、慣性でだんだん止まっていく（回った角度 = A × (1 − e^(−t/τ))）。
//         止まりきらず、文字が出ている間もゆっくり少しだけ回り続ける（＋ CFX_SLOW_SPIN × t）
//         立方体は 3D（縦と横の軸）で、枠は画面の上で、逆の向きに回る
//    3. 文字（CFX_TEXT_START から）："FULL COMBO" / "ALL PERFECT" の 1 文字ずつが、順番にグリッチで現れる
//    4. S-ALL PERFECT だけ：文字が出終わったら、一番奥（枠・立方体・文字より奥）に大きな「S」がグリッチで現れる。
//         その後、S・立方体・文字の色が、S-PERFECT の色（上が黄色・下が水色）へグリッチで切り替わる
//         （切り替わりの途中は、もとの色と行き来し、帯がよくずれる）。S はその後も、ときどきグリッチ
//    5. 消滅（CFX_EXIT_MS）：真ん中に白い線（白い枠より少し長いだけ）が走って一刀両断し、上半分は左へ・下半分は右へ、
//         はじめ速く・だんだんゆっくり（急 → 緩）離れていく。離れていく間に、だんだんノイズが強くなって消える
//         （横の細い帯が、ばらばらに抜け落ちる・左右に飛ぶ・色がずれる、ノイズの横線が走る、全体が薄くなる）
//
//  ■ 見た目：立方体は面がすけていて（奥の面もうっすら見える）、辺が明るい。
//    全体をブラウン管に通したように貼る（赤・青のにじみ、走査線、明るさのゆらぎ、ときどき帯がずれるグリッチ：drawCrt）
//
//  ■ 描き方：全部を透明な絵（layer_）に描いてから、その絵を切って貼る（出現 = グリッチ、ふだん = ブラウン管、消滅 = つぶす）
//    （透明な絵に半透明の物を重ねると、色が「透明度を掛けた値」で入る（premultiplied）ので、その前提の混ぜ方で貼る）
// =====================================================================

#include "GameCommon.h"
#include "Play/type.h"          // renderGradientText（S-PERFECT の色の文字）・JUDGE_COLOR_PERFECT / GOOD
#include "Play/GlitchLayer.h"   // drawGlitchTexture（出現のグリッチ）
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

enum class ClearKind{ None, FullCombo, AllPerfect, SAllPerfect };

// ----- 時間(ms) -----
inline constexpr double CFX_APPEAR_MS      = 320.0;    // 立方体と枠がグリッチで現れる
inline constexpr double CFX_SPIN_TAU_MS    = 380.0;    // 高速回転が慣性で止まっていく速さ（小さいほど早く止まる）
inline constexpr double CFX_TEXT_START     = 1150.0;   // 1 文字目が現れ始める
inline constexpr double CFX_LETTER_GAP_MS  = 70.0;     // 文字と文字の間
inline constexpr double CFX_LETTER_MS      = 200.0;    // 1 文字がグリッチで現れきるまで
inline constexpr double CFX_HOLD_MS        = 1100.0;   // 文字が出終わってから消え始めるまで（S-ALL PERFECT は S の分だけ長い）
inline constexpr double CFX_S_DELAY_MS     = 150.0;    // 文字が出終わってから S が現れ始めるまで
inline constexpr double CFX_S_APPEAR_MS    = 360.0;    // S がグリッチで現れる
inline constexpr double CFX_S_COLOR_MS     = 450.0;    // S の色が白から S-PERFECT の色へ切り替わっていく
inline constexpr double CFX_S_EXTRA_MS     = 900.0;    // S-ALL PERFECT のとき、消え始めるまでを延ばす分
inline constexpr double CFX_EXIT_MS        = 620.0;    // 一刀両断して、離れながらノイズで消える
inline constexpr float  CFX_SLASH_SLIDE    = 300.0f;   // 消滅で、上半分・下半分が左右に離れる量(px)
inline constexpr int    CFX_SLASH_BANDS    = 26;       // 消滅で、上下それぞれを切る横の帯の数（多いほど細かいノイズ）

// ----- 形 -----
inline constexpr float  CFX_CX             = SCREEN_W * 0.5f;   // 立方体の真ん中
inline constexpr float  CFX_CY             = 470.0f;
inline constexpr float  CFX_CUBE           = 230.0f;   // 立方体の 1 辺
inline constexpr float  CFX_FRAME          = 400.0f;   // 白い四角の枠の 1 辺
inline constexpr float  CFX_SLASH_LEN      = CFX_FRAME * 1.5f;   // 消滅の切る線の長さ(px)。白い枠（回ると対角線で最大 1.41 倍）より少し長いだけ
inline constexpr float  CFX_FRAME_THICK    = 5.0f;
inline constexpr float  CFX_TEXT_Y         = 790.0f;   // 文字の縦の真ん中
inline constexpr int    CFX_TEXT_SIZE      = 110;      // 文字の大きさ(pt)
inline constexpr int    CFX_S_SIZE         = 600;      // S の大きさ(pt)。高さ 720px くらい（立方体と文字の両方にかかる）
inline constexpr float  CFX_SPIN_TURNS     = 3.0f;     // 高速回転で回る量（回転）
inline constexpr float  CFX_SLOW_SPIN      = 0.35f;    // 止まった後もゆっくり回る速さ(ラジアン/秒)
inline constexpr Uint8  CFX_DIM_ALPHA      = 140;      // 後ろを暗くする濃さ
inline constexpr Uint8  CFX_FACE_ALPHA     = 105;      // 立方体の手前の面の濃さ（すけて見える）
inline constexpr Uint8  CFX_BACK_ALPHA     = 45;       // 立方体の奥の面の濃さ
inline constexpr Uint8  CFX_S_ALPHA        = 150;      // S の濃さ（一番奥にあると分かるように、少し暗く）
inline constexpr int    CFX_LINE_GAP       = 4;        // 走査線の間隔(px)。後ろの 2 行が薄い線（1px の帯はソフトウェアの描画で崩れるので 2 行）
inline constexpr float  CFX_LINE_DIM       = 0.5f;     // 走査線の行の濃さ

inline constexpr SDL_Color CFX_BLUE   = { 60, 150, 255, 255};   // フルコンボ
inline constexpr SDL_Color CFX_YELLOW = {255, 215,   0, 255};   // ALL PERFECT・S-ALL PERFECT

class ClearFx{
public:
    // 演出を始める（nowMs：PlayScene の時計 globalMs）
    void start(SDL_Renderer* r, ClearKind kind, double nowMs){
        destroy();
        kind_ = kind;
        startMs_ = nowMs;
        if(kind_ == ClearKind::None) return;
        color_ = (kind_ == ClearKind::FullCombo) ? CFX_BLUE : CFX_YELLOW;
        const char* text = (kind_ == ClearKind::FullCombo) ? "FULL COMBO" : "ALL PERFECT";

        // 文字：1 文字ずつの白い絵（色は貼るときに付ける）
        if(TTF_Font* f = TTF_OpenFont("fonts/prac.ttf", CFX_TEXT_SIZE)){
            for(const char* p = text; *p; ++p){
                Letter L;
                const char s[2] = {*p, '\0'};
                if(*p != ' '){
                    if(SDL_Surface* sf = TTF_RenderUTF8_Blended(f, s, SDL_Color{255, 255, 255, 255})){
                        L.tex = SDL_CreateTextureFromSurface(r, sf);
                        L.w = sf->w;
                        L.h = sf->h;
                        SDL_FreeSurface(sf);
                    }
                }
                else{
                    int w = 0, h = 0;
                    TTF_SizeUTF8(f, " ", &w, &h);
                    L.w = w;
                    L.h = h;
                }
                letters_.push_back(L);
            }
            TTF_CloseFont(f);
        }
        // S（S-ALL PERFECT だけ）：白と、S-PERFECT の色（上が黄色・下が水色）の 2 枚
        if(kind_ == ClearKind::SAllPerfect){
            if(TTF_Font* f = TTF_OpenFont("fonts/prac.ttf", CFX_S_SIZE)){
                if(SDL_Surface* sf = TTF_RenderUTF8_Blended(f, "S", SDL_Color{255, 255, 255, 255})){
                    sWhite_ = SDL_CreateTextureFromSurface(r, sf);
                    sW_ = sf->w;
                    sH_ = sf->h;
                    SDL_FreeSurface(sf);
                }
                if(SDL_Surface* sf = renderGradientText(f, "S", JUDGE_COLOR_PERFECT, JUDGE_COLOR_GOOD)){
                    sGrad_ = SDL_CreateTextureFromSurface(r, sf);
                    SDL_FreeSurface(sf);
                }
                TTF_CloseFont(f);
            }
        }
        layer_  = makeLayer(r);
        sLayer_ = (kind_ == ClearKind::SAllPerfect) ? makeLayer(r) : nullptr;
    }

    bool active() const { return kind_ != ClearKind::None; }

    // 始めてから消え終わるまでの長さ
    double totalMs() const { return exitStartMs() + CFX_EXIT_MS; }

    void destroy(){
        for(Letter& L : letters_) if(L.tex) SDL_DestroyTexture(L.tex);
        letters_.clear();
        for(SDL_Texture** t : {&sWhite_, &sGrad_, &layer_, &sLayer_}){
            if(*t){ SDL_DestroyTexture(*t); *t = nullptr; }
        }
        kind_ = ClearKind::None;
    }
    ~ClearFx(){ destroy(); }

    // 毎フレーム、画面の一番手前のあたりに描く
    void draw(SDL_Renderer* r, double nowMs){
        if(kind_ == ClearKind::None) return;
        const double t = nowMs - startMs_;
        if(t < 0.0 || t >= totalMs()) return;
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

        // 後ろを暗くする（出るときに濃くなり、消えるときに薄くなる）
        const double exitT = (t - exitStartMs()) / CFX_EXIT_MS;
        const double dim = std::min(std::clamp(t / CFX_APPEAR_MS, 0.0, 1.0), 1.0 - std::clamp(exitT, 0.0, 1.0));
        SDL_SetRenderDrawColor(r, 0, 0, 0, static_cast<Uint8>(CFX_DIM_ALPHA * dim));
        const SDL_Rect full = {0, 0, SCREEN_W, SCREEN_H};
        SDL_RenderFillRect(r, &full);

        if(!layer_){
            drawContent(r, t, true);   // 透明な絵が作れない環境：切らずにそのまま
            return;
        }

        // S が現れる途中：S だけ別の絵に描いて、グリッチで貼る（文字・立方体より奥）
        const bool sAppearing = (kind_ == ClearKind::SAllPerfect) && sLayer_ && t >= sStartMs() && t < sStartMs() + CFX_S_APPEAR_MS;
        if(sAppearing){
            SDL_Texture* prev = beginLayer(r, sLayer_);
            drawS(r, t);
            SDL_SetRenderTarget(r, prev);
            const SDL_Rect area = sRect();
            drawGlitchTexture(r, sLayer_, area, (t - sStartMs()) / CFX_S_APPEAR_MS, 14, 70.0f, 12.0f);
        }

        SDL_Texture* prev = beginLayer(r, layer_);
        drawContent(r, t, !sAppearing);
        SDL_SetRenderTarget(r, prev);

        if(t < CFX_APPEAR_MS){
            // 出現：横の帯に切って、ばらばらに現れる（グリッチ）
            const SDL_Rect area = {static_cast<int>(CFX_CX - CFX_FRAME), static_cast<int>(CFX_CY - CFX_FRAME),
                                   static_cast<int>(CFX_FRAME * 2.0f), static_cast<int>(CFX_FRAME * 2.0f)};
            drawGlitchTexture(r, layer_, area, t / CFX_APPEAR_MS, 18, 60.0f, 10.0f);
        }
        else if(exitT >= 0.0){
            drawSlash(r, std::clamp(exitT, 0.0, 1.0));
        }
        else{
            drawCrt(r, colorSwitching(t));
        }
        SDL_RenderSetClipRect(r, nullptr);
    }

private:
    struct Letter{ SDL_Texture* tex = nullptr; int w = 0, h = 0; };
    ClearKind kind_ = ClearKind::None;
    double startMs_ = 0.0;
    SDL_Color color_ = CFX_YELLOW;
    std::vector<Letter> letters_;
    SDL_Texture* sWhite_ = nullptr;
    SDL_Texture* sGrad_ = nullptr;
    int sW_ = 0, sH_ = 0;
    SDL_Texture* layer_ = nullptr;
    SDL_Texture* sLayer_ = nullptr;

    static double hash01(uint32_t x){
        x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
        return (x & 0xFFFFFF) / static_cast<double>(0x1000000);
    }
    static SDL_BlendMode premultiplied(){
        static const SDL_BlendMode m = SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
            SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
        return m;
    }
    static SDL_Texture* makeLayer(SDL_Renderer* r){
        SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, SCREEN_W, SCREEN_H);
        if(t && SDL_SetTextureBlendMode(t, premultiplied()) != 0) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        return t;
    }
    static SDL_Texture* beginLayer(SDL_Renderer* r, SDL_Texture* layer){
        SDL_Texture* prev = SDL_GetRenderTarget(r);
        SDL_SetRenderTarget(r, layer);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
        SDL_RenderClear(r);
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        return prev;
    }

    double textEndMs() const {
        const int n = static_cast<int>(letters_.size());
        return CFX_TEXT_START + std::max(0, n - 1) * CFX_LETTER_GAP_MS + CFX_LETTER_MS;
    }
    double sStartMs() const { return textEndMs() + CFX_S_DELAY_MS; }
    double exitStartMs() const {
        return textEndMs() + CFX_HOLD_MS + (kind_ == ClearKind::SAllPerfect ? CFX_S_EXTRA_MS : 0.0);
    }
    SDL_Rect sRect() const {
        return SDL_Rect{static_cast<int>(CFX_CX - sW_ * 0.5f), static_cast<int>((CFX_CY + CFX_TEXT_Y) * 0.5f - sH_ * 0.5f), sW_, sH_};
    }

    // 回った角度：一瞬の高速回転が慣性で止まっていき、その後もゆっくり回る
    static float spinAngle(double t){
        if(t <= 0.0) return 0.0f;
        const double fast = CFX_SPIN_TURNS * 6.2831853 * (1.0 - std::exp(-t / CFX_SPIN_TAU_MS));
        return static_cast<float>(fast + CFX_SLOW_SPIN * t / 1000.0);
    }

    // S-ALL PERFECT で、S・立方体・文字の色が S-PERFECT の色へ切り替わっていく進み具合（0 → 1）
    double colorT(double t) const{
        if(kind_ != ClearKind::SAllPerfect) return 0.0;
        return (t - (sStartMs() + CFX_S_APPEAR_MS)) / CFX_S_COLOR_MS;
    }
    bool colorSwitching(double t) const{ const double c = colorT(t); return c > 0.0 && c < 1.0; }
    // 今 S-PERFECT の色か（切り替わりの途中は、45ms ごとに、進み具合の確率で行き来する。S・立方体・文字で同じ）
    bool gradAt(double t) const{
        const double c = colorT(t);
        if(c <= 0.0) return false;
        if(c >= 1.0) return true;
        return hash01((SDL_GetTicks() / 45u) * 2654435761u + 77u) < c;
    }
    // S-PERFECT の色：v = 形の上の端からの割合（上 30% が黄色、下 30% が水色、間はなめらか。S-PERFECT の文字と同じ）
    static SDL_Color gradColor(float v){
        const SDL_Color a = JUDGE_COLOR_PERFECT, b = JUDGE_COLOR_GOOD;
        const float k = std::clamp((v - 0.3f) / 0.4f, 0.0f, 1.0f);
        return SDL_Color{static_cast<Uint8>(a.r + (b.r - a.r) * k), static_cast<Uint8>(a.g + (b.g - a.g) * k),
                         static_cast<Uint8>(a.b + (b.b - a.b) * k), 255};
    }

    // 太さのある線（傾きの変換は使わない）
    static void line(SDL_Renderer* r, float x1, float y1, float x2, float y2, float th, SDL_Color c){
        const float dx = x2 - x1, dy = y2 - y1, len = std::sqrt(dx * dx + dy * dy);
        if(len < 0.5f) return;
        const float nx = -dy / len * th * 0.5f, ny = dx / len * th * 0.5f;
        const SDL_Vertex v[4] = {{{x1 + nx, y1 + ny}, c, {0, 0}}, {{x2 + nx, y2 + ny}, c, {0, 0}},
                                 {{x2 - nx, y2 - ny}, c, {0, 0}}, {{x1 - nx, y1 - ny}, c, {0, 0}}};
        const int idx[6] = {0, 1, 2, 0, 2, 3};
        SDL_RenderGeometry(r, nullptr, v, 4, idx, 6);
    }

    // すけて見える立方体：6 つの面を奥から順に塗る（奥の面はうすく、手前の面は少し濃く。光の当たり方で明るさを変える）。
    //   辺は、奥の辺はうすく、手前の辺ははっきり明るく
    //   grad：S-PERFECT の色（角ごとに、その高さの色を付ける → 面の中はなめらかにつながる）
    void drawSolidCube(SDL_Renderer* r, float cx, float cy, float size, float ax, float ay, bool grad) const{
        const float h = size * 0.5f;
        const float cxs = std::cos(ax), sxs = std::sin(ax), cys = std::cos(ay), sys = std::sin(ay);
        auto rot = [&](float x, float y, float z, float& ox, float& oy, float& oz){
            const float y1 = y * cxs - z * sxs, z1 = y * sxs + z * cxs;   // X 軸
            ox = x * cys + z1 * sys; oy = y1; oz = -x * sys + z1 * cys;    // Y 軸
        };
        float px[8], py[8], pz[8];
        for(int i = 0; i < 8; i++){
            float X, Y, Z;
            rot((i & 1) ? h : -h, (i & 2) ? h : -h, (i & 4) ? h : -h, X, Y, Z);
            const float persp = 900.0f / (900.0f + Z);   // 少しだけ遠近
            px[i] = cx + X * persp;
            py[i] = cy + Y * persp;
            pz[i] = Z;
        }
        static constexpr int FACE[6][4] = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};
        const float L[3] = {-0.45f, -0.70f, -0.55f};
        const float Ln = 1.0f / std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
        // 面の奥行き（4 つの角の z の平均）で、奥から順に並べる
        int order[6] = {0, 1, 2, 3, 4, 5};
        float depth[6];
        for(int f = 0; f < 6; f++) depth[f] = pz[FACE[f][0]] + pz[FACE[f][1]] + pz[FACE[f][2]] + pz[FACE[f][3]];
        std::sort(order, order + 6, [&](int a, int b){ return depth[a] > depth[b]; });
        for(int oi = 0; oi < 6; oi++){
            const int f = order[oi];
            const int axis = f / 2;
            const float sgn = (f % 2) ? 1.0f : -1.0f;
            float n[3];
            rot(axis == 0 ? sgn : 0.0f, axis == 1 ? sgn : 0.0f, axis == 2 ? sgn : 0.0f, n[0], n[1], n[2]);
            const bool front = n[2] < -0.02f;
            const float lit = std::max(0.0f, (n[0] * L[0] + n[1] * L[1] + n[2] * L[2]) * Ln);
            const float k = front ? 0.55f + 0.7f * lit : 0.45f;
            const Uint8 fa = front ? CFX_FACE_ALPHA : CFX_BACK_ALPHA;
            const float top = cy - size * 0.9f, span = size * 1.8f;   // S-PERFECT の色の上の端・高さ（立方体がどう回っても入る範囲）
            SDL_Vertex v[4];
            for(int q = 0; q < 4; q++){
                const int vi = FACE[f][q];
                const SDL_Color base = grad ? gradColor((py[vi] - top) / span) : color_;
                const SDL_Color c = {static_cast<Uint8>(std::min(255.0f, base.r * k)), static_cast<Uint8>(std::min(255.0f, base.g * k)),
                                     static_cast<Uint8>(std::min(255.0f, base.b * k)), fa};
                v[q] = {{px[vi], py[vi]}, c, {0, 0}};
            }
            const int idx[6] = {0, 1, 2, 0, 2, 3};
            SDL_RenderGeometry(r, nullptr, v, 4, idx, 6);
            const SDL_Color ec = front ? SDL_Color{255, 255, 255, 230}
                                       : SDL_Color{static_cast<Uint8>((color_.r + 255) / 2), static_cast<Uint8>((color_.g + 255) / 2),
                                                   static_cast<Uint8>((color_.b + 255) / 2), 90};
            for(int q = 0; q < 4; q++){
                const int a = FACE[f][q], b = FACE[f][(q + 1) % 4];
                line(r, px[a], py[a], px[b], py[b], front ? 3.0f : 2.0f, ec);
            }
        }
    }

    // 画面の上で回った正方形の枠
    static void drawSquareFrame(SDL_Renderer* r, float cx, float cy, float size, float angle, float th, SDL_Color c){
        const float hs = size * 0.5f, cs = std::cos(angle), sn = std::sin(angle);
        const float lx[4] = {-hs, hs, hs, -hs}, ly[4] = {-hs, -hs, hs, hs};
        float x[4], y[4];
        for(int k = 0; k < 4; k++){ x[k] = cx + lx[k] * cs - ly[k] * sn; y[k] = cy + lx[k] * sn + ly[k] * cs; }
        for(int k = 0; k < 4; k++){
            const int n = (k + 1) % 4;
            // 角が欠けないように、線を太さの半分だけ延ばす
            const float dx = x[n] - x[k], dy = y[n] - y[k], len = std::sqrt(dx * dx + dy * dy);
            const float ex = dx / len * th * 0.5f, ey = dy / len * th * 0.5f;
            line(r, x[k] - ex, y[k] - ey, x[n] + ex, y[n] + ey, th, c);
        }
    }

    // S（白 → S-PERFECT の色へ、グリッチで切り替わる。その後も、ときどき帯がずれる）
    void drawS(SDL_Renderer* r, double t) const{
        if(!sWhite_) return;
        const Uint32 ticks = SDL_GetTicks();
        const bool grad = gradAt(t);                 // 切り替わりの途中は、立方体・文字と一緒に行き来する
        SDL_Texture* tex = (grad && sGrad_) ? sGrad_ : sWhite_;
        const bool switching = colorSwitching(t);
        const SDL_Rect d = sRect();
        const Uint8 a = CFX_S_ALPHA;

        // いつもの見た目：帯ごと（ときどき帯がずれる。切り替わりの途中は、よくずれる）
        const uint32_t gslot = ticks / 80u;
        const bool glitch = switching || hash01(gslot * 40503u + 13u) < 0.08;
        const int bands = 10;
        for(int b = 0; b < bands; b++){
            const int y0 = sH_ * b / bands, y1 = sH_ * (b + 1) / bands;
            int dx = 0;
            if(glitch && hash01(gslot * 977u + b * 131u) < 0.35) dx = static_cast<int>((hash01(gslot * 31u + b * 7u) * 2.0 - 1.0) * 40.0);
            const SDL_Rect src = {0, y0, sW_, y1 - y0};
            if(glitch && dx != 0){
                SDL_SetTextureAlphaMod(tex, 90);
                SDL_SetTextureColorMod(tex, 255, 60, 90);
                SDL_Rect dr = {d.x + dx - 8, d.y + y0, sW_, y1 - y0};
                SDL_RenderCopy(r, tex, &src, &dr);
                SDL_SetTextureColorMod(tex, 60, 170, 255);
                dr.x = d.x + dx + 8;
                SDL_RenderCopy(r, tex, &src, &dr);
            }
            SDL_SetTextureColorMod(tex, 255, 255, 255);
            SDL_SetTextureAlphaMod(tex, a);
            const SDL_Rect dst = {d.x + dx, d.y + y0, sW_, y1 - y0};
            SDL_RenderCopy(r, tex, &src, &dst);
        }
        SDL_SetTextureAlphaMod(tex, 255);
    }

    // 透明な絵の中身：S（一番奥）→ 白い枠 → 立方体 → 文字（手前）
    void drawContent(SDL_Renderer* r, double t, bool withS) const{
        if(withS && kind_ == ClearKind::SAllPerfect && t >= sStartMs() + CFX_S_APPEAR_MS) drawS(r, t);
        const bool grad = gradAt(t);   // S-ALL PERFECT：立方体・文字も S-PERFECT の色へ

        const float spin = spinAngle(t - CFX_APPEAR_MS * 0.5);
        drawSquareFrame(r, CFX_CX, CFX_CY, CFX_FRAME, 0.785398f - spin * 0.6f, CFX_FRAME_THICK, SDL_Color{255, 255, 255, 235});
        drawSolidCube(r, CFX_CX, CFX_CY, CFX_CUBE, 0.55f + spin * 0.35f, 0.6f + spin, grad);

        // 文字：1 文字ずつ、順番にグリッチで現れる
        float total = 0.0f;
        for(const Letter& L : letters_) total += L.w;
        float x = CFX_CX - total * 0.5f;
        const Uint32 slot = SDL_GetTicks() / 40u;
        for(size_t i = 0; i < letters_.size(); i++){
            const Letter& L = letters_[i];
            const double p = (t - CFX_TEXT_START - i * CFX_LETTER_GAP_MS) / CFX_LETTER_MS;
            if(L.tex && p > 0.0){
                const float s = static_cast<float>(1.0 - std::min(1.0, p));   // ずれの強さ（現れきると 0）
                const int y = static_cast<int>(CFX_TEXT_Y - L.h * 0.5f);
                // 現れきって S-PERFECT の色のときは、細い帯に分けて、帯ごとにその高さの色にする
                const bool gradLetter = grad && p >= 1.0;
                const int slices = gradLetter ? 16 : 4;
                for(int b = 0; b < slices; b++){
                    const uint32_t k = slot * 977u + static_cast<uint32_t>(i) * 7919u + b * 131u;
                    if(p < 1.0 && hash01(k) >= p * 1.2) continue;   // まだ現れていない帯
                    const int y0 = L.h * b / slices, y1 = L.h * (b + 1) / slices;
                    const int dx = static_cast<int>((hash01(k * 3u + 1u) * 2.0 - 1.0) * 30.0 * s);
                    const SDL_Rect src = {0, y0, L.w, y1 - y0};
                    if(s > 0.05f){
                        SDL_SetTextureAlphaMod(L.tex, static_cast<Uint8>(160 * s));
                        SDL_SetTextureColorMod(L.tex, 255, 60, 90);
                        SDL_Rect dr = {static_cast<int>(x) + dx - 6, y + y0, L.w, y1 - y0};
                        SDL_RenderCopy(r, L.tex, &src, &dr);
                        SDL_SetTextureColorMod(L.tex, 60, 170, 255);
                        dr.x = static_cast<int>(x) + dx + 6;
                        SDL_RenderCopy(r, L.tex, &src, &dr);
                    }
                    const SDL_Color lc = gradLetter ? gradColor((y0 + y1) * 0.5f / L.h) : color_;
                    SDL_SetTextureColorMod(L.tex, lc.r, lc.g, lc.b);
                    SDL_SetTextureAlphaMod(L.tex, 255);
                    const SDL_Rect dst = {static_cast<int>(x) + dx, y + y0, L.w, y1 - y0};
                    SDL_RenderCopy(r, L.tex, &src, &dst);
                }
                SDL_SetTextureColorMod(L.tex, 255, 255, 255);
            }
            x += L.w;
        }
    }

    // ふだんの貼り方：ブラウン管を通したように（赤・青のにじみ → 走査線の帯 → ときどき帯がずれる）
    //   busy：色が切り替わっている途中（帯がよくずれる）
    void drawCrt(SDL_Renderer* r, bool busy) const{
        const Uint32 ticks = SDL_GetTicks();
        const float tt = ticks / 1000.0f;
        const float flick = 0.9f + 0.1f * std::sin(tt * 9.0f) * std::sin(tt * 3.1f + 0.7f);
        const uint32_t gk = (ticks / 80u) * 2654435761u + 0xC1EAu;
        const bool glitch = hash01(gk) < (busy ? 0.6 : 0.07);
        const float gh = 12.0f + static_cast<float>(hash01(gk + 1u)) * 40.0f;
        const float gy = CFX_CY - CFX_FRAME * 0.6f + static_cast<float>(hash01(gk + 2u)) * (CFX_TEXT_Y + 60.0f - (CFX_CY - CFX_FRAME * 0.6f));
        const float gs = (hash01(gk + 3u) < 0.5 ? -1.0f : 1.0f) * (8.0f + 14.0f * static_cast<float>(hash01(gk + 4u)));

        // にじみ（足し算で、赤を左・青を右）
        SDL_SetTextureBlendMode(layer_, SDL_BLENDMODE_ADD);
        SDL_SetTextureAlphaMod(layer_, 75);
        SDL_SetTextureColorMod(layer_, 255, 60, 90);
        SDL_FRect d = {-3.0f, 0.0f, static_cast<float>(SCREEN_W), static_cast<float>(SCREEN_H)};
        SDL_RenderCopyF(r, layer_, nullptr, &d);
        SDL_SetTextureColorMod(layer_, 60, 200, 255);
        d.x = 3.0f;
        SDL_RenderCopyF(r, layer_, nullptr, &d);
        SDL_SetTextureColorMod(layer_, 255, 255, 255);

        // 本体：横の帯ごとに貼る（後ろの 2 行は薄い＝走査線。グリッチの帯の中はずらす）。1 回の SDL_RenderGeometry で
        if(SDL_SetTextureBlendMode(layer_, premultiplied()) != 0) SDL_SetTextureBlendMode(layer_, SDL_BLENDMODE_BLEND);
        static std::vector<SDL_Vertex> v;
        static std::vector<int> idx;
        v.clear();
        idx.clear();
        auto band = [&](float y0, float y1, float k){
            if(y1 <= y0) return;
            const float mid = (y0 + y1) * 0.5f;
            const float x0 = (glitch && mid >= gy && mid < gy + gh) ? gs : 0.0f;
            const Uint8 c8 = static_cast<Uint8>(255.0f * k);
            const SDL_Color c = {c8, c8, c8, c8};   // premultiplied：色と透明度を同じだけ下げる
            const float v0 = y0 / SCREEN_H, v1 = y1 / SCREEN_H;
            const int b = static_cast<int>(v.size());
            v.push_back({{x0, y0}, c, {0.0f, v0}});
            v.push_back({{x0 + SCREEN_W, y0}, c, {1.0f, v0}});
            v.push_back({{x0 + SCREEN_W, y1}, c, {1.0f, v1}});
            v.push_back({{x0, y1}, c, {0.0f, v1}});
            const int q[6] = {0, 1, 2, 0, 2, 3};
            for(int i = 0; i < 6; i++) idx.push_back(b + q[i]);
        };
        const int off = static_cast<int>(std::fmod(tt * 6.0, static_cast<double>(CFX_LINE_GAP)));
        for(int y = off - CFX_LINE_GAP; y < SCREEN_H; y += CFX_LINE_GAP){
            const int yl = y + CFX_LINE_GAP - 2;
            band(static_cast<float>(std::max(0, y)), static_cast<float>(std::clamp(yl, 0, SCREEN_H)), flick);
            band(static_cast<float>(std::clamp(yl, 0, SCREEN_H)), static_cast<float>(std::clamp(yl + 2, 0, SCREEN_H)), flick * CFX_LINE_DIM);
        }
        if(!idx.empty()) SDL_RenderGeometry(r, layer_, v.data(), static_cast<int>(v.size()), idx.data(), static_cast<int>(idx.size()));
        SDL_SetTextureAlphaMod(layer_, 255);
    }

    // 消滅：一刀両断して、上半分は左へ・下半分は右へ、急 → 緩で離れていきながら、だんだんノイズが走って消える
    //   q：消滅の進み具合（0 〜 1）
    //   ・離れる量 = CFX_SLASH_SLIDE × easeOut(q)（easeOut(x) = 1 − (1 − x)^3：はじめ速く、だんだんゆっくり）
    //   ・ノイズの強さ = q（だんだん強く）。上下それぞれを CFX_SLASH_BANDS 本の細い帯に切り、30ms ごとに
    //     ノイズの強さの割合の帯が抜け落ち、残りの帯も左右に飛ぶ・赤と青の色ずれが大きくなる。ノイズの横線も走る
    //   ・全体の濃さ = 1 − q^1.6（終わりに向けて薄くなり、消える）
    void drawSlash(SDL_Renderer* r, double q) const{
        auto easeOut = [](double x){ x = std::clamp(x, 0.0, 1.0); return 1.0 - (1.0 - x) * (1.0 - x) * (1.0 - x); };
        const float mid = CFX_CY;                                          // 切る高さ（立方体の真ん中）
        const float slide = static_cast<float>(easeOut(q)) * CFX_SLASH_SLIDE;
        const float noise = static_cast<float>(q);
        const float fadeK = static_cast<float>(1.0 - std::pow(q, 1.6));
        const Uint8 mainA = static_cast<Uint8>(255.0f * fadeK);
        const uint32_t slot = SDL_GetTicks() / 30u;

        for(int part = 0; part < 2; part++){
            const bool top = (part == 0);
            const float s0 = top ? 0.0f : mid, s1 = top ? mid : static_cast<float>(SCREEN_H);
            for(int b = 0; b < CFX_SLASH_BANDS; b++){
                const float a0 = s0 + (s1 - s0) * b / CFX_SLASH_BANDS, a1 = s0 + (s1 - s0) * (b + 1) / CFX_SLASH_BANDS;
                const uint32_t k = slot * 977u + static_cast<uint32_t>(b) * 131u + part * 7919u;
                if(hash01(k) < noise * 0.95) continue;   // 抜け落ちた帯
                float dx = top ? -slide : slide;
                if(hash01(k * 3u + 1u) < 0.25 + 0.5 * noise) dx += static_cast<float>((hash01(k * 7u + 3u) * 2.0 - 1.0) * (8.0 + 110.0 * noise));
                const SDL_Rect src = {0, static_cast<int>(a0), SCREEN_W, std::max(1, static_cast<int>(a1) - static_cast<int>(a0))};
                const SDL_FRect dst = {dx, static_cast<float>(src.y), static_cast<float>(SCREEN_W), static_cast<float>(src.h)};
                // 色ずれ（足し算で、赤を左・青を右。ノイズが強いほど大きく）
                const float split = 3.0f + 18.0f * noise;
                SDL_SetTextureBlendMode(layer_, SDL_BLENDMODE_ADD);
                SDL_SetTextureAlphaMod(layer_, static_cast<Uint8>((60.0f + 120.0f * noise) * fadeK));
                SDL_SetTextureColorMod(layer_, 255, 40, 60);
                SDL_FRect d1 = dst; d1.x -= split;
                SDL_RenderCopyF(r, layer_, &src, &d1);
                SDL_SetTextureColorMod(layer_, 40, 200, 255);
                SDL_FRect d2 = dst; d2.x += split;
                SDL_RenderCopyF(r, layer_, &src, &d2);
                // 本体（premultiplied なので、薄くするときは色も同じだけ下げる）
                if(SDL_SetTextureBlendMode(layer_, premultiplied()) != 0) SDL_SetTextureBlendMode(layer_, SDL_BLENDMODE_BLEND);
                SDL_SetTextureColorMod(layer_, mainA, mainA, mainA);
                SDL_SetTextureAlphaMod(layer_, mainA);
                SDL_RenderCopyF(r, layer_, &src, &dst);
            }
        }
        SDL_SetTextureColorMod(layer_, 255, 255, 255);
        SDL_SetTextureAlphaMod(layer_, 255);
        if(SDL_SetTextureBlendMode(layer_, premultiplied()) != 0) SDL_SetTextureBlendMode(layer_, SDL_BLENDMODE_BLEND);

        // ノイズの横線：立方体と文字のあたりに、だんだん多く・濃く走る（30ms ごとに場所が変わる）
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        const float areaTop = CFX_CY - CFX_FRAME * 0.75f, areaBot = CFX_TEXT_Y + 70.0f;
        const int lines = static_cast<int>(4 + 40 * noise);
        for(int i = 0; i < lines; i++){
            const uint32_t k = slot * 2654435761u + static_cast<uint32_t>(i) * 40503u;
            const float y = areaTop + static_cast<float>(hash01(k)) * (areaBot - areaTop);
            const float w = 60.0f + static_cast<float>(hash01(k + 1u)) * CFX_FRAME * 1.4f;
            const float x = CFX_CX - CFX_FRAME + static_cast<float>(hash01(k + 2u)) * CFX_FRAME * 2.0f - w * 0.5f
                          + ((y < mid) ? -slide : slide);
            const float h = 1.0f + static_cast<float>(hash01(k + 3u)) * 3.0f;
            const bool cyan = hash01(k + 4u) < 0.3;
            SDL_SetRenderDrawColor(r, cyan ? 120 : 230, cyan ? 230 : 230, 255, static_cast<Uint8>((40 + 150 * noise) * fadeK));
            const SDL_FRect nl = {x, y, w, h};
            SDL_RenderFillRectF(r, &nl);
        }

        // 切る線：はじめに左から右へ速く走って光り、だんだん細く薄くなって消える（長さは白い枠より少し長いだけ）
        const float run = static_cast<float>(easeOut(q / 0.10));
        const float lh = 2.0f + 7.0f * static_cast<float>(1.0 - q);
        const Uint8 la = static_cast<Uint8>(255.0 * (1.0 - easeOut(q)));
        if(la > 0){
            const float lx0 = CFX_CX - CFX_SLASH_LEN * 0.5f;
            SDL_SetRenderDrawColor(r, 255, 255, 255, static_cast<Uint8>(la * 0.35f));
            const SDL_FRect glow = {lx0, mid - lh * 2.0f, CFX_SLASH_LEN * run, lh * 4.0f};
            SDL_RenderFillRectF(r, &glow);
            SDL_SetRenderDrawColor(r, 255, 255, 255, la);
            const SDL_FRect ln = {lx0, mid - lh * 0.5f, CFX_SLASH_LEN * run, lh};
            SDL_RenderFillRectF(r, &ln);
        }
    }
};