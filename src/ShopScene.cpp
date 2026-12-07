// =====================================================================
//  ShopScene.cpp — SHOP 画面  src/ShopScene.cpp
//
//  ■ 画面の配置（立方体と台座は、メニュー・選曲画面と同じ真ん中の位置：CubeShowcase.h）
//    左   ：ITEMS   … 選んでいる種類の品物のカード（正方形を 3 列。↑↓←→・ホイールで送る。ENTER・クリックで買う／装備する）
//    右   ：SEARCH  … 名前で探す欄（クリックか Tab で入力）・並べ方（おすすめ／安い／高い／名前）・絞り込み（すべて／未購入／購入済み）
//    下   ：KIND    … 品物の種類（楽曲／ノーツスキン／レーン／ノーツ音）。Q・E（PageUp・PageDown）・クリックで切り替える
//    真ん中の立方体をクリック：選曲画面と同じく、持っている Cube の数のウィンドウを開く／閉じる（立方体の右斜め上）
//
//  ■ カード（難易度のマークと同じ、大きさの違う 2 つの四角）
//    大きい四角 ＝ カードそのもの。ウィンドウと同じブラウン管のような塗り（HoloWindow.h）
//    小さい四角 ＝ 白い枠。ゆっくり回る
//    真ん中     ＝ 種類ごとのマークが、立体で回る（厚みのある板を Y 軸のまわりに回して、遠近をつけて描く：drawShopMark）
//      楽曲：8 分音符の付いたフォルダ / ノーツスキン：ふつうのノーツ / レーン：4 レーンのプレイ画面 / ノーツ音：ドットでできた 8 分音符
//
//  ■ 品物と値段は shop.json、買った物と装備は shop_save.json（ShopData.h）。Cube は cubes.json（CubeWallet.h）
//    ・楽曲：カード 1 枚が scores/ のフォルダ（選曲画面のデフォルトのジャンル）1 つ。
//            カードをクリック（ENTER）すると、曲の一覧のウィンドウ（SONGS）を開く。
//            一覧の一番上の ALL BUY で、まだ買っていない曲をまとめて買う（値段 = その曲の値段の合計）。曲のカードを選ぶと 1 曲だけ買う
//    ・曲のカード：品物のカードと同じ形。小さい四角は Cube の色の枠がブラウン管を通したように回り（drawCrtSquare）、
//                  真ん中はその曲のジャケット（品物のマークより大きく、四角の 0.9 倍。選曲画面と同じ探し方）
//    ・ノーツスキン・レーン：買うと持ち物に入り、ENTER で装備する（ノーツスキンは、装備中をもう一度選ぶと外れる）
//    ・ノーツ音：sounds/tap/ の音（1 つ tapSoundPrice Cube）。装備 = 設定のノーツ音を変える（プレイ画面で鳴る。TapSound.h）
//
//  ■ カードを手に取る
//    カードをクリック（ENTER）すると、そのカードが元の場所から手元（左）へ寄ってきて、少し浮いて影ができ、ゆっくり上下にゆれる。
//    寄ってきたら、そのカードからウィンドウを作り出す（QuarryReveal.h。光の線の出る所がカード）
//      ジャンルのカード → 曲の一覧（GENRE_HOLD に持つ） / 品物・曲のカード、ALL BUY → 購入のウィンドウ（PUR_HOLD に持つ）
//    閉じると、ウィンドウはグリッチで消え、カードは元の場所へ戻る（手に取っている間、元の場所は薄い枠だけ）
//
//  ■ 購入のウィンドウ（PURCHASE）
//    左：手に持ったカードと、名前・説明・値段　右：
//      ノーツスキン・レーン：プレビュー（通常 → ロング → ドラッグ → ドラッグロング → レーン の順に流れてくる。ShopPreview.h）
//      ノーツ音：ノーツ音のマーク（ドットの 8 分音符。ブラウン管を通したように回る）。クリック（SPACE）で、その音が鳴る
//      曲：曲名・作曲者・難易度のマーク（選曲画面と同じ。EASY・HARD・MASTER だけ）・試聴（ChartCreate で決めた開始位置から：SongPreview.h）
//      ALL BUY：まとめて買う曲の名前と値段
//
//  ■ 出方・消え方
//    ・入ってきたとき：3 つのウィンドウが、少しずつ時間をずらして Cube から作り出される（ほかの画面と同じ）
//    ・ESC：曲の一覧・購入のウィンドウは閉じる。何も開いていなければ、ウィンドウがグリッチで消えてから、来た画面（メニュー／選曲画面）へ戻る
// =====================================================================

#include "GameCommon.h"
#include "Play/PlaySceneManager.h"
#include "Play/GlitchLayer.h"
#include "CubeShowcase.h"
#include "SphereBackdrop.h"     // 背景の球・球の中のウィンドウ（パネル）
#include "QuarryReveal.h"
#include "HoloWindow.h"
#include "ShopData.h"
#include "FramePacer.h"         // フレームの速さ（g_framePacer）
#include "ShopTree.h"           // スキルツリーの形（ハニカムのマス・親子・shop_tree.json）
#include "ShopPreview.h"        // ノーツスキン・レーンのプレビュー
#include "Play/drawFrame.h"     // holoNow（難易度のマークのゆらぎ・グリッチ）
#include "Play/loadScore.h"     // listDifficulties（曲の難易度）
#include "TapSound.h"           // ノーツ音
#include "SongPreview.h"        // 曲の試聴（選曲画面と同じ：開始位置から流して、フェードでくり返す）
#include <algorithm>
#include <filesystem>
#include <functional>
#include <map>
#include <cmath>
#include <string>
#include <vector>

