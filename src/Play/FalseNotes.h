#pragma once

// =====================================================================
//  FalseNotes.h — false ノーツ（当たり判定のない、見た目だけのノーツ）
//
//  ■ 目的
//    ノーツでお絵描きをする、ニセのノーツでプレイヤーをだます、などの演出用。
//    判定・コンボ・スコア・タップ音・Cube には一切かかわらない（noteJudge.h はこのノーツを知らない）
//
//  ■ 1 つの false ノーツが持つもの（譜面ファイルでは各難易度の "falseNotes"）
//    start / end       ：出現する時刻・消滅する時刻(ms)。この間だけ見える
//    x / width         ：出現する横の位置（レーン単位。0 = 1 レーンの左端、6 = 6 レーンの右端。小数も可）と幅（レーン数）
//    y                 ：出現する縦の位置（判定ラインからの高さ px。0 = 判定ライン、上がプラス）。posMode = 0 のとき
//    posMode / aheadMs ：縦の位置の決め方。0 = px 描画（y）、1 = スナップ描画、2 = 平面描画（y。下の ■ を参照）
//                        スナップ：「start + aheadMs の時刻のノーツ」が出現の瞬間にいる高さ（aheadPx）に出る。流れはしない
//                        （エディタで「16 分の 3 マス先」のように決めたものを、保存のときに px にしたのが aheadPx。
//                         ふつうのノーツ速度のときの px なので、プレイヤーのノーツ速度の設定を PlayScene.cpp で掛ける）
//    dir / speed       ：進む方向（度。0 = 上（奥）、90 = 右、180 = 下（手前）、270 = 左）と速さ
//                        速さは A_SpeedEvent と同じ単位（1.8 = ふつうのノーツと同じ速さ。0 = その場に止まる）
//                        プレイヤーのノーツ速度の設定も、ふつうのノーツと同じく掛かる
//    appear / appearMs ：出現の方法（0 = すぐ、1 = グリッチ）とグリッチの長さ(ms)
//    disappear / disappearMs：消滅の方法（0 = すぐ、1 = グリッチ）とグリッチの長さ(ms)
//    type / long / longPx：見た目（0 = 通常、3 = DRAG、4 = LANE）、ロングの形か、ロングの帯の長さ(px)
//    changes           ：途中で見た目を変える [{time, type, long}]（time の時刻から、その見た目になる）
//
//  ■ 位置の計算（スクロールや B_SpeedEvent には影響されない、画面の上の自由な位置）
//    出てからの時間 e = 今 − start
//    x(px) = レーンの左端 + x × レーン幅 + sin(dir) × 速さ × e
//    y(px) = 判定ライン − 高さ         − cos(dir) × 速さ × e
//      高さ：px 固定なら y。スナップなら aheadPx × ノーツ速度の設定（読み込みのときに y に入れておく）
//    （レーンと同じ描き先に描くので、レーンを傾けると一緒に傾く）
//
//  ■ 平面描画（posMode = 2）
//    px 描画と同じく y の高さに出すが、レーンを傾けても遠近を付けない「平らな」変換で描く。
//    px 描画は、傾けると奥ほど小さく・縦に詰まって見える（ノーツで描いた絵や文字が、上ほど潰れる）。
//    平面描画は、傾けていないときと同じ形・同じ間隔のまま、レーン全体の大きさ（zoom）だけ合わせる。
//    判定ライン（高さ 0）の所では、傾けたレーンとぴったり重なる
//    ・平らな変換：傾けたときの変換（Play/TiltProjection.h）の sinθ = 0・cosθ = 1 にしたもの
//        画面の X = 中心 + (x − 中心)·zoom、画面の Y = 判定ライン − 高さ·zoom
//    ・ヘッドの太さも、傾けたとき用に縦へ伸ばす（headH）のをやめて、いつもの NOTE_HEAD_H にする（平らなので伸ばす必要がない）
//    ・roundedRect.h は add した瞬間に g_tiltProj で点を変換するので、ノーツごとに g_tiltProj を差し替えれば、
//      同じ入れ物の中で「傾くノーツ」と「平らなノーツ」を混ぜられる（描き終わったら元に戻す）
//    ・傾けていないときは、px 描画とまったく同じ
//    ・レーンカバー（壁）より手前に描く（px 描画・スナップ描画はカバーに隠れる）。renderGame.h で、
//      カバーを描いた後に only = 2 でもう一度呼ぶ
//
//  ■ ブラウン管を通したような見た目（見えている間ずっと。ノーツスキン hologram のときは、スキンの方で付く：Play/NoteSkin.h）
//    ・色はふつうのノーツと同じ（通常 = 白、DRAG = 黄、LANE = 赤）。枠は付けない
//    ・ホログラムのように：光を「足して」描く（下が透けつつ明るく光る。FALSE_HOLO_BRIGHT）。形の下は少しだけ暗くし
//      （FALSE_HOLO_ERASE）、まわりにうすい光のにじみ（FALSE_HOLO_GLOW）、明るさが少しちらつく（FALSE_HOLO_FLICKER）
//      ※ 透明な絵が使えない描画方式のときは、ふつうに半透明（FALSE_CRT_ALPHA）で描く
//    ・にじみ：赤の成分を左、青の成分を右へ FALSE_CRT_FRINGE px ずらす（色を「分ける」だけなので、形の中は元の色のまま。
//      ふちにだけ赤・青が出る。前は赤と青を上から足していたので、白いノーツが紫がかっていた）
//    ・形の上に、FALSE_CRT_LINE_GAP px おきに暗い走査線を引く。線はゆっくり下へ流れる
//
//  ■ 軽さ（数百個重なっても重くならないように）
//    1. 全部の false ノーツを、今の描き先と同じ大きさの透明な絵に「濃いまま（不透明）」で描く
//       → 重なっても濃さが増えない（文字のように重ねて並べても、どこも同じ半透明になる）
//    2. その絵を、横の帯（走査線の行は薄く）に切って 5 回貼る（各 1 回の SDL_RenderGeometry）
//         ① 形の下を少し暗くする　② まわりの光のにじみ　③ 赤の成分を左へずらして足す　④ 緑の成分を足す　⑤ 青の成分を右へずらして足す
//       ③〜⑤を合わせると、形の中はノーツの色そのまま（赤・緑・青を同じだけ足す）で、ふちだけ赤・青に分かれる
//    → にじみ・走査線は、ノーツがいくつあっても「絵 1 枚ぶん」で済む
//    ・絵が作れない・この貼り方が使えない描画方式のときは、1 つずつ半透明で描き、走査線もノーツごとに引く（にじみは無し）
//    ・ときどき（FALSE_CRT_GLITCH_SLOT_MS ごとに FALSE_CRT_GLITCH_CHANCE の確率で）、形の一部の帯が左右にずれ、
//      赤と青の色ずれが付く（ノーツごとに起きる時が違う）
//
//  ■ グリッチの出方・消え方（粗い）
//    ノーツの形（ヘッド・ロングの帯）を横の太い帯（ヘッドの高さあたり FALSE_GLITCH_BANDS 本）に切り、
//    出るときは、帯がばらばらに現れていく（現れる割合 = 進み具合）。帯は左右に大きくずれ、赤と青の色ずれが付く。
//    消えるときはその逆。どちらも進み具合に合わせてずれが小さくなる（FALSE_GLITCH_SLOT_MS ごとに形が変わる）
//
//  ■ ロングの芯：ふつうのロングと同じ大きさ（幅は帯の LONG_CORE_WIDTH_RATIO、上下の空きは LONG_CORE_TAIL_MARGIN・LONG_CORE_HEAD_GAP）
//
//  ■ ロングの形の長さ（longPx）
//    エディタで「何分の何マス」で決めた長さを、保存のときに「出現の瞬間にその長さのロングが見える長さ(px)」にしたもの。
//    ふつうのノーツ速度のときの px なので、プレイヤーのノーツ速度の設定を PlayScene.cpp で掛ける
// =====================================================================

