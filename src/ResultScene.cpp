#include "GameCommon.h"
#include "Play/type.h"          // 判定の色（JUDGE_COLOR_FAIR など）・グラデーションの文字
#include "Play/renderGame.h"    // Cube の描き方（drawCubeMark）・太い線（drawThickLine）
#include "Play/CyberTerrain.h"  // 背景を流れる点と線の地形
#include "Play/OutroStage.h"    // プレイ画面の終わりの演出から受け取る値（地形の流れた距離・Cube の回り方）
#include "HoloWindow.h"         // ウィンドウの見た目（Cube の色のホログラム・走査線・たまにグリッチ）
#include <vector>
#include <string>
#include <map>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

#define SCREEN_W 1920
#define SCREEN_H 1080

// =====================================================================
//  リザルト画面：真ん中の Cube から光の線が枝分かれして、少し透けるホログラムのウィンドウにつながる
//
//  ■ 背景
//    プレイ画面の背景と同じ色の上に、プレイ画面の終わりの演出の続きの地形（90 度に倒した地形・地平線 HORIZON_Y）を
//    ぼかして流し続ける。ぼかし方：画面の 1/4 の大きさの絵に地形を描き、なめらかに引き伸ばして貼る（軽い）。
//    始まりの FADE_MS は、ぼかしていない地形からぼかした地形へ入れ替える（プレイ画面からのつなぎ目が分からないように）
//
//  ■ Cube と線（選曲画面の星座と同じ見た目。Constellation.h の drawStarLine・drawStarCube に合わせてある）
//    Cube はプレイ画面の終わりの演出で止まった所・大きさ（OutroStage.h の CUBE_X・CUBE_FINAL_Y・CUBE_SIZE）で回り続ける。
//    真ん中の Cube から 2 本の線が左右に伸び、ウィンドウの辺につながる（つなぎ目に印は付けない）
//
//  ■ ウィンドウ（HoloWindow.h のホログラム。WINDOW_ALPHA で少し透かして、後ろの地形を少し見せる）
//    左の大きなウィンドウ「RESULT」：上の段に RANK（SSS など）・AUTO や FULL COMBO などの文字・スコア・パーセント表記。
//      下の段は SPACE で切り替える
//        判定（DETAIL）：S-PERFECT / PERFECT・GOOD・FAIR（FAST / LATE の内訳）/ MISS / FAST・LATE の合計 / MAX COMBO
//        グラフ（TIMING）：叩いたズレの分布（棒グラフ）・平均とばらつき・FAST と LATE の割合のバー
//    右のウィンドウ「JACKET」：ジャケット絵（プレイ画面の背景と同じ探し方）
//    文字には暗い影を付けて、ウィンドウが透けていても読みやすくする
//
//  ■ キー：SPACE = 判定 / グラフ の切り替え、ENTER = 選曲画面へ
//
//  ■ 重くしないための工夫
//    文字の絵は 1 回作ったら覚えておく（毎フレーム作り直さない。スコアのカウントアップの間だけ数字が変わる）
// =====================================================================