namespace shopscene{

// ----- 配置 -----
constexpr SDL_Rect ITEM_WIN   = {  60, 110,  620, 740};
constexpr SDL_Rect SIDE_WIN   = {1240, 110,  620, 480};
constexpr SDL_Rect KIND_WIN   = {  60, 910, 1800, 140};
// 球の中のウィンドウ：3 つのウィンドウを、それぞれパネルとして球のまわりに置く（上のタブも入るように上へ 50px 広げる）
//   ITEMS の下の端と、下のウィンドウのタブの上の端がちょうど重ならないように切る
constexpr SDL_Rect ITEM_PANEL = {ITEM_WIN.x - 10, ITEM_WIN.y - 50, ITEM_WIN.w + 20, ITEM_WIN.h + 60};
constexpr SDL_Rect SIDE_PANEL = {SIDE_WIN.x - 10, SIDE_WIN.y - 50, SIDE_WIN.w + 20, SIDE_WIN.h + 60};
constexpr SDL_Rect KIND_PANEL = {KIND_WIN.x - 10, KIND_WIN.y - 50, KIND_WIN.w + 20, KIND_WIN.h + 60};
constexpr double SHOP_PANEL_SPREAD = 1.15;   // 横の位置を何倍に広げて、まわりに置くか
constexpr SDL_Rect PUR_WIN    = {340, 120, 1240, 820};                                // 購入のウィンドウ
constexpr SDL_Rect PUR_HOLD   = {PUR_WIN.x + 50, PUR_WIN.y + 70, 400, 400};          //   手に持ったカードの場所（左）
constexpr int      PUR_RX     = PUR_WIN.x + 520;                                     //   右の列（プレビュー・難易度など）
constexpr int      PUR_RW     = PUR_WIN.x + PUR_WIN.w - 40 - PUR_RX;
constexpr SDL_Rect SONG_WIN   = {720, 110, 1140, 840};                               // 曲の一覧
constexpr SDL_Rect GENRE_HOLD = {170, 300, 380, 380};                                //   手に持ったジャンルのカードの場所（左）
constexpr int      SONG_COLS  = 4;                                                   // 曲のカードの列の数
constexpr int      SONG_PAD   = 30;
constexpr int      SONG_GAP   = 16;
constexpr int      SONG_CARD  = (SONG_WIN.w - SONG_PAD * 2 - SONG_GAP * (SONG_COLS - 1)) / SONG_COLS;   // 正方形
constexpr int      SONG_LIST_TOP    = SONG_WIN.y + 206;                              // 曲のカードが並ぶ範囲（ALL BUY の下から）
constexpr int      SONG_LIST_BOTTOM = SONG_WIN.y + SONG_WIN.h - 58;
constexpr double   FLY_MS     = 320.0;   // カードが手元へ寄ってくる時間（その後にウィンドウを作り出す）
constexpr double   RETURN_MS  = 260.0;   // 閉じたとき、カードが元の場所へ戻る時間

constexpr int    CARD_COLS   = 3;      // カードの列の数
constexpr int    CARD_GAP    = 14;
constexpr int    LIST_PAD    = 20;     // ITEMS のウィンドウの内側の余白
constexpr int    CARD_H      = (ITEM_WIN.w - LIST_PAD * 2 - CARD_GAP * (CARD_COLS - 1)) / CARD_COLS;   // 正方形（幅 = 高さ）
constexpr double STAGGER_MS  = 120.0;  // ウィンドウごとの出始めのずれ
constexpr double EXIT_MS     = 300.0;  // ESC で消えるグリッチの長さ
constexpr Uint32 TOAST_MS    = 1600;   // 「購入しました」などの知らせを出す長さ

constexpr SDL_Color BASE_COLOR = {15, 15, 25, 255};
constexpr SDL_Color C_TEXT  = {235, 235, 245, 255};
constexpr SDL_Color C_SUB   = {150, 155, 180, 255};
constexpr SDL_Color C_CYAN  = {0, 255, 255, 255};
constexpr SDL_Color C_GOLD  = {255, 215, 0, 255};
constexpr SDL_Color C_SHORT = {255, 110, 110, 255};   // Cube が足りないときの値段の色

enum class SortMode{ Recommend = 0, Cheap, Expensive, Name };
constexpr int SORT_COUNT = 4;
constexpr const char* SORT_NAMES[SORT_COUNT] = {"おすすめ", "安い順", "高い順", "名前順"};
enum class FilterMode{ All = 0, NotOwned, Owned };
constexpr int FILTER_COUNT = 3;
constexpr const char* FILTER_NAMES[FILTER_COUNT] = {"すべて", "未購入", "購入済み"};

// 文字：y は縦の真ん中、align は 0 = 左・1 = 真ん中・2 = 右
inline void drawText(SDL_Renderer* r, TTF_Font* font, const std::string& text, SDL_Color c, int x, int y, int align = 0, int maxW = 0){
    if(!font || text.empty()) return;
    SDL_Surface* s = TTF_RenderUTF8_Blended(font, text.c_str(), SDL_Color{c.r, c.g, c.b, 255});
    if(!s) return;
    if(SDL_Texture* t = SDL_CreateTextureFromSurface(r, s)){
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        SDL_SetTextureAlphaMod(t, c.a);   // 薄くするのは、色の a で
        SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
        float sc = 1.0f;
        if(maxW > 0 && s->w > maxW) sc = static_cast<float>(maxW) / s->w;   // 入らないときは縮める
        const int w = static_cast<int>(s->w * sc), h = static_cast<int>(s->h * sc);
        const int left = (align == 0) ? x : (align == 1 ? x - w / 2 : x - w);
        SDL_Rect dst = {left, y - h / 2, w, h};
        SDL_RenderCopy(r, t, nullptr, &dst);
        SDL_DestroyTexture(t);
    }
    SDL_FreeSurface(s);
}

inline bool pointIn(const SDL_Rect& r, int x, int y){
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

// 透明な絵（premultiplied で中身が入る前提の混ぜ方。MenuScene.cpp と同じ）
inline SDL_Texture* makeLayer(SDL_Renderer* r){
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, SCREEN_W, SCREEN_H);
    if(t){
        const SDL_BlendMode pm = SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
            SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
        if(SDL_SetTextureBlendMode(t, pm) != 0) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
    }
    return t;
}
inline SDL_Texture* beginLayer(SDL_Renderer* r, SDL_Texture* layer){
    SDL_Texture* prev = SDL_GetRenderTarget(r);
    SDL_SetRenderTarget(r, layer);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
    SDL_RenderClear(r);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    return prev;
}

// 英字の大文字・小文字を区別しない比べのため、小文字にする
inline std::string lower(std::string s){
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    return s;
}
// UTF-8 の最後の 1 文字を消す
inline void popUtf8(std::string& s){
    if(s.empty()) return;
    size_t i = s.size() - 1;
    while(i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) i--;
    s.erase(i);
}

// =====================================================================
//  立体のマーク
//    マークは「厚みのある板（凸の多角形を z0〜z1 に押し出したもの）」の集まり（ShopPrism）。
//    座標は -1〜1（y は下がプラス）。Y 軸のまわりに angle だけ回し、少し上から見下ろすように X 軸のまわりに tilt だけ傾けて、
//    遠近（PERSPECTIVE）をつけて画面に写す。
//    面（手前・奥のふた、横の面）を、奥から順に塗る（画家のアルゴリズム。順番は drawShopMark の中）。横の面は向きで明るさを変える
// =====================================================================
struct ShopPrism{
    std::vector<SDL_FPoint> poly;   // 凸の多角形（時計回り・反時計回りどちらでもよい）
    float z0 = -0.15f, z1 = 0.15f;  // 厚み（z0 が手前）
    SDL_Color col = {255, 255, 255, 255};
};
constexpr float PERSPECTIVE = 4.0f;   // 小さいほど遠近が強い

inline std::vector<SDL_FPoint> rectPoly(float x0, float y0, float x1, float y1){
    return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
}
inline std::vector<SDL_FPoint> ellipsePoly(float cx, float cy, float rx, float ry, float rotDeg = 0.0f, int n = 16){
    std::vector<SDL_FPoint> v;
    const float a = rotDeg * 3.14159265f / 180.0f;
    for(int i = 0; i < n; i++){
        const float t = i * 2.0f * 3.14159265f / n;
        const float x = std::cos(t) * rx, y = std::sin(t) * ry;
        v.push_back({cx + x * std::cos(a) - y * std::sin(a), cy + x * std::sin(a) + y * std::cos(a)});
    }
    return v;
}
inline std::vector<SDL_FPoint> roundRectPoly(float x0, float y0, float x1, float y1, float rad, int seg = 4){
    // 右上 → 右下 → 左下 → 左上 の角を、順に丸く回る（y は下がプラス）
    std::vector<SDL_FPoint> v;
    const float cx[4] = {x1 - rad, x1 - rad, x0 + rad, x0 + rad};
    const float cy[4] = {y0 + rad, y1 - rad, y1 - rad, y0 + rad};
    const float start[4] = {-90.0f, 0.0f, 90.0f, 180.0f};
    for(int c = 0; c < 4; c++){
        for(int i = 0; i <= seg; i++){
            const float t = (start[c] + i * 90.0f / seg) * 3.14159265f / 180.0f;
            v.push_back({cx[c] + std::cos(t) * rad, cy[c] + std::sin(t) * rad});
        }
    }
    return v;
}
// 8 分音符（玉・棒・旗）。(ox, oy) を中心に k 倍
inline void addEighthNote(std::vector<ShopPrism>& out, float ox, float oy, float k, float z0, float z1, SDL_Color col){
    auto P = [&](float x, float y){ return SDL_FPoint{ox + x * k, oy + y * k}; };
    ShopPrism head; head.z0 = z0; head.z1 = z1; head.col = col;
    for(const auto& p : ellipsePoly(-0.22f, 0.5f, 0.3f, 0.21f, -22.0f)) head.poly.push_back(P(p.x, p.y));
    ShopPrism stem; stem.z0 = z0; stem.z1 = z1; stem.col = col;
    for(const auto& p : rectPoly(0.0f, -0.75f, 0.1f, 0.48f)) stem.poly.push_back(P(p.x, p.y));
    ShopPrism flag; flag.z0 = z0; flag.z1 = z1; flag.col = col;
    flag.poly = {P(0.1f, -0.75f), P(0.5f, -0.38f), P(0.5f, -0.12f), P(0.1f, -0.45f)};
    out.push_back(head);
    out.push_back(stem);
    out.push_back(flag);
}

// 種類ごとのマークの形
inline std::vector<ShopPrism> shopMarkShape(ShopKind kind){
    // 色は全部 Cube の色（HOLO_WINDOW_COLOR）とその暗い色だけ。明るさの違いで形を見せる
    std::vector<ShopPrism> m;
    const SDL_Color cube = HOLO_WINDOW_COLOR;
    const SDL_Color dark = {static_cast<Uint8>(cube.r * 0.28f), static_cast<Uint8>(cube.g * 0.28f), static_cast<Uint8>(cube.b * 0.28f), 255};
    const SDL_Color white = cube;
    switch(kind){
        case ShopKind::Music:{
            // フォルダ（タブ付き）と、その手前の面に 8 分音符
            const SDL_Color folder = cube;
            ShopPrism body; body.poly = rectPoly(-0.9f, -0.5f, 0.9f, 0.72f); body.z0 = -0.14f; body.z1 = 0.14f; body.col = folder;
            ShopPrism tab;  tab.poly = {{-0.9f, -0.72f}, {-0.28f, -0.72f}, {-0.12f, -0.5f}, {-0.9f, -0.5f}}; tab.z0 = -0.1f; tab.z1 = 0.14f; tab.col = folder;
            m.push_back(tab);
            m.push_back(body);
            addEighthNote(m, 0.02f, 0.12f, 0.62f, -0.24f, -0.14f, dark);   // 暗い色で、フォルダの面に彫ったように
            break;
        }
        case ShopKind::Skin:{
            // ふつうのノーツ（角の丸い横長の板）
            ShopPrism note; note.poly = roundRectPoly(-0.85f, -0.22f, 0.85f, 0.22f, 0.12f); note.z0 = -0.18f; note.z1 = 0.18f; note.col = white;
            m.push_back(note);
            break;
        }
        case ShopKind::Lane:{
            // 4 レーンのプレイ画面：暗い板・レーンの線・判定ライン・ノーツ
            ShopPrism base; base.poly = rectPoly(-0.8f, -0.95f, 0.8f, 0.95f); base.z0 = 0.0f; base.z1 = 0.08f; base.col = dark;
            m.push_back(base);
            for(int i = 0; i <= 4; i++){
                const float x = -0.8f + i * 0.4f;
                ShopPrism line; line.poly = rectPoly(x - 0.025f, -0.95f, x + 0.025f, 0.95f); line.z0 = -0.05f; line.z1 = 0.0f; line.col = cube;
                m.push_back(line);
            }
            ShopPrism judge; judge.poly = rectPoly(-0.8f, 0.55f, 0.8f, 0.62f); judge.z0 = -0.06f; judge.z1 = 0.0f; judge.col = cube;
            m.push_back(judge);
            ShopPrism note1; note1.poly = roundRectPoly(-0.37f, -0.35f, -0.03f, -0.22f, 0.04f, 2); note1.z0 = -0.12f; note1.z1 = 0.0f; note1.col = white;
            ShopPrism note2; note2.poly = roundRectPoly(0.43f, 0.12f, 0.77f, 0.25f, 0.04f, 2); note2.z0 = -0.12f; note2.z1 = 0.0f; note2.col = white;
            m.push_back(note1);
            m.push_back(note2);
            break;
        }
        case ShopKind::Sound:{
            // ドットでできた 8 分音符（1 つの '#' が 1 つの小さな立方体）
            static const char* DOTS[9] = {
                "...##..",
                "...#.#.",
                "...#..#",
                "...#..#",
                "...#...",
                "...#...",
                ".###...",
                "####...",
                ".##....",
            };
            const float cell = 0.22f;
            for(int r = 0; r < 9; r++){
                for(int c = 0; c < 7; c++){
                    if(DOTS[r][c] != '#') continue;
                    const float x = (c - 3.0f) * cell, y = (r - 4.0f) * cell;
                    ShopPrism d; d.poly = rectPoly(x - cell * 0.4f, y - cell * 0.4f, x + cell * 0.4f, y + cell * 0.4f);
                    d.z0 = -cell * 0.4f; d.z1 = cell * 0.4f; d.col = cube;
                    m.push_back(d);
                }
            }
            break;
        }
    }
    return m;
}

// マークを (cx, cy) に、大きさ size（-1〜1 が size/2）で、Y 軸のまわりに angle 回して描く
inline void drawShopMark(SDL_Renderer* r, const std::vector<ShopPrism>& shape, float cx, float cy, float size, float angle,
                         float tilt = 0.25f, float alpha = 1.0f){
    // 塗る順番：
    //   板どうし … 厚みの位置（z）の層で、奥の層から（フォルダの上の音符のような「貼ってある物」が、フォルダに隠れないように）。
    //              同じ層の中は、真ん中の遠い順（ドットの音符の立方体どうし）
    //   1 枚の板 … 奥のふた → 横の面（遠い順）→ 手前のふた
    struct Face{ std::vector<SDL_FPoint> pts; float depth; SDL_Color col; };
    struct Block{ float layer; float depth; std::vector<Face> faces; };
    std::vector<Block> blocks;
    const float ca = std::cos(angle), sa = std::sin(angle);
    const float half = size * 0.5f;
    const float ct = std::cos(tilt), st = std::sin(tilt);
    auto project = [&](float x, float y, float z, float& depth){
        const float X  = x * ca + z * sa;
        const float Z0 = -x * sa + z * ca;
        const float Y  = y * ct - Z0 * st;   // 上から見下ろす傾き
        const float Z  = y * st + Z0 * ct;
        depth = Z;
        const float p = PERSPECTIVE / (PERSPECTIVE + Z);
        return SDL_FPoint{cx + X * p * half, cy + Y * p * half};
    };
    auto shade = [&](SDL_Color c, float k){
        return SDL_Color{static_cast<Uint8>(std::min(255.0f, c.r * k)), static_cast<Uint8>(std::min(255.0f, c.g * k)),
                         static_cast<Uint8>(std::min(255.0f, c.b * k)), static_cast<Uint8>(c.a * alpha)};
    };
    const bool frontA = ca > 0.0f;   // z0 側（手前）のふたが、こちらを向いているか
    for(const auto& pr : shape){
        const size_t n = pr.poly.size();
        if(n < 3) continue;
        Block bl;
        std::vector<SDL_FPoint> a(n), b(n);
        std::vector<float> da(n), db(n);
        float sumA = 0.0f, sumB = 0.0f;
        for(size_t i = 0; i < n; i++){
            a[i] = project(pr.poly[i].x, pr.poly[i].y, pr.z0, da[i]);
            b[i] = project(pr.poly[i].x, pr.poly[i].y, pr.z1, db[i]);
            sumA += da[i];
            sumB += db[i];
        }
        const Face capA = {a, sumA / n, shade(pr.col, frontA ? 1.0f : 0.55f)};
        const Face capB = {b, sumB / n, shade(pr.col, frontA ? 0.55f : 1.0f)};
        std::vector<Face> sides;
        for(size_t i = 0; i < n; i++){
            const size_t j = (i + 1) % n;
            const float ex = pr.poly[j].x - pr.poly[i].x, ey = pr.poly[j].y - pr.poly[i].y;
            const float len = std::max(1e-5f, std::sqrt(ex * ex + ey * ey));
            const float k = 0.5f + 0.35f * std::fabs(ey / len * sa) + 0.15f * std::fabs(ex / len);
            sides.push_back({{a[i], a[j], b[j], b[i]}, (da[i] + da[j] + db[i] + db[j]) * 0.25f, shade(pr.col, k)});
        }
        std::stable_sort(sides.begin(), sides.end(), [](const Face& x, const Face& y){ return x.depth > y.depth; });
        bl.faces.push_back(frontA ? capB : capA);   // 奥のふた
        for(auto& f : sides) bl.faces.push_back(std::move(f));
        bl.faces.push_back(frontA ? capA : capB);   // 手前のふた
        bl.layer = (pr.z0 + pr.z1) * 0.5f * (frontA ? 1.0f : -1.0f);   // 大きいほど奥の層
        bl.depth = (sumA + sumB) / (2.0f * n);
        blocks.push_back(std::move(bl));
    }
    std::stable_sort(blocks.begin(), blocks.end(), [](const Block& x, const Block& y){
        if(std::fabs(x.layer - y.layer) > 0.01f) return x.layer > y.layer;
        return x.depth > y.depth;
    });
    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    for(const auto& bl : blocks){
        for(const auto& f : bl.faces){
            const int base = static_cast<int>(v.size());
            for(const auto& p : f.pts) v.push_back({p, f.col, {0, 0}});
            for(size_t i = 1; i + 1 < f.pts.size(); i++){
                idx.push_back(base);
                idx.push_back(base + static_cast<int>(i));
                idx.push_back(base + static_cast<int>(i) + 1);
            }
        }
    }
    if(!idx.empty()) SDL_RenderGeometry(r, nullptr, v.data(), static_cast<int>(v.size()), idx.data(), static_cast<int>(idx.size()));
}

// 正方形の枠（中心 cx, cy・1 辺 size・angle だけ回す・太さ thick）
inline void drawSquareOutline(SDL_Renderer* r, float cx, float cy, float size, float angle, float thick, SDL_Color c){
    SDL_Vertex v[8];
    int idx[24];
    const float cs = std::cos(angle), sn = std::sin(angle);
    const float lx[4] = {-1.0f, 1.0f, 1.0f, -1.0f}, ly[4] = {-1.0f, -1.0f, 1.0f, 1.0f};
    const float ro = size * 0.5f + thick * 0.5f, ri = size * 0.5f - thick * 0.5f;
    for(int k = 0; k < 4; k++){
        v[k * 2]     = {{cx + (lx[k] * cs - ly[k] * sn) * ro, cy + (lx[k] * sn + ly[k] * cs) * ro}, c, {0, 0}};
        v[k * 2 + 1] = {{cx + (lx[k] * cs - ly[k] * sn) * ri, cy + (lx[k] * sn + ly[k] * cs) * ri}, c, {0, 0}};
    }
    int n = 0;
    for(int k = 0; k < 4; k++){
        const int o0 = k * 2, i0 = o0 + 1, o1 = ((k + 1) % 4) * 2, i1 = o1 + 1;
        idx[n++] = o0; idx[n++] = o1; idx[n++] = i1;
        idx[n++] = o0; idx[n++] = i1; idx[n++] = i0;
    }
    SDL_RenderGeometry(r, nullptr, v, 8, idx, 24);
}

// =====================================================================
//  マークをブラウン管に通したように描く
//    1. マークを小さな絵（MARK_TEX × MARK_TEX、透明）に描く
//    2. 絵を、左に赤・右に青でうすくずらして重ねる（にじみ）
//    3. 本体は、横の細い帯に分けて貼り、MARK_LINE_GAP 本に 1 本を薄くする（走査線。マークのある所だけに線が出る）。
//       線はゆっくり下へ流れ、全体の明るさを少しゆらす
//    4. ときどき（MARK_GLITCH_SLOT_MS ごとに MARK_GLITCH_CHANCE の確率）、横の帯が左右にずれる（カードごとに起きる時が違う）
//    ※ 描く先を切り替えると切り抜きの範囲が外れるので、戻したあと clip を付け直す
// =====================================================================
constexpr int    MARK_TEX            = 112;    // マークを描く絵の大きさ(px)。ここに 1:1 で描いて、そのまま貼る
constexpr int    CRT_BIG             = 384;    // 曲のカードの回る四角を描く絵の大きさ(px)（手に持って大きくなったカードでも入る）
constexpr int    MARK_LINE_GAP       = 3;
constexpr float  MARK_LINE_DIM       = 0.45f;  // 走査線の所の濃さ（ほかを 1 として）
constexpr double MARK_LINE_SPEED     = 6.0;    // 走査線が流れる速さ(px/秒)
constexpr Uint32 MARK_GLITCH_SLOT_MS = 80;
constexpr double MARK_GLITCH_CHANCE  = 0.04;

inline double markHash01(uint32_t x){
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return (x & 0xFFFFFF) / static_cast<double>(0x1000000);
}

// 絵 tex（texSize × texSize、透明。中身は描いてある）を、(cx, cy) を中心にブラウン管を通したように貼る
inline void drawCrtTex(SDL_Renderer* r, SDL_Texture* tex, int texSize, float cx, float cy, uint32_t seed, const SDL_Rect* clip){
    const Uint32 ticks = SDL_GetTicks();
    const int off = static_cast<int>(std::fmod(ticks / 1000.0 * MARK_LINE_SPEED, static_cast<double>(MARK_LINE_GAP)));
    if(clip) SDL_RenderSetClipRect(r, clip);

    const float t = ticks / 1000.0f;
    const float flick = 0.9f + 0.1f * std::sin(t * 9.0f + seed * 0.7f) * std::sin(t * 3.1f + seed);
    const SDL_FRect dst = {cx - texSize * 0.5f, cy - texSize * 0.5f, static_cast<float>(texSize), static_cast<float>(texSize)};
    auto blit = [&](float dx, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 a){
        SDL_SetTextureColorMod(tex, cr, cg, cb);
        SDL_SetTextureAlphaMod(tex, a);
        SDL_FRect d = dst;
        d.x += dx;
        SDL_RenderCopyF(r, tex, nullptr, &d);
    };
    // にじみ（赤を左・青を右）→ 本体
    blit(-2.0f, 255, 70, 100, 60);
    blit( 2.0f, 70, 190, 255, 60);
    const Uint8 mainA = static_cast<Uint8>(225.0f * flick);
    const uint32_t gk = (ticks / MARK_GLITCH_SLOT_MS) * 2654435761u + seed * 40503u;
    if(markHash01(gk) < MARK_GLITCH_CHANCE){
        // グリッチ：横の帯を 1 本ずらして貼る（ほかの所はふつうに）
        const int gh = 8 + static_cast<int>(markHash01(gk + 1u) * 18.0);
        const int gy = static_cast<int>(markHash01(gk + 2u) * (texSize - gh));
        const float gs = (markHash01(gk + 3u) < 0.5 ? -1.0f : 1.0f) * (4.0f + 7.0f * static_cast<float>(markHash01(gk + 4u)));
        SDL_SetTextureColorMod(tex, 255, 255, 255);
        SDL_SetTextureAlphaMod(tex, mainA);
        const SDL_Rect top = {0, 0, texSize, gy}, band = {0, gy, texSize, gh}, bot = {0, gy + gh, texSize, texSize - gy - gh};
        const SDL_FRect dTop = {dst.x, dst.y, dst.w, static_cast<float>(gy)};
        const SDL_FRect dBand = {dst.x + gs, dst.y + gy, dst.w, static_cast<float>(gh)};
        const SDL_FRect dBot = {dst.x, dst.y + gy + gh, dst.w, static_cast<float>(texSize - gy - gh)};
        SDL_RenderCopyF(r, tex, &top, &dTop);
        SDL_RenderCopyF(r, tex, &bot, &dBot);
        SDL_SetTextureColorMod(tex, 255, 90, 120);
        SDL_FRect dBandR = dBand; dBandR.x -= 3.0f;
        SDL_RenderCopyF(r, tex, &band, &dBandR);
        SDL_SetTextureColorMod(tex, 90, 200, 255);
        SDL_FRect dBandB = dBand; dBandB.x += 3.0f;
        SDL_RenderCopyF(r, tex, &band, &dBandB);
        SDL_SetTextureColorMod(tex, 255, 255, 255);
        SDL_RenderCopyF(r, tex, &band, &dBand);
    }
    else{
        // 走査線：MARK_LINE_GAP 行ごとに、1 行だけ薄く貼る（そのほかの行はまとめて 1 回で貼る）
        SDL_SetTextureColorMod(tex, 255, 255, 255);
        for(int y = off - MARK_LINE_GAP; y < texSize; y += MARK_LINE_GAP){
            const int y0 = std::max(0, y), yLine = y + MARK_LINE_GAP - 1;   // 帯の最後の 1 行が線
            if(yLine - y0 > 0){
                SDL_SetTextureAlphaMod(tex, mainA);
                const SDL_Rect src = {0, y0, texSize, std::min(yLine, texSize) - y0};
                const SDL_FRect d = {dst.x, dst.y + y0, dst.w, static_cast<float>(src.h)};
                if(src.h > 0) SDL_RenderCopyF(r, tex, &src, &d);
            }
            if(yLine >= 0 && yLine < texSize){
                SDL_SetTextureAlphaMod(tex, static_cast<Uint8>(mainA * MARK_LINE_DIM));
                const SDL_Rect src = {0, yLine, texSize, 1};
                const SDL_FRect d = {dst.x, dst.y + yLine, dst.w, 1.0f};
                SDL_RenderCopyF(r, tex, &src, &d);
            }
        }
    }
    SDL_SetTextureColorMod(tex, 255, 255, 255);
    SDL_SetTextureAlphaMod(tex, 255);
}


// 絵 tex を空にして、描く先にする（戻す先を返す）
inline SDL_Texture* beginCrtTex(SDL_Renderer* r, SDL_Texture* tex){
    SDL_Texture* prev = SDL_GetRenderTarget(r);
    SDL_SetRenderTarget(r, tex);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
    SDL_RenderClear(r);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    return prev;
}

//   texSize：tex の大きさ（ふつうは MARK_TEX。手に持って大きくなったカードは CRT_BIG の絵を使う）
inline void drawCrtMark(SDL_Renderer* r, SDL_Texture* tex, const std::vector<ShopPrism>& shape, float cx, float cy, float size,
                        float angle, float tilt, uint32_t seed, const SDL_Rect* clip, int texSize = MARK_TEX){
    if(!tex){
        drawShopMark(r, shape, cx, cy, size, angle, tilt);
        return;
    }
    SDL_Texture* prev = beginCrtTex(r, tex);
    drawShopMark(r, shape, texSize * 0.5f, texSize * 0.5f, size, angle, tilt);
    SDL_SetRenderTarget(r, prev);
    drawCrtTex(r, tex, texSize, cx, cy, seed, clip);
}

// 曲のカードの小さい四角：Cube の色の枠（回る）を、ブラウン管を通したように描く
//   tex は CRT_BIG × CRT_BIG。回った四角の対角線（1 辺の √2 倍）が入るように、size は CRT_BIG / 1.5 まで
inline void drawCrtSquare(SDL_Renderer* r, SDL_Texture* tex, float cx, float cy, float size, float angle, uint32_t seed, const SDL_Rect* clip){
    const SDL_Color cube = HOLO_WINDOW_COLOR;
    if(!tex){
        drawSquareOutline(r, cx, cy, size, angle, 3.0f, cube);
        return;
    }
    size = std::min(size, CRT_BIG / 1.5f);
    SDL_Texture* prev = beginCrtTex(r, tex);
    const float c = CRT_BIG * 0.5f;
    drawSquareOutline(r, c, c, size + 10.0f, angle, 7.0f, SDL_Color{cube.r, cube.g, cube.b, 40});   // まわりのにじみ
    drawSquareOutline(r, c, c, size, angle, 3.0f, cube);
    SDL_SetRenderTarget(r, prev);
    drawCrtTex(r, tex, CRT_BIG, cx, cy, seed, clip);
}

// =====================================================================
//  難易度のマーク（選曲画面の drawDiffMark と同じ見た目：難易度の色の回る四角 ＋ 白い枠の四角。ゆらぎ・ときどきグリッチ）
//    SHOP で出すのは EASY・HARD・MASTER だけ（名前にその言葉が入っている難易度。色も選曲画面と同じ）
// =====================================================================
struct ShopDiff{
    std::string name, level, creator;
    SDL_Color color;
    int rank;            // 0 = EASY、1 = HARD、2 = MASTER（この順に並べる）
};
// 名前から EASY・HARD・MASTER のどれかを決める（選曲画面と同じく MASTER を先に見る）。どれでもなければ -1
inline int shopDiffRank(const std::string& name, SDL_Color& color){
    std::string up = name;
    for(char& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if(up.find("MASTER") != std::string::npos){ color = {200, 110, 255, 255}; return 2; }
    if(up.find("HARD")   != std::string::npos){ color = {255, 170,  60, 255}; return 1; }
    if(up.find("NORMAL") != std::string::npos) return -1;
    if(up.find("EASY")   != std::string::npos){ color = { 80, 220, 120, 255}; return 0; }
    return -1;
}

// 難易度の名前に「6LINE」が入っているか（大文字・小文字、間の空白・-・_ は気にしない）→ マークを六角形に
//   選曲画面（SelectScene.cpp の isSixLineDifficulty）と同じ決め方
inline bool shopIsSixLine(const std::string& name){
    std::string up;
    for(char ch : name){
        if(ch == ' ' || ch == '-' || ch == '_') continue;
        up += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return up.find("6LINE") != std::string::npos;
}

inline void drawDiffMark(SDL_Renderer* renderer, float cx, float cy, float size, SDL_Color c, double alphaMul, uint32_t salt, bool hex = false){
    //   hex = true（6LINE）：色の形と白い枠を、四角ではなく六角形にする（同じくらいの大きさに見えるよう半径を合わせる）
    const Uint32 ticks = SDL_GetTicks();
    const float t = ticks / 1000.0f;
    const float ang = t * 1.1f + salt * 0.7f;
    const HoloFx holo = holoNow();
    const float flick = holo.flicker * (0.88f + 0.12f * std::sin(t * 9.0f + salt));
    const uint32_t slot = ticks / 60u;
    const bool gl = holo.glitch || holoHash01(slot * 31u + salt * 7u) < 0.07;
    const float gx = gl ? static_cast<float>(holoHash01(slot * 13u + salt) * 2.0 - 1.0) * size * 0.12f : 0.0f;
    const float a = static_cast<float>(std::clamp(alphaMul, 0.0, 1.0)) * 255.0f * flick;
    const int n = hex ? 6 : 4;                                   // 角の数
    const float cornerK = hex ? 1.12f : 1.41421356f;             // 中心から角までの長さ（四角の半分の大きさの何倍か）
    const float base = hex ? 0.0f : 0.785398f;                   // 四角は 45° から（今までと同じ向き）

    std::vector<SDL_Vertex> v;
    std::vector<int> idx;
    // 塗った多角形（中心からの扇）
    auto poly = [&](float x, float y, float half, float th, SDL_Color col){
        const int b0 = static_cast<int>(v.size());
        v.push_back({{x, y}, col, {0, 0}});
        for(int k = 0; k < n; k++){
            const float q = th + base + 6.2831853f * k / n;
            v.push_back({{x + std::cos(q) * half * cornerK, y + std::sin(q) * half * cornerK}, col, {0, 0}});
        }
        for(int k = 0; k < n; k++){ idx.push_back(b0); idx.push_back(b0 + 1 + k); idx.push_back(b0 + 1 + (k + 1) % n); }
    };
    const float half = size * 0.5f;
    if(gl){
        const Uint8 ga = static_cast<Uint8>(a * 0.35f);
        poly(cx + gx - 3.0f, cy, half, ang, SDL_Color{255, 40, 60, ga});
        poly(cx + gx + 3.0f, cy, half, ang, SDL_Color{40, 200, 255, ga});
    }
    poly(cx + gx, cy, half, ang, SDL_Color{c.r, c.g, c.b, static_cast<Uint8>(a * 0.62f)});

    // 白い枠（逆向きに回る）
    const float rOut = (size * 0.31f + 1.0f) * cornerK;
    const float rIn  = (size * 0.31f - 1.0f) * cornerK;
    const float th = -ang * 1.4f;
    const SDL_Color wc = {255, 255, 255, static_cast<Uint8>(a * 0.9f)};
    const int b0 = static_cast<int>(v.size());
    for(int k = 0; k < n; k++){
        const float q = th + base + 6.2831853f * k / n;
        v.push_back({{cx + gx + std::cos(q) * rOut, cy + std::sin(q) * rOut}, wc, {0, 0}});
        v.push_back({{cx + gx + std::cos(q) * rIn,  cy + std::sin(q) * rIn},  wc, {0, 0}});
    }
    for(int k = 0; k < n; k++){
        const int o0 = b0 + k * 2, i0 = o0 + 1;
        const int o1 = b0 + ((k + 1) % n) * 2, i1 = o1 + 1;
        idx.insert(idx.end(), {o0, o1, i1, o0, i1, i0});
    }
    SDL_RenderGeometry(renderer, nullptr, v.data(), static_cast<int>(v.size()), idx.data(), static_cast<int>(idx.size()));
}

// =====================================================================
//  Cube の数のウィンドウ（選曲画面と同じ：立方体をクリックで開く／閉じる。立方体の右斜め上）
//    出るときは Cube から作り出し（光の線がそのまま結ぶ線になる）、消えるときはグリッチ
// =====================================================================
struct CubeWin{
    SDL_Texture* layer = nullptr;
    double appear = 0.0;
    Uint32 lastTick = 0;
    long long total = 0;
};
inline void drawCubeWin(SDL_Renderer* renderer, CubeWin& cw, TTF_Font* font, TTF_Font* labelFont, float cubeX, float cubeY){
    const Uint32 now = SDL_GetTicks();
    const double dt = (cw.lastTick == 0) ? 0.0 : std::min<double>(now - cw.lastTick, 100.0);
    cw.lastTick = now;
    const double before = cw.appear;
    if(g_showcase.windowOpen) cw.appear = std::min(1.0, cw.appear + dt / QuarryReveal::TOTAL_MS);
    else                      cw.appear = std::max(0.0, cw.appear - dt / 160.0);
    if(cw.appear <= 0.0) return;
    if(before <= 0.0) cw.total = loadCubeWallet();   // 開き始めた瞬間に読み直す（買った分も入る）

    const std::string numText = std::to_string(cw.total);
    int numW = 0, numH = 0;
    if(font) TTF_SizeUTF8(font, numText.c_str(), &numW, &numH);
    const float iconSize = std::max(12.0f, numH * 0.6f);
    const int contentW = 24 + numW + 18 + static_cast<int>(iconSize * 1.5f) + 24;
    const int winW = std::max(320, contentW);
    const SDL_Rect win = {static_cast<int>(cubeX + 110.0f), static_cast<int>(cubeY - 120.0f) - 130, winW, 130};
    const SDL_Color lineCol = HOLO_WINDOW_COLOR;

    auto drawWindow = [&](bool withLine){
        if(withLine) drawThickLine(renderer, cubeX, cubeY, static_cast<float>(win.x), static_cast<float>(win.y + win.h), 2.5f, lineCol);
        drawHoloWindow(renderer, win, 1.0, true, 3, 0xC0BEu);
        drawText(renderer, labelFont, "TOTAL CUBE", SDL_Color{150, 220, 255, 255}, win.x + 24, win.y + 30);
        const int numY = win.y + 84;
        drawText(renderer, font, numText, SDL_Color{255, 255, 255, 255}, win.x + 24, numY);
        const float t = static_cast<float>(std::fmod(g_showcase.cubeT, 2000.0 * 3.14159265358979));
        const float iconX = win.x + 24 + numW + 18 + iconSize * 0.75f;
        drawCubeMark(renderer, iconX, static_cast<float>(numY), iconSize, t);   // 中に逆回転の小さな立方体（renderGame.h）
    };

    if(cw.appear >= 1.0){
        drawWindow(true);
        return;
    }
    if(!cw.layer) cw.layer = makeLayer(renderer);
    if(!cw.layer){
        drawWindow(true);
        return;
    }
    const bool appearing = g_showcase.windowOpen;
    SDL_Texture* prev = beginLayer(renderer, cw.layer);
    drawWindow(!appearing);
    SDL_SetRenderTarget(renderer, prev);
    if(appearing){
        const SDL_Rect winArea = {win.x - 8, win.y - 8, win.w + 16, win.h + 16};
        QuarryReveal::draw(renderer, cw.layer, win, winArea, cubeX, cubeY, cw.appear * QuarryReveal::TOTAL_MS, true, lineCol, 2.5f);
        return;
    }
    const SDL_Rect area = {static_cast<int>(cubeX) - 4, win.y - 4,
                           win.x + win.w + 4 - (static_cast<int>(cubeX) - 4), static_cast<int>(cubeY) + 4 - (win.y - 4)};
    drawGlitchTexture(renderer, cw.layer, area, cw.appear);
}

} // namespace shopscene

// 前の SHOP（ウィンドウの形）。今は使っていないが、戻したいときのために残してある
[[maybe_unused]] static GameScene shopSceneWindows(SDL_Window* window, SDL_Renderer* renderer, PlayerSettings& playerSettings){
    using namespace shopscene;
    (void)window;

    TTF_Font* titleFont = TTF_OpenFont("fonts/prac.ttf", 52);
    TTF_Font* font      = TTF_OpenFont("fonts/prac.ttf", 34);
    TTF_Font* labelFont = TTF_OpenFont("fonts/prac.ttf", 24);
    TTF_Font* smallFont = TTF_OpenFont("fonts/prac.ttf", 20);
    TTF_Font* numFont   = TTF_OpenFont("fonts/prac.ttf", 52);   // Cube の数のウィンドウの数
    CubeWin cubeWin;
    g_showcase.windowOpen = false;   // 入ったときは閉じた状態から
    std::vector<ShopPrism> markShape[SHOP_KIND_COUNT];
    for(int k = 0; k < SHOP_KIND_COUNT; k++) markShape[k] = shopMarkShape(static_cast<ShopKind>(k));
    auto makeCrtTex = [&](int size){
        SDL_Texture* t = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, size, size);
        if(t){
            SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
        }
        return t;
    };
    SDL_Texture* markTex = makeCrtTex(MARK_TEX);
    SDL_Texture* crtBig  = makeCrtTex(CRT_BIG);   // 曲のカードの回る四角

    ShopCatalog catalog = loadShopCatalog();
    ShopSave save = loadShopSave();
    long long cubes = loadCubeWallet();   // 値段の色（足りるか）と、購入のウィンドウに使う

    // 3 つのウィンドウの出方用（Cube から作り出す）・購入のウィンドウ用・曲の一覧用・消えるとき用
    SDL_Texture* winLayer[3] = {makeLayer(renderer), makeLayer(renderer), makeLayer(renderer)};
    SDL_Texture* purLayer  = makeLayer(renderer);
    SDL_Texture* songLayer = makeLayer(renderer);
    SDL_Texture* exitLayer = makeLayer(renderer);

    int kind = 0;                         // 選んでいる種類（ShopKind の番号）
    int cursor = 0;                       // 見えている一覧の中の番号
    double scroll = 0.0;                  // 一覧のスクロール（px）。なめらかに scrollTarget へ近づける
    double scrollTarget = 0.0;
    std::string search;                   // 探す文字
    bool searching = false;               // 探す欄に文字を打っているか
    SortMode sortMode = SortMode::Recommend;
    FilterMode filterMode = FilterMode::All;

    // 選曲画面から「SHOP へ行く」で来たとき：楽曲の、そのフォルダを選んでおく（曲も分かれば、曲の一覧を開いて選んでおく）
    std::string focusId = g_shopFocusFolder;
    std::string focusSong = g_shopFocusSong;
    g_shopFocusFolder.clear();
    g_shopFocusSong.clear();

    // ----- 手に持つカード -----
    //   クリックしたカードが、元の場所から手元（GENRE_HOLD・PUR_HOLD）へ寄ってきて、少し浮いたまま上下にゆれる。
    //   寄ってきたら、そのカードからウィンドウを作り出す。閉じると、元の場所へ戻る
    struct Held{
        bool active = false;
        int  type = 0;                    // 0 = 品物のカード、1 = ジャンルのカード、2 = 曲のカード
        ShopItem item;                    // 0・1
        int  seed = 0;                    // カードごとに回り方を変える数
        std::string folder;               // 1・2
        int  song = -1;                   // 2：曲の番号
        SDL_FRect from{}, to{};
        Sint64 start = 0;                 // 寄り始める時刻
        bool returning = false;
        Uint32 retStart = 0;
        SDL_FRect retFrom{}, back{};      // 戻り始めた場所・戻る先
    };
    Held genreHeld;                       // 曲の一覧を開いている間の、ジャンルのカード
    Held buyHeld;                         // 購入のウィンドウを開いている間の、カード

    // 曲の一覧のウィンドウ
    struct SongWin{
        bool   open = false;
        bool   closing = false;
        Sint64 openTick = 0;              // 作り出し始める時刻（カードが寄ってきてから）
        Uint32 closeTick = 0;
        std::string folder;
        int    cursor = -1;               // -1 = ALL BUY、0 から = 曲
        double scroll = 0.0, scrollTarget = 0.0;
    } songWin;

    // 購入のウィンドウ
    struct Purchase{
        int type = 0;                     // 0 = 品物（ノーツスキンなど）、1 = ALL BUY、2 = 曲 1 つ
        ShopItem item;
        std::string folder;
        std::vector<std::string> ids;     // 買う曲
        int song = -1;
        std::string name;
        long long price = 0;
    } pur;
    bool purOpen = false, purClosing = false;
    Sint64 purOpenTick = 0;
    Uint32 purCloseTick = 0;
    int purChoice = 0;                    // 0 = 購入する、1 = やめる
    std::vector<ShopDiff> purDiffs;       // 曲の難易度（EASY・HARD・MASTER だけ。マークで出す）
    Mix_Chunk* sndChunk = nullptr;        // ノーツ音の購入のウィンドウで鳴らす音
    Uint32 sndPlayTick = 0;               // 最後に鳴らした時刻（マークが少しはずむ）
    Mix_Music* pvMusic = nullptr;         // 曲の試聴
    SongPreview pv;
    bool pvStarted = false;

    std::map<std::string, SDL_Texture*> jacketCache;   // 曲の id → ジャケット（無ければ nullptr を入れておく）

    std::string toast;                    // 知らせ（購入しました など）
    Uint32 toastTick = 0;
    SDL_Color toastColor = C_CYAN;

    const Uint32 enterTick = SDL_GetTicks();
    bool exiting = false;
    Uint32 exitTick = 0;
    GameScene nextScene = g_shopReturnScene;
    bool running = true;

    // 今の種類・探す文字・並べ方・絞り込みで見える品物（catalog.goods[kind] の番号の並び）
    auto buildView = [&](){
        std::vector<int> v;
        const auto& goods = catalog.goods[kind];
        const std::string q = lower(search);
        for(int i = 0; i < static_cast<int>(goods.size()); i++){
            const ShopItem& g = goods[i];
            if(!q.empty() && lower(g.name).find(q) == std::string::npos && lower(g.desc).find(q) == std::string::npos) continue;
            const bool own = isShopOwned(catalog, save, g);
            if(filterMode == FilterMode::NotOwned && own) continue;
            if(filterMode == FilterMode::Owned && !own) continue;
            v.push_back(i);
        }
        std::stable_sort(v.begin(), v.end(), [&](int a, int b){
            const ShopItem& x = goods[a];
            const ShopItem& y = goods[b];
            switch(sortMode){
                case SortMode::Cheap:     return x.price != y.price ? x.price < y.price : x.order < y.order;
                case SortMode::Expensive: return x.price != y.price ? x.price > y.price : x.order < y.order;
                case SortMode::Name:      return x.name < y.name;
                default:                  return x.order < y.order;
            }
        });
        return v;
    };
    std::vector<int> view = buildView();

    // 並びが変わっても、選んでいた品物を選んだままにする
    auto rebuild = [&](){
        std::string keep;
        if(cursor >= 0 && cursor < static_cast<int>(view.size())) keep = catalog.goods[kind][view[cursor]].id;
        view = buildView();
        cursor = 0;
        for(int i = 0; i < static_cast<int>(view.size()); i++) if(catalog.goods[kind][view[i]].id == keep) cursor = i;
    };
    auto setKind = [&](int k){
        if(k == kind) return;
        kind = k;
        cursor = 0;
        scroll = scrollTarget = 0.0;
        view = buildView();
    };
    if(!focusId.empty()){
        kind = static_cast<int>(ShopKind::Music);
        view = buildView();
        for(int i = 0; i < static_cast<int>(view.size()); i++) if(catalog.goods[kind][view[i]].id == focusId) cursor = i;
    }

    // カード i の四角（3 列に並べる。1 行ずつスクロール）
    auto cardRect = [&](int i){
        const int col = i % CARD_COLS, row = i / CARD_COLS;
        return SDL_Rect{ITEM_WIN.x + LIST_PAD + col * (CARD_H + CARD_GAP),
                        ITEM_WIN.y + LIST_PAD + row * (CARD_H + CARD_GAP) - static_cast<int>(std::lround(scroll)), CARD_H, CARD_H};
    };
    auto maxScroll = [&](){
        const int rows = (static_cast<int>(view.size()) + CARD_COLS - 1) / CARD_COLS;
        return std::max(0.0, rows * static_cast<double>(CARD_H + CARD_GAP) - CARD_GAP - (ITEM_WIN.h - LIST_PAD * 2));
    };
    // 選んでいるカードが見える所までスクロールする
    auto keepVisible = [&](){
        const double top = (cursor / CARD_COLS) * static_cast<double>(CARD_H + CARD_GAP);
        const double viewH = ITEM_WIN.h - LIST_PAD * 2;
        if(top < scrollTarget) scrollTarget = top;
        if(top + CARD_H > scrollTarget + viewH) scrollTarget = top + CARD_H - viewH;
        scrollTarget = std::clamp(scrollTarget, 0.0, maxScroll());
    };
    keepVisible();
    scroll = scrollTarget;

    auto toF = [](const SDL_Rect& r){ return SDL_FRect{static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.w), static_cast<float>(r.h)}; };
    auto toI = [](const SDL_FRect& r){
        return SDL_Rect{static_cast<int>(std::lround(r.x)), static_cast<int>(std::lround(r.y)), static_cast<int>(std::lround(r.w)), static_cast<int>(std::lround(r.h))};
    };