#include "GameCommon.h"
#include "Play/loadScore.h"     // json・toUtf8Path
#include "Play/roundedRect.h"
#include "Play/drawFrame.h"     // NOTE_SIDE_MARGIN・NOTE_RADIUS
#include "Play/NoteSkin.h"      // noteskin::targetSize（透明な絵の大きさ）
#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <vector>

struct FalseNoteLook{
    int32_t time = 0;     // この時刻から（changes のとき）
    int  type = 0;        // 0 = 通常、3 = DRAG、4 = LANE
    bool isLong = false;  // ロングの形
};

struct FalseNote{
    int32_t start = 0, end = 1000;
    double  x = 0.0;              // レーン単位
    int     width = 1;            // レーン数
    double  y = 400.0;            // 判定ラインからの高さ(px)
    int     posMode = 0;          // 0 = px 描画（y）、1 = スナップ描画（aheadMs 先のノーツの位置）、2 = 平面描画（y・傾けても潰れない）
    int32_t aheadMs = 0;
    double  dirDeg = 180.0;       // 0 = 上、90 = 右、180 = 下、270 = 左
    double  speed = 0.0;          // A_SpeedEvent と同じ単位（px/ms）
    int     appear = 0;           // 0 = すぐ、1 = グリッチ
    int32_t appearMs = 250;
    int     disappear = 0;        // 0 = すぐ、1 = グリッチ
    int32_t disappearMs = 250;
    int     type = 0;
    bool    isLong = false;
    double  longPx = 200.0;       // ロングの形のときの帯の長さ(px)
    std::vector<FalseNoteLook> changes;   // 時刻の順
};