namespace resultstage{

// 判定の幅（noteJudge.h と同じ値にしておく）
constexpr int PERFECT_MS = 60;
constexpr int GOOD_MS    = 80;
constexpr int BAD_MS     = 90;

// グラフ：-BAD_MS 〜 +BAD_MS を BIN_MS ずつに区切った棒グラフ
constexpr int BIN_MS    = 5;
constexpr int BIN_COUNT = BAD_MS * 2 / BIN_MS;   // 36本

constexpr SDL_Color BG_COLOR      = {60, 62, 86, 255};   // プレイ画面の背景と同じ色（PlayBackground の BASE_COLOR）
constexpr SDL_Color LINE_COLOR    = {200, 250, 255, 255};   // 光の線（Cube の色）
constexpr SDL_Color COLOR_PERFECT = {255, 215,   0, 255};
constexpr SDL_Color COLOR_GOOD    = {  0, 255, 255, 255};
constexpr SDL_Color COLOR_BAD     = JUDGE_COLOR_FAIR;   // FAIR（前の BAD）：明るい緑
constexpr SDL_Color COLOR_MISS    = {170, 170, 180, 255};
constexpr SDL_Color COLOR_FAST    = { 80, 170, 255, 255};
constexpr SDL_Color COLOR_LATE    = {255, 140,  60, 255};
constexpr SDL_Color COLOR_WHITE   = {255, 255, 255, 255};
constexpr SDL_Color COLOR_GRAY    = {190, 195, 215, 255};
constexpr SDL_Color COLOR_DIM     = {120, 120, 140, 255};   // 0 のときの数字（目立たせない）

// リザルトの曲
constexpr const char* RESULT_BGM_PATH = "sounds/月の降る街.mp3";   // 無ければ曲なしで表示する
constexpr int BGM_FADE_IN_MS  = 1200;   // 画面に入ったとき、だんだん大きく
constexpr int BGM_FADE_OUT_MS = 600;    // ENTER を押したとき、だんだん小さく

// 背景
constexpr int    BLUR_DIV  = 4;        // ぼかす絵の大きさ（画面の 1/何 か）。大きいほど強くぼける
constexpr float  BLUR_LINE = 3.0f;     // ぼかす絵に描くときの線・点の太さの倍率（小さく描くので太くしておく）
constexpr double FADE_MS   = 600.0;    // ぼかしていない地形 → ぼかした地形 に入れ替える時間
constexpr float  BLUR_BRIGHT = 1.0f;   // ぼかした地形の明るさ（情報の文字を読みやすくするため、明るくしすぎない）

// 線と情報の出方
constexpr double LINE_START_MS = 350.0;   // 画面に入ってから、1 本目の線が伸び始めるまで
constexpr double LINE_STAGGER  = 170.0;   // 線ごとのずれ
constexpr double LINE_GROW_MS  = 320.0;   // 線が伸びきるまで
constexpr double TEXT_IN_MS    = 380.0;   // 線が届いてから、情報が出きるまで
constexpr float  CUBE_EDGE_R   = 175.0f;  // 線の始まり：Cube の真ん中からこの距離（Cube のふち）

inline double rsEaseOut(double t){
    t = std::clamp(t, 0.0, 1.0);
    return 1.0 - std::pow(1.0 - t, 3.0);
}

std::string rsCalcRank(int score){
    if(score >= 990000) return "SSS";
    else if(score >= 950000) return "SS";
    else if(score >= 900000) return "S";
    else if(score >= 880000) return "AAA";
    else if(score >= 850000) return "AA";
    else if(score >= 800000) return "A";
    else if(score >= 700000) return "B";
    else if(score >= 600000) return "C";
    return "F";
}

SDL_Color rsRankColor(const std::string& rank){
    if(rank == "SSS") return {255, 215, 0, 255};
    if(rank == "SS")  return {255, 255, 100, 255};
    if(rank == "S")   return {0, 255, 255, 255};
    if(rank == "AAA" || rank == "AA" || rank == "A") return {0, 255, 120, 255};
    if(rank == "B")   return {255, 165, 0, 255};
    if(rank == "C")   return {200, 200, 200, 255};
    return {211, 211, 211, 200};
}

enum class RsAlign{ Left, Center, Right };

// 文字の絵を覚えておく（フォント・文字・色が同じなら作り直さない）
class RsTextCache{
public:
    explicit RsTextCache(SDL_Renderer* r) : r_(r){}
    ~RsTextCache(){ clear(); }
    struct E{ SDL_Texture* tex = nullptr; int w = 0, h = 0; };
    E get(TTF_Font* f, const std::string& s, SDL_Color c){
        char key[32];
        std::snprintf(key, sizeof(key), "%p|%02x%02x%02x|", static_cast<void*>(f), c.r, c.g, c.b);
        const std::string k = std::string(key) + s;
        auto it = map_.find(k);
        if(it != map_.end()) return it->second;
        E e;
        if(f && !s.empty()){
            if(SDL_Surface* surf = TTF_RenderUTF8_Blended(f, s.c_str(), SDL_Color{c.r, c.g, c.b, 255})){
                e.tex = SDL_CreateTextureFromSurface(r_, surf);
                e.w = surf->w;
                e.h = surf->h;
                if(e.tex) SDL_SetTextureBlendMode(e.tex, SDL_BLENDMODE_BLEND);
                SDL_FreeSurface(surf);
            }
        }
        if(map_.size() > 300) clear();   // カウントアップの数字などで増えすぎたら作り直す
        map_[k] = e;
        return e;
    }
    // y は文字の縦の中心
    void draw(TTF_Font* f, const std::string& s, SDL_Color c, int x, int y, RsAlign align, Uint8 alpha){
        const E e = get(f, s, c);
        if(!e.tex || alpha == 0) return;
        int left = x;
        if(align == RsAlign::Center) left = x - e.w / 2;
        if(align == RsAlign::Right)  left = x - e.w;
        // 文字の影：同じ文字を暗い色で右下に少しずらして先に描く（ウィンドウが透けていても、後ろの地形に負けないように）
        if(shadow_){
            const E sh = get(f, s, SDL_Color{0, 6, 12, 255});
            if(sh.tex){
                SDL_SetTextureAlphaMod(sh.tex, static_cast<Uint8>(alpha * 0.7f));
                const SDL_Rect sd = {left + 2, y - e.h / 2 + 2, e.w, e.h};
                SDL_RenderCopy(r_, sh.tex, nullptr, &sd);
            }
        }
        SDL_SetTextureAlphaMod(e.tex, alpha);
        const SDL_Rect dst = {left, y - e.h / 2, e.w, e.h};
        SDL_RenderCopy(r_, e.tex, nullptr, &dst);
    }
    void setShadow(bool on){ shadow_ = on; }
    void clear(){
        for(auto& [k, e] : map_) if(e.tex) SDL_DestroyTexture(e.tex);
        map_.clear();
    }
private:
    SDL_Renderer* r_;
    bool shadow_ = true;
    std::map<std::string, E> map_;
};

void rsFillRect(SDL_Renderer* renderer, const SDL_Rect& r, SDL_Color c, Uint8 alpha){
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, static_cast<Uint8>(c.a * alpha / 255));
    SDL_RenderFillRect(renderer, &r);
}

// ----- 選曲画面の星座と同じ部品（Constellation.h と同じ形・同じ数） -----
inline SDL_Color rsWithA(SDL_Color c, float a){ c.a = static_cast<Uint8>(std::clamp(a, 0.0f, 255.0f)); return c; }

// まわりが透明になっていく光の円（足す混ぜ方）
void rsGlowDisc(SDL_Renderer* r, float x, float y, float rad, SDL_Color c, float a){
    if(a <= 0.0f || rad <= 1.0f) return;
    const int SEG = 32;
    SDL_Vertex v[SEG + 2];
    int idx[SEG * 3];
    v[0] = {{x, y}, rsWithA(c, a), {0, 0}};
    for(int k = 0; k <= SEG; k++){
        const float t = 6.2831853f * k / SEG;
        v[k + 1] = {{x + std::cos(t) * rad, y + std::sin(t) * rad}, rsWithA(c, 0.0f), {0, 0}};
    }
    for(int k = 0; k < SEG; k++){ idx[k * 3] = 0; idx[k * 3 + 1] = k + 1; idx[k * 3 + 2] = k + 2; }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
    SDL_RenderGeometry(r, nullptr, v, SEG + 2, idx, SEG * 3);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
}