    // ----- 手に持つカードの位置 -----
    auto heldStarted = [&](const Held& h){ return h.active && static_cast<Sint64>(SDL_GetTicks()) >= h.start; };
    //   lift：どれだけ持ち上がっているか（0 = 元の場所、1 = 手元）。影の濃さとずれに使う
    auto heldRect = [&](const Held& h, float& lift){
        const Uint32 now = SDL_GetTicks();
        auto lerp = [](const SDL_FRect& a, const SDL_FRect& b, float k){
            return SDL_FRect{a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.w + (b.w - a.w) * k, a.h + (b.h - a.h) * k};
        };
        if(h.returning){
            const float p = static_cast<float>(std::clamp((now - h.retStart) / RETURN_MS, 0.0, 1.0));
            const float e = p * p * (3.0f - 2.0f * p);
            lift = 1.0f - e;
            return lerp(h.retFrom, h.back, e);
        }
        const double since = static_cast<double>(static_cast<Sint64>(now) - h.start);
        const float p = static_cast<float>(std::clamp(since / FLY_MS, 0.0, 1.0));
        // 少し行き過ぎてから戻る（手に取った感じ）
        const float q = p - 1.0f;
        const float e = 1.0f + 2.4f * q * q * q + 1.4f * q * q;
        lift = p;
        SDL_FRect r = lerp(h.from, h.to, e);
        if(p >= 1.0f) r.y += 5.0f * static_cast<float>(std::sin((since - FLY_MS) / 1000.0 * 2.4));   // 手に持って、ゆっくり上下にゆれる
        return r;
    };
    auto startReturn = [&](Held& h, const SDL_FRect& back){
        if(!h.active || h.returning) return;
        float lift = 0.0f;
        h.retFrom = heldRect(h, lift);
        h.back = back;
        h.returning = true;
        h.retStart = SDL_GetTicks();
    };
    auto heldFinished = [&](const Held& h){ return h.active && h.returning && SDL_GetTicks() - h.retStart >= RETURN_MS; };

    // ----- 曲の一覧のウィンドウ -----
    auto songsOf = [&](const std::string& folder) -> const std::vector<ShopSong>& {
        static const std::vector<ShopSong> none;
        auto it = catalog.songs.find(folder);
        return it != catalog.songs.end() ? it->second : none;
    };
    auto allBuyRect = [&](){ return SDL_Rect{SONG_WIN.x + 30, SONG_WIN.y + 96, SONG_WIN.w - 60, 92}; };
    auto songCardRect = [&](int i){
        const int col = i % SONG_COLS, row = i / SONG_COLS;
        return SDL_Rect{SONG_WIN.x + SONG_PAD + col * (SONG_CARD + SONG_GAP),
                        SONG_LIST_TOP + row * (SONG_CARD + SONG_GAP) - static_cast<int>(std::lround(songWin.scroll)), SONG_CARD, SONG_CARD};
    };
    auto songMaxScroll = [&](){
        const int rows = (static_cast<int>(songsOf(songWin.folder).size()) + SONG_COLS - 1) / SONG_COLS;
        return std::max(0.0, rows * static_cast<double>(SONG_CARD + SONG_GAP) - SONG_GAP - (SONG_LIST_BOTTOM - SONG_LIST_TOP));
    };
    auto keepSongVisible = [&](){
        if(songWin.cursor < 0){
            songWin.scrollTarget = 0.0;
            return;
        }
        const double top = (songWin.cursor / SONG_COLS) * static_cast<double>(SONG_CARD + SONG_GAP);
        const double viewH = SONG_LIST_BOTTOM - SONG_LIST_TOP;
        if(top < songWin.scrollTarget) songWin.scrollTarget = top;
        if(top + SONG_CARD > songWin.scrollTarget + viewH) songWin.scrollTarget = top + SONG_CARD - viewH;
        songWin.scrollTarget = std::clamp(songWin.scrollTarget, 0.0, songMaxScroll());
    };
    // ジャンルのカード（ITEMS の i 番目）を手に取って、曲の一覧を開く。at：カードが寄り始める時刻
    auto openSongWin = [&](int i, Sint64 at, const std::string& selectSong){
        if(i < 0 || i >= static_cast<int>(view.size())) return;
        const ShopItem& it = catalog.goods[kind][view[i]];
        genreHeld = Held{};
        genreHeld.active = true;
        genreHeld.type = 1;
        genreHeld.item = it;
        genreHeld.seed = view[i];
        genreHeld.folder = it.id;
        genreHeld.from = sphereRectToScreen(toF(cardRect(i)));   // 球の上に貼られている、今のカードの場所から
        genreHeld.to = toF(GENRE_HOLD);
        genreHeld.start = at;
        songWin = SongWin{};
        songWin.open = true;
        songWin.openTick = at + static_cast<Sint64>(FLY_MS);
        songWin.folder = it.id;
        const auto& songs = songsOf(it.id);
        for(int k = 0; k < static_cast<int>(songs.size()); k++) if(songs[k].id == selectSong) songWin.cursor = k;
        keepSongVisible();
        songWin.scroll = songWin.scrollTarget;
    };
    auto closeSongWin = [&](){
        if(!songWin.open || songWin.closing) return;
        songWin.closing = true;
        songWin.closeTick = SDL_GetTicks();
        // ジャンルのカードを、ITEMS の今の場所へ戻す（買って並びが変わっていても、そのカードの所へ）
        SDL_FRect back = genreHeld.from;
        for(int i = 0; i < static_cast<int>(view.size()); i++){
            if(kind == static_cast<int>(ShopKind::Music) && catalog.goods[kind][view[i]].id == genreHeld.folder) back = sphereRectToScreen(toF(cardRect(i)));
        }
        startReturn(genreHeld, back);
    };
    // 選曲画面から曲を決めて来たとき：ITEMS のウィンドウができてから、そのカードを手に取って曲の一覧を出す
    if(!focusSong.empty() && cursor >= 0 && cursor < static_cast<int>(view.size()) &&
       kind == static_cast<int>(ShopKind::Music) && catalog.goods[kind][view[cursor]].id == focusId){
        openSongWin(cursor, static_cast<Sint64>(enterTick) + static_cast<Sint64>(QuarryReveal::TOTAL_MS + 80.0), focusSong);
    }

    auto showToast = [&](const std::string& s, SDL_Color c){
        toast = s;
        toastColor = c;
        toastTick = SDL_GetTicks();
    };

    // ----- 購入のウィンドウ -----
    auto stopPreview = [&](){
        pv.stop();
        if(pvMusic){
            Mix_HaltMusic();
            Mix_FreeMusic(pvMusic);
            pvMusic = nullptr;
        }
        pvStarted = false;
    };
    auto clearDiffs = [&](){
        purDiffs.clear();
        if(sndChunk){
            Mix_FreeChunk(sndChunk);
            sndChunk = nullptr;
        }
    };
    // ノーツ音の品物の id（"tap/ファイル名"）→ ファイル名
    auto tapFileOf = [](const std::string& id){
        const std::string prefix = TAP_SOUND_SHOP_PREFIX;
        return id.compare(0, prefix.size(), prefix) == 0 ? id.substr(prefix.size()) : id;
    };
    // 装備している品物の id（ノーツ音は設定のノーツ音から）
    auto equippedIdOf = [&](ShopKind k){
        if(k == ShopKind::Sound){
            const std::string& t = playerSettings.tapSound;
            return (t.empty() || isTapSoundOff(t)) ? std::string() : std::string(TAP_SOUND_SHOP_PREFIX) + t;
        }
        return shopEquippedId(catalog, save, k);
    };
    // 装備する（ノーツ音は設定のノーツ音を変えて保存する → プレイ画面で鳴る）
    auto equip = [&](const ShopItem& it){
        if(it.kind == ShopKind::Sound){
            playerSettings.tapSound = tapFileOf(it.id);
            savePlayerSettings(playerSettings);
            return;
        }
        save.equipped[SHOP_KIND_KEYS[static_cast<int>(it.kind)]] = it.id;
        saveShopSave(save);
    };
    auto fileExists = [](const std::string& p){
        std::error_code ec;
        return std::filesystem::exists(toUtf8Path(p), ec);
    };
    // h：手に取るカード（from は元の場所）。カードが寄ってきてから、そのカードからウィンドウを作り出す
    auto openPurchase = [&](const Purchase& p, Held h){
        stopPreview();
        clearDiffs();
        pur = p;
        purOpen = true;
        purClosing = false;
        purChoice = 0;
        const Sint64 now = static_cast<Sint64>(SDL_GetTicks());
        purOpenTick = now + static_cast<Sint64>(FLY_MS);
        buyHeld = h;
        buyHeld.active = true;
        buyHeld.to = toF(PUR_HOLD);
        buyHeld.start = now;
        if(p.type == 2 && p.song >= 0 && p.song < static_cast<int>(songsOf(p.folder).size())){
            const ShopSong& sg = songsOf(p.folder)[p.song];
            // 難易度：EASY・HARD・MASTER だけを、その順に（選曲画面と同じマークで出す）
            for(const DifficultyInfo& d : listDifficulties(sg.scorePath)){
                ShopDiff sd;
                sd.rank = shopDiffRank(d.name, sd.color);
                if(sd.rank < 0) continue;
                sd.name = d.name;
                sd.level = d.level;
                sd.creator = d.chartCreator;
                purDiffs.push_back(sd);
            }
            std::stable_sort(purDiffs.begin(), purDiffs.end(), [](const ShopDiff& a, const ShopDiff& b){ return a.rank < b.rank; });
            // 試聴：選曲画面と同じ探し方（譜面の "bgm" → 曲名.mp3 → 曲名.wav）。鳴らし始めるのはウィンドウを作り出し始めてから
            std::string path;
            if(!sg.bgm.empty() && fileExists("sounds/" + sg.bgm)) path = "sounds/" + sg.bgm;
            else if(fileExists("sounds/" + sg.title + ".mp3"))   path = "sounds/" + sg.title + ".mp3";
            else if(fileExists("sounds/" + sg.title + ".wav"))   path = "sounds/" + sg.title + ".wav";
            if(!path.empty()) pvMusic = Mix_LoadMUS(path.c_str());
        }
        if(p.type == 0 && p.item.kind == ShopKind::Sound){
            // 買う前でも鳴らせるように、買ったかどうかを見ずに読む。音量は設定の SE 音量
            sndChunk = loadTapSound(tapFileOf(p.item.id), false);
            if(sndChunk) Mix_VolumeChunk(sndChunk, playerSettings.seVolume * MIX_MAX_VOLUME / 100);
        }
    };
    // ノーツ音のマーク（購入のウィンドウの右）と、鳴らす
    auto soundMarkRect = [&](){ return SDL_Rect{PUR_RX + PUR_RW / 2 - 170, PUR_WIN.y + 150, 340, 340}; };
    auto playSound = [&](){
        if(!sndChunk) return;
        Mix_PlayChannel(-1, sndChunk, 0);
        sndPlayTick = SDL_GetTicks();
    };
    auto closePurchase = [&](){
        if(!purOpen || purClosing) return;
        purClosing = true;
        purCloseTick = SDL_GetTicks();
        startReturn(buyHeld, buyHeld.from);
        stopPreview();
    };

    // 選んでいる品物を「決める」：楽曲は曲の一覧を開く。ほかは、持っていなければ購入のウィンドウ、持っていれば装備
    auto act = [&](){
        if(cursor < 0 || cursor >= static_cast<int>(view.size())) return;
        const ShopItem& it = catalog.goods[kind][view[cursor]];
        if(it.kind == ShopKind::Music){
            openSongWin(cursor, static_cast<Sint64>(SDL_GetTicks()), std::string());
            return;
        }
        if(!isShopOwned(catalog, save, it)){
            Purchase p;
            p.type = 0;
            p.item = it;
            p.name = it.name;
            p.price = it.price;
            Held h;
            h.type = 0;
            h.item = it;
            h.seed = view[cursor];
            h.from = sphereRectToScreen(toF(cardRect(cursor)));   // 球の上に貼られている、今のカードの場所から
            openPurchase(p, h);
            return;
        }
        // 装備しているノーツスキンをもう一度選ぶと外す（いつもの見た目に戻る）
        if(it.kind == ShopKind::Skin && equippedIdOf(it.kind) == it.id){
            save.equipped.erase(SHOP_KIND_KEYS[kind]);
            saveShopSave(save);
            showToast("「" + it.name + "」を外しました", C_SUB);
            return;
        }
        equip(it);
        showToast("「" + it.name + "」を装備しました", C_CYAN);
    };

    // 曲の一覧で「決める」：ALL BUY ならジャンルのカードを、曲なら曲のカードを手に取って、購入のウィンドウ
    auto actSong = [&](){
        const auto& songs = songsOf(songWin.folder);
        const bool free = isShopGenreFree(catalog, save, songWin.folder);
        Purchase p;
        p.folder = songWin.folder;
        Held h;
        h.folder = songWin.folder;
        if(songWin.cursor < 0){
            const ShopGenreRest rest = shopGenreRest(catalog, save, songWin.folder);
            if(rest.ids.empty()){
                showToast(free ? "このジャンルは無料で遊べます" : "このジャンルの曲は、すべて購入済みです", C_SUB);
                return;
            }
            p.type = 1;
            p.ids = rest.ids;
            p.price = rest.price;
            p.name = songWin.folder;
            float lift = 0.0f;
            h.type = 1;
            h.item = genreHeld.item;
            h.seed = genreHeld.seed;
            h.from = heldRect(genreHeld, lift);   // 手に持っているジャンルのカードを、そのまま購入のウィンドウへ
        }
        else{
            if(songWin.cursor >= static_cast<int>(songs.size())) return;
            const ShopSong& sg = songs[songWin.cursor];
            if(isShopSongUnlocked(catalog, save, songWin.folder, sg.id)){
                showToast("「" + sg.title + "」は" + ((free || sg.price == 0) ? "無料で遊べます" : "購入済みです"), C_SUB);
                return;
            }
            p.type = 2;
            p.ids = {sg.id};
            p.song = songWin.cursor;
            p.price = sg.price;
            p.name = sg.title;
            h.type = 2;
            h.song = songWin.cursor;
            h.seed = songWin.cursor;
            h.from = toF(songCardRect(songWin.cursor));
        }
        openPurchase(p, h);
    };