// 譜面ファイルから、この難易度の false ノーツを読む（無ければ空）
//   難易度の選び方は loadScore.h と同じ
inline bool loadFalseNotes(const std::string& filename, int difficultyIndex, std::vector<FalseNote>& out){
    out.clear();
    std::ifstream file(toUtf8Path(filename));
    if(!file.is_open()) return false;
    json j;
    try{
        file >> j;
    }
    catch(const json::exception&){
        return false;
    }
    const json* root = &j;
    if(j.contains("difficulties") && j.at("difficulties").is_array()){
        const auto& diffs = j.at("difficulties");
        if(difficultyIndex < 0 || static_cast<size_t>(difficultyIndex) >= diffs.size()) return false;
        root = &diffs[difficultyIndex];
    }
    if(!root->contains("falseNotes") || !root->at("falseNotes").is_array()) return true;
    for(const auto& it : root->at("falseNotes")){
        try{
            FalseNote f;
            f.start       = it.value("start", 0);
            f.end         = it.value("end", f.start + 1000);
            f.x           = it.value("x", 0.0);
            f.width       = std::clamp(it.value("width", 1), 1, 6);
            f.y           = it.value("y", 400.0);
            f.posMode     = it.value("posMode", 0);
            f.aheadMs     = it.value("aheadMs", 0);
            if(f.posMode == 1) f.y = it.value("aheadPx", f.y);   // スナップ：出現の瞬間の高さ（ノーツ速度の設定は PlayScene.cpp で掛ける）
            f.dirDeg      = it.value("dir", 180.0);
            f.speed       = it.value("speed", 0.0);
            f.appear      = it.value("appear", 0);
            f.appearMs    = std::max(0, it.value("appearMs", 250));
            f.disappear   = it.value("disappear", 0);
            f.disappearMs = std::max(0, it.value("disappearMs", 250));
            f.type        = it.value("type", 0);
            f.isLong      = it.value("long", false);
            f.longPx      = std::max(0.0, it.value("longPx", 200.0));
            if(it.contains("changes") && it.at("changes").is_array()){
                for(const auto& c : it.at("changes")){
                    FalseNoteLook l;
                    l.time   = c.value("time", f.start);
                    l.type   = c.value("type", 0);
                    l.isLong = c.value("long", false);
                    f.changes.push_back(l);
                }
                std::stable_sort(f.changes.begin(), f.changes.end(),
                                 [](const FalseNoteLook& a, const FalseNoteLook& b){ return a.time < b.time; });
            }
            if(f.end > f.start) out.push_back(f);
        }
        catch(const json::exception& e){
            printf("JSON / falseNotes / error : %s\n", e.what());
        }
    }
    return true;
}

// 見た目の色（renderGame.h のノーツと同じ）
inline SDL_Color falseNoteColor(int type){
    if(type == 3) return SDL_Color{250, 250, 150, 255};   // DRAG
    if(type == 4) return SDL_Color{255,  50,  50, 255};   // LANE
    return SDL_Color{255, 255, 255, 255};                  // 通常
}

inline double falseHash01(uint32_t x){
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return (x & 0xFFFFFF) / static_cast<double>(0x1000000);
}

inline constexpr int    FALSE_GLITCH_BANDS   = 3;       // グリッチで切る横の帯の数（ヘッドの高さあたり。少ないほど粗い）
inline constexpr float  FALSE_GLITCH_SHIFT   = 46.0f;   // 帯を左右にずらす最大(px)
inline constexpr float  FALSE_GLITCH_RGB     = 14.0f;   // 赤・青の色ずれの最大(px)
inline constexpr Uint32 FALSE_GLITCH_SLOT_MS = 70;      // 出る・消えるグリッチの形が変わる間隔