// 星座の線（a → b）。grow：伸びた割合（0〜1。a から b へ伸びる）。伸びている間は先が光る
void rsStarLine(SDL_Renderer* r, float ax, float ay, float bx, float by, float alpha, float grow){
    if(alpha <= 0.0f || grow <= 0.0f) return;
    const float ex = ax + (bx - ax) * grow, ey = ay + (by - ay) * grow;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_ADD);
    drawThickLine(r, ax, ay, ex, ey, 5.0f, rsWithA(LINE_COLOR, 22.0f * alpha));
    drawThickLine(r, ax, ay, ex, ey, 1.6f, rsWithA(LINE_COLOR, 120.0f * alpha));
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    if(grow < 1.0f) rsGlowDisc(r, ex, ey, 14.0f, LINE_COLOR, 200.0f * alpha);
}

// ウィンドウの位置と、線がつながる所（ウィンドウの、真ん中の Cube の側の辺の真ん中）
struct RsNode{ float x, y; };
constexpr SDL_Rect MAIN_RECT   = {  70, 100, 620, 900};   // 左の大きなウィンドウ（RANK・パーセント・判定 / グラフ）
constexpr RsNode   MAIN_NODE   = { 690.0f, 514.0f};
constexpr SDL_Rect JACKET_RECT = {1250, 214, 560, 600};   // 右のウィンドウ（ジャケット絵）
constexpr RsNode   JACKET_NODE = {1250.0f, 514.0f};
constexpr int      JACKET_PAD  = 40;                      // ジャケット絵のまわりの余白
constexpr double WINDOW_ALPHA = 0.8;    // ウィンドウの濃さ（1 = HoloWindow.h のまま。少し下げて、後ろの地形を少し透かす）
constexpr double SWITCH_MS    = 260.0;  // SPACE で 判定 / グラフ を切り替えるときの時間（前半で消え、後半で出る）

// 大きなウィンドウの中の列（ウィンドウの左端からの距離）
constexpr int COL_LABEL       = 40;    // 判定名（左揃え）
constexpr int COL_COUNT_RIGHT = 300;   // 判定の数（右揃え）
constexpr int COL_FAST_TAG    = 330;   // 「FAST」（左揃え）
constexpr int COL_FAST_RIGHT  = 440;   // FAST の数（右揃え）
constexpr int COL_LATE_TAG    = 470;   // 「LATE」（左揃え）
constexpr int COL_LATE_RIGHT  = 580;   // LATE の数（右揃え）
constexpr int HEADER_H        = 300;   // 上の段（RANK・パーセント）の高さ。この下に区切り線
constexpr int HEADER_RANK_Y   = 92;    // RANK（SSS など）の縦の中心（ウィンドウの上端から）
constexpr int HEADER_PCT_Y    = 196;   // パーセント表記とスコアの縦の中心
constexpr int HEADER_STATUS_Y = 266;   // AUTO / FULL COMBO などの文字の縦の中心

} // namespace resultstage