    // 購入のウィンドウで決める
    auto decidePurchase = [&](){
        const bool enough = cubes >= pur.price;
        if(purChoice == 0 && !enough) return;   // 足りないときの「購入する」は押せない
        if(purChoice == 0){
            if(pur.type != 0){
                if(shopBuySongs(catalog, save, pur.folder, pur.ids)){
                    cubes = loadCubeWallet();
                    showToast(pur.type == 1 ? "「" + pur.name + "」の楽曲をすべて購入しました"
                                            : "「" + pur.name + "」を購入しました", C_GOLD);
                    rebuild();
                }
            }
            else if(shopBuy(catalog, save, pur.item)){
                cubes = loadCubeWallet();
                equip(pur.item);   // 買ったらすぐ装備する
                showToast("「" + pur.name + "」を購入して装備しました", C_GOLD);
                rebuild();
            }
        }
        closePurchase();
    };

    auto beginExit = [&](){
        if(exiting) return;
        exiting = true;
        exitTick = SDL_GetTicks();
        if(searching){ searching = false; SDL_StopTextInput(); }
    };

    // ----- ウィンドウの中身 -----
    int mx = 0, my = 0;

    // 右のウィンドウのボタンの位置
    auto searchBox = [&](){ return SDL_Rect{SIDE_WIN.x + 30, SIDE_WIN.y + 74, SIDE_WIN.w - 60, 64}; };
    auto sortButton = [&](int i){
        const int bw = (SIDE_WIN.w - 60 - 12) / 2, bh = 58;
        return SDL_Rect{SIDE_WIN.x + 30 + (i % 2) * (bw + 12), SIDE_WIN.y + 206 + (i / 2) * (bh + 12), bw, bh};
    };
    auto filterButton = [&](int i){
        const int bw = (SIDE_WIN.w - 60 - 24) / 3, bh = 58;
        return SDL_Rect{SIDE_WIN.x + 30 + i * (bw + 12), SIDE_WIN.y + 392, bw, bh};
    };
    auto kindButton = [&](int i){
        const int bw = (KIND_WIN.w - 80 - 24 * (SHOP_KIND_COUNT - 1)) / SHOP_KIND_COUNT;
        return SDL_Rect{KIND_WIN.x + 40 + i * (bw + 24), KIND_WIN.y + 22, bw, 72};
    };