inline constexpr double FALSE_CRT_ALPHA          = 0.5;    // 半透明の濃さ（ふつうのノーツを 1 として）
inline constexpr double FALSE_BODY_ALPHA         = 0.5;    // ノーツスキン hologram のとき（スキンの方でブラウン管の見た目が付く）の濃さ
inline constexpr float  FALSE_CRT_FRINGE         = 2.0f;   // 赤・青のにじみのずれ(px)
inline constexpr float  FALSE_CRT_LINE_GAP       = 3.0f;   // 走査線の間隔(px)
inline constexpr Uint8  FALSE_CRT_LINE_ALPHA     = 60;     // 走査線の暗さ
inline constexpr double FALSE_CRT_LINE_SPEED     = 6.0;    // 走査線が流れる速さ(px/秒)
inline constexpr Uint32 FALSE_CRT_GLITCH_SLOT_MS = 80;
inline constexpr double FALSE_CRT_GLITCH_CHANCE  = 0.04;   // ノーツ 1 つで、だいたい 2 秒に 1 回、80ms だけ

inline constexpr int    FALSE_LAYER_LINE_GAP  = 4;      // 透明な絵で描くときの走査線の間隔(px)（この行数ごとに、後ろの FALSE_LAYER_LINE_ROWS 行が線）
inline constexpr int    FALSE_LAYER_LINE_ROWS = 2;      // 線の太さ(px)。1 にしないこと（Play/NoteSkin.h の ※）
inline constexpr float  FALSE_LAYER_LINE_DIM  = 0.55f;  // 線の行の濃さ（ほかの行を 1 として）
// ホログラムの見た目（色はノーツの色のまま。光を「足す」ので、下が透けつつ明るく光って見える）
inline constexpr double FALSE_HOLO_BRIGHT     = 0.85;   // 足す明るさ（ノーツの色 × これ。光のにじみと合わせて 1 くらいにすると、色が白に飛ばない）
inline constexpr double FALSE_HOLO_ERASE      = 0.3;    // 形の下を暗くする量（0 = 暗くしない＝光だけ、1 = 下が見えない）
inline constexpr float  FALSE_HOLO_GLOW       = 0.07f;  // まわりの光のにじみの明るさ（上下左右に 1 つずつ、合わせて 4 つ。形の中にも重なる）
inline constexpr float  FALSE_HOLO_GLOW_PX    = 4.0f;   // 光のにじみの広がり(px)
inline constexpr float  FALSE_HOLO_FLICKER    = 0.12f;  // 明るさのちらつき（0 = ちらつかない）
inline constexpr int    FALSE_CORNER_SEGS     = 2;      // 角 1 つを何本の線で丸めるか（角の丸みが小さいので 2 で十分。多いほど点が増えて重い）