// =====================================================================
GameScene resultScene(SDL_Window* window, SDL_Renderer* renderer, const ResultData& result, SDL_Texture* targetTex){
    using namespace resultstage;
    TTF_Font* fontRank  = TTF_OpenFont("fonts/prac.ttf", 150);
    TTF_Font* fontLarge = TTF_OpenFont("fonts/prac.ttf", 80);
    TTF_Font* fontMed   = TTF_OpenFont("fonts/prac.ttf", 44);
    TTF_Font* fontSmall = TTF_OpenFont("fonts/prac.ttf", 32);
    TTF_Font* fontTab   = TTF_OpenFont("fonts/prac.ttf", 24);

    auto closeFonts = [&](){
        for(TTF_Font* f : {fontRank, fontLarge, fontMed, fontSmall, fontTab}){
            if(f) TTF_CloseFont(f);
        }
    };

    if(!fontRank || !fontLarge || !fontMed || !fontSmall || !fontTab){
        std::cout << "[ERROR] ResultSceneフォント読込失敗\n";
        closeFonts();
        return GameScene::Select;
    }

    RsTextCache text(renderer);
    const std::string rank = rsCalcRank(result.score);
    const SDL_Color rColor = rsRankColor(rank);

    // ----- ズレの集計（一度だけ） -----
    //   fastOf[judgeType] / lateOf[judgeType]：判定ごとの FAST / LATE の数（1 = PERFECT, 2 = GOOD, 3 = BAD）
    //   MISS は叩いていないのでズレが記録されない → 内訳なし
    int fastCount = 0, lateCount = 0;
    int fastOf[4] = {}, lateOf[4] = {};
    int bins[BIN_COUNT] = {};
    double sum = 0.0, sumSq = 0.0;
    for(const TimingSample& s : result.timings){
        // FAST/LATE は PERFECT 以外で数える（プレイ中の表示と同じ）
        if(s.judgeType != 1){
            const int jt = std::clamp(s.judgeType, 0, 3);
            if(s.diffMs < 0){ fastCount++; fastOf[jt]++; }
            else if(s.diffMs > 0){ lateCount++; lateOf[jt]++; }
        }
        int idx = (static_cast<int>(s.diffMs) + BAD_MS) / BIN_MS;
        idx = std::clamp(idx, 0, BIN_COUNT - 1);
        bins[idx]++;
        sum   += s.diffMs;
        sumSq += static_cast<double>(s.diffMs) * s.diffMs;
    }
    // プレイ画面から受け取る追加の値（S-PERFECT の数・パーセント・譜面のパス。OutroStage.h の g_resultExtra）
    const ResultExtra extra = g_resultExtra.valid ? g_resultExtra : ResultExtra{};
    g_resultExtra.valid = false;
    const int sPerfect = extra.valid ? extra.sPerfectCount : 0;
    const int perfectOnly = result.perfectCount - sPerfect;   // S-PERFECT を除いた PERFECT
    // PERFECT の FAST / LATE（S-PERFECT を除いた、PERFECT の判定だけの数。プレイ画面で数えて g_resultExtra で受け取る）
    //   受け取れなかったとき（ResultExtra が無い）は、PERFECT 全部（S-PERFECT を含む）で数える
    int perfFast = 0, perfLate = 0;
    if(extra.valid){
        perfFast = extra.perfectFast;
        perfLate = extra.perfectLate;
    }
    else{
        for(const TimingSample& s : result.timings){
            if(s.judgeType != 1) continue;
            if(s.diffMs < 0) perfFast++;
            else if(s.diffMs > 0) perfLate++;
        }
    }

    // ジャケット絵（プレイ画面の背景・選曲画面と同じ探し方：譜面の "jacket" → jackets/<譜面のファイル名>.png → .jpg）
    SDL_Texture* jacketTex = nullptr;
    if(extra.valid && !extra.scorePath.empty()){
        std::vector<std::string> cand;
        {
            std::ifstream in(toUtf8Path(extra.scorePath));
            if(in){
                nlohmann::json j = nlohmann::json::parse(in, nullptr, false);
                if(j.is_object()){
                    const std::string jk = j.value("jacket", std::string(""));
                    if(!jk.empty()) cand.push_back("jackets/" + jk);
                }
            }
        }
        const std::string stem = std::filesystem::path(toUtf8Path(extra.scorePath)).stem().string();
        cand.push_back("jackets/" + stem + ".png");
        cand.push_back("jackets/" + stem + ".jpg");
        for(const std::string& c : cand){
            std::error_code ec;
            if(!std::filesystem::exists(toUtf8Path(c), ec)) continue;
            jacketTex = IMG_LoadTexture(renderer, c.c_str());
            if(jacketTex){
                SDL_SetTextureBlendMode(jacketTex, SDL_BLENDMODE_BLEND);
                SDL_SetTextureScaleMode(jacketTex, SDL_ScaleModeLinear);
                break;
            }
        }
    }

    // RANK の下の文字：AUTO（オートプレイ）＋ S-ALL PERFECT / ALL PERFECT / FULL COMBO
    std::string status;
    if(result.isSAP) status = "S-ALL PERFECT";
    else if(result.isAP) status = "ALL PERFECT";
    else if(result.isFC) status = "FULL COMBO";
    if(result.isAutoplay) status = status.empty() ? "AUTO PLAY" : "AUTO " + status;

    // 表示の切り替え（SPACE）：page = 今のページ（0 = 判定、1 = グラフ）、prevPage = 切り替える前のページ
    int page = 0, prevPage = 0;
    double switchAt = -1e9;   // 切り替えた時刻（elapsedMs）

    const int sampleCount = static_cast<int>(result.timings.size());
    const int maxBin = std::max(1, *std::max_element(bins, bins + BIN_COUNT));
    const double mean   = sampleCount > 0 ? sum / sampleCount : 0.0;
    const double stddev = sampleCount > 0 ? std::sqrt(std::max(0.0, sumSq / sampleCount - mean * mean)) : 0.0;

    // ----- 背景の地形：プレイ画面の終わりの演出の続き -----
    const bool fromOutro = g_outroHandoff.valid;
    CyberTerrain terrain;
    terrain.setOffset(fromOutro ? g_outroHandoff.terrainOffset : 0.0);
    const double cubeT0 = fromOutro ? g_outroHandoff.cubeT : 0.0;
    g_outroHandoff.valid = false;   // 1 回使ったら終わり（次のリザルトに残さない）
    // ぼかす絵（画面の 1/BLUR_DIV）。足す混ぜ方で貼るので、不透明な黒で消してから描く
    SDL_Texture* blurTex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,
                                             SCREEN_W / BLUR_DIV, SCREEN_H / BLUR_DIV);
    if(blurTex){
        SDL_SetTextureBlendMode(blurTex, SDL_BLENDMODE_ADD);
        SDL_SetTextureScaleMode(blurTex, SDL_ScaleModeLinear);   // なめらかに引き伸ばす（＝ぼける）
    }
    const float cubeY = outrostage::CUBE_FINAL_Y;
    SDL_Texture* sapTex = nullptr;   // 「S-ALL PERFECT」のグラデーションの文字（RANK の下）
    int sapW = 0, sapH = 0;
    SDL_Texture* spLabelTex = nullptr;   // 「S-PERFECT」のグラデーションの文字（判定の行）
    int spW = 0, spH = 0;
    // 上が PERFECT の色（黄色）、下が GOOD の色（水色）のグラデーションの文字（Play/type.h の renderGradientText）。1 回だけ作る
    auto gradientTex = [&](TTF_Font* f, const char* str, int& w, int& h) -> SDL_Texture*{
        SDL_Texture* t = nullptr;
        if(SDL_Surface* gs = renderGradientText(f, str, JUDGE_COLOR_PERFECT, JUDGE_COLOR_GOOD)){
            t = SDL_CreateTextureFromSurface(renderer, gs);
            if(t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
            w = gs->w; h = gs->h;
            SDL_FreeSurface(gs);
        }
        return t;
    };

    // ----- 描画 -----
    //   elapsedMs：画面に入ってからの時間、timeMs：地形を進める時刻
    auto drawAll = [&](double elapsedMs, double timeMs){
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, BG_COLOR.r, BG_COLOR.g, BG_COLOR.b, 255);
        SDL_RenderClear(renderer);

        // ===== 背景：地形（ぼかし） =====
        terrain.update(timeMs);
        terrain.setLaneHide(0.0f);   // レーンは無いので、真ん中の地形も描く
        const float fadeIn = fromOutro ? static_cast<float>(std::clamp(elapsedMs / FADE_MS, 0.0, 1.0)) : 1.0f;
        if(blurTex){
            SDL_Texture* prev = SDL_GetRenderTarget(renderer);
            SDL_SetRenderTarget(renderer, blurTex);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderClear(renderer);
            SDL_RenderSetScale(renderer, 1.0f / BLUR_DIV, 1.0f / BLUR_DIV);   // 画面の座標のまま、小さく描く
            terrain.setLineScale(BLUR_LINE);
            terrain.setBrightness(BLUR_BRIGHT * fadeIn);
            terrain.draw(renderer, 90.0, outrostage::HORIZON_Y, outrostage::LIFT);
            SDL_RenderSetScale(renderer, 1.0f, 1.0f);
            SDL_SetRenderTarget(renderer, prev);
            SDL_RenderCopy(renderer, blurTex, nullptr, nullptr);
        }
        if(fadeIn < 1.0f || !blurTex){
            // ぼかしていない地形（プレイ画面の最後と同じ見た目）を、だんだん消す
            terrain.setLineScale(1.0f);
            terrain.setBrightness(blurTex ? 1.0f - fadeIn : 1.0f);
            terrain.draw(renderer, 90.0, outrostage::HORIZON_Y, outrostage::LIFT);
        }

        // ===== Cube =====
        drawCubeMark(renderer, outrostage::CUBE_X, cubeY, outrostage::CUBE_SIZE,
                     static_cast<float>(cubeT0 + elapsedMs * 0.0012), 1.0f);

        // ===== 線とウィンドウ =====
        //   i 番目（0 = 左の大きなウィンドウ、1 = 右のジャケット）の線：伸びる進み具合 grow と、ウィンドウの出る進み具合 show（0〜1）
        auto growOf = [&](int i){ return rsEaseOut((elapsedMs - LINE_START_MS - i * LINE_STAGGER) / LINE_GROW_MS); };
        auto showOf = [&](int i){ return rsEaseOut((elapsedMs - LINE_START_MS - i * LINE_STAGGER - LINE_GROW_MS) / TEXT_IN_MS); };
        //   真ん中の Cube のふち → ウィンドウの辺 まで線を伸ばす（つなぎ目に印は付けない）。届いたらウィンドウが出る
        auto drawLink = [&](int i, RsNode n){
            const double g = growOf(i);
            if(g <= 0.0) return;
            const float dx = n.x - outrostage::CUBE_X, dy = n.y - cubeY;
            const float len = std::sqrt(dx * dx + dy * dy);
            const float ux = dx / len, uy = dy / len;
            const float x0 = outrostage::CUBE_X + ux * CUBE_EDGE_R, y0 = cubeY + uy * CUBE_EDGE_R;
            rsStarLine(renderer, x0, y0, n.x, n.y, 1.0f, static_cast<float>(g));
        };
        // ウィンドウ：小さな Cube が出るのと一緒に、少し下から上がりながら出る
        auto rectOf = [&](int i, SDL_Rect r){
            r.y += static_cast<int>((1.0 - showOf(i)) * 24.0);
            return r;
        };
        auto drawPanel = [&](int i, const SDL_Rect& r, const char* title){
            const double sh = showOf(i);
            if(sh <= 0.0) return;
            drawHoloWindowTab(renderer, fontTab, title, r, static_cast<Uint8>(255 * sh));
            drawHoloWindow(renderer, r, sh * WINDOW_ALPHA, true, 3, static_cast<uint32_t>(i * 7919 + 17));
        };
        const SDL_Rect mainR   = rectOf(0, MAIN_RECT);
        const SDL_Rect jacketR = rectOf(1, JACKET_RECT);
        drawPanel(0, mainR, "RESULT");
        drawPanel(1, jacketR, "JACKET");
        drawLink(0, MAIN_NODE);
        drawLink(1, JACKET_NODE);

        // ===== 左の大きなウィンドウ：上の段（RANK・AUTO / FULL COMBO など・スコア・パーセント） =====
        {
            const Uint8 a = static_cast<Uint8>(255 * showOf(0));
            const SDL_Rect& r = mainR;
            const double countT = rsEaseOut((elapsedMs - LINE_START_MS - LINE_GROW_MS) / 900.0);   // カウントアップ

            // 縦に 3 段：① RANK（大きく、左）とスコア（右）② パーセント表記 ③ AUTO / FULL COMBO などの文字
            //   （パーセント表記は横に長いので、1 段まるごと使う。横に並べると文字が重なるため）
            text.draw(fontRank, rank, rColor, r.x + COL_LABEL, r.y + HEADER_RANK_Y, RsAlign::Left, a);

            // パーセント表記（プレイ中の右のウィンドウと同じ形：小数 4 けた。101% から減っていく数）
            if(extra.valid){
                const long long v = static_cast<long long>(std::floor(extra.percent * countT * 10000.0 + 1e-6));
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%lld.%04lld%%", v / 10000, v % 10000);
                text.draw(fontLarge, buf, COLOR_WHITE, r.x + COL_LABEL, r.y + HEADER_PCT_Y, RsAlign::Left, a);
            }
            // スコア（RANK の右。上に小さく「SCORE」）
            char scoreBuf[16];
            std::snprintf(scoreBuf, sizeof(scoreBuf), "%07d", static_cast<int>(result.score * countT));
            text.draw(fontTab, "SCORE", COLOR_GRAY, r.x + r.w - 40, r.y + HEADER_RANK_Y - 30, RsAlign::Right, a);
            text.draw(fontMed, scoreBuf, COLOR_WHITE, r.x + r.w - 40, r.y + HEADER_RANK_Y + 12, RsAlign::Right, a);

            // AUTO / S-ALL PERFECT / ALL PERFECT / FULL COMBO
            const int sy = r.y + HEADER_STATUS_Y;
            if(!status.empty() && result.isSAP && !result.isAutoplay){
                if(!sapTex) sapTex = gradientTex(fontMed, status.c_str(), sapW, sapH);
                if(sapTex){
                    SDL_SetTextureAlphaMod(sapTex, a);
                    const SDL_Rect gd = {r.x + COL_LABEL, sy - sapH / 2, sapW, sapH};
                    SDL_RenderCopy(renderer, sapTex, nullptr, &gd);
                }
            }
            else if(!status.empty()){
                const SDL_Color sc = result.isAutoplay ? SDL_Color{190, 140, 255, 255}   // 紫：自分のプレイではないと分かる色
                                                       : COLOR_PERFECT;
                text.draw(fontMed, status, sc, r.x + COL_LABEL, sy, RsAlign::Left, a);
            }
            rsFillRect(renderer, SDL_Rect{r.x + 30, r.y + HEADER_H, r.w - 60, 2}, SDL_Color{150, 200, 230, 160}, a);
        }

        // ===== 左の大きなウィンドウ：下の段（SPACE で 判定 / グラフ を切り替える） =====
        //   切り替えの前半は前のページが左へ消え、後半で新しいページが右から出る
        {
            const double sw = std::clamp((elapsedMs - switchAt) / SWITCH_MS, 0.0, 1.0);
            const int shown = (sw < 0.5) ? prevPage : page;
            const double k = (sw < 0.5) ? 1.0 - sw * 2.0 : (sw - 0.5) * 2.0;   // 見えている濃さ（0〜1）
            const Uint8 a = static_cast<Uint8>(255 * showOf(0) * rsEaseOut(k));
            const int dx = (sw >= 1.0) ? 0 : static_cast<int>((sw < 0.5 ? -1.0 : 1.0) * (1.0 - rsEaseOut(k)) * 30.0);
            const SDL_Rect r = {mainR.x + dx, mainR.y, mainR.w, mainR.h};
            const int top = r.y + HEADER_H;

            if(shown == 0){
                // ----- 判定（DETAIL） -----
                //   [判定名] [数]   [FAST 数] [LATE 数]
                int y = top + 52;
                auto countAt = [&](int v, int x, int yy, TTF_Font* f){
                    text.draw(f, std::to_string(v), v > 0 ? COLOR_WHITE : COLOR_DIM, x, yy, RsAlign::Right, a);
                };
                auto fastLate = [&](int f, int l, int yy){
                    text.draw(fontTab, "FAST", COLOR_FAST, r.x + COL_FAST_TAG, yy, RsAlign::Left, a);
                    countAt(f, r.x + COL_FAST_RIGHT, yy, fontTab);
                    text.draw(fontTab, "LATE", COLOR_LATE, r.x + COL_LATE_TAG, yy, RsAlign::Left, a);
                    countAt(l, r.x + COL_LATE_RIGHT, yy, fontTab);
                };
                // S-PERFECT（文字は上が黄色・下が水色のグラデーション）
                if(!spLabelTex) spLabelTex = gradientTex(fontSmall, "S-PERFECT", spW, spH);
                if(spLabelTex){
                    SDL_SetTextureAlphaMod(spLabelTex, a);
                    const SDL_Rect d = {r.x + COL_LABEL, y - spH / 2, spW, spH};
                    SDL_RenderCopy(renderer, spLabelTex, nullptr, &d);
                }
                text.draw(fontSmall, std::to_string(sPerfect), COLOR_WHITE, r.x + COL_COUNT_RIGHT, y, RsAlign::Right, a);
                y += 58;
                text.draw(fontSmall, "PERFECT", COLOR_PERFECT, r.x + COL_LABEL, y, RsAlign::Left, a);
                text.draw(fontSmall, std::to_string(perfectOnly), COLOR_WHITE, r.x + COL_COUNT_RIGHT, y, RsAlign::Right, a);
                fastLate(perfFast, perfLate, y);
                y += 58;
                text.draw(fontSmall, "GOOD", COLOR_GOOD, r.x + COL_LABEL, y, RsAlign::Left, a);
                text.draw(fontSmall, std::to_string(result.goodCount), COLOR_WHITE, r.x + COL_COUNT_RIGHT, y, RsAlign::Right, a);
                fastLate(fastOf[2], lateOf[2], y);
                y += 58;
                text.draw(fontSmall, "FAIR", COLOR_BAD, r.x + COL_LABEL, y, RsAlign::Left, a);
                text.draw(fontSmall, std::to_string(result.badCount), COLOR_WHITE, r.x + COL_COUNT_RIGHT, y, RsAlign::Right, a);
                fastLate(fastOf[3], lateOf[3], y);
                y += 58;
                text.draw(fontSmall, "MISS", COLOR_MISS, r.x + COL_LABEL, y, RsAlign::Left, a);
                text.draw(fontSmall, std::to_string(result.missCount), COLOR_WHITE, r.x + COL_COUNT_RIGHT, y, RsAlign::Right, a);
                y += 40;
                rsFillRect(renderer, SDL_Rect{r.x + 30, y, r.w - 60, 1}, SDL_Color{110, 130, 160, 255}, a);
                y += 40;
                // FAST / LATE の合計（PERFECT を除く。プレイ中の表示と同じ）
                text.draw(fontSmall, "FAST", COLOR_FAST, r.x + COL_LABEL, y, RsAlign::Left, a);
                text.draw(fontSmall, std::to_string(fastCount), COLOR_WHITE, r.x + COL_COUNT_RIGHT, y, RsAlign::Right, a);
                text.draw(fontSmall, "LATE", COLOR_LATE, r.x + COL_FAST_TAG, y, RsAlign::Left, a);
                text.draw(fontSmall, std::to_string(lateCount), COLOR_WHITE, r.x + COL_LATE_RIGHT, y, RsAlign::Right, a);
                y += 58;
                text.draw(fontSmall, "MAX COMBO", COLOR_WHITE, r.x + COL_LABEL, y, RsAlign::Left, a);
                text.draw(fontSmall, std::to_string(result.maxCombo), COLOR_WHITE, r.x + COL_LATE_RIGHT, y, RsAlign::Right, a);
            }
            else{
                // ----- グラフ（TIMING）：叩いたズレの分布 -----
                const int px = r.x + 50, pw = r.w - 100;
                const int py = top + 80, ph = 230;
                const int bottom = py + ph;
                auto toX = [&](double ms){ return px + static_cast<int>((ms + BAD_MS) / (BAD_MS * 2.0) * pw); };
                text.draw(fontSmall, "FAST", COLOR_FAST, px, top + 40, RsAlign::Left, a);
                text.draw(fontSmall, "LATE", COLOR_LATE, px + pw, top + 40, RsAlign::Right, a);

                // 判定の幅を背景の帯で示す（外側から FAIR → GOOD → PERFECT）
                rsFillRect(renderer, SDL_Rect{toX(-BAD_MS),     py, toX(BAD_MS)     - toX(-BAD_MS),     ph}, SDL_Color{COLOR_BAD.r, COLOR_BAD.g, COLOR_BAD.b, 28}, a);
                rsFillRect(renderer, SDL_Rect{toX(-GOOD_MS),    py, toX(GOOD_MS)    - toX(-GOOD_MS),    ph}, SDL_Color{0, 255, 255, 28}, a);
                rsFillRect(renderer, SDL_Rect{toX(-PERFECT_MS), py, toX(PERFECT_MS) - toX(-PERFECT_MS), ph}, SDL_Color{255, 215, 0, 28}, a);

                // 棒：このページが出てから、下から伸びる
                const double growT = rsEaseOut((elapsedMs - std::max(switchAt + SWITCH_MS * 0.5, LINE_START_MS + LINE_GROW_MS)) / 600.0);
                const int barW = std::max(2, pw / BIN_COUNT - 2);
                for(int i = 0; i < BIN_COUNT; i++){
                    if(bins[i] == 0) continue;
                    const double centerMs = -BAD_MS + (i + 0.5) * BIN_MS;
                    const double absC = std::fabs(centerMs);
                    const SDL_Color c = (absC <= PERFECT_MS) ? COLOR_PERFECT : (absC <= GOOD_MS) ? COLOR_GOOD : COLOR_BAD;
                    const int h = static_cast<int>(static_cast<double>(bins[i]) / maxBin * (ph - 10) * growT);
                    rsFillRect(renderer, SDL_Rect{toX(-BAD_MS + i * BIN_MS) + 1, bottom - h, barW, h}, c, a);
                }
                // 0ms の線と、平均の位置（金色の印）
                rsFillRect(renderer, SDL_Rect{toX(0) - 1, py, 2, ph}, COLOR_WHITE, a);
                if(sampleCount > 0) rsFillRect(renderer, SDL_Rect{toX(mean) - 3, bottom + 4, 6, 14}, SDL_Color{255, 190, 30, 255}, a);
                rsFillRect(renderer, SDL_Rect{px, bottom, pw, 2}, SDL_Color{150, 160, 200, 255}, a);
                // 目盛り
                const int ticks[] = {-BAD_MS, -PERFECT_MS, 0, PERFECT_MS, BAD_MS};
                for(int t : ticks){
                    char buf[16];
                    if(t == 0) std::snprintf(buf, sizeof(buf), "0");
                    else       std::snprintf(buf, sizeof(buf), "%+d", t);
                    text.draw(fontTab, buf, COLOR_GRAY, toX(t), bottom + 36, RsAlign::Center, a);
                }

                if(sampleCount > 0){
                    // 平均とばらつき
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "平均  %+.1f ms", mean);
                    text.draw(fontSmall, buf, COLOR_WHITE, px, bottom + 92, RsAlign::Left, a);
                    std::snprintf(buf, sizeof(buf), "ばらつき  %.1f ms", stddev);
                    text.draw(fontSmall, buf, COLOR_WHITE, px + pw, bottom + 92, RsAlign::Right, a);

                    // FAST と LATE の割合のバー（PERFECT も含めた、早かった・遅かったの数）
                    const int allFast = fastCount + perfFast, allLate = lateCount + perfLate;
                    const int tot = std::max(1, allFast + allLate);
                    const int by = bottom + 140, bh = 18;
                    const int fw = static_cast<int>(static_cast<double>(allFast) / tot * pw * growT);
                    const int lw = static_cast<int>(static_cast<double>(allLate) / tot * pw * growT);
                    rsFillRect(renderer, SDL_Rect{px, by, pw, bh}, SDL_Color{40, 45, 70, 255}, a);
                    rsFillRect(renderer, SDL_Rect{px, by, fw, bh}, COLOR_FAST, a);
                    rsFillRect(renderer, SDL_Rect{px + pw - lw, by, lw, bh}, COLOR_LATE, a);
                    text.draw(fontTab, "FAST " + std::to_string(allFast), COLOR_FAST, px, by + 42, RsAlign::Left, a);
                    text.draw(fontTab, "LATE " + std::to_string(allLate), COLOR_LATE, px + pw, by + 42, RsAlign::Right, a);
                    text.draw(fontTab, "（PERFECT を含む）", COLOR_GRAY, px + pw / 2, by + 42, RsAlign::Center, a);
                }
                else{
                    text.draw(fontSmall, "記録なし", COLOR_GRAY, px + pw / 2, py + ph / 2, RsAlign::Center, a);
                }
            }

            // ページの印（下の端）：今のページを明るく
            const Uint8 ba = static_cast<Uint8>(255 * showOf(0));
            const int hy = mainR.y + mainR.h - 34;
            text.draw(fontTab, "判定", page == 0 ? COLOR_WHITE : COLOR_DIM, mainR.x + mainR.w / 2 - 70, hy, RsAlign::Center, ba);
            text.draw(fontTab, "グラフ", page == 1 ? COLOR_WHITE : COLOR_DIM, mainR.x + mainR.w / 2 + 70, hy, RsAlign::Center, ba);
            text.draw(fontTab, "SPACE", COLOR_GRAY, mainR.x + mainR.w - 40, hy, RsAlign::Right, ba);
        }

        // ===== 右のウィンドウ：ジャケット絵 =====
        {
            const Uint8 a = static_cast<Uint8>(255 * showOf(1));
            const SDL_Rect& r = jacketR;
            const int side = std::min(r.w, r.h) - JACKET_PAD * 2;
            const SDL_Rect d = {r.x + (r.w - side) / 2, r.y + (r.h - side) / 2, side, side};
            if(jacketTex){
                int tw = 0, th = 0;
                SDL_QueryTexture(jacketTex, nullptr, nullptr, &tw, &th);
                const int m = std::min(tw, th);
                const SDL_Rect src = {(tw - m) / 2, (th - m) / 2, m, m};   // 真ん中を正方形に切り抜く
                SDL_SetTextureAlphaMod(jacketTex, a);
                SDL_RenderCopy(renderer, jacketTex, &src, &d);
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(renderer, 200, 250, 255, static_cast<Uint8>(a * 0.6));
                SDL_RenderDrawRect(renderer, &d);
            }
            else{
                rsFillRect(renderer, d, SDL_Color{20, 30, 45, 200}, a);
                text.draw(fontSmall, "NO IMAGE", COLOR_DIM, d.x + d.w / 2, d.y + d.h / 2, RsAlign::Center, a);
            }
        }

        text.draw(fontTab, "SPACE：判定 / グラフ   ENTER：次へ", COLOR_GRAY, SCREEN_W / 2, SCREEN_H - 22, RsAlign::Center,
                  static_cast<Uint8>(255 * showOf(1)));
    };

    // 遷移用の1枚絵：アニメーションが終わった状態で描く
    if(targetTex != nullptr){
        SDL_SetRenderTarget(renderer, targetTex);
        drawAll(1e9, 0.0);
        SDL_SetRenderTarget(renderer, NULL);
        if(blurTex) SDL_DestroyTexture(blurTex);
        if(sapTex) SDL_DestroyTexture(sapTex);
        if(spLabelTex) SDL_DestroyTexture(spLabelTex);
        if(jacketTex) SDL_DestroyTexture(jacketTex);
        closeFonts();
        return GameScene::Result;
    }

    // リザルトの曲：フェードインで流し始め、ループさせる
    Mix_HaltMusic();   // プレイ曲が残っていれば止める
    Mix_Music* bgm = Mix_LoadMUS(RESULT_BGM_PATH);
    if(bgm){
        Mix_FadeInMusic(bgm, -1, BGM_FADE_IN_MS);   // -1 = 無限ループ
    }
    else{
        std::cout << "[情報]リザルトの曲が見つからない: " << RESULT_BGM_PATH << "\n";
    }

    bool running = true;
    bool leaving = false;            // ENTER が押されて、フェードアウト中か
    Uint32 leaveTicks = 0;           // フェードアウトを始めた時刻
    SDL_Event e;
    GameScene nextScene = GameScene::Select;
    const Uint32 startTicks = SDL_GetTicks();

    while(running){
        while(SDL_PollEvent(&e) != 0){
            if(e.type == SDL_QUIT){
                running = false;
                nextScene = GameScene::Shutdown;
            }
            // SPACE：判定 / グラフ を切り替える（切り替えている途中にもう一度押したら、すぐ次へ）
            if(!leaving && e.type == SDL_KEYDOWN && !e.key.repeat && e.key.keysym.sym == SDLK_SPACE){
                const double now = static_cast<double>(SDL_GetTicks() - startTicks);
                prevPage = (now - switchAt < SWITCH_MS * 0.5) ? prevPage : page;
                page = 1 - page;
                switchAt = now;
            }
            if(!leaving && e.type == SDL_KEYDOWN && !e.key.repeat &&
               (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_KP_ENTER)){
                // すぐには抜けず、曲をフェードアウトさせてから選曲画面へ
                leaving = true;
                leaveTicks = SDL_GetTicks();
                nextScene = GameScene::Select;
                if(bgm) Mix_FadeOutMusic(BGM_FADE_OUT_MS);
            }
        }

        // フェードアウトが終わったら抜ける（曲が無いときも同じ時間だけ待つ）
        if(leaving && SDL_GetTicks() - leaveTicks >= static_cast<Uint32>(BGM_FADE_OUT_MS)){
            running = false;
        }

        const double elapsed = static_cast<double>(SDL_GetTicks() - startTicks);
        drawAll(elapsed, elapsed);

        // フェードアウトに合わせて画面も暗くする
        if(leaving){
            double t = std::clamp(static_cast<double>(SDL_GetTicks() - leaveTicks) / BGM_FADE_OUT_MS, 0.0, 1.0);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, static_cast<Uint8>(255 * t));
            SDL_Rect full = {0, 0, SCREEN_W, SCREEN_H};
            SDL_RenderFillRect(renderer, &full);
        }

        SDL_RenderPresent(renderer);
        g_framePacer.endFrame(window);   // 待たずに回り続けて CPU を使い切らないように
    }

    if(bgm){
        Mix_HaltMusic();
        Mix_FreeMusic(bgm);
    }
    if(blurTex) SDL_DestroyTexture(blurTex);
    if(sapTex) SDL_DestroyTexture(sapTex);
    if(spLabelTex) SDL_DestroyTexture(spLabelTex);
    if(jacketTex) SDL_DestroyTexture(jacketTex);
    closeFonts();
    return nextScene;
}