    // ----- ジャケット（選曲画面と同じ探し方：譜面の "jacket" → 曲名.png → 曲名.jpg → default.png）-----
    auto jacketOf = [&](const ShopSong& sg) -> SDL_Texture* {
        auto found = jacketCache.find(sg.id);
        if(found != jacketCache.end()) return found->second;
        std::vector<std::string> cand;
        if(!sg.jacket.empty()) cand.push_back("jackets/" + sg.jacket);
        cand.push_back("jackets/" + sg.title + ".png");
        cand.push_back("jackets/" + sg.title + ".jpg");
        cand.push_back("jackets/default.png");
        SDL_Texture* t = nullptr;
        for(const std::string& c : cand){
            if(!fileExists(c)) continue;
            t = IMG_LoadTexture(renderer, c.c_str());
            if(t) break;
        }
        if(t) SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
        jacketCache[sg.id] = t;
        return t;
    };
    // ジャケットを (cx, cy) に 1 辺 side の正方形で描く（真ん中を正方形に切り抜く）。走査線を薄く重ね、Cube の色の細い枠
    auto drawJacket = [&](const ShopSong& sg, float cx, float cy, float side){
        const SDL_FRect d = {cx - side * 0.5f, cy - side * 0.5f, side, side};
        SDL_Texture* t = jacketOf(sg);
        if(t){
            int tw = 0, th = 0;
            SDL_QueryTexture(t, nullptr, nullptr, &tw, &th);
            const int m = std::min(tw, th);
            const SDL_Rect src = {(tw - m) / 2, (th - m) / 2, m, m};
            SDL_SetTextureAlphaMod(t, 255);
            SDL_RenderCopyF(renderer, t, &src, &d);
        }
        else{
            SDL_SetRenderDrawColor(renderer, 22, 26, 40, 240);
            SDL_RenderFillRectF(renderer, &d);
            drawText(renderer, smallFont, "NO IMAGE", C_SUB, static_cast<int>(cx), static_cast<int>(cy), 1);
        }
        const float off = static_cast<float>(std::fmod(SDL_GetTicks() / 1000.0 * MARK_LINE_SPEED, 3.0));
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 46);
        for(float y = d.y + off; y < d.y + d.h; y += 3.0f){
            const SDL_FRect line = {d.x, y, d.w, 1.0f};
            SDL_RenderFillRectF(renderer, &line);
        }
        const SDL_Color cube = HOLO_WINDOW_COLOR;
        SDL_SetRenderDrawColor(renderer, cube.r, cube.g, cube.b, 200);
        SDL_RenderDrawRectF(renderer, &d);
    };

    // ----- カード -----
    // 品物のカード（ITEMS の並びと、手に持ったとき）
    auto drawItemCard = [&](const SDL_Rect& r, const ShopItem& it, int seed, bool sel, const SDL_Rect* clip){
        const int k = static_cast<int>(it.kind);
        const float tsec = SDL_GetTicks() / 1000.0f;
        const bool own = isShopOwned(catalog, save, it);
        // 大きい四角：ブラウン管のような塗り（ウィンドウと同じ）
        drawHoloWindow(renderer, r, 1.0, sel, sel ? 3 : 1, 0x5A10u + static_cast<uint32_t>(seed) * 7u + static_cast<uint32_t>(k));
        // 小さい四角：白い枠。ゆっくり回る（選んでいるカードは少し速く）
        //   重ならないように：回った四角の対角線（1 辺の √2 倍）が、カードの上の端と名前の文字の上の端の間に入る大きさにする。
        //   マークは、その四角の内側の円（半径 = 1 辺の半分）に入る大きさにする（回っても・遠近で大きく見えても、はみ出さない）
        const float textTop = r.y + r.h - 54.0f;                      // 名前の文字の上の端
        const float mcx = r.x + r.w * 0.5f;
        const float mcy = (r.y + 6.0f + textTop) * 0.5f;
        const float sq = std::min(r.w * 0.62f, (textTop - r.y - 12.0f) / 1.42f);
        const float spin = tsec * (sel ? 0.9f : 0.45f) + seed * 0.7f;
        drawSquareOutline(renderer, mcx, mcy, sq, -spin, 2.0f, SDL_Color{255, 255, 255, static_cast<Uint8>(sel ? 230 : 150)});
        // 真ん中：種類ごとのマークが立体で回る（Cube の色・ブラウン管を通したように）
        //   マークの一番遠い角は、中心から (大きさ/2) × 1.15 × 遠近の 1.33 倍 ≒ 大きさの 0.77 倍 → 四角の 1 辺の半分に入るのは 0.62 倍
        //   マークを描く絵（MARK_TEX）に入らない大きさ（手に持って大きくなったカード）は、大きい絵（CRT_BIG）に描く
        const float markSize = std::min(sq * 0.62f, CRT_BIG / 1.6f);
        const bool big = markSize * 1.6f > MARK_TEX;
        drawCrtMark(renderer, big ? crtBig : markTex, markShape[k], mcx, mcy, markSize, tsec * (sel ? 1.6f : 0.9f) + seed * 1.3f,
                    k == static_cast<int>(ShopKind::Skin) ? 0.6f : 0.25f,   // ノーツは平たいので、上から多めに見下ろす
                    static_cast<uint32_t>(seed) * 13u + static_cast<uint32_t>(k), clip, big ? CRT_BIG : MARK_TEX);

        // 名前と、値段・状態
        drawText(renderer, labelFont, it.name, sel ? C_CYAN : C_TEXT, r.x + r.w / 2, r.y + r.h - 40, 1, r.w - 20);
        std::string state;
        SDL_Color sc = C_SUB;
        if(it.kind == ShopKind::Music){
            // 全部買った：解放済み（無料のジャンルは「無料」）。まだ：残りの曲の値段の合計（一部買ったなら、何曲持っているかも）
            const ShopGenreRest rest = shopGenreRest(catalog, save, it.id);
            if(rest.ids.empty()){
                state = isShopGenreFree(catalog, save, it.id) ? "無料" : "解放済み";
                sc = C_CYAN;
            }
            else{
                const int have = rest.total - static_cast<int>(rest.ids.size());
                state = (have > 0 ? std::to_string(have) + "/" + std::to_string(rest.total) + " 曲   " : std::string())
                      + std::to_string(rest.price) + " Cube";
                sc = (cubes >= rest.price) ? C_GOLD : C_SHORT;
            }
        }
        else if(own){
            if(it.id == equippedIdOf(it.kind)){ state = "装備中"; sc = C_CYAN; }
            else{ state = (it.price == 0) ? "無料" : "購入済み"; }
        }
        if(state.empty()){
            state = std::to_string(it.price) + " Cube";
            sc = (cubes >= it.price) ? C_GOLD : C_SHORT;
        }
        drawText(renderer, smallFont, state, sc, r.x + r.w / 2, r.y + r.h - 16, 1, r.w - 20);
    };

    // 曲のカード（品物のカードと同じ形：大きい四角 ＝ カード、小さい四角 ＝ Cube の色の枠がブラウン管を通したように回る、真ん中 ＝ ジャケット）
    //   ジャケットは見やすいように、品物のマーク（四角の 0.62 倍）より大きく、四角の 0.9 倍。回る四角はジャケットの奥
    auto drawSongCard = [&](const SDL_Rect& r, const std::string& folder, int song, bool sel, const SDL_Rect* clip){
        const auto& songs = songsOf(folder);
        if(song < 0 || song >= static_cast<int>(songs.size())) return;
        const ShopSong& sg = songs[song];
        const float tsec = SDL_GetTicks() / 1000.0f;
        drawHoloWindow(renderer, r, 1.0, sel, sel ? 3 : 1, 0x5B10u + static_cast<uint32_t>(song) * 7u);
        const float textTop = r.y + r.h - 54.0f;
        const float mcx = r.x + r.w * 0.5f;
        const float mcy = (r.y + 6.0f + textTop) * 0.5f;
        const float sq = std::min(r.w * 0.62f, (textTop - r.y - 12.0f) / 1.42f);
        const float spin = tsec * (sel ? 0.9f : 0.45f) + song * 0.7f;
        drawCrtSquare(renderer, crtBig, mcx, mcy, sq, -spin, static_cast<uint32_t>(song) * 17u + 5u, clip);
        drawJacket(sg, mcx, mcy, sq * 0.9f);

        const bool free = isShopGenreFree(catalog, save, folder);
        const bool have = isShopSongUnlocked(catalog, save, folder, sg.id);
        drawText(renderer, labelFont, sg.title, sel ? C_CYAN : C_TEXT, r.x + r.w / 2, r.y + r.h - 40, 1, r.w - 20);
        std::string state;
        SDL_Color sc = C_CYAN;
        if(have) state = (free || sg.price == 0) ? "無料" : "購入済み";
        else{
            state = std::to_string(sg.price) + " Cube";
            sc = (cubes >= sg.price) ? C_GOLD : C_SHORT;
        }
        drawText(renderer, smallFont, state, sc, r.x + r.w / 2, r.y + r.h - 16, 1, r.w - 20);
    };

    // 手に持ったカードを描く（影 → カード）
    auto drawHeld = [&](const Held& h){
        float lift = 0.0f;
        const SDL_FRect fr = heldRect(h, lift);
        const SDL_FRect shadow = {fr.x + 14.0f * lift, fr.y + 20.0f * lift, fr.w, fr.h};
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, static_cast<Uint8>(110 * lift));
        SDL_RenderFillRectF(renderer, &shadow);
        // 下にあるものが透けないように、カードの形を暗く塗っておく
        SDL_SetRenderDrawColor(renderer, BASE_COLOR.r, BASE_COLOR.g, BASE_COLOR.b, 235);
        SDL_RenderFillRectF(renderer, &fr);
        const SDL_Rect r = toI(fr);
        if(h.type == 2) drawSongCard(r, h.folder, h.song, true, nullptr);
        else            drawItemCard(r, h.item, h.seed, true, nullptr);
        SDL_RenderSetClipRect(renderer, nullptr);
    };
    // カードを手に取っている間、元の場所は薄い枠だけにする
    auto drawEmptySlot = [&](const SDL_Rect& r){
        drawHoloWindow(renderer, r, 0.3, false, 1, 0x5C00u);
    };

    auto drawItems = [&](){
        drawHoloWindowTab(renderer, labelFont, "ITEMS", ITEM_WIN, 255);
        drawHoloWindow(renderer, ITEM_WIN, 1.0, true, 3, 0x5A01u);
        const SDL_Rect inner = {ITEM_WIN.x + 4, ITEM_WIN.y + 4, ITEM_WIN.w - 8, ITEM_WIN.h - 8};
        SDL_Rect prevClip{};
        const bool hadClip = SDL_RenderIsClipEnabled(renderer) == SDL_TRUE;
        if(hadClip) SDL_RenderGetClipRect(renderer, &prevClip);
        SDL_RenderSetClipRect(renderer, &inner);
        for(int i = 0; i < static_cast<int>(view.size()); i++){
            const SDL_Rect r = cardRect(i);
            if(r.y + r.h < inner.y || r.y > inner.y + inner.h) continue;
            const ShopItem& it = catalog.goods[kind][view[i]];
            const bool heldGenre = heldStarted(genreHeld) && it.kind == ShopKind::Music && it.id == genreHeld.folder;
            const bool heldItem = heldStarted(buyHeld) && buyHeld.type == 0 && it.kind == buyHeld.item.kind && it.id == buyHeld.item.id;
            if(heldGenre || heldItem){
                drawEmptySlot(r);
                continue;
            }
            drawItemCard(r, it, view[i], i == cursor, &inner);
        }
        if(view.empty()){
            drawText(renderer, font, catalog.goods[kind].empty() ? "まだありません" : "見つかりません", C_SUB,
                     ITEM_WIN.x + ITEM_WIN.w / 2, ITEM_WIN.y + ITEM_WIN.h / 2, 1);
        }
        SDL_RenderSetClipRect(renderer, hadClip ? &prevClip : nullptr);
    };

    auto drawSide = [&](){
        drawHoloWindowTab(renderer, labelFont, "SEARCH", SIDE_WIN, 255);
        drawHoloWindow(renderer, SIDE_WIN, 1.0, searching, 3, 0x5A02u);
        drawText(renderer, labelFont, "名前で探す", C_SUB, SIDE_WIN.x + 30, SIDE_WIN.y + 44);
        const SDL_Rect sb = searchBox();
        drawHoloWindow(renderer, sb, 1.0, searching || pointIn(sb, mx, my), searching ? 3 : 1, 0x5A20u);
        if(search.empty() && !searching){
            drawText(renderer, labelFont, "クリック / Tab で入力", SDL_Color{110, 115, 140, 255}, sb.x + 18, sb.y + sb.h / 2);
        }
        else{
            const bool caret = searching && (SDL_GetTicks() / 500) % 2 == 0;
            drawText(renderer, font, search + (caret ? "|" : ""), C_TEXT, sb.x + 18, sb.y + sb.h / 2, 0, sb.w - 36);
        }
        drawText(renderer, labelFont, "並べ方", C_SUB, SIDE_WIN.x + 30, SIDE_WIN.y + 178);
        for(int i = 0; i < SORT_COUNT; i++){
            const SDL_Rect b = sortButton(i);
            const bool on = (static_cast<int>(sortMode) == i);
            drawHoloWindow(renderer, b, 1.0, on || pointIn(b, mx, my), on ? 3 : 1, 0x5A30u + static_cast<uint32_t>(i));
            drawText(renderer, labelFont, SORT_NAMES[i], on ? C_CYAN : C_TEXT, b.x + b.w / 2, b.y + b.h / 2, 1);
        }
        drawText(renderer, labelFont, "絞り込み", C_SUB, SIDE_WIN.x + 30, SIDE_WIN.y + 366);
        for(int i = 0; i < FILTER_COUNT; i++){
            const SDL_Rect b = filterButton(i);
            const bool on = (static_cast<int>(filterMode) == i);
            drawHoloWindow(renderer, b, 1.0, on || pointIn(b, mx, my), on ? 3 : 1, 0x5A40u + static_cast<uint32_t>(i));
            drawText(renderer, labelFont, FILTER_NAMES[i], on ? C_CYAN : C_TEXT, b.x + b.w / 2, b.y + b.h / 2, 1);
        }
    };

    auto drawKinds = [&](){
        drawHoloWindowTab(renderer, labelFont, "KIND", KIND_WIN, 255);
        drawHoloWindow(renderer, KIND_WIN, 1.0, true, 3, 0x5A04u);
        for(int i = 0; i < SHOP_KIND_COUNT; i++){
            const SDL_Rect b = kindButton(i);
            const bool on = (i == kind);
            drawHoloWindow(renderer, b, 1.0, on || pointIn(b, mx, my), on ? 3 : 1, 0x5A50u + static_cast<uint32_t>(i));
            drawText(renderer, font, SHOP_KIND_NAMES[i], on ? C_CYAN : C_TEXT, b.x + b.w / 2, b.y + b.h / 2, 1);
        }
        drawText(renderer, labelFont, "[Q/E]:種類   [↑↓←→]:選ぶ   [ENTER]:購入・装備（楽曲：曲の一覧）   [Tab]:探す   [ESC]:戻る",
                 SDL_Color{150, 150, 170, 255}, KIND_WIN.x + KIND_WIN.w / 2, KIND_WIN.y + KIND_WIN.h - 22, 1);
    };

    // 購入のウィンドウのボタン（右の列の下）
    auto purButton = [&](int i){
        const int bw = 260, bh = 70, gap = 40;
        const int x0 = PUR_RX + (PUR_RW - (bw * 2 + gap)) / 2;
        return SDL_Rect{x0 + i * (bw + gap), PUR_WIN.y + PUR_WIN.h - 108, bw, bh};
    };
    // since：ウィンドウを作り出し始めてからの時間（プレビュー・難易度の文字の出方に使う）
    auto drawPurchase = [&](double since){
        const bool enough = cubes >= pur.price;
        drawHoloWindowTab(renderer, labelFont, "PURCHASE", PUR_WIN, 255);
        drawHoloWindow(renderer, PUR_WIN, 1.0, true, 3, 0x5A60u);

        // ----- 左：手に持ったカードの下に、名前・説明・値段 -----
        drawHoloWindow(renderer, PUR_HOLD, 0.25, false, 1, 0x5A61u);   // カードを置く所（カードはこの上に別に描く）
        const int lx = PUR_HOLD.x + PUR_HOLD.w / 2;
        const int ly = PUR_HOLD.y + PUR_HOLD.h;
        const ShopSong* sg = (pur.type == 2 && pur.song >= 0 && pur.song < static_cast<int>(songsOf(pur.folder).size()))
                           ? &songsOf(pur.folder)[pur.song] : nullptr;
        std::string sub;
        if(pur.type == 0) sub = pur.item.desc;
        else if(pur.type == 1) sub = "残り " + std::to_string(pur.ids.size()) + " 曲をまとめて";
        else if(sg) sub = sg->composer;
        drawText(renderer, font, pur.name, C_TEXT, lx, ly + 44, 1, PUR_HOLD.w + 40);
        if(!sub.empty()) drawText(renderer, labelFont, sub, C_SUB, lx, ly + 88, 1, PUR_HOLD.w + 40);
        drawText(renderer, font, std::to_string(pur.price) + " Cube", C_GOLD, lx, ly + 144, 1);
        if(enough){
            drawText(renderer, labelFont, "持っている Cube  " + std::to_string(cubes) + "  →  " + std::to_string(cubes - pur.price),
                     C_SUB, lx, ly + 192, 1, PUR_HOLD.w + 60);
        }
        else{
            drawText(renderer, labelFont, "Cube が足りません（あと " + std::to_string(pur.price - cubes) + " 個）",
                     C_SHORT, lx, ly + 192, 1, PUR_HOLD.w + 60);
        }

        // ----- 右 -----
        const int ry = PUR_WIN.y + 50;
        if(pur.type == 0 && (pur.item.kind == ShopKind::Skin || pur.item.kind == ShopKind::Lane)){
            // ノーツスキン・レーンのプレビュー：もう一方は今装備している物で
            const std::string skin = (pur.item.kind == ShopKind::Skin) ? pur.item.id : shopEquippedId(catalog, save, ShopKind::Skin);
            const std::string lane = (pur.item.kind == ShopKind::Lane) ? pur.item.id : shopEquippedId(catalog, save, ShopKind::Lane);
            drawText(renderer, labelFont, "PREVIEW", SDL_Color{150, 220, 255, 255}, PUR_RX, ry);
            drawText(renderer, smallFont, "通常 → ロング → ドラッグ → ドラッグロング → レーン", C_SUB, PUR_RX + PUR_RW, ry, 2);
            const SDL_Rect area = {PUR_RX, ry + 26, PUR_RW, PUR_WIN.y + PUR_WIN.h - 140 - (ry + 26)};
            drawHoloWindow(renderer, area, 0.6, false, 1, 0x5A62u);
            const SDL_Rect inner = {area.x + 3, area.y + 3, area.w - 6, area.h - 6};
            shoppreview::drawNotePreview(renderer, inner, skin, lane, since);
        }
        else if(pur.type == 0 && pur.item.kind == ShopKind::Sound){
            // ノーツ音：ノーツ音のマーク（ノーツ音のカードと同じ、ドットでできた 8 分音符）をクリックすると、その音が鳴る
            drawText(renderer, labelFont, "SOUND", SDL_Color{150, 220, 255, 255}, PUR_RX, ry);
            drawText(renderer, smallFont, "マークをクリックすると鳴ります（SPACE でも）", C_SUB, PUR_RX + PUR_RW, ry, 2);
            const SDL_Rect mr = soundMarkRect();
            const float cx = mr.x + mr.w * 0.5f, cy = mr.y + mr.h * 0.5f;
            const float tsec = SDL_GetTicks() / 1000.0f;
            const bool hov = pointIn(mr, mx, my);
            // 鳴らした瞬間：少し大きくなって戻り、四角が広がって消える
            const float k = std::clamp((SDL_GetTicks() - sndPlayTick) / 260.0f, 0.0f, 1.0f);
            const float bump = (sndPlayTick == 0) ? 1.0f : 1.0f + 0.12f * (1.0f - k) * (1.0f - k);
            drawSquareOutline(renderer, cx, cy, mr.w * 0.66f * bump, -tsec * (hov ? 0.9f : 0.45f), 2.0f,
                              SDL_Color{255, 255, 255, static_cast<Uint8>(hov ? 230 : 150)});
            drawCrtMark(renderer, crtBig, markShape[static_cast<int>(ShopKind::Sound)], cx, cy, std::min(mr.w * 0.62f * 0.62f * 1.5f, CRT_BIG / 1.6f) * bump,
                        tsec * (hov ? 1.6f : 0.9f), 0.25f, 0x50u, nullptr, CRT_BIG);
            SDL_RenderSetClipRect(renderer, nullptr);
            if(sndPlayTick != 0 && k < 1.0f){
                // 鳴らした瞬間の破裂：プレイ画面の S-PERFECT と同じ色（上が黄色・下が水色。Play/BurstFx.h）の 3 つの四角
                for(int i = 0; i < 3; i++){
                    drawSPerfectSquareFrame(renderer, cx, cy, mr.w * (0.55f + 0.5f * k) * (1.0f - i * 0.25f), 0.785398f + (0.35f - i * 0.6f) * k,
                                            3.0f - i * 0.5f, static_cast<Uint8>(255 * (1.0f - k) * BURST_SQ_ALPHA[i]));
                }
            }
            if(!sndChunk) drawText(renderer, labelFont, "音のファイルが読めません", C_SHORT, static_cast<int>(cx), mr.y + mr.h + 30, 1);
        }
        else if(pur.type == 0){
            drawText(renderer, font, pur.item.desc, C_TEXT, PUR_RX, ry + 80, 0, PUR_RW);
        }
        else if(pur.type == 2 && sg){
            // 曲：曲名・作曲者・難易度のマーク（選曲画面と同じ。EASY・HARD・MASTER だけ）・試聴
            drawText(renderer, titleFont, sg->title, C_TEXT, PUR_RX, ry + 30, 0, PUR_RW);
            drawText(renderer, labelFont, sg->composer.empty() ? std::string("作曲者 不明") : "作曲者  " + sg->composer, C_SUB, PUR_RX, ry + 82, 0, PUR_RW);
            drawText(renderer, labelFont, "DIFFICULTY", SDL_Color{150, 220, 255, 255}, PUR_RX, ry + 140);
            const double appear = std::clamp(since / 400.0, 0.0, 1.0);
            for(size_t i = 0; i < purDiffs.size(); i++){
                const ShopDiff& d = purDiffs[i];
                const float dcx = PUR_RX + 90.0f + i * 220.0f;
                const float dcy = ry + 250.0f;
                drawDiffMark(renderer, dcx, dcy, 110.0f, d.color, appear, static_cast<uint32_t>(i) + 300u,
                             shopIsSixLine(d.name));   // 名前に 6LINE が入っている難易度は六角形
                drawText(renderer, font, d.level, HOLO_FRONT_COLOR, static_cast<int>(dcx), static_cast<int>(dcy), 1, 90);
                drawText(renderer, labelFont, d.name, d.color, static_cast<int>(dcx), static_cast<int>(dcy) + 92, 1, 200);
                if(!d.creator.empty()){
                    drawText(renderer, smallFont, "譜面  " + d.creator, C_SUB, static_cast<int>(dcx), static_cast<int>(dcy) + 124, 1, 200);
                }
            }
            if(purDiffs.empty()) drawText(renderer, labelFont, "EASY・HARD・MASTER の譜面がありません", C_SUB, PUR_RX, ry + 196);
            // 試聴：鳴っている間は、小さな棒がゆれる
            const int py = PUR_WIN.y + PUR_WIN.h - 172;
            if(pvMusic){
                drawText(renderer, labelFont, "PREVIEW", SDL_Color{150, 220, 255, 255}, PUR_RX, py);
                const float tsec = SDL_GetTicks() / 1000.0f;
                const SDL_Color cube = HOLO_WINDOW_COLOR;
                for(int i = 0; i < 12; i++){
                    const float hgt = 6.0f + 22.0f * (0.5f + 0.5f * std::sin(tsec * (5.0f + i * 0.9f) + i * 1.7f));
                    const SDL_FRect bar = {static_cast<float>(PUR_RX + 130 + i * 12), py + 14.0f - hgt, 7.0f, hgt};
                    SDL_SetRenderDrawColor(renderer, cube.r, cube.g, cube.b, 200);
                    SDL_RenderFillRectF(renderer, &bar);
                }
                drawText(renderer, smallFont, "試聴中", C_SUB, PUR_RX + 290, py);
            }
            else{
                drawText(renderer, labelFont, "曲のファイルが見つからないので、試聴できません", C_SUB, PUR_RX, py, 0, PUR_RW);
            }
        }
        else if(pur.type == 1){
            // ALL BUY：まとめて買う曲の名前
            drawText(renderer, labelFont, "まとめて購入する曲", SDL_Color{150, 220, 255, 255}, PUR_RX, ry);
            const auto& songs = songsOf(pur.folder);
            int shown = 0;
            const int maxLines = 9;
            for(const std::string& id : pur.ids){
                if(shown >= maxLines) break;
                for(const ShopSong& s2 : songs){
                    if(s2.id != id) continue;
                    drawText(renderer, labelFont, s2.title, C_TEXT, PUR_RX + 10, ry + 48 + shown * 46, 0, PUR_RW - 160);
                    drawText(renderer, labelFont, std::to_string(s2.price) + " Cube", C_SUB, PUR_RX + PUR_RW, ry + 48 + shown * 46, 2);
                    shown++;
                }
            }
            if(static_cast<int>(pur.ids.size()) > maxLines){
                drawText(renderer, labelFont, "ほか " + std::to_string(pur.ids.size() - maxLines) + " 曲", C_SUB, PUR_RX + 10, ry + 48 + shown * 46);
            }
        }

        const char* names[2] = {"購入する", "やめる"};
        for(int i = 0; i < 2; i++){
            const SDL_Rect b = purButton(i);
            const bool disabled = (i == 0 && !enough);
            const bool on = (i == purChoice);
            drawHoloWindow(renderer, b, disabled ? 0.45 : 1.0, on, on ? 3 : 1, 0x5A70u + static_cast<uint32_t>(i));
            drawText(renderer, font, names[i], disabled ? SDL_Color{110, 110, 130, 255} : (on ? C_CYAN : C_TEXT), b.x + b.w / 2, b.y + b.h / 2, 1);
        }
    };

    // 曲の一覧のウィンドウの中身
    auto drawSongWin = [&](){
        const auto& songs = songsOf(songWin.folder);
        const bool free = isShopGenreFree(catalog, save, songWin.folder);
        const ShopGenreRest rest = shopGenreRest(catalog, save, songWin.folder);
        drawHoloWindowTab(renderer, labelFont, "SONGS", SONG_WIN, 255);
        drawHoloWindow(renderer, SONG_WIN, 1.0, true, 3, 0x5A80u);
        drawText(renderer, font, songWin.folder, C_TEXT, SONG_WIN.x + 34, SONG_WIN.y + 50, 0, SONG_WIN.w - 360);
        drawText(renderer, labelFont, std::to_string(rest.total - static_cast<int>(rest.ids.size())) + " / " + std::to_string(rest.total) + " 曲 購入済み",
                 C_SUB, SONG_WIN.x + SONG_WIN.w - 34, SONG_WIN.y + 50, 2);

        // ALL BUY（まだ買っていない曲をまとめて。値段 = その曲の値段の合計）
        const SDL_Rect ab = allBuyRect();
        const bool abSel = (songWin.cursor < 0);
        const bool abDone = rest.ids.empty();
        drawHoloWindow(renderer, ab, abDone ? 0.5 : 1.0, abSel, abSel ? 3 : 1, 0x5A81u);
        drawText(renderer, font, "ALL BUY", abDone ? SDL_Color{110, 110, 130, 255} : (abSel ? C_CYAN : C_TEXT), ab.x + 28, ab.y + ab.h / 2);
        if(abDone){
            drawText(renderer, labelFont, free ? "無料のジャンル" : "すべて購入済み", C_CYAN, ab.x + ab.w - 28, ab.y + ab.h / 2, 2);
        }
        else{
            drawText(renderer, labelFont, "残り " + std::to_string(rest.ids.size()) + " 曲をまとめて購入", C_SUB, ab.x + 230, ab.y + ab.h / 2);
            drawText(renderer, font, std::to_string(rest.price) + " Cube", (cubes >= rest.price) ? C_GOLD : C_SHORT, ab.x + ab.w - 28, ab.y + ab.h / 2, 2);
        }

        // 曲のカード
        const SDL_Rect listArea = {SONG_WIN.x + 4, SONG_LIST_TOP - 4, SONG_WIN.w - 8, SONG_LIST_BOTTOM - SONG_LIST_TOP + 8};
        SDL_Rect prevClip{};
        const bool hadClip = SDL_RenderIsClipEnabled(renderer) == SDL_TRUE;
        if(hadClip) SDL_RenderGetClipRect(renderer, &prevClip);
        SDL_RenderSetClipRect(renderer, &listArea);
        for(int i = 0; i < static_cast<int>(songs.size()); i++){
            const SDL_Rect r = songCardRect(i);
            if(r.y + r.h < listArea.y || r.y > listArea.y + listArea.h) continue;
            if(heldStarted(buyHeld) && buyHeld.type == 2 && buyHeld.song == i && buyHeld.folder == songWin.folder){
                drawEmptySlot(r);
                continue;
            }
            drawSongCard(r, songWin.folder, i, i == songWin.cursor, &listArea);
        }
        SDL_RenderSetClipRect(renderer, hadClip ? &prevClip : nullptr);
        drawText(renderer, labelFont, "[↑↓←→]:選ぶ   [ENTER]:購入   [ESC]:閉じる", SDL_Color{150, 150, 170, 255},
                 SONG_WIN.x + SONG_WIN.w / 2, SONG_WIN.y + SONG_WIN.h - 26, 1);
    };

    constexpr int WIN_COUNT = 3;
    const SDL_Rect wins[WIN_COUNT] = {ITEM_WIN, SIDE_WIN, KIND_WIN};
    auto drawWin = [&](int w){
        switch(w){
            case 0: drawItems();  break;
            case 1: drawSide();   break;
            default: drawKinds(); break;
        }
    };

    // ウィンドウを、出てくる途中は src から作り出し、消える途中はグリッチで描く（出きっていれば、そのまま）
    //   qms：作り出し始めてからの時間、fade：消える途中の残り（1 = 消え始め、0 = 消えた。消えていないときは -1）
    auto drawRevealed = [&](SDL_Texture* layer, const SDL_Rect& win, float sx, float sy, double qms, double fade, const std::function<void()>& draw){
        const SDL_Rect area = {win.x - 8, win.y - 50, win.w + 16, win.h + 58};
        if(fade < 0.0 && (QuarryReveal::done(qms) || !layer)){
            draw();
            return;
        }
        if(!layer) return;
        SDL_Texture* prev = beginLayer(renderer, layer);
        draw();
        SDL_SetRenderTarget(renderer, prev);
        if(fade >= 0.0){
            SDL_RenderSetClipRect(renderer, &area);
            drawGlitchTexture(renderer, layer, area, fade);
            SDL_RenderSetClipRect(renderer, nullptr);
        }
        else{
            QuarryReveal::draw(renderer, layer, win, area, sx, sy, qms);
        }
    };

    auto setupPanels = [&](){
        spherePanelsBegin();
        spherePanelAdd(ITEM_PANEL, SHOP_PANEL_SPREAD);
        spherePanelAdd(SIDE_PANEL, SHOP_PANEL_SPREAD);
        spherePanelAdd(KIND_PANEL, SHOP_PANEL_SPREAD);
    };
    setupPanels();

    while(running){
        // マウスの位置：曲の一覧・購入のウィンドウ（画面に固定）が開いていなければ、球の上に貼った位置から、ふだんの配置の位置に直す
        if(purOpen || songWin.open) SDL_GetMouseState(&mx, &my);
        else sphereMouseState(&mx, &my);
        const double el = static_cast<double>(SDL_GetTicks() - enterTick);
        if(exiting && SDL_GetTicks() - exitTick >= EXIT_MS){
            break;
        }

        SDL_Event e;
        while(SDL_PollEvent(&e)){
            if(e.type == SDL_QUIT){
                nextScene = GameScene::Shutdown;
                running = false;
                break;
            }
            sphereHandleEvent(e);   // 背景の球をつかんでいる間の動き・離したとき
            if(exiting) continue;
            if(!purOpen && !songWin.open) sphereMapEvent(e);   // 球の上に貼った位置 → ふだんの配置の位置

            // ----- 購入のウィンドウ -----
            if(purOpen){
                if(purClosing) continue;
                if(e.type == SDL_KEYDOWN && !e.key.repeat){
                    switch(e.key.keysym.sym){
                        case SDLK_LEFT:  purChoice = 0; break;
                        case SDLK_RIGHT: purChoice = 1; break;
                        case SDLK_RETURN:
                        case SDLK_KP_ENTER: decidePurchase(); break;
                        case SDLK_ESCAPE: closePurchase(); break;
                        case SDLK_SPACE: if(pur.type == 0 && pur.item.kind == ShopKind::Sound) playSound(); break;
                        default: break;
                    }
                }
                else if(e.type == SDL_MOUSEMOTION){
                    for(int i = 0; i < 2; i++) if(pointIn(purButton(i), e.motion.x, e.motion.y)) purChoice = i;
                }
                else if(e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT){
                    const SDL_Rect withTab = {PUR_WIN.x, PUR_WIN.y - 44, PUR_WIN.w, PUR_WIN.h + 44};
                    bool hit = false;
                    if(pur.type == 0 && pur.item.kind == ShopKind::Sound && pointIn(soundMarkRect(), e.button.x, e.button.y)){
                        playSound();
                        hit = true;
                    }
                    for(int i = 0; i < 2 && !hit; i++){
                        if(pointIn(purButton(i), e.button.x, e.button.y)){ purChoice = i; decidePurchase(); hit = true; }
                    }
                    if(!hit && !pointIn(withTab, e.button.x, e.button.y)) closePurchase();
                }
                continue;
            }

            // ----- 曲の一覧のウィンドウ -----
            if(songWin.open){
                if(songWin.closing) continue;
                const int n = static_cast<int>(songsOf(songWin.folder).size());
                if(e.type == SDL_KEYDOWN){
                    int& c = songWin.cursor;
                    switch(e.key.keysym.sym){
                        case SDLK_LEFT:
                            if(c > 0){ c--; keepSongVisible(); }
                            break;
                        case SDLK_RIGHT:
                            if(c + 1 < n){ c++; keepSongVisible(); }
                            break;
                        case SDLK_UP:
                            if(c >= SONG_COLS) c -= SONG_COLS;
                            else c = -1;                     // 一番上の行から上 → ALL BUY
                            keepSongVisible();
                            break;
                        case SDLK_DOWN:
                            if(c < 0){ if(n > 0) c = 0; }
                            else if(c + SONG_COLS < n) c += SONG_COLS;
                            else if(c / SONG_COLS < (n - 1) / SONG_COLS) c = n - 1;
                            keepSongVisible();
                            break;
                        case SDLK_RETURN:
                        case SDLK_KP_ENTER:
                            if(!e.key.repeat) actSong();
                            break;
                        case SDLK_ESCAPE:
                            if(!e.key.repeat) closeSongWin();
                            break;
                        default: break;
                    }
                }
                else if(e.type == SDL_MOUSEWHEEL){
                    songWin.scrollTarget = std::clamp(songWin.scrollTarget - e.wheel.y * (SONG_CARD + SONG_GAP), 0.0, songMaxScroll());
                }
                else if(e.type == SDL_MOUSEMOTION){
                    const int x = e.motion.x, y = e.motion.y;
                    if(pointIn(allBuyRect(), x, y)) songWin.cursor = -1;
                    else if(y >= SONG_LIST_TOP && y < SONG_LIST_BOTTOM){
                        for(int i = 0; i < n; i++) if(pointIn(songCardRect(i), x, y)) songWin.cursor = i;
                    }
                }
                else if(e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT){
                    const int x = e.button.x, y = e.button.y;
                    const SDL_Rect withTab = {SONG_WIN.x, SONG_WIN.y - 44, SONG_WIN.w, SONG_WIN.h + 44};
                    if(pointIn(allBuyRect(), x, y)){ songWin.cursor = -1; actSong(); }
                    else if(y >= SONG_LIST_TOP && y < SONG_LIST_BOTTOM && pointIn(SONG_WIN, x, y)){
                        for(int i = 0; i < n; i++) if(pointIn(songCardRect(i), x, y)){ songWin.cursor = i; actSong(); break; }
                    }
                    else if(!pointIn(withTab, x, y) && !pointIn(GENRE_HOLD, x, y)) closeSongWin();
                }
                continue;
            }

            // ----- 探す欄に文字を打っている間 -----
            if(searching){
                if(e.type == SDL_TEXTINPUT){
                    search += e.text.text;
                    rebuild();
                    keepVisible();
                    continue;
                }
                if(e.type == SDL_KEYDOWN){
                    const SDL_Keycode k = e.key.keysym.sym;
                    if(k == SDLK_BACKSPACE){ popUtf8(search); rebuild(); keepVisible(); continue; }
                    if(k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_ESCAPE || k == SDLK_TAB){
                        if(!e.key.repeat){ searching = false; SDL_StopTextInput(); }
                        continue;
                    }
                    if(k == SDLK_UP || k == SDLK_DOWN){
                        searching = false;
                        SDL_StopTextInput();
                    }
                    else{
                        continue;   // 打っている間は、ほかのキーの操作はしない
                    }
                }
            }

            // カードが元の場所へ戻っている間は、ほかの操作をしない（戻り終わってから）
            if(genreHeld.active || buyHeld.active) continue;

            if(e.type == SDL_KEYDOWN){
                switch(e.key.keysym.sym){
                    case SDLK_ESCAPE:
                        if(!e.key.repeat) beginExit();
                        break;
                    case SDLK_q:
                    case SDLK_PAGEUP:
                        setKind((kind + SHOP_KIND_COUNT - 1) % SHOP_KIND_COUNT);
                        break;
                    case SDLK_e:
                    case SDLK_PAGEDOWN:
                        setKind((kind + 1) % SHOP_KIND_COUNT);
                        break;
                    case SDLK_LEFT:
                        if(cursor > 0){ cursor--; keepVisible(); }
                        break;
                    case SDLK_RIGHT:
                        if(cursor + 1 < static_cast<int>(view.size())){ cursor++; keepVisible(); }
                        break;
                    case SDLK_UP:
                        if(cursor - CARD_COLS >= 0){ cursor -= CARD_COLS; keepVisible(); }
                        break;
                    case SDLK_DOWN:
                        if(cursor + CARD_COLS < static_cast<int>(view.size())){ cursor += CARD_COLS; keepVisible(); }
                        else if(cursor / CARD_COLS < (static_cast<int>(view.size()) - 1) / CARD_COLS){ cursor = static_cast<int>(view.size()) - 1; keepVisible(); }
                        break;
                    case SDLK_RETURN:
                    case SDLK_KP_ENTER:
                        if(!e.key.repeat) act();
                        break;
                    case SDLK_TAB:
                        if(!e.key.repeat){ searching = true; SDL_StartTextInput(); }
                        break;
                    case SDLK_F3:
                        sortMode = static_cast<SortMode>((static_cast<int>(sortMode) + 1) % SORT_COUNT);
                        rebuild();
                        keepVisible();
                        break;
                    default:
                        break;
                }
            }
            else if(e.type == SDL_MOUSEWHEEL){
                if(pointIn(ITEM_WIN, mx, my)){
                    scrollTarget -= e.wheel.y * (CARD_H + CARD_GAP);
                    scrollTarget = std::clamp(scrollTarget, 0.0, maxScroll());
                }
            }
            else if(e.type == SDL_MOUSEMOTION){
                if(pointIn(ITEM_WIN, e.motion.x, e.motion.y)){
                    for(int i = 0; i < static_cast<int>(view.size()); i++){
                        if(pointIn(cardRect(i), e.motion.x, e.motion.y)) cursor = i;
                    }
                }
            }
            else if(e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT){
                const int x = e.button.x, y = e.button.y;
                bool hit = false;
                if(pointIn(searchBox(), x, y)){
                    if(!searching){ searching = true; SDL_StartTextInput(); }
                    hit = true;
                }
                else if(searching){
                    searching = false;
                    SDL_StopTextInput();
                }
                // 真ん中の立方体は球の上に貼っていないので、本当の画面の位置で調べる（上にウィンドウが重なっていなければ）
                if(!hit && !sphereOverPanel(g_sphereRawX, g_sphereRawY) && hitShowcaseCube(g_sphereRawX, g_sphereRawY)){
                    countShowcaseClick();   // 選曲画面と同じ：速く回る・20 連打で十二面体
                    g_showcase.boost = std::min(SPIN_BOOST_MAX, g_showcase.boost + SPIN_BOOST_ADD);
                    g_showcase.windowOpen = !g_showcase.windowOpen;   // Cube の数のウィンドウを開く／閉じる
                    hit = true;
                }
                for(int i = 0; i < SORT_COUNT && !hit; i++){
                    if(pointIn(sortButton(i), x, y)){ sortMode = static_cast<SortMode>(i); rebuild(); keepVisible(); hit = true; }
                }
                for(int i = 0; i < FILTER_COUNT && !hit; i++){
                    if(pointIn(filterButton(i), x, y)){ filterMode = static_cast<FilterMode>(i); rebuild(); keepVisible(); hit = true; }
                }
                for(int i = 0; i < SHOP_KIND_COUNT && !hit; i++){
                    if(pointIn(kindButton(i), x, y)){ setKind(i); hit = true; }
                }
                if(!hit && pointIn(ITEM_WIN, x, y)){
                    for(int i = 0; i < static_cast<int>(view.size()); i++){
                        if(pointIn(cardRect(i), x, y)){ cursor = i; act(); hit = true; break; }
                    }
                }
                // 何も無い所：背景の球をつかんで見回す
                if(!hit && !sphereOverPanel(g_sphereRawX, g_sphereRawY)) sphereDragBegin(x, y);
            }
        }
        if(!running) break;

        const Uint32 now = SDL_GetTicks();
        scroll += (scrollTarget - scroll) * 0.25;
        if(std::fabs(scrollTarget - scroll) < 0.5) scroll = scrollTarget;
        songWin.scroll += (songWin.scrollTarget - songWin.scroll) * 0.25;
        if(std::fabs(songWin.scrollTarget - songWin.scroll) < 0.5) songWin.scroll = songWin.scrollTarget;
        if(songWin.closing && now - songWin.closeTick >= EXIT_MS) songWin = SongWin{};
        if(heldFinished(genreHeld) && !songWin.open) genreHeld = Held{};
        if(purClosing && now - purCloseTick >= std::max(EXIT_MS, RETURN_MS)){
            purOpen = false;
            purClosing = false;
            buyHeld = Held{};
            clearDiffs();
        }
        // 試聴：ウィンドウを作り出し始めたら鳴らす（開始位置からフェードイン → 切りのいい所でフェードアウト → くり返し）
        if(purOpen && !purClosing && pvMusic && !pvStarted && static_cast<Sint64>(now) >= purOpenTick){
            const auto& songs = songsOf(pur.folder);
            const double startMs = (pur.song >= 0 && pur.song < static_cast<int>(songs.size())) ? songs[pur.song].previewStartMs : 0.0;
            pv.start(pvMusic, startMs);
            pvStarted = true;
        }
        if(pvStarted) pv.update();

        // ===== 背景・台座と立方体 =====
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer, BASE_COLOR.r, BASE_COLOR.g, BASE_COLOR.b, 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        float cubeX, cubeY;
        showcaseCubeCenter(cubeX, cubeY);
        drawSphereBackdrop(renderer, 1.0f, cubeX, cubeY);   // 背景の球（メニュー・選曲画面と同じ。ぼかしが無いので、背景の色の上の一番奥）
        draw_CubeShowcase(renderer);

        // ===== 3 つのウィンドウ：パネルの絵に描いて、球の上の場所へ貼る =====
        setupPanels();
        SDL_Texture* panelPrev = spherePanelsBeginDraw(renderer);
        if(exiting){
            // ESC：全部をまとめてグリッチで消す
            if(exitLayer){
                SDL_Texture* prev = beginLayer(renderer, exitLayer);
                for(int w = 0; w < WIN_COUNT; w++) drawWin(w);
                SDL_SetRenderTarget(renderer, prev);
                const double p = 1.0 - std::clamp((now - exitTick) / EXIT_MS, 0.0, 1.0);
                drawGlitchTexture(renderer, exitLayer, SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, p);
            }
        }
        else{
            for(int w = 0; w < WIN_COUNT; w++){
                const double qms = el - w * STAGGER_MS;
                if(qms <= 0.0) continue;
                const SDL_Rect& f = wins[w];
                drawRevealed(winLayer[w], f, cubeX, cubeY, qms, -1.0, [&](){ drawWin(w); });
            }
        }

        spherePanelsFinish(renderer, panelPrev);

        // ===== Cube の数のウィンドウ（立方体をクリックで開く・閉じる）=====
        if(!exiting) drawCubeWin(renderer, cubeWin, numFont, labelFont, cubeX, cubeY);

        // ===== 曲の一覧のウィンドウ（手に取ったジャンルのカードから作り出す。閉じるときはグリッチで消え、カードは元の場所へ）=====
        if(!exiting && heldStarted(genreHeld)){
            float lift = 0.0f;
            heldRect(genreHeld, lift);
            const double fade = songWin.closing ? 1.0 - std::clamp((now - songWin.closeTick) / EXIT_MS, 0.0, 1.0) : -1.0;
            const double dim = songWin.open ? (fade >= 0.0 ? fade : 1.0) * lift : 0.0;
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, static_cast<Uint8>(120 * dim));
            SDL_Rect full = {0, 0, SCREEN_W, SCREEN_H};
            SDL_RenderFillRect(renderer, &full);
            const double qms = static_cast<double>(static_cast<Sint64>(now) - songWin.openTick);
            if(songWin.open && (qms > 0.0 || fade >= 0.0)){
                drawRevealed(songLayer, SONG_WIN, GENRE_HOLD.x + GENRE_HOLD.w * 0.5f, GENRE_HOLD.y + GENRE_HOLD.h * 0.5f, qms, fade, drawSongWin);
            }
            // ALL BUY で購入のウィンドウへ持っていっている間は、ここには描かない
            if(!(buyHeld.active && buyHeld.type == 1)) drawHeld(genreHeld);
        }

        // ===== 購入のウィンドウ（手に取ったカードから作り出す。閉じるときはグリッチで消え、カードは元の場所へ）=====
        if(!exiting && purOpen){
            float lift = 0.0f;
            heldRect(buyHeld, lift);
            const double fade = purClosing ? 1.0 - std::clamp((now - purCloseTick) / EXIT_MS, 0.0, 1.0) : -1.0;
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, static_cast<Uint8>(140 * (fade >= 0.0 ? fade : 1.0) * (purClosing ? 1.0 : lift)));
            SDL_Rect full = {0, 0, SCREEN_W, SCREEN_H};
            SDL_RenderFillRect(renderer, &full);
            const double qms = static_cast<double>(static_cast<Sint64>(now) - purOpenTick);
            if(qms > 0.0 || fade >= 0.0){
                drawRevealed(purLayer, PUR_WIN, PUR_HOLD.x + PUR_HOLD.w * 0.5f, PUR_HOLD.y + PUR_HOLD.h * 0.5f, qms, fade,
                             [&](){ drawPurchase(std::max(0.0, qms)); });
            }
            drawHeld(buyHeld);
        }

        // ===== 知らせ（画面の上の真ん中）=====
        if(!toast.empty() && now - toastTick < TOAST_MS){
            const double t = (now - toastTick) / static_cast<double>(TOAST_MS);
            const Uint8 a = static_cast<Uint8>(255.0 * std::min(1.0, (1.0 - t) * 4.0));
            drawText(renderer, font, toast, SDL_Color{toastColor.r, toastColor.g, toastColor.b, a}, SCREEN_W / 2, 56, 1);
        }

        SDL_RenderPresent(renderer);
        SDL_Delay(8);
    }

    if(searching) SDL_StopTextInput();
    stopPreview();
    clearDiffs();
    for(auto& [id, t] : jacketCache) if(t) SDL_DestroyTexture(t);
    for(SDL_Texture* t : winLayer) if(t) SDL_DestroyTexture(t);
    for(SDL_Texture* t : {purLayer, songLayer, exitLayer, cubeWin.layer, markTex, crtBig}) if(t) SDL_DestroyTexture(t);
    g_showcase.windowOpen = false;
    spherePanelsEnd();   // 球の中のウィンドウを片付ける（次の画面が自分のウィンドウを置く）
    for(TTF_Font* f : {titleFont, font, labelFont, smallFont, numFont}) if(f) TTF_CloseFont(f);

    // 戻った先で、ウィンドウを Cube から作り出す（メニュー：ウィンドウを上げる / 選曲画面：ジャンルのウィンドウを出す）
    if(nextScene == GameScene::Menu)   g_sceneHandoff = SceneHandoff::SelectToMenu;
    if(nextScene == GameScene::Select) g_sceneHandoff = SceneHandoff::MenuToSelect;
    return nextScene;
}