namespace falsenotes{
// 貼り方（SDL の決まった混ぜ方には無いので、作っておく）
//   ERASE：下の絵を「貼る物の透明度」ぶん暗く・透明にする（色・透明度とも 下 ×（1 − 透明度））
//   ADD_COLOR：色だけ足す（透明度は変えない）　ADD_ALL：色も透明度も足す
inline SDL_BlendMode blendErase(){
    static const SDL_BlendMode m = SDL_ComposeCustomBlendMode(
        SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
        SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    return m;
}
inline SDL_BlendMode blendAddColor(){
    static const SDL_BlendMode m = SDL_ComposeCustomBlendMode(
        SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
        SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
    return m;
}
inline SDL_BlendMode blendAddAll(){
    static const SDL_BlendMode m = SDL_ComposeCustomBlendMode(
        SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD,
        SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE, SDL_BLENDOPERATION_ADD);
    return m;
}
// 大きさごとに 1 枚ずつ作って使い回す透明な絵（false ノーツ専用。スキンの絵とは別）
inline SDL_Texture* layerFor(SDL_Renderer* r, int w, int h){
    struct Entry{ SDL_Renderer* r; int w, h; SDL_Texture* tex; };
    static std::vector<Entry> cache;
    for(const Entry& e : cache) if(e.r == r && e.w == w && e.h == h) return e.tex;
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, w, h);
    if(!t) return nullptr;
    // 使う貼り方が全部使えるか（使えない描画方式なら、絵を使わない描き方にもどる）
    if(SDL_SetTextureBlendMode(t, blendAddColor()) != 0 || SDL_SetTextureBlendMode(t, blendAddAll()) != 0 ||
       SDL_SetTextureBlendMode(t, blendErase()) != 0){
        SDL_DestroyTexture(t);
        return nullptr;
    }
    cache.push_back(Entry{r, w, h, t});
    return t;
}
} // namespace falsenotes

// false ノーツを全部描く（レーンと同じ描き先に、ふつうのノーツより奥に描く）
//   visualTime：表示用の時刻　laneLeft・laneWidth：レーンの左端と幅　judgeY：判定ライン（描く側の座標）
//   headH(y)：その位置でのヘッドの太さ（レーンを傾けたとき用）
//   ※ プレイヤーのノーツ速度の設定は、読み込んだ後に speed へ掛けておく（PlayScene.cpp）
//   ownCrt：false ノーツ自身のブラウン管の見た目（にじみ・走査線・ときどきのグリッチ）を付けるか
//           （ノーツスキン hologram のときは、スキンの方でノーツと一緒に付くので false。Play/NoteSkin.h）
inline void drawFalseNotes(SDL_Renderer* r, const std::vector<FalseNote>& notes, double visualTime,
                           float laneLeft, float laneWidth, float judgeY,
                           const std::function<float(double)>& headH, bool ownCrt = true, int only = 0){
    // only：描く物を選ぶ（0 = 全部、1 = 平面描画以外、2 = 平面描画だけ）
    //   レーンカバーを使うときは、平面描画のノーツだけレーンカバーの後に描く（カバーに隠れないように。renderGame.h）
    auto wanted = [only](const FalseNote& f){
        if(only == 1) return f.posMode != 2;
        if(only == 2) return f.posMode == 2;
        return true;
    };
    // 重なりの順番：ふつうのノーツ（renderGame.h の NoteLayer）と同じく、奥から ロング → DRAG → 通常 → LANE
    //   種類ごとに別の入れ物に入れて、最後に奥の入れ物から順に描く（false ノーツ全部が、ふつうのノーツより奥なのは今まで通り）
    enum FalseLayer{ FLAYER_LONG, FLAYER_DRAG, FLAYER_NORMAL, FLAYER_LANE, FLAYER_COUNT };
    static RoundedRectBatch batches[FLAYER_COUNT];
    const Uint32 ticks = SDL_GetTicks();
    const uint32_t slot = static_cast<uint32_t>(ticks / FALSE_GLITCH_SLOT_MS);
    const uint32_t crtSlot = static_cast<uint32_t>(ticks / FALSE_CRT_GLITCH_SLOT_MS);
    const float lineOff = static_cast<float>(std::fmod(ticks / 1000.0 * FALSE_CRT_LINE_SPEED, static_cast<double>(FALSE_CRT_LINE_GAP)));

    // 今見えている false ノーツが無ければ、何もしない（透明な絵も使わない）
    bool any = false;
    for(const FalseNote& f : notes){
        if(visualTime >= f.start && visualTime < f.end && wanted(f)){ any = true; break; }
    }
    if(!any) return;

    // ブラウン管の見た目を自分で付けるときは、透明な絵にまとめて描く（にじみ・走査線を絵 1 枚ぶんで済ませる）
    SDL_Texture* prevTarget = SDL_GetRenderTarget(r);
    SDL_Texture* layer = nullptr;
    int layerW = 0, layerH = 0;
    if(ownCrt && noteskin::targetSize(r, layerW, layerH) && layerW > 0 && layerH > 0){
        layer = falsenotes::layerFor(r, layerW, layerH);
        if(layer && SDL_SetRenderTarget(r, layer) == 0){
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
            SDL_RenderClear(r);
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        }
        else{
            layer = nullptr;
            SDL_SetRenderTarget(r, prevTarget);
        }
    }
    const bool perNoteCrt = ownCrt && !layer;   // 絵が使えないときだけ、前と同じ 1 つずつの描き方
    // ふちのなめらか処理（ぼかしの輪）：透明な絵に描くときは要らない（光のにじみ・走査線でふちはやわらぐ）。
    //   輪を作らないと、1 つのノーツの点の数が半分以下になり、数百個重ねても軽い
    const bool edgeAA = !layer;

    // 平面描画（posMode = 2）用の「平らな」変換（傾けて描いているときだけ）
    const TiltProjection* tiltSaved = g_tiltProj;
    TiltProjection flatProj;
    if(tiltSaved){
        flatProj = *tiltSaved;
        flatProj.sinT = 0.0;
        flatProj.cosT = 1.0;
        flatProj.dMin = -1e9;
    }

    for(size_t ni = 0; ni < notes.size(); ni++){
        const FalseNote& f = notes[ni];
        if(visualTime < f.start || visualTime >= f.end || !wanted(f)) continue;
        const double e = visualTime - f.start;
        const bool flat = tiltSaved && f.posMode == 2;   // 平面描画：このノーツだけ平らな変換で描く
        g_tiltProj = flat ? &flatProj : tiltSaved;

        // 今の見た目（途中の変更があれば、今の時刻までで一番新しいもの）
        int type = f.type;
        bool isLong = f.isLong;
        for(const FalseNoteLook& l : f.changes){
            if(l.time > visualTime) break;
            type = l.type;
            isLong = l.isLong;
        }
        const SDL_Color col = falseNoteColor(type);
        // このノーツの入れ物（今の見た目で決める。途中で種類が変わったら、そこから重なりの順番も変わる）
        RoundedRectBatch& batch = batches[isLong ? FLAYER_LONG : type == 3 ? FLAYER_DRAG : type == 4 ? FLAYER_LANE : FLAYER_NORMAL];

        // 位置
        const double a  = f.dirDeg * 3.14159265358979 / 180.0;
        const double sp = f.speed;
        const float cx  = laneLeft + static_cast<float>(f.x) * laneWidth + static_cast<float>(std::sin(a) * sp * e);
        const float cy  = judgeY - static_cast<float>(f.y) - static_cast<float>(std::cos(a) * sp * e);
        const float noteX = cx + NOTE_SIDE_MARGIN;
        const float noteW = laneWidth * f.width - NOTE_SIDE_MARGIN * 2.0f;
        const float noteH = flat ? NOTE_HEAD_H : headH(cy);
        const float headTop = cy - noteH * 0.5f;
        const float bandTop = isLong ? headTop - static_cast<float>(f.longPx) : headTop;   // 形の上の端

        // グリッチの進み具合（1 = ふつうに見えている）
        double vis = 1.0;
        if(f.appear == 1 && f.appearMs > 0 && e < f.appearMs) vis = e / f.appearMs;
        const double left = f.end - visualTime;
        if(f.disappear == 1 && f.disappearMs > 0 && left < f.disappearMs) vis = std::min(vis, left / f.disappearMs);

        if(vis >= 1.0){
            // ブラウン管を通したような見た目：にじみ → 少し薄い本体（ロングの形：帯 → 芯 → ヘッド）→ 走査線 → ときどきグリッチ
            const float shapeBot = headTop + noteH;
            // 透明な絵に描くときは濃いまま（半透明は貼るときに付ける）。そうでなければ、ここで半透明に
            const Uint8 ca = layer ? col.a : static_cast<Uint8>(col.a * (ownCrt ? FALSE_CRT_ALPHA : FALSE_BODY_ALPHA));
            if(isLong && f.longPx > 0.0){
                batch.add(noteX, bandTop, noteW, cy - bandTop, NOTE_RADIUS, SDL_Color{col.r, col.g, col.b, ca}, FALSE_CORNER_SEGS, edgeAA);
                // 芯：ふつうのロングと同じ大きさ（帯の幅の LONG_CORE_WIDTH_RATIO。上は帯の端から LONG_CORE_TAIL_MARGIN 内側、
                //     下はヘッドの上の端から LONG_CORE_HEAD_GAP 離す。renderGame.h と同じ）
                const float innerW = noteW * LONG_CORE_WIDTH_RATIO;
                const SDL_Color inner = {static_cast<Uint8>(col.r * 0.6), static_cast<Uint8>(col.g * 0.6), static_cast<Uint8>(col.b * 0.6), ca};
                const float innerTop = bandTop + LONG_CORE_TAIL_MARGIN, innerBot = headTop - LONG_CORE_HEAD_GAP;
                if(innerBot > innerTop) batch.add(noteX + (noteW - innerW) * 0.5f, innerTop, innerW, innerBot - innerTop, std::min(NOTE_RADIUS, innerW * 0.5f), inner, FALSE_CORNER_SEGS, edgeAA);
            }
            batch.add(noteX, headTop, noteW, noteH, NOTE_RADIUS, SDL_Color{col.r, col.g, col.b, ca}, FALSE_CORNER_SEGS, edgeAA);
            if(!ownCrt) continue;
            if(perNoteCrt){
                for(float ly = bandTop + lineOff; ly < shapeBot; ly += FALSE_CRT_LINE_GAP){
                    batch.add(noteX, ly, noteW, 1.0f, 0.0f, SDL_Color{0, 0, 0, FALSE_CRT_LINE_ALPHA}, 1, false);   // ぼかさない（ぼかすと線が太くなる）
                }
            }
            // ときどきのグリッチ：形の一部の帯（ヘッドの高さの 4 割くらい）が左右にずれる
            const uint32_t gk = crtSlot * 2654435761u + static_cast<uint32_t>(ni) * 40503u;
            if(falseHash01(gk) < FALSE_CRT_GLITCH_CHANCE){
                const float gh = std::max(3.0f, noteH * (0.3f + 0.3f * static_cast<float>(falseHash01(gk + 1u))));
                const float gy = bandTop + static_cast<float>(falseHash01(gk + 2u)) * std::max(0.0f, shapeBot - bandTop - gh);
                const float gs = (falseHash01(gk + 3u) < 0.5 ? -1.0f : 1.0f) * (5.0f + 8.0f * static_cast<float>(falseHash01(gk + 4u)));
                batch.add(noteX + gs - 4.0f, gy, noteW, gh, 0.0f, SDL_Color{255, 40, 60, 110});
                batch.add(noteX + gs + 4.0f, gy, noteW, gh, 0.0f, SDL_Color{40, 200, 255, 110});
                batch.add(noteX + gs, gy, noteW, gh, 0.0f, SDL_Color{col.r, col.g, col.b, ca});
            }
            continue;
        }

        // グリッチ：形を横の太い帯に切って、ばらばらに出す・大きくずらす・色をずらす
        const float strength = static_cast<float>(1.0 - vis);
        const float shapeH = (headTop + noteH) - bandTop;
        const int bands = std::max(FALSE_GLITCH_BANDS, static_cast<int>(shapeH / (noteH / FALSE_GLITCH_BANDS)));
        const float bh = shapeH / bands;
        for(int b = 0; b < bands; b++){
            const uint32_t k = slot * 977u + static_cast<uint32_t>(ni) * 7919u + static_cast<uint32_t>(b) * 131u;
            if(falseHash01(k) >= vis) continue;   // まだ出ていない（もう消えた）帯
            const float y0 = bandTop + bh * b;
            const float shift = (falseHash01(k * 3u + 1u) < 0.7)
                ? static_cast<float>(falseHash01(k * 7u + 5u) * 2.0 - 1.0) * FALSE_GLITCH_SHIFT * strength : 0.0f;
            // この帯の色：ヘッドの所はノーツの色、帯の所は帯の色（芯は省く）
            const SDL_Color c = col;
            const float d = FALSE_GLITCH_RGB * strength;
            const Uint8 ra = static_cast<Uint8>(170 * strength);
            batch.add(noteX + shift - d, y0, noteW, bh + 0.5f, 0.0f, SDL_Color{255, 40, 60, ra});
            batch.add(noteX + shift + d, y0, noteW, bh + 0.5f, 0.0f, SDL_Color{40, 200, 255, ra});
            SDL_Color m = c;
            m.a = static_cast<Uint8>(c.a * (0.6 + 0.4 * falseHash01(k * 13u + 3u)));
            batch.add(noteX + shift, y0, noteW, bh + 0.5f, 0.0f, m);
        }
    }
    g_tiltProj = tiltSaved;   // 平面描画で差し替えた変換を元に戻す

    // 描いた物が画面のどこにあるか（傾けたあとの、本当に映る位置。点の位置から測る）
    //   貼り付けは、この四角（＋光のにじみ・色のずれの分）の中だけにする。画面全体に 5 回貼ると、
    //   falseノーツが少ないときでも GPU の仕事が「画面 8 枚ぶん」になって重い
    const float W = static_cast<float>(layerW), H = static_cast<float>(layerH);
    float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
    if(layer){
        for(const RoundedRectBatch& b : batches){
            for(const SDL_Vertex& vx : b.verts){
                bx0 = std::min(bx0, vx.position.x); bx1 = std::max(bx1, vx.position.x);
                by0 = std::min(by0, vx.position.y); by1 = std::max(by1, vx.position.y);
            }
        }
    }
    for(RoundedRectBatch& b : batches) b.flush(r);   // 奥（ロング）から順に
    if(!layer) return;

    // ===== 透明な絵を、元の描き先へ貼る =====
    //   帯（走査線の行は薄く）ごとの四角を作り、①少し暗くする ②光のにじみ ③赤を左 ④緑 ⑤青を右 の 5 回、同じ形で貼る
    SDL_SetRenderTarget(r, prevTarget);
    struct Band{ float y0, y1, k; };
    static std::vector<Band> bands;
    bands.clear();
    //   範囲は、描いた物の四角（上で測った、傾けたあとの位置）に、光のにじみ・色のずれの分を足したもの
    const float margin = FALSE_HOLO_GLOW_PX + FALSE_CRT_FRINGE + 4.0f;
    if(bx1 < bx0) return;   // 何も描いていない
    const float X0 = std::clamp(std::floor(bx0 - margin), 0.0f, W), X1 = std::clamp(std::ceil(bx1 + margin), 0.0f, W);
    const int y0 = std::clamp(static_cast<int>(std::floor(by0 - margin)), 0, layerH);
    const int y1 = std::clamp(static_cast<int>(std::ceil(by1 + margin)), 0, layerH);
    if(X1 <= X0 || y1 <= y0) return;
    const int off = static_cast<int>(std::fmod(ticks / 1000.0 * FALSE_CRT_LINE_SPEED, static_cast<double>(FALSE_LAYER_LINE_GAP)));
    const int first = y0 - ((y0 - off) % FALSE_LAYER_LINE_GAP + FALSE_LAYER_LINE_GAP) % FALSE_LAYER_LINE_GAP;   // y0 以下で、線の周期の始まり
    for(int y = first; y < y1; y += FALSE_LAYER_LINE_GAP){
        const int yLine = y + FALSE_LAYER_LINE_GAP - FALSE_LAYER_LINE_ROWS;
        const float a0 = static_cast<float>(std::clamp(y, y0, y1)), a1 = static_cast<float>(std::clamp(yLine, y0, y1));
        const float b1 = static_cast<float>(std::clamp(yLine + FALSE_LAYER_LINE_ROWS, y0, y1));
        if(a1 > a0) bands.push_back({a0, a1, 1.0f});
        if(b1 > a1) bands.push_back({a1, b1, FALSE_LAYER_LINE_DIM});
    }
    static std::vector<SDL_Vertex> v;
    static std::vector<int> idx;
    // ホログラムの光のゆらぎ（全体の明るさが少しちらつく）
    const float tt = ticks / 1000.0f;
    const float flick = 1.0f - FALSE_HOLO_FLICKER * (0.5f + 0.5f * std::sin(tt * 9.0f) * std::sin(tt * 3.1f + 1.0f));
    // 1 回ぶんの貼り付け
    //   dx・dy：ずらす量　mr・mg・mb：使う色の成分（0〜1）　colorK：足す明るさ　alphaK：暗くする量・足す透明度
    //   offsets：同じ形を何か所にずらして重ねるか（光のにじみ用。無ければ 1 か所）
    auto pass = [&](const std::vector<SDL_FPoint>& offsets, float mr, float mg, float mb, float colorK, float alphaK, SDL_BlendMode mode){
        v.clear();
        idx.clear();
        for(const SDL_FPoint& o : offsets){
            for(const Band& b : bands){
                const float kc = std::clamp(colorK * b.k * flick, 0.0f, 1.0f) * 255.0f;
                const float ka = std::clamp(alphaK * b.k, 0.0f, 1.0f) * 255.0f;
                const SDL_Color c = {static_cast<Uint8>(kc * mr), static_cast<Uint8>(kc * mg), static_cast<Uint8>(kc * mb), static_cast<Uint8>(ka)};
                const float v0 = b.y0 / H, v1 = b.y1 / H;
                const int base = static_cast<int>(v.size());
                const float u0 = X0 / W, u1 = X1 / W;
                v.push_back({{o.x + X0, b.y0 + o.y}, c, {u0, v0}});
                v.push_back({{o.x + X1, b.y0 + o.y}, c, {u1, v0}});
                v.push_back({{o.x + X1, b.y1 + o.y}, c, {u1, v1}});
                v.push_back({{o.x + X0, b.y1 + o.y}, c, {u0, v1}});
                const int q[6] = {0, 1, 2, 0, 2, 3};
                for(int i = 0; i < 6; i++) idx.push_back(base + q[i]);
            }
        }
        if(idx.empty()) return;
        SDL_SetTextureBlendMode(layer, mode);
        SDL_RenderGeometry(r, layer, v.data(), static_cast<int>(v.size()), idx.data(), static_cast<int>(idx.size()));
    };
    const float F = FALSE_CRT_FRINGE, G = FALSE_HOLO_GLOW_PX;
    const float bright = static_cast<float>(FALSE_HOLO_BRIGHT), erase = static_cast<float>(FALSE_HOLO_ERASE);
    pass({{0.0f, 0.0f}},                                  0, 0, 0, 0.0f,   erase, falsenotes::blendErase());      // ① 下を少し暗く（形が見えるように）
    pass({{-G, 0.0f}, {G, 0.0f}, {0.0f, -G}, {0.0f, G}},  1, 1, 1, FALSE_HOLO_GLOW, 0.0f, falsenotes::blendAddColor());   // ② まわりの光のにじみ
    pass({{-F, 0.0f}},                                    1, 0, 0, bright, 0.0f,  falsenotes::blendAddColor());   // ③ 赤を左へずらして足す
    pass({{0.0f, 0.0f}},                                  0, 1, 0, bright, erase, falsenotes::blendAddAll());     // ④ 緑（と透明度）を足す
    pass({{F, 0.0f}},                                     0, 0, 1, bright, 0.0f,  falsenotes::blendAddColor());   // ⑤ 青を右へずらして足す
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
}