// =====================================================================
//  SHOP：スキルツリー（ShopTree.h の形を描いて、さわれるようにする）
//
//  ■ 見た目
//    ・真ん中に Cube。そのまわりに、回る立方体の枠（線だけの立方体）と、逆向きに回る六角形の枠
//    ・6 方向にディレクトリ（曲のジャンル）。そこから外へ、ハニカム（六角形のマス）の上にノードが枝分かれ
//      曲 = ジャケット、ノーツスキン・レーン・ノーツ音 = 種類のマーク（立体で回る）、ディレクトリ = フォルダのマーク
//    ・ノードの状態：持っている = 水色の枠 / 買える（親を持っている）= 金色の枠がゆっくり光る / まだ = 灰色で暗い
//    ・線（親 → 子）：親を持っていれば明るく、光の粒が子へ流れる
//    ・7 つ目からのディレクトリは次のページ。Cube の左右の矢印（Q・E / PageUp・PageDown）で移る
//    ・入ってきたとき・ページを移ったとき：ノードが Cube から自分のマスへ飛び出す（近いマスから順に）
//
//  ■ 操作
//    ・何もない所をドラッグ：平らに動かす（離すと少し滑ってから止まる＝慣性）。ホイール：上下に動かす
//    ・Ctrl ＋ ホイール：ズーム。マウスの所にある物が、ズームの前と後で同じ画面の位置に残る
//    ・ノードをクリック：選ぶ（横に名前・値段・状態が出る。曲は試聴、ノーツ音はその音が鳴る）
//      持っているノーツスキン・レーン・ノーツ音を、選んでいる状態でもう一度クリック：装備する（スキンは外す）
//    ・買えるノードを長押し：Cube からチャージ（Cube が流れ込み、輪が満ちて、ノードがだんだん強くふるえる）→ 満ちたら購入
//      途中で離すとやめる（輪が戻る）
//    ・真ん中の Cube をクリック：持っている Cube の数のウィンドウ
//    ・Home：見る場所と大きさを最初に戻す　ESC：選択を外す → もう一度で前の画面へ
//
//  ■ 開発者モード（F12 で ON / OFF。SHOP_TREE_DEV_MODE を 0 にすると、配布用に無くせる）
//    ・マス目が見える。ノードを左ドラッグ：あいているマスへ移す（Cube のまわり 1 マスと、ディレクトリのマスには置けない）
//    ・ノードから右ドラッグして別のノード（またはディレクトリ）で離す：そこを親にする
//      別のジャンルのノードを親にすると、そのジャンルの木に移る（ノーツスキンなどをジャンルに入れるとき）
//    ・変えるたびに shop_tree.json に保存する（Ctrl ＋ S でも保存）。買う操作はできない
// =====================================================================
#ifndef SHOP_TREE_DEV_MODE
#define SHOP_TREE_DEV_MODE 1
#endif

namespace shoptreeui{
using namespace shopscene;
using namespace shoptree;

constexpr float  ZOOM_MIN       = 0.3f;
constexpr float  ZOOM_MAX       = 2.4f;
constexpr float  ZOOM_START     = 0.62f;
constexpr double ZOOM_STEP      = 1.15;     // Ctrl ＋ ホイール 1 目盛りで何倍か
constexpr float  NODE_R         = 62.0f;    // ノードの六角形の大きさ（中心から角まで, px。ズーム 1）。マス（HEX_SIZE）より小さくしてすき間を作る
constexpr float  ROOT_SCALE     = 1.25f;    // ディレクトリのノードの大きさ（ふつうのノードの何倍か）
constexpr float  HUB_WIRE       = 150.0f;   // 真ん中の線だけの立方体の大きさ（1 辺の半分, px）
constexpr float  HUB_HEX        = 205.0f;   // 真ん中の六角形の枠の大きさ（中心から角まで, px）
constexpr double HUB_SPIN       = 0.35;     // 枠の回る速さ（ラジアン/秒）。立方体と六角形は逆向き
constexpr double CHARGE_DELAY   = 140.0;    // 押してから、チャージが始まるまで（ms。クリックと見分ける）
constexpr double CHARGE_MS      = 1300.0;   // チャージが満ちるまで（ms）
constexpr double CHARGE_BACK_MS = 300.0;    // 離したとき、輪が 0 に戻るまで（ms）
constexpr double FRICTION_MS    = 260.0;    // 慣性：この時間で速さが約 1/2.7 になる
constexpr double APPEAR_MS      = 520.0;    // ノードが Cube から自分のマスへ飛び出す時間
constexpr double APPEAR_STEP_MS = 45.0;     // マス 1 つ遠いごとに、飛び出すのを遅らせる
constexpr double COLLAPSE_MS    = 260.0;    // ページを移る・出ていくときに、ノードが Cube へ戻る時間
constexpr double BURST_MS       = 750.0;    // 買ったときの破裂
constexpr float  CLICK_MOVE_PX  = 8.0f;     // これより動いたらクリックではなくドラッグ

constexpr SDL_Color C_OWN    = {0, 230, 255, 255};
constexpr SDL_Color C_AVAIL  = {255, 205, 60, 255};
constexpr SDL_Color C_LOCK   = {95, 100, 120, 255};
constexpr SDL_Color C_ROOT   = HOLO_FRONT_COLOR;

// ----- 文字の絵を覚えておく（毎フレーム文字の絵を作らない）-----
struct TextCache{
    struct E{ SDL_Texture* tex = nullptr; int w = 0, h = 0; };
    SDL_Renderer* r = nullptr;
    std::map<std::pair<TTF_Font*, std::string>, E> map;
    E get(TTF_Font* f, const std::string& s){
        auto key = std::make_pair(f, s);
        auto it = map.find(key);
        if(it != map.end()) return it->second;
        E e;
        if(f && !s.empty()){
            if(SDL_Surface* surf = TTF_RenderUTF8_Blended(f, s.c_str(), SDL_Color{255, 255, 255, 255})){
                e.tex = SDL_CreateTextureFromSurface(r, surf);
                e.w = surf->w;
                e.h = surf->h;
                if(e.tex){
                    SDL_SetTextureBlendMode(e.tex, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureScaleMode(e.tex, SDL_ScaleModeLinear);
                }
                SDL_FreeSurface(surf);
            }
        }
        if(map.size() > 600) clear();
        map[key] = e;
        return e;
    }
    // align：0 = 左、1 = 真ん中、2 = 右。y は文字の真ん中
    void draw(TTF_Font* f, const std::string& s, SDL_Color c, float x, float y, int align = 0, float scale = 1.0f){
        const E e = get(f, s);
        if(!e.tex) return;
        const float w = e.w * scale, h = e.h * scale;
        const float left = (align == 0) ? x : (align == 1 ? x - w * 0.5f : x - w);
        SDL_SetTextureColorMod(e.tex, c.r, c.g, c.b);
        SDL_SetTextureAlphaMod(e.tex, c.a);
        const SDL_FRect d = {left, y - h * 0.5f, w, h};
        SDL_RenderCopyF(r, e.tex, nullptr, &d);
    }
    float width(TTF_Font* f, const std::string& s, float scale = 1.0f){ return get(f, s).w * scale; }
    void clear(){
        for(auto& [k, e] : map) if(e.tex) SDL_DestroyTexture(e.tex);
        map.clear();
    }
};

inline float easeOutBackF(float t){
    const float c1 = 1.70158f, c3 = c1 + 1.0f, u = t - 1.0f;
    return 1.0f + c3 * u * u * u + c1 * u * u;
}
inline float hash01(uint32_t x){
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return (x & 0xFFFFFF) / 16777215.0f;
}
inline SDL_Color withA(SDL_Color c, float a){ c.a = static_cast<Uint8>(std::clamp(a, 0.0f, 1.0f) * c.a); return c; }

// とがった頭の六角形の角（中心 cx, cy・大きさ R・回す角度 rot）
inline void hexCorners(float cx, float cy, float R, float rot, SDL_FPoint out[6]){
    for(int i = 0; i < 6; i++){
        const float a = rot + (-90.0f + 60.0f * i) * 0.01745329f;
        out[i] = {cx + R * std::cos(a), cy + R * std::sin(a)};
    }
}
inline void fillHex(SDL_Renderer* r, float cx, float cy, float R, SDL_Color c, float rot = 0.0f){
    SDL_FPoint p[6];
    hexCorners(cx, cy, R, rot, p);
    SDL_Vertex v[7];
    v[0] = {{cx, cy}, c, {0, 0}};
    for(int i = 0; i < 6; i++) v[i + 1] = {p[i], c, {0, 0}};
    const int idx[18] = {0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5, 0, 5, 6, 0, 6, 1};
    SDL_RenderGeometry(r, nullptr, v, 7, idx, 18);
}
inline void strokeHex(SDL_Renderer* r, float cx, float cy, float R, float thick, SDL_Color c, float rot = 0.0f){
    SDL_FPoint p[6];
    hexCorners(cx, cy, R, rot, p);
    for(int i = 0; i < 6; i++) drawThickLine(r, p[i].x, p[i].y, p[(i + 1) % 6].x, p[(i + 1) % 6].y, thick, c);
}
// 錠前のマーク（買えないノード）
inline void drawLock(SDL_Renderer* r, float cx, float cy, float s, SDL_Color c){
    const float w = s, h = s * 0.75f;
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    const SDL_FRect body = {cx - w * 0.5f, cy - h * 0.2f, w, h};
    SDL_RenderFillRectF(r, &body);
    const float rr = w * 0.32f;
    for(int i = 0; i < 10; i++){   // つる（半円）
        const float a0 = 3.14159f + 3.14159f * i / 10.0f, a1 = 3.14159f + 3.14159f * (i + 1) / 10.0f;
        drawThickLine(r, cx + rr * std::cos(a0), cy - h * 0.2f + rr * std::sin(a0) * 1.3f,
                      cx + rr * std::cos(a1), cy - h * 0.2f + rr * std::sin(a1) * 1.3f, std::max(1.5f, s * 0.12f), c);
    }
}
// 真ん中の Cube（ズームに合わせた大きさ。メニューと同じ、中に逆回転の立方体が入ったガラスの Cube）
inline void drawHubCube(SDL_Renderer* r, float x, float y, float size, float t){
    float ax, ay, az, iax, iay, iaz;
    showcaseViewAngles(0.5f + t * 0.4f, t, 0.3f, ax, ay, az);
    showcaseViewAngles(0.5f - t * 0.4f, -t, 0.3f, iax, iay, iaz);
    const GemPoly& P = gemCube();
    const float s = size * 0.5f;
    drawGemGlass(r, P, x, y, s, ax, ay, az, 1.0f, HOLO_FRONT_COLOR, 1.0f, [&](bool bleed){
        drawGemCore(r, P, x, y, s * CUBE_CORE_SCALE, iax, iay, iaz, CUBE_CORE_ALPHA, GEM_CUBE_COLOR, bleed);
    });
}
// 線だけの立方体（縦の軸のまわりに回る。少し上から見下ろす）
inline void drawWireCube(SDL_Renderer* r, float cx, float cy, float half, float ang, float thick, SDL_Color c){
    const float tilt = 0.55f;
    float px[8], py[8];
    for(int i = 0; i < 8; i++){
        const float x = (i & 1) ? half : -half, y = (i & 2) ? half : -half, z = (i & 4) ? half : -half;
        const float x1 = x * std::cos(ang) + z * std::sin(ang), z1 = -x * std::sin(ang) + z * std::cos(ang);
        const float y2 = y * std::cos(tilt) - z1 * std::sin(tilt);
        px[i] = cx + x1;
        py[i] = cy + y2;
    }
    static const int E[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for(const auto& e : E) drawThickLine(r, px[e[0]], py[e[0]], px[e[1]], py[e[1]], thick, c);
}
} // namespace shoptreeui

inline GameScene shopTreeScene(SDL_Window* window, SDL_Renderer* renderer, PlayerSettings& playerSettings){
    using namespace shoptreeui;
    (void)window;

    TTF_Font* font      = TTF_OpenFont("fonts/prac.ttf", 34);
    TTF_Font* labelFont = TTF_OpenFont("fonts/prac.ttf", 24);
    TTF_Font* smallFont = TTF_OpenFont("fonts/prac.ttf", 20);
    TTF_Font* numFont   = TTF_OpenFont("fonts/prac.ttf", 52);
    TextCache text;
    text.r = renderer;
    CubeWin cubeWin;
    g_showcase.windowOpen = false;
    std::vector<ShopPrism> markShape[SHOP_KIND_COUNT];
    for(int k = 0; k < SHOP_KIND_COUNT; k++) markShape[k] = shopMarkShape(static_cast<ShopKind>(k));

    ShopCatalog catalog = loadShopCatalog();
    ShopSave save = loadShopSave();
    long long cubes = loadCubeWallet();
    TreeModel tree = buildTree(catalog, loadTreeJson());

    // ----- 見る場所（平らに動かす・ズーム）-----
    //   画面の位置 = 画面の真ん中 + (ページの中の位置 × zoom) + pan
    float zoom = ZOOM_START;
    float panX = 0.0f, panY = 0.0f;
    float velX = 0.0f, velY = 0.0f;       // 慣性の速さ（px/ms）
    const float CX0 = SCREEN_W * 0.5f, CY0 = SCREEN_H * 0.5f;
    auto toScreen = [&](float wx, float wy, float& sx, float& sy){ sx = CX0 + wx * zoom + panX; sy = CY0 + wy * zoom + panY; };
    auto toWorld  = [&](float sx, float sy, float& wx, float& wy){ wx = (sx - CX0 - panX) / zoom; wy = (sy - CY0 - panY) / zoom; };
    auto cellScreen = [&](const Hex& h, float& sx, float& sy){ float wx, wy; hexToPixel(h, wx, wy); toScreen(wx, wy, sx, sy); };

    int page = 0;
    Uint32 appearTick = SDL_GetTicks();   // ノードが飛び出し始めた時刻（入ってきた・ページを移った）
    int pendingPage = -1;                 // ページを移る途中（ノードが Cube へ戻ってから移る）
    Uint32 collapseTick = 0;
    bool exiting = false;
    Uint32 exitTick = 0;

    int selected = -1;                    // 選んでいるノード
    int hoverNode = -1;
    // 押している状態
    bool panning = false;
    int  pressNode = -1;                  // 押したノード（チャージ・クリックの候補）
    Uint32 pressTick = 0;
    int pressX = 0, pressY = 0;
    bool pressMoved = false;
    double charge = 0.0;                  // 今のチャージ（0〜1）
    int chargeNode = -1;                  // チャージしている（していた）ノード
    bool reasonShown = false;             // 買えない理由をこの押下でもう出したか
    int lastMX = 0, lastMY = 0;
    // 慣性の速さを決めるための、直近の見る場所（イベントの時刻つき）
    //   1 フレームの間にマウスの動きがまとめて届いても、イベントの時刻で割るので速さが狂わない
    struct PanSample{ Uint32 t; float x, y; };
    std::vector<PanSample> panHist;

    // 開発者モード
    bool devMode = false;
    int  devDrag = -1;                    // 左ドラッグで動かしているノード
    int  devParentFrom = -1;              // 右ドラッグで親を決めているノード
    int  mouseX = 0, mouseY = 0;

    struct Burst{ float wx, wy; Uint32 t0; SDL_Color c; };
    std::vector<Burst> bursts;

    // 知らせ
    std::string toast;
    Uint32 toastTick = 0;
    SDL_Color toastColor = C_CYAN;
    auto showToast = [&](const std::string& s, SDL_Color c){ toast = s; toastColor = c; toastTick = SDL_GetTicks(); };

    // ----- ジャケット -----
    std::map<std::string, SDL_Texture*> jacketCache;
    auto fileExists = [](const std::string& p){ std::error_code ec; return std::filesystem::exists(toUtf8Path(p), ec); };
    auto jacketOf = [&](const ShopSong& sg) -> SDL_Texture* {
        auto found = jacketCache.find(sg.id);
        if(found != jacketCache.end()) return found->second;
        std::vector<std::string> cand;
        if(!sg.jacket.empty()) cand.push_back("jackets/" + sg.jacket);
        cand.push_back("jackets/" + sg.title + ".png");
        cand.push_back("jackets/" + sg.title + ".jpg");
        cand.push_back("jackets/default.png");
        SDL_Texture* t = nullptr;
        for(const std::string& c : cand){
            if(!fileExists(c)) continue;
            t = IMG_LoadTexture(renderer, c.c_str());
            if(t) break;
        }
        if(t) SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
        jacketCache[sg.id] = t;
        return t;
    };

    // ----- ノードの中身・状態 -----
    auto songOf = [&](const TreeNode& n) -> const ShopSong* {
        auto it = catalog.songs.find(n.folder);
        if(it == catalog.songs.end() || n.song < 0 || n.song >= static_cast<int>(it->second.size())) return nullptr;
        return &it->second[n.song];
    };
    auto itemOf = [&](const TreeNode& n) -> const ShopItem* {
        const auto& g = catalog.goods[static_cast<int>(n.kind)];
        return (n.item >= 0 && n.item < static_cast<int>(g.size())) ? &g[n.item] : nullptr;
    };
    auto nodeName = [&](const TreeNode& n) -> std::string {
        if(n.type == NodeType::Root) return n.dir >= 0 ? tree.dirs[n.dir].name : n.folder;
        if(n.type == NodeType::Song){ const ShopSong* s = songOf(n); return s ? s->title : n.id; }
        const ShopItem* it = itemOf(n);
        return it ? it->name : n.id;
    };
    auto nodePrice = [&](const TreeNode& n) -> long long {
        if(n.type == NodeType::Song){ const ShopSong* s = songOf(n); return s ? s->price : 0; }
        if(n.type == NodeType::Item){ const ShopItem* it = itemOf(n); return it ? it->price : 0; }
        return 0;
    };
    auto owned = [&](int i) -> bool {
        if(i < 0) return true;
        const TreeNode& n = tree.nodes[i];
        if(n.type == NodeType::Root) return true;
        if(n.type == NodeType::Song){ const ShopSong* s = songOf(n); return s && isShopSongUnlocked(catalog, save, n.folder, s->id); }
        const ShopItem* it = itemOf(n);
        return it && isShopOwned(catalog, save, *it);
    };
    auto available = [&](int i) -> bool { return owned(tree.find(tree.nodes[i].parent)); };   // 親を持っている
    auto tapFileOf = [](const std::string& id){
        const std::string prefix = TAP_SOUND_SHOP_PREFIX;
        return id.compare(0, prefix.size(), prefix) == 0 ? id.substr(prefix.size()) : id;
    };
    auto equippedIdOf = [&](ShopKind k){
        if(k == ShopKind::Sound){
            const std::string& t = playerSettings.tapSound;
            return (t.empty() || isTapSoundOff(t)) ? std::string() : std::string(TAP_SOUND_SHOP_PREFIX) + t;
        }
        return shopEquippedId(catalog, save, k);
    };
    auto isEquipped = [&](const TreeNode& n){
        if(n.type != NodeType::Item) return false;
        const ShopItem* it = itemOf(n);
        return it && equippedIdOf(it->kind) == it->id;
    };
    auto equipToggle = [&](const TreeNode& n){
        const ShopItem* it = itemOf(n);
        if(!it) return;
        if(it->kind == ShopKind::Skin && isEquipped(n)){
            save.equipped.erase(SHOP_KIND_KEYS[static_cast<int>(it->kind)]);
            saveShopSave(save);
            showToast("「" + it->name + "」を外しました", C_SUB);
            return;
        }
        if(it->kind == ShopKind::Sound){
            playerSettings.tapSound = tapFileOf(it->id);
            savePlayerSettings(playerSettings);
        }
        else{
            save.equipped[SHOP_KIND_KEYS[static_cast<int>(it->kind)]] = it->id;
            saveShopSave(save);
        }
        showToast("「" + it->name + "」を装備しました", C_CYAN);
    };

    // ----- 試聴（曲）・音（ノーツ音）：選んだときに鳴らす -----
    Mix_Music* pvMusic = nullptr;
    SongPreview pv;
    bool pvStarted = false;
    Uint32 pvAt = 0;
    double pvStartMs = 0.0;
    Mix_Chunk* sndChunk = nullptr;
    auto stopSounds = [&](){
        pv.stop();
        if(pvMusic){ Mix_HaltMusic(); Mix_FreeMusic(pvMusic); pvMusic = nullptr; }
        pvStarted = false;
        if(sndChunk){ Mix_FreeChunk(sndChunk); sndChunk = nullptr; }
    };
    auto select = [&](int i){
        if(i == selected) return;
        selected = i;
        stopSounds();
        if(i < 0) return;
        const TreeNode& n = tree.nodes[i];
        if(n.type == NodeType::Song){
            if(const ShopSong* sg = songOf(n)){
                std::string path;
                if(!sg->bgm.empty() && fileExists("sounds/" + sg->bgm)) path = "sounds/" + sg->bgm;
                else if(fileExists("sounds/" + sg->title + ".mp3"))    path = "sounds/" + sg->title + ".mp3";
                else if(fileExists("sounds/" + sg->title + ".wav"))    path = "sounds/" + sg->title + ".wav";
                if(!path.empty()) pvMusic = Mix_LoadMUS(path.c_str());
                pvAt = SDL_GetTicks() + 300;   // 少し待ってから（ノードをなぞっているだけで次々鳴らないように）
                pvStartMs = sg->previewStartMs;
            }
        }
        else if(n.type == NodeType::Item){
            const ShopItem* it = itemOf(n);
            if(it && it->kind == ShopKind::Sound){
                sndChunk = loadTapSound(tapFileOf(it->id), false);
                if(sndChunk){
                    Mix_VolumeChunk(sndChunk, playerSettings.seVolume * MIX_MAX_VOLUME / 100);
                    Mix_PlayChannel(-1, sndChunk, 0);
                }
            }
        }
    };

    // ----- 買う -----
    auto buy = [&](int i) -> bool {
        const TreeNode& n = tree.nodes[i];
        bool ok = false;
        if(n.type == NodeType::Song){
            const ShopSong* sg = songOf(n);
            ok = sg && shopBuySongs(catalog, save, n.folder, {sg->id});
        }
        else if(n.type == NodeType::Item){
            const ShopItem* it = itemOf(n);
            ok = it && shopBuy(catalog, save, *it);
            if(ok) equipToggle(n);   // 買ったらすぐ装備する（今までの SHOP と同じ）
        }
        cubes = loadCubeWallet();
        cubeWin.total = cubes;
        if(ok){
            float wx, wy;
            hexToPixel(n.cell, wx, wy);
            bursts.push_back({wx, wy, SDL_GetTicks(), C_AVAIL});
            showToast("「" + nodeName(n) + "」を購入しました", C_GOLD);
        }
        return ok;
    };
    // 買えない理由（無ければ空）
    auto blockReason = [&](int i) -> std::string {
        const TreeNode& n = tree.nodes[i];
        if(n.type == NodeType::Root) return "";
        if(owned(i)) return "";
        if(!available(i)) return "つながっている前のノードを先に買ってください";
        if(cubes < nodePrice(n)) return "Cube が足りません";
        return "";
    };
    auto buyable = [&](int i){ return i >= 0 && tree.nodes[i].type != NodeType::Root && !owned(i) && available(i) && cubes >= nodePrice(tree.nodes[i]); };

    // ----- ページ・見る場所 -----
    auto nodeOnPage = [&](int i){ const TreeNode& n = tree.nodes[i]; return n.dir >= 0 && tree.dirs[n.dir].page == page; };
    auto resetView = [&](){ zoom = ZOOM_START; panX = panY = 0.0f; velX = velY = 0.0f; };
    auto gotoPage = [&](int p){
        if(tree.pages <= 1 || exiting) return;
        p = ((p % tree.pages) + tree.pages) % tree.pages;
        if(p == page && pendingPage < 0) return;
        pendingPage = p;
        collapseTick = SDL_GetTicks();
        select(-1);
    };
    // 選曲画面から来たとき：その曲（またはジャンル）のページへ行って、真ん中に寄せて選んでおく
    {
        std::string focus = g_shopFocusSong.empty() ? std::string() : "song:" + g_shopFocusSong;
        if(focus.empty() && !g_shopFocusFolder.empty()) focus = rootId(g_shopFocusFolder);
        g_shopFocusFolder.clear();
        g_shopFocusSong.clear();
        const int f = tree.find(focus);
        if(f >= 0 && tree.nodes[f].dir >= 0){
            page = tree.dirs[tree.nodes[f].dir].page;
            float wx, wy;
            hexToPixel(tree.nodes[f].cell, wx, wy);
            zoom = 0.9f;
            panX = -wx * zoom;
            panY = -wy * zoom;
            if(tree.nodes[f].type != NodeType::Root) select(f);
        }
    }

    // ノードの今の大きさ・位置（飛び出す途中・戻る途中も入れて）。見えなければ false
    auto nodeScreen = [&](int i, float& sx, float& sy, float& R, float& alpha) -> bool {
        const TreeNode& n = tree.nodes[i];
        if(!nodeOnPage(i)) return false;
        const Uint32 now = SDL_GetTicks();
        float hx, hy;
        toScreen(0.0f, 0.0f, hx, hy);
        float tx, ty;
        cellScreen(n.cell, tx, ty);
        float k = 1.0f;
        alpha = 1.0f;
        // 飛び出す（入ってきた・ページを移った）
        const double delay = (hexDist(n.cell) - ROOT_DIST + 1) * APPEAR_STEP_MS + (n.type == NodeType::Root ? 0.0 : 80.0);
        const double ap = std::clamp((static_cast<double>(now - appearTick) - std::max(0.0, delay)) / APPEAR_MS, 0.0, 1.0);
        if(ap <= 0.0) return false;
        k = easeOutBackF(static_cast<float>(ap));
        alpha = static_cast<float>(std::min(1.0, ap * 3.0));
        // 戻る（ページを移る・出ていく）
        double cp = 0.0;
        if(pendingPage >= 0) cp = std::clamp((now - collapseTick) / COLLAPSE_MS, 0.0, 1.0);
        if(exiting) cp = std::clamp((now - exitTick) / COLLAPSE_MS, 0.0, 1.0);
        if(cp > 0.0){
            const float c = static_cast<float>(cp * cp);
            k *= 1.0f - c;
            alpha *= 1.0f - c;
        }
        sx = hx + (tx - hx) * k;
        sy = hy + (ty - hy) * k;
        R = NODE_R * zoom * (n.type == NodeType::Root ? ROOT_SCALE : 1.0f) * std::clamp(0.3f + 0.7f * k, 0.0f, 1.2f);
        return alpha > 0.01f;
    };
    auto hitNode = [&](int mx, int my) -> int {
        for(int i = static_cast<int>(tree.nodes.size()) - 1; i >= 0; i--){
            float sx, sy, R, a;
            if(!nodeScreen(i, sx, sy, R, a)) continue;
            const float dx = mx - sx, dy = my - sy;
            if(dx * dx + dy * dy <= R * R * 0.8f) return i;
        }
        return -1;
    };
    // Cube の横の矢印（ページが 2 つ以上のとき）
    auto arrowRect = [&](int side){
        float hx, hy;
        toScreen(0.0f, 0.0f, hx, hy);
        const float off = std::max(130.0f, HUB_HEX * zoom + 40.0f);
        return SDL_Rect{static_cast<int>(hx + side * off - 36), static_cast<int>(hy - 46), 72, 92};
    };
    auto hitHub = [&](int mx, int my){
        float hx, hy;
        toScreen(0.0f, 0.0f, hx, hy);
        const float r = SHOWCASE_CUBE_SIZE * zoom * 0.7f;
        return (mx - hx) * (mx - hx) + (my - hy) * (my - hy) <= r * r;
    };

    // 開発者モード：マスに置けるか（そのページで空いていて、Cube のまわりでも、ディレクトリのマスでもない）
    auto devCanPlace = [&](const Hex& h, int self){
        if(hexDist(h) <= 1) return false;
        const int o = tree.nodeAt(page, h);
        return o < 0 || o == self;
    };
    auto devSave = [&](){
        saveTree(tree);
        showToast("shop_tree.json に保存しました", C_CYAN);
    };

    const Uint32 enterTick = SDL_GetTicks();
    (void)enterTick;
    GameScene nextScene = g_shopReturnScene;
    bool running = true;
    Uint32 lastFrame = SDL_GetTicks();

    while(running){
        const Uint32 now = SDL_GetTicks();
        const double dt = std::min<double>(now - lastFrame, 50.0);
        lastFrame = now;
        if(exiting && now - exitTick >= COLLAPSE_MS + 60) break;
        // ページを移る：ノードが Cube へ戻りきったら、次のページを飛び出させる
        if(pendingPage >= 0 && now - collapseTick >= COLLAPSE_MS){
            page = pendingPage;
            pendingPage = -1;
            appearTick = now;
        }

        SDL_Event e;
        while(SDL_PollEvent(&e)){
            if(e.type == SDL_QUIT){ nextScene = GameScene::Shutdown; running = false; break; }
            if(exiting) continue;
            if(e.type == SDL_MOUSEMOTION){ mouseX = e.motion.x; mouseY = e.motion.y; }

            if(e.type == SDL_KEYDOWN && !e.key.repeat){
                const SDL_Keycode k = e.key.keysym.sym;
                const bool ctrl = (SDL_GetModState() & KMOD_CTRL) != 0;
                if(k == SDLK_ESCAPE){
                    if(devDrag >= 0 || devParentFrom >= 0){ devDrag = devParentFrom = -1; }
                    else if(g_showcase.windowOpen) g_showcase.windowOpen = false;
                    else if(selected >= 0) select(-1);
                    else{ exiting = true; exitTick = now; stopSounds(); }
                }
#if SHOP_TREE_DEV_MODE
                else if(k == SDLK_F12){
                    devMode = !devMode;
                    devDrag = devParentFrom = -1;
                    pressNode = -1;
                    charge = 0.0;
                    if(!devMode) devSave();
                    showToast(devMode ? "開発者モード ON（左ドラッグ：移す　右ドラッグ：親を決める）" : "開発者モード OFF", C_GOLD);
                }
                else if(devMode && ctrl && k == SDLK_s) devSave();
#endif
                else if(k == SDLK_q || k == SDLK_PAGEUP) gotoPage(page - 1);
                else if(k == SDLK_e || k == SDLK_PAGEDOWN) gotoPage(page + 1);
                else if(k == SDLK_HOME) resetView();
                (void)ctrl;
            }
            else if(e.type == SDL_MOUSEWHEEL){
                const bool ctrl = (SDL_GetModState() & KMOD_CTRL) != 0;
                const float notches = (e.wheel.preciseY != 0.0f) ? e.wheel.preciseY : static_cast<float>(e.wheel.y);
                if(ctrl){
                    // ズーム：マウスの所にある物が、前と後で同じ画面の位置に残るように pan を直す
                    int mx, my;
                    SDL_GetMouseState(&mx, &my);
                    float wx, wy;
                    toWorld(static_cast<float>(mx), static_cast<float>(my), wx, wy);
                    zoom = std::clamp(static_cast<float>(zoom * std::pow(ZOOM_STEP, notches)), ZOOM_MIN, ZOOM_MAX);
                    panX = mx - CX0 - wx * zoom;
                    panY = my - CY0 - wy * zoom;
                }
                else{
                    panY += notches * 90.0f;
                    velX = velY = 0.0f;
                }
            }
            else if(e.type == SDL_MOUSEBUTTONDOWN){
                const int mx = e.button.x, my = e.button.y;
                lastMX = mx; lastMY = my;
                panHist.clear();
                if(e.button.button == SDL_BUTTON_LEFT){
                    velX = velY = 0.0f;
                    if(tree.pages > 1 && pendingPage < 0){
                        if(pointIn(arrowRect(-1), mx, my)){ gotoPage(page - 1); continue; }
                        if(pointIn(arrowRect(+1), mx, my)){ gotoPage(page + 1); continue; }
                    }
                    if(hitHub(mx, my)){ g_showcase.windowOpen = !g_showcase.windowOpen; continue; }
                    const int h = hitNode(mx, my);
                    if(devMode){
                        if(h >= 0 && tree.nodes[h].type != NodeType::Root) devDrag = h;
                        else panning = true;
                        continue;
                    }
                    if(h >= 0){
                        pressNode = h;
                        pressTick = now;
                        pressX = mx; pressY = my;
                        pressMoved = false;
                        reasonShown = false;
                    }
                    else{
                        panning = true;
                        select(-1);
                    }
                }
                else if(e.button.button == SDL_BUTTON_RIGHT && devMode){
                    const int h = hitNode(mx, my);
                    if(h >= 0 && tree.nodes[h].type != NodeType::Root) devParentFrom = h;
                }
            }
            else if(e.type == SDL_MOUSEMOTION){
                const int mx = e.motion.x, my = e.motion.y;
                if(pressNode >= 0 && !pressMoved && std::hypot(mx - pressX, my - pressY) > CLICK_MOVE_PX && charge <= 0.0){
                    // ノードの上から動かした：買わずに、見る場所を動かす
                    pressMoved = true;
                    pressNode = -1;
                    panning = true;
                }
                if(panning){
                    const float dx = static_cast<float>(mx - lastMX), dy = static_cast<float>(my - lastMY);
                    panX += dx;
                    panY += dy;
                    panHist.push_back({e.motion.timestamp, panX, panY});
                    while(panHist.size() > 2 && e.motion.timestamp - panHist.front().t > 120) panHist.erase(panHist.begin());
                }
                lastMX = mx; lastMY = my;
            }
            else if(e.type == SDL_MOUSEBUTTONUP){
                const int mx = e.button.x, my = e.button.y;
                if(e.button.button == SDL_BUTTON_LEFT){
                    if(panning){
                        panning = false;
                        // 慣性：離す直前（80ms くらい）に動いた量 ÷ かかった時間 = 滑り出す速さ
                        velX = velY = 0.0f;
                        const Uint32 tUp = e.button.timestamp;
                        if(!panHist.empty() && tUp - panHist.back().t <= 60){   // 止めてから離した → 滑らない
                            const PanSample& last = panHist.back();
                            const PanSample* first = &panHist.back();
                            for(const PanSample& ps : panHist) if(last.t - ps.t <= 80){ first = &ps; break; }
                            const float span = static_cast<float>(std::max<Uint32>(16, last.t - first->t));
                            velX = (last.x - first->x) / span;
                            velY = (last.y - first->y) / span;
                            const float sp = std::sqrt(velX * velX + velY * velY), MAXV = 5.0f;   // 速すぎて遠くへ飛ばないように
                            if(sp > MAXV){ velX *= MAXV / sp; velY *= MAXV / sp; }
                        }
                        panHist.clear();
                    }
                    if(devDrag >= 0){
                        float wx, wy;
                        toWorld(static_cast<float>(mx), static_cast<float>(my), wx, wy);
                        const Hex h = pixelToHex(wx, wy);
                        if(devCanPlace(h, devDrag) && tree.nodes[devDrag].cell != h){
                            tree.nodes[devDrag].cell = h;
                            devSave();
                        }
                        devDrag = -1;
                    }
                    if(pressNode >= 0){
                        // チャージが始まる前に離した → クリック
                        if(charge <= 0.0 && now - pressTick < CHARGE_DELAY + 120){
                            const int h = pressNode;
                            if(h == selected && tree.nodes[h].type == NodeType::Item && owned(h)) equipToggle(tree.nodes[h]);
                            else select(h);
                        }
                        pressNode = -1;
                    }
                }
                else if(e.button.button == SDL_BUTTON_RIGHT && devParentFrom >= 0){
                    const int h = hitNode(mx, my);
                    if(h >= 0 && h != devParentFrom){
                        if(tree.isDescendant(h, devParentFrom)) showToast("自分の子孫は親にできません", C_SHORT);
                        else{
                            tree.nodes[devParentFrom].parent = tree.nodes[h].id;
                            tree.relink();
                            devSave();
                        }
                    }
                    devParentFrom = -1;
                }
            }
        }
        if(!running) break;

        // ===== 慣性：離したあとも少し滑ってから止まる =====
        if(!panning && (velX != 0.0f || velY != 0.0f)){
            panX += velX * static_cast<float>(dt);
            panY += velY * static_cast<float>(dt);
            const float f = static_cast<float>(std::exp(-dt / FRICTION_MS));
            velX *= f;
            velY *= f;
            if(std::fabs(velX) < 0.005f && std::fabs(velY) < 0.005f) velX = velY = 0.0f;
        }

        // ===== チャージ（長押しで買う）=====
        {
            const bool holding = pressNode >= 0 && !devMode && (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK);
            if(holding && now - pressTick >= CHARGE_DELAY){
                if(buyable(pressNode)){
                    if(chargeNode != pressNode){ chargeNode = pressNode; charge = 0.0; }
                    if(selected != pressNode) select(pressNode);
                    charge = std::max(charge, (now - pressTick - CHARGE_DELAY) / CHARGE_MS);   // 押してからの時間で決める（フレームの速さに左右されない）
                    if(charge >= 1.0){
                        buy(pressNode);
                        charge = 0.0;
                        pressNode = -1;
                    }
                }
                else if(!reasonShown){
                    reasonShown = true;
                    const std::string why = blockReason(pressNode);
                    if(!why.empty()){
                        showToast(why, C_SHORT);
                        chargeNode = pressNode;
                        bursts.push_back({0.0f, 0.0f, now, C_SHORT});   // 赤い小さなゆれ（下で、買えないときの印に使う）
                        bursts.back().wx = -99999.0f;   // 破裂は出さない（ゆれだけ）
                    }
                    if(selected != pressNode) select(pressNode);
                }
            }
            else if(charge > 0.0){
                charge = std::max(0.0, charge - dt / CHARGE_BACK_MS);   // 離した → 輪が戻る
            }
        }
        // 試聴
        if(pvMusic && !pvStarted && now >= pvAt){ pv.start(pvMusic, pvStartMs); pvStarted = true; }
        if(pvStarted) pv.update();
        g_showcase.cubeT += 0.0012 * dt;   // Cube の回る角度（メニューと同じ速さ）

        // ===== 描く =====
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(renderer, BASE_COLOR.r, BASE_COLOR.g, BASE_COLOR.b, 255);
        SDL_RenderClear(renderer);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        float cubeX0, cubeY0;
        showcaseCubeCenter(cubeX0, cubeY0);
        drawSphereBackdrop(renderer, 0.7f, cubeX0, cubeY0);

        float hubX, hubY;
        toScreen(0.0f, 0.0f, hubX, hubY);
        const float tSec = now / 1000.0f;
        const float exitK = exiting ? 1.0f - static_cast<float>(std::clamp((now - exitTick) / COLLAPSE_MS, 0.0, 1.0)) : 1.0f;

        // ----- 開発者モード：マス目 -----
        if(devMode){
            float w0x, w0y, w1x, w1y;
            toWorld(0.0f, 0.0f, w0x, w0y);
            toWorld(static_cast<float>(SCREEN_W), static_cast<float>(SCREEN_H), w1x, w1y);
            const Hex a = pixelToHex(w0x, w0y), b = pixelToHex(w1x, w1y);
            const int r0 = std::min(a.r, b.r) - 1, r1 = std::max(a.r, b.r) + 1;
            for(int r = r0; r <= r1; r++){
                const int q0 = static_cast<int>(std::floor((w0x / (HEX_SIZE * 1.7320508f)) - r * 0.5f)) - 1;
                const int q1 = static_cast<int>(std::ceil((w1x / (HEX_SIZE * 1.7320508f)) - r * 0.5f)) + 1;
                for(int q = q0; q <= q1; q++){
                    float sx, sy;
                    cellScreen(Hex{q, r}, sx, sy);
                    const bool blocked = hexDist(Hex{q, r}) <= 1;
                    strokeHex(renderer, sx, sy, HEX_SIZE * zoom * 0.97f, 1.0f, blocked ? SDL_Color{255, 80, 80, 40} : SDL_Color{120, 200, 255, 38});
                }
            }
        }

        // ----- 線（Cube → ディレクトリ）：細い点線 -----
        for(int i = 0; i < static_cast<int>(tree.nodes.size()); i++){
            if(tree.nodes[i].type != NodeType::Root) continue;
            float sx, sy, R, a;
            if(!nodeScreen(i, sx, sy, R, a)) continue;
            const float dx = sx - hubX, dy = sy - hubY, len = std::sqrt(dx * dx + dy * dy);
            const float from = SHOWCASE_CUBE_SIZE * zoom * 0.55f, to = len - R;
            for(float d = from; d < to; d += 14.0f * zoom + 4.0f){
                const float e = std::min(d + 6.0f * zoom + 2.0f, to);
                drawThickLine(renderer, hubX + dx / len * d, hubY + dy / len * d, hubX + dx / len * e, hubY + dy / len * e,
                              std::max(1.0f, 2.0f * zoom), withA(HOLO_FRONT_COLOR, 0.35f * a));
            }
        }

        // ----- 線（親 → 子）-----
        for(int i = 0; i < static_cast<int>(tree.nodes.size()); i++){
            const TreeNode& n = tree.nodes[i];
            if(n.type == NodeType::Root) continue;
            const int p = tree.find(n.parent);
            float sx, sy, R, a, px, py, pR, pa;
            if(p < 0 || !nodeScreen(i, sx, sy, R, a) || !nodeScreen(p, px, py, pR, pa)) continue;
            const float dx = sx - px, dy = sy - py, len = std::sqrt(dx * dx + dy * dy);
            if(len < 1.0f) continue;
            const float ux = dx / len, uy = dy / len;
            const float x0 = px + ux * pR * 0.85f, y0 = py + uy * pR * 0.85f, x1 = sx - ux * R * 0.85f, y1 = sy - uy * R * 0.85f;
            const bool lit = owned(p);
            const SDL_Color c = lit ? (owned(i) ? C_OWN : C_AVAIL) : C_LOCK;
            drawThickLine(renderer, x0, y0, x1, y1, std::max(1.5f, 4.0f * zoom), withA(c, a * (lit ? 0.85f : 0.4f)));
            if(lit && !owned(i)){
                // 光の粒が子へ流れる（買えるノードへの道）
                for(int k = 0; k < 2; k++){
                    const float f = std::fmod(tSec * 0.8f + k * 0.5f + i * 0.13f, 1.0f);
                    const float bx = x0 + (x1 - x0) * f, by = y0 + (y1 - y0) * f;
                    SDL_SetRenderDrawColor(renderer, 255, 240, 190, static_cast<Uint8>(220 * a * std::sin(f * 3.14159f)));
                    const SDL_FRect dot = {bx - 3.0f * zoom - 1, by - 3.0f * zoom - 1, 6.0f * zoom + 2, 6.0f * zoom + 2};
                    SDL_RenderFillRectF(renderer, &dot);
                }
            }
        }

        // ----- 真ん中：回る線の立方体と、逆に回る六角形の枠・Cube -----
        {
            const float ang = static_cast<float>(tSec * HUB_SPIN);
            const float k = exitK;
            drawWireCube(renderer, hubX, hubY, HUB_WIRE * zoom * k, ang, std::max(1.5f, 2.5f * zoom), withA(HOLO_FRONT_COLOR, 0.55f * k));
            strokeHex(renderer, hubX, hubY, HUB_HEX * zoom * k, std::max(1.5f, 3.0f * zoom), withA(HOLO_FRONT_COLOR, 0.8f * k), -ang * 1.2f);
            strokeHex(renderer, hubX, hubY, HUB_HEX * zoom * k * 1.08f, std::max(1.0f, 1.2f * zoom), withA(HOLO_FRONT_COLOR, 0.35f * k), -ang * 1.2f);
            drawHubCube(renderer, hubX, hubY, SHOWCASE_CUBE_SIZE * zoom * 0.9f, static_cast<float>(std::fmod(g_showcase.cubeT, 2000.0 * 3.14159265358979)));
        }

        // ----- チャージ：Cube からノードへ、小さな Cube が流れ込む -----
        if(chargeNode >= 0 && charge > 0.0){
            float sx, sy, R, a;
            if(nodeScreen(chargeNode, sx, sy, R, a)){
                const float p = static_cast<float>(charge);
                drawThickLine(renderer, hubX, hubY, sx, sy, std::max(1.0f, 2.0f * zoom), withA(C_AVAIL, 0.25f + 0.5f * p));
                const int count = 4 + static_cast<int>(10 * p);
                for(int k = 0; k < count; k++){
                    const float f = std::fmod(tSec * (1.2f + 2.4f * p) + hash01(k * 7 + 1), 1.0f);
                    const float wob = (hash01(k * 13 + 5) - 0.5f) * 30.0f * zoom * std::sin(f * 3.14159f);
                    const float bx = hubX + (sx - hubX) * f - (sy - hubY) / std::max(1.0f, std::hypot(sx - hubX, sy - hubY)) * wob;
                    const float by = hubY + (sy - hubY) * f + (sx - hubX) / std::max(1.0f, std::hypot(sx - hubX, sy - hubY)) * wob;
                    drawCubeMark(renderer, bx, by, (10.0f + 8.0f * p) * zoom, tSec * 3.0f + k, std::sin(f * 3.14159f));
                }
            }
        }

        // ----- ノード -----
        hoverNode = (devDrag < 0 && !panning) ? hitNode(mouseX, mouseY) : -1;
        for(int i = 0; i < static_cast<int>(tree.nodes.size()); i++){
            float sx, sy, R, a;
            if(!nodeScreen(i, sx, sy, R, a)) continue;
            if(sx < -R * 2 || sx > SCREEN_W + R * 2 || sy < -R * 2 || sy > SCREEN_H + R * 2) continue;
            const TreeNode& n = tree.nodes[i];
            const bool own = owned(i), avail = available(i);
            // チャージ中はふるえる（だんだん強く）。買えないノードを押したときは、短く赤くゆれる
            if(i == chargeNode && charge > 0.0){
                const float p = static_cast<float>(charge);
                const float amp = (1.0f + 10.0f * p * p) * zoom;
                sx += (hash01(now / 16 * 3 + 1) - 0.5f) * 2.0f * amp;
                sy += (hash01(now / 16 * 3 + 2) - 0.5f) * 2.0f * amp;
            }
            for(const Burst& b : bursts){
                if(b.wx > -90000.0f || i != chargeNode) continue;
                const float bp = static_cast<float>((now - b.t0) / 300.0);
                if(bp < 1.0f) sx += std::sin(bp * 40.0f) * 6.0f * zoom * (1.0f - bp);
            }
            if(devMode && i == devDrag){ sx = static_cast<float>(mouseX); sy = static_cast<float>(mouseY); }

            SDL_Color edge = (n.type == NodeType::Root) ? C_ROOT : own ? C_OWN : avail ? C_AVAIL : C_LOCK;
            float glow = 0.0f;
            if(n.type != NodeType::Root && !own && avail) glow = 0.35f + 0.25f * std::sin(tSec * 3.0f + i);   // 買える：ゆっくり光る
            if(i == chargeNode && charge > 0.0) glow = 0.6f + 0.9f * static_cast<float>(charge);
            if(i == hoverNode || i == selected) glow = std::max(glow, 0.5f);
            if(glow > 0.0f) fillHex(renderer, sx, sy, R * (1.12f + 0.08f * glow), withA(edge, 0.12f * glow * a));
            fillHex(renderer, sx, sy, R, SDL_Color{12, 16, 30, static_cast<Uint8>(215 * a)});
            const float contentA = a * ((own || n.type == NodeType::Root) ? 1.0f : avail ? 0.85f : 0.35f);
            // 中身
            if(n.type == NodeType::Song){
                if(const ShopSong* sg = songOf(n)){
                    if(SDL_Texture* t = jacketOf(*sg)){
                        int tw = 0, th = 0;
                        SDL_QueryTexture(t, nullptr, nullptr, &tw, &th);
                        const int m = std::min(tw, th);
                        const SDL_Rect src = {(tw - m) / 2, (th - m) / 2, m, m};
                        const float side = R * 1.05f;
                        const SDL_FRect d = {sx - side * 0.5f, sy - side * 0.5f, side, side};
                        SDL_SetTextureAlphaMod(t, static_cast<Uint8>(255 * contentA));
                        SDL_SetTextureColorMod(t, own || avail ? 255 : 120, own || avail ? 255 : 120, own || avail ? 255 : 140);
                        SDL_RenderCopyF(renderer, t, &src, &d);
                        SDL_SetTextureColorMod(t, 255, 255, 255);
                    }
                    else drawShopMark(renderer, markShape[static_cast<int>(ShopKind::Music)], sx, sy, R * 0.7f, tSec * 0.8f + i * 0.7f, 0.25f, contentA);
                }
            }
            else{
                const ShopKind k = (n.type == NodeType::Root) ? ShopKind::Music : n.kind;
                drawShopMark(renderer, markShape[static_cast<int>(k)], sx, sy, R * 0.95f, tSec * 0.8f + i * 0.7f, 0.25f, contentA);
            }
            strokeHex(renderer, sx, sy, R, std::max(1.5f, (n.type == NodeType::Root ? 4.0f : 3.0f) * zoom), withA(edge, a));
            if(!own && !avail && n.type != NodeType::Root) drawLock(renderer, sx, sy + R * 0.45f, R * 0.3f, withA(SDL_Color{200, 205, 220, 255}, a));
            if(isEquipped(n)){
                fillHex(renderer, sx + R * 0.62f, sy - R * 0.55f, R * 0.18f, withA(C_GOLD, a));   // 装備中の印
            }
            // チャージの輪
            if(i == chargeNode && charge > 0.0){
                const float rr = R * 1.22f, p = static_cast<float>(charge);
                const int seg = 48;
                for(int s = 0; s < static_cast<int>(seg * p); s++){
                    const float a0 = -1.5708f + 6.28318f * s / seg, a1 = -1.5708f + 6.28318f * (s + 1) / seg;
                    drawThickLine(renderer, sx + rr * std::cos(a0), sy + rr * std::sin(a0), sx + rr * std::cos(a1), sy + rr * std::sin(a1),
                                  std::max(2.0f, 5.0f * zoom), withA(C_AVAIL, a));
                }
            }
            // 名前（小さすぎるときは出さない）
            if(zoom >= 0.5f || n.type == NodeType::Root){
                const float sc = std::clamp(zoom * (n.type == NodeType::Root ? 1.15f : 0.95f), 0.55f, 1.4f);
                TTF_Font* f = (n.type == NodeType::Root) ? labelFont : smallFont;
                const std::string nm = nodeName(n);
                text.draw(f, nm, withA(SDL_Color{235, 240, 250, 255}, a), sx, sy + R + 14.0f * sc, 1, sc);
                if(n.type != NodeType::Root && !own && zoom >= 0.7f){
                    const SDL_Color pc = cubes >= nodePrice(n) ? C_AVAIL : C_SHORT;
                    text.draw(smallFont, std::to_string(nodePrice(n)) + " Cube", withA(pc, a * (avail ? 1.0f : 0.5f)), sx, sy + R + 36.0f * sc, 1, sc * 0.85f);
                }
            }
        }

        // ----- 買ったときの破裂 -----
        for(size_t b = 0; b < bursts.size();){
            const double bp = (now - bursts[b].t0) / BURST_MS;
            if(bp >= 1.0){ bursts.erase(bursts.begin() + b); continue; }
            if(bursts[b].wx > -90000.0f){
                float sx, sy;
                toScreen(bursts[b].wx, bursts[b].wy, sx, sy);
                const float p = static_cast<float>(bp), e = 1.0f - (1.0f - p) * (1.0f - p);
                strokeHex(renderer, sx, sy, NODE_R * zoom * (1.0f + 1.6f * e), std::max(1.5f, 5.0f * zoom * (1.0f - p)), withA(bursts[b].c, 1.0f - p));
                for(int k = 0; k < 10; k++){
                    const float ang = k * 0.628f + hash01(k + bursts[b].t0) * 0.5f;
                    const float d = NODE_R * zoom * (0.8f + 2.2f * e);
                    drawCubeMark(renderer, sx + std::cos(ang) * d, sy + std::sin(ang) * d, 12.0f * zoom * (1.0f - p * 0.5f), tSec * 4.0f + k, 1.0f - p);
                }
            }
            b++;
        }

        // ----- 開発者モード：親を決める線 -----
        if(devMode && devParentFrom >= 0){
            float sx, sy, R, a;
            if(nodeScreen(devParentFrom, sx, sy, R, a)) drawThickLine(renderer, sx, sy, static_cast<float>(mouseX), static_cast<float>(mouseY), 3.0f, C_GOLD);
        }
        if(devMode && devDrag >= 0){
            float wx, wy;
            toWorld(static_cast<float>(mouseX), static_cast<float>(mouseY), wx, wy);
            const Hex h = pixelToHex(wx, wy);
            float sx, sy;
            cellScreen(h, sx, sy);
            strokeHex(renderer, sx, sy, NODE_R * zoom, 3.0f, devCanPlace(h, devDrag) ? C_OWN : C_SHORT);
        }

        // ----- 選んでいるノードの横：名前・値段・状態（ウィンドウではなく、文字だけ）-----
        if(selected >= 0 && !exiting){
            float sx, sy, R, a;
            if(nodeScreen(selected, sx, sy, R, a)){
                const TreeNode& n = tree.nodes[selected];
                // Cube と反対の側に出す（画面からはみ出すなら逆へ）
                bool right = sx >= hubX;
                if(right && sx > SCREEN_W - 560) right = false;
                if(!right && sx < 560) right = true;
                const float lx = right ? sx + R + 40.0f : sx - R - 40.0f;
                const int al = right ? 0 : 2;
                drawThickLine(renderer, sx + (right ? R : -R) * 0.9f, sy, lx + (right ? -8.0f : 8.0f), sy - 40.0f, 2.0f, withA(HOLO_FRONT_COLOR, 0.7f * a));
                text.draw(font, nodeName(n), withA(SDL_Color{255, 255, 255, 255}, a), lx, sy - 40.0f, al);
                std::string kindText;
                if(n.type == NodeType::Root) kindText = "ディレクトリ";
                else if(n.type == NodeType::Song){ const ShopSong* sg = songOf(n); kindText = "楽曲" + std::string(sg && !sg->composer.empty() ? "  /  " + sg->composer : ""); }
                else kindText = SHOP_KIND_NAMES[static_cast<int>(n.kind)];
                text.draw(smallFont, kindText, withA(C_SUB, a), lx, sy - 6.0f, al);
                std::string state;
                SDL_Color sc = C_SUB;
                if(n.type == NodeType::Root){ state = "ここから枝分かれします"; }
                else if(owned(selected)){
                    if(n.type == NodeType::Item){ state = isEquipped(n) ? "装備中" : "もう一度クリックで装備"; sc = C_OWN; }
                    else { state = "購入済み"; sc = C_OWN; }
                }
                else if(!available(selected)){ state = "前のノードを買うと開きます"; sc = C_LOCK; }
                else{
                    state = std::to_string(nodePrice(n)) + " Cube   長押しで購入";
                    sc = (cubes >= nodePrice(n)) ? C_AVAIL : C_SHORT;
                    if(cubes < nodePrice(n)) state = std::to_string(nodePrice(n)) + " Cube   （Cube が足りません）";
                }
                if(selected == chargeNode && charge > 0.0) state = "チャージ中…";
                text.draw(labelFont, state, withA(sc, a), lx, sy + 26.0f, al);
            }
        }

        // ----- ページの矢印と番号（Cube の横）-----
        if(tree.pages > 1 && !exiting){
            for(int side = -1; side <= 1; side += 2){
                const SDL_Rect ar = arrowRect(side);
                const bool hov = pointIn(ar, mouseX, mouseY);
                const float ax = ar.x + ar.w * 0.5f, ay = ar.y + ar.h * 0.5f;
                const float s = hov ? 30.0f : 24.0f;
                const float bob = std::sin(tSec * 3.0f) * 4.0f * side;
                const SDL_Color c = withA(HOLO_FRONT_COLOR, hov ? 1.0f : 0.75f);
                for(int k = 0; k < 2; k++){
                    const float off = -side * k * s * 0.55f;
                    drawThickLine(renderer, ax - side * s * 0.5f + bob + off, ay - s, ax + side * s * 0.6f + bob + off, ay, 3.0f, c);
                    drawThickLine(renderer, ax + side * s * 0.6f + bob + off, ay, ax - side * s * 0.5f + bob + off, ay + s, 3.0f, c);
                }
            }
            text.draw(labelFont, std::to_string(page + 1) + " / " + std::to_string(tree.pages), SDL_Color{235, 245, 255, 255},
                      hubX, hubY + std::max(110.0f, HUB_HEX * zoom + 30.0f), 1);
        }

        // ----- Cube の数のウィンドウ -----
        if(!exiting) drawCubeWin(renderer, cubeWin, numFont, labelFont, hubX, hubY);

        // ----- 上：操作の説明・持っている Cube -----
        text.draw(labelFont, "SHOP", C_CYAN, 40.0f, 40.0f, 0);
        text.draw(smallFont, "ドラッグ：移動   Ctrl+ホイール：ズーム   長押し：購入   Q / E：ページ   Home：戻す   ESC：もどる",
                  C_SUB, 40.0f, 76.0f, 0);
        drawCubeMark(renderer, SCREEN_W - 60.0f, 48.0f, 30.0f, static_cast<float>(std::fmod(g_showcase.cubeT, 2000.0 * 3.14159265358979)));
        text.draw(font, std::to_string(cubes), SDL_Color{255, 255, 255, 255}, SCREEN_W - 92.0f, 48.0f, 2);
        if(devMode){
            text.draw(labelFont, "DEV MODE   左ドラッグ：マスへ移す   右ドラッグ：親を決める   Ctrl+S：保存   F12：終わる",
                      C_GOLD, SCREEN_W * 0.5f, SCREEN_H - 40.0f, 1);
        }

        // ----- 知らせ -----
        if(!toast.empty() && now - toastTick < TOAST_MS){
            const double t = (now - toastTick) / static_cast<double>(TOAST_MS);
            text.draw(font, toast, withA(toastColor, static_cast<float>(std::min(1.0, (1.0 - t) * 4.0))), SCREEN_W * 0.5f, 120.0f, 1);
        }

        SDL_RenderPresent(renderer);
        g_framePacer.endFrame(window);
    }

    if(devMode) saveTree(tree);
    stopSounds();
    for(auto& [id, t] : jacketCache) if(t) SDL_DestroyTexture(t);
    if(cubeWin.layer) SDL_DestroyTexture(cubeWin.layer);
    text.clear();
    g_showcase.windowOpen = false;
    for(TTF_Font* f : {font, labelFont, smallFont, numFont}) if(f) TTF_CloseFont(f);

    if(nextScene == GameScene::Menu)   g_sceneHandoff = SceneHandoff::SelectToMenu;
    if(nextScene == GameScene::Select) g_sceneHandoff = SceneHandoff::MenuToSelect;
    return nextScene;
}

GameScene shopScene(SDL_Window* window, SDL_Renderer* renderer, PlayerSettings& playerSettings){
    return shopTreeScene(window, renderer, playerSettings);
}