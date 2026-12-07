#include "GameCommon.h"
#include "ScoreMirror.h"   // 保存した譜面を、ビルド用の scores フォルダにも書く
#include "SongGenre.h"     // 楽曲のジャンル（Pops・Vocaloid など。譜面の "genres"）
#include <array>
#include <nlohmann/json.hpp>
#include <limits>
#include <cfloat>
#include <string>
#include <vector>
#include <unordered_map>
#include <cstring>
#include <ctime>       // ブループリントにコピーした時刻を出す
#include <functional>
#include <filesystem>  // マイプリセット（config/easing_presets.json）を保存するフォルダを作る
#include <fstream>
#include "Editortempo.h"
#include "bpmdetect.h"
#include "musicAnalyze.h"   // Music Settings：オフセット・BPM・BPM の変化を自動で決める
#include "InputBinding.h"   // キー設定（レーンのキー）を読む：キーボード配置モードで使う
#include "Play/drawFrame.h"      // NOTE_SIDE_MARGIN などノーツの形（プレイ画面と共通）
#include "Play/roundedRect.h"    // 角丸の描画（プレイ画面と共通）
#include "Play/SpeedEasing.h"    // A_SPEED・B_SPEED のイージング（プリセット・自分で作った曲線。プレイ画面と共通）
#include "imgui.h"
#include "imgui_internal.h"   // BringWindowToDisplayFront：配置のウィンドウをパネルより手前に保つ
#include "imgui_impl_sdl2.h"
#include "imgui_impl_sdlrenderer2.h"

using json = nlohmann::json;

#define SCREEN_W 1920
#define SCREEN_H 1080
struct EditorNote{
    int noteTypeInt = 0;
    int lane;
    int width = 1;
    int32_t time = 0;
    int32_t duration = 0; //0のときはノーマルノーツ処理
    bool hasCustomSpeed = false;
    double customSpeed = 1.0;

    bool selected = false;   // 範囲選択で選ばれているか（エディタ専用。JSONには保存しない）
    bool tailSelected = false;   // ロングの「終端だけ」が範囲選択で選ばれているか（ドラッグで長さを変える。エディタ専用）

    bool isLong() const {return duration > 0;}
};

// ノーツの種類のボタン（NOTE パネル）。シアンのノーツ（Normal_c = 5）は使わないことにしたので並べない
static const char* kNoteTypeNames[]  = {"Normal(0)", "Drag(3)", "Lane(4)"};
static const int   kNoteTypeValues[] = {0, 3, 4};
static constexpr int kNoteTypeCount  = 3;

inline int noteTypeToComboIndex(int typeValue){
    for(int i = 0; i < kNoteTypeCount; i++){
        if(kNoteTypeValues[i] == typeValue) return i;
    }
    return 0;
}
// 速度イベント（A_SpeedEvent と B_SpeedEvent を同じ形・同じ並びで持つ。isB で見分ける）
//   A_SpeedEvent（前の SPEED）：座標の式の速さ。画面のノーツの間隔が一緒に伸び縮みする → 譜面の "speedEvents"
//   B_SpeedEvent              ：速度の式の速さ（A と同じ単位。1.8 = ふつう、0 でノーツが止まる、3.6 で 2 倍の速さ）→ 譜面の "bSpeedEvents"
//   1 つの並びで持つので、線のドラッグ・Ctrl+ドラッグで長さを変える・編集ウィンドウ・BPM 変更の追従は、A も B も同じ処理で動く
//   レーンごと：lane（左端のレーン 0〜5）と width（レーン数）の範囲のノーツだけに効く。いつもは 0 と 6（全部のレーン）
//     Ctrl + 左クリックで線を掴むと、ノーツのように左右（レーン）・上下（時刻）に動かせ、◀ ▶ の矢印で幅を変えられる
struct EditorSpeedEvent{
    int32_t time = 0;
    double target = 1.0;
    int easing = 1;     // イージングの番号（Play/SpeedEasing.h：1〜31 = プリセット、100 = 自分で作った曲線）
    EaseCurve curve;    // easing = 100 のときの曲線（譜面の "easeCurve"）
    int32_t duration = 500;
    int lane = 0;       // 効くレーンの左端（0〜5）
    int width = 6;      // 効くレーンの数（1〜6）。6 = 全部のレーン（今まで通り）
    bool isB = false;   // true = B_SpeedEvent
    bool selected = false;   // 範囲選択で選ばれているか（エディタ専用。JSON には保存しない）
};
// 速度イベントがレーン L に効くか（L = −1：全部のレーンに効くものだけ）
inline bool speedCoversLane(const EditorSpeedEvent& s, int L){
    if(L < 0) return s.lane <= 0 && s.lane + s.width >= 6;
    return L >= s.lane && L < s.lane + s.width;
}
// 速度イベントの色（線・帯・文字・枠）：A は黄色、B は赤
inline SDL_Color speedEventColor(bool isB){ return isB ? SDL_Color{255, 80, 80, 255} : SDL_Color{255, 220, 80, 255}; }
inline const char* speedEventName(bool isB){ return isB ? "B_SPEED" : "A_SPEED"; }
// =====================================================================
//  false ノーツ（当たり判定のない、見た目だけのノーツ。プレイ側は Play/FalseNotes.h）
//    エディタでは Ctrl+N で「false ノーツ編集」に切り替えて置く・直す
//    譜面ファイルでは各難易度の "falseNotes" に入る（中身の意味は Play/FalseNotes.h の説明と同じ）
// =====================================================================
struct EditorFalseLook{
    int32_t time = 0;     // この時刻から、この見た目になる
    int  type = 0;        // 0 = 通常、3 = DRAG、4 = LANE
    bool isLong = false;
};
struct EditorFalseNote{
    int32_t start = 0, end = 1000;   // 出現・消滅する時刻(ms)
    double  x = 0.0;                 // 出現する横の位置（レーン単位。小数も可）
    int     width = 1;               // 幅（レーン数）
    double  y = 400.0;               // 出現する縦の位置（判定ラインからの高さ px）。posMode = 0・2 のとき使う
    // 縦の位置の決め方
    //   0 = px 描画：y の高さに出す
    //   2 = 平面描画：px 描画と同じく y の高さに出すが、レーンを傾けても潰れない（遠近を付けずに描く。Play/FalseNotes.h）
    //   1 = スナップ：「出現の時刻から aheadCount × (1/aheadDiv) 小節先（4 分なら 1 拍）の時刻のノーツ」が、
    //       出現の瞬間にいる高さに出す（スナップの間隔だけ判定ラインから空ける）。そこから流れはしない
    //       （動くのは、ほかと同じく「進む方向・速さ」の分だけ）
    int     posMode = 0;
    int     aheadDiv = 16;           // 何分か（4 = 4 分、16 = 16 分）
    int     aheadCount = 4;          // その何マス先か
    double  dirDeg = 180.0;          // 進む方向（0 = 上、90 = 右、180 = 下、270 = 左）
    double  speed = 0.0;             // 進む速さ（A_SPEED と同じ単位。0 = 止まったまま）
    int     appear = 1;              // 出現の方法（0 = すぐ、1 = グリッチ）。新しく置くときはグリッチ
    int32_t appearMs = 250;
    int     disappear = 1;           // 消滅の方法（0 = すぐ、1 = グリッチ）。新しく置くときはグリッチ
    int32_t disappearMs = 250;
    int     type = 0;                // 見た目（最初）
    bool    isLong = false;
    double  longPx = 200.0;          // ロングの形のときの帯の長さ(px)。保存のときに longDiv・longCount から計算する（プレイ用）
    // ロングの形の長さ：ふつうのロングと同じく「何分の何マス」（4 分 × 1 = 4 分のロングと同じ長さ）
    int     longDiv = 4;
    int     longCount = 1;
    std::vector<EditorFalseLook> changes;   // 途中で見た目を変える（時刻の順）

    bool    selected = false;        // 範囲選択で選ばれているか（エディタ専用。JSON には保存しない）
    bool    endSelected = false;     // 小さな帯の上の端（消滅の時刻）だけが範囲選択で選ばれているか（エディタ専用）
                                     //   ふつうのロングの終端と同じく、どれか 1 つのつまみをドラッグすると、全部が同じだけ伸び縮みする
};

// スナップの配置で選べる「何分」
//   ふつうのノーツのスナップ（TOOL の「スナップ（分）」）と同じ並び
inline constexpr int FALSE_PLACE_DIVS[] = {4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 1920};
inline constexpr const char* FALSE_PLACE_DIV_NAMES[] = {"4 分", "6 分", "8 分", "12 分", "16 分", "24 分", "32 分", "48 分",
                                                        "64 分", "96 分", "128 分", "1920 分"};
inline constexpr int FALSE_PLACE_DIV_COUNT = 12;
inline constexpr int FALSE_PLACE_COUNT_MAX = 1920 * 64;   // 「何マス」の上限（1920 分でも 64 拍ぶん）
// スナップの配置は、マイナス（判定ラインより下 ＝ 出現の時刻より前のノーツの位置）にも置ける
//   何マスの下限は −FALSE_PLACE_COUNT_MAX。配置の図で下へ動かせるのは FALSE_PLACE_NEG_BEATS 拍まで
inline constexpr float FALSE_PLACE_NEG_BEATS = 16.0f;

// スナップの配置で「何 ms 先のノーツの位置か」（BPM の変化も入れて、出現の時刻から数える）
inline int32_t falseAheadMs(const EditorFalseNote& f, const TempoMap& tm){
    const double beats = f.aheadCount * 4.0 / std::max(1, f.aheadDiv);
    const double b0 = tempoBeatAt(tm, static_cast<double>(f.start));
    return static_cast<int32_t>(std::lround(tempoTimeAt(tm, b0 + beats) - f.start));
}

// =====================================================================
//  エディタの中で、プレイと同じ「ノーツの流れ方」を計算する（false ノーツのプレビュー・配置のウィンドウ用）
//    ・A_SPEED：その時刻の速さ（Play/updateSpeed.h と同じ。変わり始めの速さから target へイージング）
//    ・B_SPEED：スクロール位置 S(t)（Play/BSpeedEvent.h の ScrollMap と同じ式。1.8 = 倍率 1）
//    ・判定ラインからの高さ = (S(ノーツの時刻) − S(今)) × 今の速さ（Play/renderGame.h の computeNoteY と同じ）
//    プレイヤーのノーツ速度の設定は入れない（ふつうの速さ 1.8 で見る）
// =====================================================================
struct EditorScroll{
    //   A と B は同じ 1 つの速さを変える（Play/BSpeedEvent.h の ScrollMap::buildUnified と同じ決まり）
    //     速さ = 座標の倍率 a × 速度の倍率 m。A（目標 X）：a → X、m → 1。B（目標 X）：a はそのまま（0 なら 1.8 へ）、m → X ÷ a
    static constexpr double BASE = 1.8;
    //   イージングの値・積分は Play/SpeedEasing.h（プレイの ScrollMap と同じ式）
    struct Seg{ double t0, a0, a1, m0, m1, dur, s0; int easing; EaseCurve curve; };
    std::vector<Seg> segs;

    static double ease(const Seg& s, double u){ return speedease::value(s.easing, &s.curve, u); }
    static double easeInt(const Seg& s, double u){ return speedease::integral(s.easing, &s.curve, u); }
    const Seg* find(double t) const{
        const Seg* s = nullptr;
        for(const auto& x : segs){ if(x.t0 <= t) s = &x; else break; }
        return s;
    }
    //   lane：そのレーンに効く速度イベントだけを使う（−1 = 全部のレーンに効くものだけ）
    void build(const std::vector<EditorSpeedEvent>& evs, int lane = -1){
        segs.clear();
        std::vector<EditorSpeedEvent> sorted;
        for(const auto& ev : evs) if(speedCoversLane(ev, lane)) sorted.push_back(ev);
        std::stable_sort(sorted.begin(), sorted.end(), [](const EditorSpeedEvent& x, const EditorSpeedEvent& y){ return x.time < y.time; });
        for(const auto& ev : sorted){
            Seg s{};
            s.t0 = ev.time;
            s.dur = std::max(0.0, static_cast<double>(ev.duration));
            s.easing = (s.dur > 0.0 && speedease::usable(ev.easing, &ev.curve)) ? ev.easing : 0;
            if(s.easing == EASE_CUSTOM) s.curve = ev.curve;
            s.a0 = speedAt(s.t0);
            s.m0 = multiplierAt(s.t0);
            if(!ev.isB){ s.a1 = ev.target; s.m1 = 1.0; }
            else{
                s.a1 = (std::fabs(s.a0) > 1e-6) ? s.a0 : BASE;
                s.m1 = ev.target / s.a1;
            }
            s.s0 = at(s.t0);
            segs.push_back(s);
        }
    }
    double speedAt(double t) const{
        const Seg* s = find(t);
        if(!s) return BASE;
        const double dt = t - s->t0;
        if(s->easing == 0 || dt >= s->dur) return s->a1;
        return s->a0 + (s->a1 - s->a0) * ease(*s, dt / s->dur);
    }
    double multiplierAt(double t) const{
        const Seg* s = find(t);
        if(!s) return 1.0;
        const double dt = t - s->t0;
        if(s->easing == 0 || dt >= s->dur) return s->m1;
        return s->m0 + (s->m1 - s->m0) * ease(*s, dt / s->dur);
    }
    double at(double t) const{
        const Seg* s = find(t);
        if(!s) return t;
        const double dt = t - s->t0;
        if(s->easing == 0) return s->s0 + s->m1 * dt;
        if(dt <= s->dur) return s->s0 + s->m0 * dt + (s->m1 - s->m0) * s->dur * easeInt(*s, dt / s->dur);
        return s->s0 + s->m0 * s->dur + (s->m1 - s->m0) * s->dur * easeInt(*s, 1.0) + s->m1 * (dt - s->dur);
    }
    // 時刻 target のノーツが、時刻 t に、判定ラインから何 px 上に見えるか
    double heightAt(double target, double t) const{
        return (at(target) - at(t)) * speedAt(t);
    }
};

// false ノーツの速度を決めるレーン（左端のレーン。小数の位置は切り捨て）
inline int falseSpeedLane(const EditorFalseNote& f){
    return std::clamp(static_cast<int>(std::floor(f.x + 1e-6)), 0, 5);
}

// ロングの形の長さ(ms)：出現の時刻から longCount × (1/longDiv) 小節（BPM の変化も入れる）
inline int32_t falseLongMs(const EditorFalseNote& f, const TempoMap& tm){
    const double beats = f.longCount * 4.0 / std::max(1, f.longDiv);
    const double b0 = tempoBeatAt(tm, static_cast<double>(f.start));
    return static_cast<int32_t>(std::lround(tempoTimeAt(tm, b0 + beats) - f.start));
}

// false ノーツの「出現した位置の高さ」（進む方向・速さで動く分は入れない）
//   px 固定なら y、スナップなら「aheadMs 先のノーツ」が出現の瞬間にいる高さ（そのあとは変わらない）
inline double falseBaseHeight(const EditorFalseNote& f, double /*t*/, const TempoMap& tm, const EditorScroll& sc){
    if(f.posMode != 1) return f.y;
    return sc.heightAt(static_cast<double>(f.start + falseAheadMs(f, tm)), static_cast<double>(f.start));
}

// ロングの形の帯の長さ(px)：出現の瞬間に、その長さのふつうのロングが画面で見える長さ（ふつうのノーツ速度のとき）
//   ヘッドの時刻 = スナップなら aheadMs 先、px 固定なら出現の時刻
inline double falseLongPx(const EditorFalseNote& f, const TempoMap& tm, const EditorScroll& sc){
    const double t0 = static_cast<double>(f.start);
    const double head = t0 + (f.posMode == 1 ? falseAheadMs(f, tm) : 0);
    return std::max(0.0, sc.heightAt(head + falseLongMs(f, tm), t0) - sc.heightAt(head, t0));
}

struct FlashEffect{
    int lane;
    int width = 1;
    uint32_t spawnTime;
};

struct EditorBpmEvent{
    int32_t time = 0;
    double bpm = 120.0;
    int sigNum = 4;   // 拍子の分子（1 小節に何拍）
    int sigDen = 4;   // 拍子の分母（何分音符を 1 拍とするか）
};

struct EditorDifficulty{
    std::string name = "EASY";
    std::string level = "0";
    std::string chartCreator = "Unknown";
    double bpm = 120.0;
    int sigNum = 4;   // 曲の始まり（最初の BPM イベントより前）の拍子
    int sigDen = 4;

    std::vector<EditorNote> notes;
    std::vector<EditorSpeedEvent> speedEvents;
    std::vector<EditorBpmEvent> bpmEvents;
    std::vector<EditorFalseNote> falseNotes;   // false ノーツ（見た目だけ）

    TempoMap alignedMap;
    bool tempoAligned = false;
};

struct ChartMeta{
    std::string bgm;
    std::string composer = "Unknown";
    double offsetMs = 0.0;
    double previewStartMs = 0.0;   // 選曲画面の試聴を始める位置（曲ファイル上の ms。JSON の "previewStart"）
    std::vector<std::string> genres;   // ジャンル（SongGenre.h の名前。何個でも。JSON の "genres"）
    long long price = -1;              // SHOP でこの曲を 1 曲買うときの値段（Cube。JSON の "price"）。-1 = 決めない（shop.json の値段）
};

//JSON保存・読込

// 保存できたら true（画面に「保存しました／失敗しました」を出すのに使う）
// 譜面ファイルに書く中身（文字）を作る。保存と「保存していない変更があるか」の比べに使う
inline std::string buildChartText(const ChartMeta& meta, const std::vector<EditorDifficulty>& difficulties){
    json j;
    j["bgm"] = meta.bgm;
    j["composer"] = meta.composer;
    j["offset"] = meta.offsetMs;
    j["previewStart"] = meta.previewStartMs;
    j["genres"] = normalizeSongGenres(meta.genres);   // ジャンル（一覧の順にそろえて書く）
    if(meta.price >= 0) j["price"] = meta.price;      // SHOP の値段（決めたときだけ書く）

    json diffArr = json::array();
    for(const auto& d : difficulties){
        json dj;
        dj["name"] = d.name;
        dj["level"] = d.level;
        dj["chartCreator"] = d.chartCreator;
        dj["bpm"] = d.bpm;
        dj["sigNum"] = d.sigNum;
        dj["sigDen"] = d.sigDen;

        json notesArr = json::array();
        for(const auto& n : d.notes){
            json item;
            item["type"] = n.noteTypeInt;
            item["time"] = n.time;
            item["lane"] = n.lane;
            if(n.width != 1) item["width"] = n.width;
            if(n.duration > 0) item["duration"] = n.duration;
            if(n.hasCustomSpeed) item["speed"] = n.customSpeed;

            notesArr.push_back(item);
        }
        dj["notes"] = notesArr;

        // A_SpeedEvent は今まで通り "speedEvents"、B_SpeedEvent は "bSpeedEvents" に分けて書く（中身の形は同じ）
        json speedArr = json::array();
        json bSpeedArr = json::array();
        for(const auto& s : d.speedEvents){
            json item;
            item["time"] = s.time;
            item["target"] = s.target;
            item["easing"] = s.easing;
            if(s.easing == EASE_CUSTOM) item["easeCurve"] = speedease::toJson(s.curve);   // 自分で作った曲線
            item["duration"] = s.duration;
            if(s.lane != 0 || s.width != 6){   // 全部のレーンのとき（いつも）は書かない（前の譜面と同じ形のまま）
                item["lane"] = s.lane;
                item["width"] = s.width;
            }
            (s.isB ? bSpeedArr : speedArr).push_back(item);
        }
        dj["speedEvents"] = speedArr;
        if(!bSpeedArr.empty()) dj["bSpeedEvents"] = bSpeedArr;

        // false ノーツ（見た目だけ）
        if(!d.falseNotes.empty()){
            json falseArr = json::array();
            for(const auto& f : d.falseNotes){
                json item;
                item["start"] = f.start;
                item["end"] = f.end;
                item["x"] = f.x;
                item["width"] = f.width;
                item["y"] = f.y;
                if(f.posMode == 1){
                    // スナップの配置：何分の何マス先か（エディタ用）と、出現の瞬間のその高さ(px、ふつうのノーツ速度のとき。プレイ用)
                    std::vector<TempoPoint> pts;
                    for(const auto& b : d.bpmEvents) pts.push_back({static_cast<double>(b.time), b.bpm});
                    const TempoMap tm = makeTempoMap(d.bpm, pts);
                    EditorScroll sc;
                    sc.build(d.speedEvents, falseSpeedLane(f));   // その false ノーツのレーンに効く速度イベントで
                    item["posMode"] = 1;
                    item["aheadDiv"] = f.aheadDiv;
                    item["aheadCount"] = f.aheadCount;
                    item["aheadMs"] = falseAheadMs(f, tm);
                    item["aheadPx"] = falseBaseHeight(f, f.start, tm, sc);
                }
                else if(f.posMode == 2){
                    item["posMode"] = 2;   // 平面描画（高さは px 描画と同じく y）
                }
                item["dir"] = f.dirDeg;
                item["speed"] = f.speed;
                item["appear"] = f.appear;
                item["appearMs"] = f.appearMs;
                item["disappear"] = f.disappear;
                item["disappearMs"] = f.disappearMs;
                item["type"] = f.type;
                item["long"] = f.isLong;
                {
                    std::vector<TempoPoint> pts;
                    for(const auto& b : d.bpmEvents) pts.push_back({static_cast<double>(b.time), b.bpm});
                    const TempoMap tm = makeTempoMap(d.bpm, pts);
                    EditorScroll sc;
                    sc.build(d.speedEvents, falseSpeedLane(f));   // その false ノーツのレーンに効く速度イベントで
                    item["longDiv"] = f.longDiv;
                    item["longCount"] = f.longCount;
                    item["longMs"] = falseLongMs(f, tm);
                    item["longPx"] = falseLongPx(f, tm, sc);   // プレイはこの長さ（ふつうのノーツ速度のとき）を使う
                }
                if(!f.changes.empty()){
                    json ch = json::array();
                    for(const auto& c : f.changes){
                        ch.push_back(json{{"time", c.time}, {"type", c.type}, {"long", c.isLong}});
                    }
                    item["changes"] = ch;
                }
                falseArr.push_back(item);
            }
            dj["falseNotes"] = falseArr;
        }

        json bpmArr = json::array();
        for(const auto& b : d.bpmEvents){
            json item;
            item["time"] = b.time;
            item["bpm"] = b.bpm;
            item["sigNum"] = b.sigNum;
            item["sigDen"] = b.sigDen;
            bpmArr.push_back(item);
        }
        dj["bpmEvents"] = bpmArr;

        diffArr.push_back(dj);
    }
    j["difficulties"] = diffArr;

    return j.dump(2);
}

inline bool saveChart(const std::string& path, const ChartMeta& meta, const std::vector<EditorDifficulty>& difficulties){
    const std::string content = buildChartText(meta, difficulties);
    std::ofstream out(toUtf8Path(path));
    if(out.is_open()){
        out << content;
        out.close();
        printf("[譜面エディタ] 保存完了 : %s\n", path.c_str());
        // ビルド用の scores フォルダ（プロジェクトの scores/ など）があれば、そこにも同じ内容を書く（ScoreMirror.h）
        mirrorScoreToSource(toUtf8Path(path), content);
        return true;
    }
    else{
        printf("[譜面エディタ] 保存失敗 : %s\n", path.c_str());
        return false;
    }
}

inline EditorDifficulty parseOneDifficulty(const json& src){
    EditorDifficulty d;
    d.name = src.value("name", std::string("EASY"));
    d.level = src.value("level", std::string("0"));
    d.chartCreator = src.value("chartCreator", std::string("Unknown"));
    d.bpm = src.value("bpm", 120.0);
    d.sigNum = std::max(1, src.value("sigNum", 4));   // 拍子がない古い譜面は 4/4
    d.sigDen = std::max(1, src.value("sigDen", 4));

    if(src.contains("notes")){
        for(const auto& item : src.at("notes")){
            EditorNote n;
            n.noteTypeInt = item.value("type", 0);
            n.time = item.value("time", 0);
            n.lane = item.value("lane", 0);
            n.width = item.value("width", 1);
            n.duration = item.value("duration", 0);
            if(item.contains("speed")){
                n.hasCustomSpeed = true;
                n.customSpeed = item.at("speed").get<double>();
            }

            // カスタムパス（"path"）は使わないことにしたので読まない（古い譜面に書いてあっても、保存し直すと消える）

            d.notes.push_back(n);
        }
    }

    // "speedEvents" = A_SpeedEvent、"bSpeedEvents" = B_SpeedEvent。読んだら 1 つの並びにまとめて時刻の順にする
    for(const char* key : {"speedEvents", "bSpeedEvents"}){
        if(!src.contains(key) || !src.at(key).is_array()) continue;
        for(const auto& item : src.at(key)){
            EditorSpeedEvent s;
            s.time = item.value("time", 0);
            s.target = item.value("target", 1.0);
            s.easing = item.value("easing", 1);
            if(s.easing == EASE_CUSTOM){
                // 自分で作った曲線。読めなければ直線にする
                if(!item.contains("easeCurve") || !speedease::fromJson(item.at("easeCurve"), s.curve)){
                    s.easing = 1;
                    s.curve = EaseCurve{};
                }
            }
            s.duration = item.value("duration", 500);
            s.isB = (std::string(key) == "bSpeedEvents");
            s.lane = std::clamp(item.value("lane", 0), 0, 5);
            s.width = std::clamp(item.value("width", 6), 1, 6 - s.lane);
            d.speedEvents.push_back(s);
        }
    }
    std::stable_sort(d.speedEvents.begin(), d.speedEvents.end(),
                     [](const EditorSpeedEvent& a, const EditorSpeedEvent& b){ return a.time < b.time; });

    // false ノーツ
    if(src.contains("falseNotes") && src.at("falseNotes").is_array()){
        for(const auto& it : src.at("falseNotes")){
            EditorFalseNote f;
            f.start       = it.value("start", 0);
            f.end         = it.value("end", f.start + 1000);
            f.x           = it.value("x", 0.0);
            f.width       = std::clamp(it.value("width", 1), 1, 6);
            f.y           = it.value("y", 400.0);
            f.posMode     = std::clamp(it.value("posMode", 0), 0, 2);
            f.aheadDiv    = std::max(1, it.value("aheadDiv", 16));
            f.aheadCount  = std::clamp(it.value("aheadCount", 4), -FALSE_PLACE_COUNT_MAX, FALSE_PLACE_COUNT_MAX);
            f.dirDeg      = it.value("dir", 180.0);
            f.speed       = it.value("speed", 0.0);
            f.appear      = it.value("appear", 0);
            f.appearMs    = it.value("appearMs", 250);
            f.disappear   = it.value("disappear", 0);
            f.disappearMs = it.value("disappearMs", 250);
            f.type        = it.value("type", 0);
            f.isLong      = it.value("long", false);
            f.longPx      = it.value("longPx", 200.0);
            if(it.contains("longDiv")){
                f.longDiv   = std::max(1, it.value("longDiv", 4));
                f.longCount = std::max(0, it.value("longCount", 1));
            }
            else{
                // 前の譜面（長さを px で持っていた）：ふつうの速さ 1.8 で ms に直し、16 分のマスにする
                const double beats = (f.longPx / 1.8) / (60000.0 / std::max(1.0, d.bpm));
                f.longDiv = 16;
                f.longCount = std::max(1, static_cast<int>(std::lround(beats * 4.0)));
            }
            if(it.contains("changes") && it.at("changes").is_array()){
                for(const auto& c : it.at("changes")){
                    EditorFalseLook l;
                    l.time = c.value("time", f.start);
                    l.type = c.value("type", 0);
                    l.isLong = c.value("long", false);
                    f.changes.push_back(l);
                }
            }
            d.falseNotes.push_back(f);
        }
    }

    if(src.contains("bpmEvents")){
        for(const auto& item : src.at("bpmEvents")){
            EditorBpmEvent b;
            b.time = item.value("time", 0);
            b.bpm = item.value("bpm", 120.0);
            b.sigNum = std::max(1, item.value("sigNum", 4));
            b.sigDen = std::max(1, item.value("sigDen", 4));
            d.bpmEvents.push_back(b);
        }
    }

    return d;
}

inline bool loadChartForEdit(const std::string & path, ChartMeta& meta, std::vector<EditorDifficulty>& difficulties){
    std::ifstream file(toUtf8Path(path));
    if(!file.is_open()) return false;

    json j;
    try{
        file >> j;
    }
    catch(const json::parse_error&){
        return false;
    }

    meta.bgm = j.value("bgm", std::string(""));
    meta.composer = j.value("composer", std::string("Unknown"));
    meta.offsetMs = j.value("offset", 0.0);
    meta.previewStartMs = j.value("previewStart", 0.0);
    meta.price = (j.contains("price") && j["price"].is_number()) ? std::max<long long>(0, j["price"].get<long long>()) : -1;
    meta.genres.clear();
    if(j.contains("genres") && j.at("genres").is_array()){
        for(const auto& g : j.at("genres")){
            if(g.is_string()) meta.genres.push_back(g.get<std::string>());
        }
    }
    meta.genres = normalizeSongGenres(meta.genres);

    difficulties.clear();
    if(j.contains("difficulties") && j.at("difficulties").is_array()){
        for(const auto& src : j.at("difficulties")){
            difficulties.push_back(parseOneDifficulty(src));
        }
    }
    else{
        difficulties.push_back(parseOneDifficulty(j));
    }

    if(difficulties.empty()){
        difficulties.push_back(EditorDifficulty{});
    }

    return true;
}

// =====================================================================
//  BPM を変えたあと、BPM イベント自身の時刻を「拍の位置」を保つように直す
//    oldMap  : 変える前のテンポ表（alignedMap）
//    baseBpm : 今の難易度の BPM（変えたあとの値）
//    events  : 今の BPM イベント。時刻は「変える前のテンポ表」で置いた位置、BPM の値は変えたあとの値
//  やること：
//    1. どのイベントも、今の時刻を「変える前のテンポ表」で拍に直す
//       （右クリックで追加したイベントも、変える前のグリッドに吸着して置いたものなので、これで正しい拍になる）
//    2. 拍の順に並べ、新しい BPM で 0ms から時刻を積み上げ直す
//       → 前の区間の BPM が変われば、後ろのイベントもその分だけ前後に動く
//  戻り値：直したあとのテンポ表（ノーツ・SPEED イベントの移動先の計算に使う）
// =====================================================================
inline TempoMap realignBpmEvents(const TempoMap& oldMap, double baseBpm, std::vector<EditorBpmEvent>& events){
    const double base = (baseBpm > 0.0) ? baseBpm : 1.0;

    // 1. 各イベントが「何拍目」にあるか（変える前のテンポ表で）
    std::vector<std::pair<double, size_t>> order;   // (拍, 番号)
    order.reserve(events.size());
    for(size_t i = 0; i < events.size(); i++){
        order.push_back({tempoBeatAt(oldMap, static_cast<double>(events[i].time)), i});
    }
    std::sort(order.begin(), order.end());

    // 2. 拍の順に、新しい BPM で時刻を積み上げ直す
    double prevBeat = 0.0;    // 1つ前の区切りの拍
    double prevTime = 0.0;    // 1つ前の区切りの時刻(ms)
    double prevBpm  = base;   // 1つ前の区切りから使われる BPM
    for(const auto& [beat, idx] : order){
        EditorBpmEvent& ev = events[idx];
        if(beat < 0.0){
            // 0ms より前に置かれたイベント（ふつうはない）：最初の BPM で戻すだけで、後ろには影響させない
            ev.time = static_cast<int32_t>(std::lround(beat * 60000.0 / base));
            continue;
        }
        const double t = prevTime + (beat - prevBeat) * 60000.0 / prevBpm;
        ev.time = static_cast<int32_t>(std::lround(t));
        prevBeat = beat;
        prevTime = t;
        if(ev.bpm > 0.0) prevBpm = ev.bpm;
    }

    // BPM タブの並びも時刻順にそろえる
    std::stable_sort(events.begin(), events.end(),
        [](const EditorBpmEvent& a, const EditorBpmEvent& b){ return a.time < b.time; });

    // 3. 直したあとの時刻（整数 ms に丸めたもの）でテンポ表を作る
    //    → 保存される値と、ノーツの移動先の計算がぴったり一致する
    std::vector<TempoPoint> pts;
    pts.reserve(events.size());
    for(const auto& ev : events) pts.push_back({static_cast<double>(ev.time), ev.bpm});
    return makeTempoMap(base, pts);
}

// =====================================================================
//  Music Settings の結果を譜面に入れる（すべての難易度）
//    ・オフセット、曲頭の BPM、BPM イベントを、解析結果で置き換える
//    ・拍子は変えない：曲頭の拍子はそのまま。新しい BPM イベントには、その位置で今まで使われていた拍子を入れる
//      （テンポは曲そのものの性質なので、難易度ごとに変えず全部そろえる）
//    ・ノーツと SPEED イベントは「何拍目か」を保って動かす（BPM を変えたときと同じ考え方）
// =====================================================================
inline void applyMusicAnalysis(const MusicAnalysis& r, ChartMeta& meta, std::vector<EditorDifficulty>& difficulties){
    // オフセットの入力欄は 0.1ms 単位なので、それに合わせて丸めてから、イベントの譜面上の時刻を決める
    meta.offsetMs = std::round(r.offsetMs * 10.0) / 10.0;

    std::vector<EditorBpmEvent> events;
    std::vector<TempoPoint> newPts;
    for(const auto& c : r.changes){
        EditorBpmEvent b;
        b.time = static_cast<int32_t>(std::lround(c.audioMs - meta.offsetMs));   // 音源上の位置 → 譜面上の時刻
        b.bpm = c.bpm;
        events.push_back(b);
        newPts.push_back({static_cast<double>(b.time), b.bpm});
    }
    const TempoMap newMap = makeTempoMap(r.bpm, newPts);

    for(auto& d : difficulties){
        std::vector<TempoPoint> oldPts;
        for(const auto& b : d.bpmEvents) oldPts.push_back({static_cast<double>(b.time), b.bpm});
        const TempoMap oldMap = makeTempoMap(d.bpm, oldPts);

        for(auto& n : d.notes){
            const int32_t newStart = remapTime(oldMap, newMap, n.time);
            if(n.duration > 0){
                const int32_t newEnd = remapTime(oldMap, newMap, n.time + n.duration);
                n.duration = std::max<int32_t>(1, newEnd - newStart);
            }
            n.time = newStart;
        }
        for(auto& sev : d.speedEvents) sev.time = remapTime(oldMap, newMap, sev.time);
        for(auto& f : d.falseNotes){   // false ノーツも、出現・消滅・見た目の変更の時刻を拍の位置で保つ
            f.start = remapTime(oldMap, newMap, f.start);
            f.end   = std::max(f.start + 1, remapTime(oldMap, newMap, f.end));
            for(auto& c : f.changes) c.time = remapTime(oldMap, newMap, c.time);
        }

        // 拍子は勝手に変えない：新しいイベントの位置を「今までのテンポ表で何拍目か」に直し、
        // そこで今まで使われていた拍子（曲頭の拍子か、それより前の一番近い BPM イベントの拍子）を入れる
        std::vector<EditorBpmEvent> evs = events;
        for(auto& b : evs){
            const int32_t oldT = remapTime(newMap, oldMap, b.time);
            b.sigNum = d.sigNum;
            b.sigDen = d.sigDen;
            int32_t best = std::numeric_limits<int32_t>::min();
            for(const auto& ob : d.bpmEvents){
                if(ob.time <= oldT && ob.time >= best){
                    best = ob.time;
                    b.sigNum = ob.sigNum;
                    b.sigDen = ob.sigDen;
                }
            }
        }

        d.bpm = r.bpm;
        d.bpmEvents = evs;   // 曲頭の拍子（d.sigNum / d.sigDen）はそのまま

        // 「今のテンポ表 = 合わせ済み」にしておく。
        //   これをしないと、毎フレームの「BPM が変わったらノーツを動かす」処理が、もう一度ノーツを動かしてしまう
        d.alignedMap = newMap;
        d.tempoAligned = true;
    }
}

// BPM をすべて倍・半分にする（倍テン・半テンの直し用。すべての難易度）
//   拍の数え方が変わるだけで、音の位置は変わらないので、ノーツ・イベントの時刻（ms）はそのまま
inline void scaleAllBpm(double factor, std::vector<EditorDifficulty>& difficulties){
    for(auto& d : difficulties){
        d.bpm *= factor;
        std::vector<TempoPoint> pts;
        for(auto& b : d.bpmEvents){
            b.bpm *= factor;
            pts.push_back({static_cast<double>(b.time), b.bpm});
        }
        d.alignedMap = makeTempoMap(d.bpm, pts);   // ノーツは動かさない
        d.tempoAligned = true;
    }
}

// =====================================================================
//  拍子
//    ・BPM は拍子に関係なく「1 分間の 4 分音符の数」のまま（ノーツの時刻・判定は変わらない）
//    ・拍子で変わるのは小節線の位置だけ。1 小節 = 分子 × (4 ÷ 分母) 拍（4 分音符いくつ分か）
//      例：4/4 → 4 拍、3/4 → 3 拍、6/8 → 3 拍、7/8 → 3.5 拍
//    ・BPM イベントのところで、新しい小節が始まる
// =====================================================================
inline constexpr int kSigMax = 64;   // 拍子の分子・分母の上限（入力欄で打てる範囲）

// 拍子の入力欄：「分子 / 分母」を横に並べる。+/- ボタンは付けず、キーボードで打つ
//   変更されたら true
inline bool timeSigInput(const char* id, int& num, int& den){
    bool changed = false;
    ImGui::PushID(id);
    ImGui::PushItemWidth(60.0f);
    changed |= ImGui::InputInt("##num", &num, 0, 0);
    ImGui::SameLine(0.0f, 6.0f);
    ImGui::TextUnformatted("/");
    ImGui::SameLine(0.0f, 6.0f);
    changed |= ImGui::InputInt("##den", &den, 0, 0);
    ImGui::PopItemWidth();
    ImGui::SameLine();
    ImGui::TextUnformatted("拍子");
    ImGui::PopID();
    num = std::clamp(num, 1, kSigMax);
    den = std::clamp(den, 1, kSigMax);
    return changed;
}

// 拍子の区切り：曲の始まり（拍 0）と各 BPM イベント。区切りごとに新しい小節が始まる
struct SigSeg{ double beat; int num, den; };
inline std::vector<SigSeg> buildSigSegs(const EditorDifficulty& d, const TempoMap& tm){
    std::vector<SigSeg> segs;
    segs.push_back({0.0, d.sigNum, d.sigDen});
    std::vector<EditorBpmEvent> evs = d.bpmEvents;   // 入力中で並びが崩れていても大丈夫なように、写して並べる
    std::stable_sort(evs.begin(), evs.end(), [](const EditorBpmEvent& a, const EditorBpmEvent& b){ return a.time < b.time; });
    for(const auto& b : evs){
        const double bb = std::max(0.0, tempoBeatAt(tm, static_cast<double>(b.time)));
        if(bb <= segs.back().beat + 1.0e-9) segs.back() = {bb, b.sigNum, b.sigDen};   // 同じ位置なら後のものを使う
        else segs.push_back({bb, b.sigNum, b.sigDen});
    }
    return segs;
}

// =====================================================================
//  区切りごとのグリッド
//    グリッドの原点は「拍 0」ではなく、各区切り（曲の始まり・BPM イベント）の先頭。
//    こうしないと 3/8 などの半端な小節のあとで、4 分の線が小節線からずれる。
//    区切りの境目そのものも、必ずグリッドの点になる。
// =====================================================================

// beat が入っている区切りの番号（eps だけ手前でも「その区切り」とみなす）
inline size_t sigSegIndexAt(const std::vector<SigSeg>& segs, double beat, double eps = 1.0e-9){
    size_t i = 0;
    while(i + 1 < segs.size() && segs[i + 1].beat <= beat + eps) i++;
    return i;
}

// 区切り i の終わりの拍（最後の区切りは終わりなし）
inline double sigSegEnd(const std::vector<SigSeg>& segs, size_t i){
    return (i + 1 < segs.size()) ? segs[i + 1].beat : std::numeric_limits<double>::infinity();
}

// 一番近いグリッドの拍（gb = 1マスの拍数）
inline double gridSnapBeat(const std::vector<SigSeg>& segs, double beat, double gb){
    const size_t i = sigSegIndexAt(segs, beat);
    const double s = segs[i].beat;
    const double e = sigSegEnd(segs, i);
    double c = s + std::round((beat - s) / gb) * gb;
    if(c > e) c = e;   // 区切りを越えたら、境目（次の区切りの先頭）のほうが近い
    return c;
}

// 次(+1)/前(-1)のグリッドの拍。eps 以内の誤差は「線の上にいる」とみなす
inline double gridStepBeat(const std::vector<SigSeg>& segs, double beat, double gb, int dir, double eps){
    const size_t i = sigSegIndexAt(segs, beat, eps);
    const double s = segs[i].beat;
    if(dir > 0){
        const long k = static_cast<long>(std::floor((beat - s + eps) / gb)) + 1;
        return std::min(s + k * gb, sigSegEnd(segs, i));   // 区切りの終わりで一度止まる
    }
    const long k = static_cast<long>(std::ceil((beat - s - eps) / gb)) - 1;
    const double c = s + k * gb;
    if(c >= s - 1.0e-9 || i == 0) return c;
    // この区切りの先頭より前 → 1つ前の区切りの、最後のグリッド線
    //   🌟 修正：区切りの先頭（BPM イベント）から eps 以内の線は「区切りの先頭と同じ線」とみなして飛ばす。
    //     BPM イベントの時刻は整数 ms に丸めて置かれるので、前の区切りのグリッド線が、イベントのほんの少し手前
    //     （1ms 未満）に来ることがある。その線に戻ると、次の計算で sigSegIndexAt が eps のせいで
    //     「もう後ろの区切りにいる」と判断し、また同じ線に戻される → BPM の変わり目から前に戻れなくなっていた
    const double ps = segs[i - 1].beat;
    const long pk = static_cast<long>(std::ceil((s - ps - eps) / gb)) - 1;
    return std::max(ps, ps + pk * gb);   // 前の区切りがとても短い（1マスより短い）ときは、その先頭で止まる
}

// =====================================================================
//  メトロノームの音（コードで作るので、音のファイルは要らない）
//    ・拍子の分母で音を変える：4 分（分母 4 以下）= 1000Hz、8 分 = 1500Hz、16 分以上 = 2000Hz
//    ・大きさ：4 分を基準に、8 分は 65%、16 分は 45%。小節の頭以外はさらに 75%
//      （8 分の小節の頭でも、4 分のふつうの拍より小さい）
// =====================================================================
struct MetronomeSounds{
    enum Kind{ QUARTER, EIGHTH, SIXTEENTH, KIND_COUNT };

    bool create(){
        int freq = 0;
        Uint16 fmt = 0;
        int ch = 0;
        if(Mix_QuerySpec(&freq, &fmt, &ch) == 0 || fmt != AUDIO_S16SYS || ch < 1) return false;
        const double hz[KIND_COUNT] = {1000.0, 1500.0, 2000.0};
        for(int k = 0; k < KIND_COUNT; k++) makeClick(k, hz[k], freq, ch);
        return true;
    }

    void destroy(){
        for(int k = 0; k < KIND_COUNT; k++){
            if(chunk_[k]) Mix_FreeChunk(chunk_[k]);   // QuickLoad で作ったものは、中の波形（pcm_）を解放しない
            chunk_[k] = nullptr;
            pcm_[k].clear();
        }
    }

    // 拍子の分母 → 音の種類
    static Kind kindFor(int den){
        if(den >= 16) return SIXTEENTH;
        if(den >= 8)  return EIGHTH;
        return QUARTER;
    }

    // 鳴らす。volume = メトロノーム全体の音量（0〜100）
    void play(Kind k, bool barHead, int volume){
        if(!chunk_[k]) return;
        const double base[KIND_COUNT] = {1.0, 0.65, 0.45};
        const double level = base[k] * (barHead ? 1.0 : 0.75) * std::clamp(volume, 0, 100) / 100.0;
        // チャンネルの音量（Mix_Volume）を変えると、同じチャンネルで鳴るノーツ音まで小さくなるので、音そのものの音量を変える
        Mix_VolumeChunk(chunk_[k], static_cast<int>(std::lround(MIX_MAX_VOLUME * level)));
        Mix_PlayChannel(-1, chunk_[k], 0);
    }

private:
    std::vector<int16_t> pcm_[KIND_COUNT];   // Mix_QuickLoad_RAW はコピーしないので、ここに持ち続ける
    Mix_Chunk* chunk_[KIND_COUNT] = {nullptr, nullptr, nullptr};

    // 60ms の「ピッ」：1ms で立ち上がり、すぐに減っていくサイン波
    void makeClick(int k, double hz, int freq, int ch){
        const double kPi = 3.14159265358979323846;
        const int n = static_cast<int>(freq * 0.06);
        pcm_[k].assign(static_cast<size_t>(n) * static_cast<size_t>(ch), 0);
        for(int i = 0; i < n; i++){
            const double t = static_cast<double>(i) / freq;
            const double env = (t < 0.001) ? t / 0.001 : std::exp(-(t - 0.001) / 0.012);
            const int16_t v = static_cast<int16_t>(0.6 * env * std::sin(2.0 * kPi * hz * t) * 32767.0);
            for(int c = 0; c < ch; c++) pcm_[k][static_cast<size_t>(i) * ch + c] = v;
        }
        chunk_[k] = Mix_QuickLoad_RAW(reinterpret_cast<Uint8*>(pcm_[k].data()),
                                      static_cast<Uint32>(pcm_[k].size() * sizeof(int16_t)));
    }
};

// 時刻 t で使われている拍子（t ちょうどの BPM イベントも含む）
inline void timeSigAt(const EditorDifficulty& d, int32_t t, int& num, int& den){
    num = d.sigNum;
    den = d.sigDen;
    int32_t best = std::numeric_limits<int32_t>::min();
    for(const auto& b : d.bpmEvents){
        if(b.time <= t && b.time >= best){
            best = b.time;
            num = b.sigNum;
            den = b.sigDen;
        }
    }
}

// =====================================================================
//  エディタの見た目（選曲画面のウィンドウにそろえる）
// =====================================================================
namespace editorui {

// 固定パネルの位置 {x, y, w, h}。中央（x = 600〜1320）がレーン
constexpr SDL_Rect TOOL_RECT = {  20,  60, 400, 300};
constexpr SDL_Rect DIFF_RECT = {  20, 410, 400, 330};
constexpr SDL_Rect PLAY_RECT = {  20, 790, 400, 260};
constexpr SDL_Rect PALETTE_RECT = {440, 60, 140, 470};   // ノーツのパレット（細い縦長。ホイールで送る）
constexpr SDL_Rect BLUEPRINT_RECT = {440, 640, 140, 130};  // ブループリントのマーク（NOTES の下。少し離して置く）
constexpr SDL_Rect NOTE_RECT = {1340,  60, 560, 700};      // DATA を無くしたので縦に伸ばした
constexpr SDL_Rect GEAR_RECT = {1852,   4,  60,  52};      // 右上の歯車（譜面のプロパティを開く）
constexpr int      PROPS_W = 980, PROPS_H = 760;           // 譜面のプロパティのウィンドウ（画面の真ん中に出す）
constexpr float    BP_SHEET_RATIO = 0.30f;                 // ブループリントの一覧：画面の下から何割の高さで出すか

constexpr ImU32 COL_ACCENT   = IM_COL32(  0, 200, 255, 255);   // 枠・タブ（選曲画面のシアン）
constexpr ImU32 COL_TAB_TEXT = IM_COL32( 15,  15,  25, 255);   // タブの文字（暗色）

inline ImVec4 rgba(int r, int g, int b, int a = 255){
    return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
}

// ImGui の部品の色・角・余白を選曲画面に合わせる
inline void applyStyle(){
    ImGuiStyle& st = ImGui::GetStyle();
    ImGui::StyleColorsDark(&st);

    st.WindowRounding    = 0.0f;   // 選曲画面のウィンドウは角なし
    st.FrameRounding     = 0.0f;
    st.GrabRounding      = 0.0f;
    st.PopupRounding     = 0.0f;
    st.ScrollbarRounding = 0.0f;
    st.TabRounding       = 0.0f;
    st.WindowBorderSize  = 0.0f;   // ウィンドウの枠は beginPanel でシアン3pxを自前で描く
    st.FrameBorderSize   = 1.0f;   // 入力欄・ボタンは細い枠（選曲画面の項目枠と同じ）
    st.WindowPadding     = ImVec2(18.0f, 16.0f);
    st.FramePadding      = ImVec2(10.0f, 6.0f);
    st.ItemSpacing       = ImVec2(10.0f, 8.0f);
    st.ScrollbarSize     = 12.0f;

    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg]             = rgba( 10,  10,  20, 215);
    c[ImGuiCol_ChildBg]              = rgba(  0,   0,   0,   0);
    c[ImGuiCol_PopupBg]              = rgba( 15,  15,  28, 245);
    c[ImGuiCol_Border]               = rgba(110, 110, 150, 255);
    c[ImGuiCol_Text]                 = rgba(235, 235, 245, 255);
    c[ImGuiCol_TextDisabled]         = rgba(150, 150, 170, 255);
    c[ImGuiCol_FrameBg]              = rgba( 30,  30,  50, 200);
    c[ImGuiCol_FrameBgHovered]       = rgba( 45,  45,  80, 220);
    c[ImGuiCol_FrameBgActive]        = rgba( 55,  55, 100, 240);
    c[ImGuiCol_Button]               = rgba( 30,  30,  50, 220);
    c[ImGuiCol_ButtonHovered]        = rgba( 45,  45,  80, 240);
    c[ImGuiCol_ButtonActive]         = rgba(  0, 150, 200, 255);
    c[ImGuiCol_Header]               = rgba( 45,  45,  80, 220);
    c[ImGuiCol_HeaderHovered]        = rgba( 55,  55, 100, 240);
    c[ImGuiCol_HeaderActive]         = rgba(  0, 150, 200, 255);
    c[ImGuiCol_CheckMark]            = rgba(  0, 255, 255, 255);
    c[ImGuiCol_SliderGrab]           = rgba(  0, 200, 255, 255);
    c[ImGuiCol_SliderGrabActive]     = rgba(  0, 255, 255, 255);
    c[ImGuiCol_Separator]            = rgba(110, 110, 150, 255);
    c[ImGuiCol_Tab]                  = rgba( 30,  30,  50, 255);
    c[ImGuiCol_TabHovered]           = rgba( 45,  45,  80, 255);
    c[ImGuiCol_ScrollbarBg]          = rgba( 10,  10,  20,   0);
    c[ImGuiCol_ScrollbarGrab]        = rgba( 70,  70, 100, 255);
    c[ImGuiCol_ScrollbarGrabHovered] = rgba( 90,  90, 130, 255);
    c[ImGuiCol_ScrollbarGrabActive]  = rgba(  0, 200, 255, 255);
    c[ImGuiCol_TextSelectedBg]       = rgba(  0, 200, 255,  90);
}

// 選曲画面と同じ見た目のウィンドウを始める（必ず ImGui::End() と対にする）
//   ・位置と大きさは固定（ドラッグで動かない）
//   ・ImGui のタイトルバーは出さず、上辺の左にシアンのタブを、周りにシアン3pxの枠を自前で描く
inline void beginPanel(const char* id, const char* title, const SDL_Rect& r){
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(r.x), static_cast<float>(r.y)), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(static_cast<float>(r.w), static_cast<float>(r.h)), ImGuiCond_Always);
    ImGui::Begin(id, nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);

    // ウィンドウ自身の描画リストに、画面全体へはみ出してよい状態で描く
    // （ウィンドウの中身より奥・ポップアップより奥になるので、ドロップダウンを隠さない）
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRectFullScreen();

    const ImVec2 textSize = ImGui::CalcTextSize(title);
    const ImVec2 tab0(static_cast<float>(r.x), static_cast<float>(r.y) - textSize.y - 10.0f);
    const ImVec2 tab1(static_cast<float>(r.x) + textSize.x + 28.0f, static_cast<float>(r.y));
    dl->AddRectFilled(tab0, tab1, COL_ACCENT);
    dl->AddText(ImVec2(tab0.x + 14.0f, tab0.y + 5.0f), COL_TAB_TEXT, title);

    const ImVec2 p0(static_cast<float>(r.x) + 1.5f, static_cast<float>(r.y) + 1.5f);
    const ImVec2 p1(static_cast<float>(r.x + r.w) - 1.5f, static_cast<float>(r.y + r.h) - 1.5f);
    dl->AddRect(p0, p1, COL_ACCENT, 0.0f, 0, 3.0f);

    dl->PopClipRect();
}

// ノーツの色（renderGame.h と同じ）
inline SDL_Color noteColor(int type){
    if(type == 3) return SDL_Color{250, 250, 150, 255};   // Drag
    if(type == 4) return SDL_Color{255,  50,  50, 255};   // Lane
    // Normal_c（5）は使わないことにしたので、古い譜面に残っていても通常と同じ白で出す
    return SDL_Color{255, 255, 255, 255};                  // Normal
}

// ノーツの上に出すマーク（例：「DRAG」「LANE / x1.5」）。何もなければ空
inline std::string noteMarker(const EditorNote& n){
    std::string s;
    auto add = [&](const std::string& part){
        if(!s.empty()) s += " / ";
        s += part;
    };
    if(n.noteTypeInt == 3) add("DRAG");
    if(n.noteTypeInt == 4) add("LANE");
    if(n.hasCustomSpeed){
        char buf[24];
        std::snprintf(buf, sizeof(buf), "x%.2g", n.customSpeed);
        add(buf);
    }
    return s;
}

inline ImU32 toImU32(SDL_Color c, int alpha = -1){
    return IM_COL32(c.r, c.g, c.b, (alpha < 0) ? c.a : alpha);
}

// ---------------------------------------------------------------------
//  ノーツの絵（パレット・ノーツ編集の種類ボタンで使う）
//    p0〜p1 の四角の中に、タイムラインと同じ形・色でノーツを描く
//    ・通常：中央に横長のヘッド
//    ・ロング：上下いっぱいの半透明の帯＋暗い芯、下にヘッド、上に白いつまみ（終点）
//    ・DRAG / LANE はヘッドの上に小さく文字を書く
// ---------------------------------------------------------------------
inline void drawNoteIcon(ImDrawList* dl, ImVec2 p0, ImVec2 p1, int type, bool isLong){
    const SDL_Color col = noteColor(type);
    const float w = p1.x - p0.x;
    const float h = p1.y - p0.y;
    const float headW = w * 0.8f;
    const float headH = std::min(16.0f, h * 0.45f);
    const float headX = p0.x + (w - headW) * 0.5f;
    const float rounding = headH * 0.35f;

    float headY;   // ヘッドの上端
    if(isLong){
        headY = p1.y - headH;
        // 帯
        dl->AddRectFilled(ImVec2(headX, p0.y), ImVec2(headX + headW, p1.y), toImU32(col, 170), rounding);
        // 芯（帯の30%の幅、ノーツ色を暗くしたもの）
        const float coreW = headW * 0.3f;
        const float coreX = headX + (headW - coreW) * 0.5f;
        dl->AddRectFilled(ImVec2(coreX, p0.y + 4.0f), ImVec2(coreX + coreW, headY + headH * 0.5f),
                          IM_COL32(static_cast<int>(col.r * 0.6), static_cast<int>(col.g * 0.6),
                                   static_cast<int>(col.b * 0.6), 200), coreW * 0.5f);
        // 終点のつまみ
        dl->AddRectFilled(ImVec2(headX + headW * 0.25f, p0.y), ImVec2(headX + headW * 0.75f, p0.y + 5.0f),
                          IM_COL32(255, 255, 255, 220), 2.5f);
    }
    else{
        headY = p0.y + (h - headH) * 0.5f;
    }
    dl->AddRectFilled(ImVec2(headX, headY), ImVec2(headX + headW, headY + headH), toImU32(col), rounding);

    const char* mark = (type == 3) ? "DRAG" : (type == 4) ? "LANE" : nullptr;
    if(mark){
        const float fs = std::min(13.0f, headH * 0.95f);
        ImFont* f = ImGui::GetFont();
        ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, mark);
        ImU32 tc = (type == 4) ? IM_COL32(255, 255, 255, 255) : IM_COL32(20, 20, 30, 255);
        dl->AddText(f, fs, ImVec2(headX + headW * 0.5f - ts.x * 0.5f, headY + headH * 0.5f - ts.y * 0.5f), tc, mark);
    }
}

// ---------------------------------------------------------------------
//  ブループリントのマーク：青い紙に白い方眼、右上の角が折れている
//    p0 = 左上、size = 1辺の長さ
// ---------------------------------------------------------------------
inline void drawBlueprintIcon(ImDrawList* dl, ImVec2 p0, float size){
    const float fold = size * 0.28f;   // 折れた角の大きさ
    const ImU32 paper = IM_COL32(40, 110, 220, 255);
    const ImU32 line  = IM_COL32(220, 235, 255, 150);
    // 紙（右上の角を切り落とした形）
    const ImVec2 pts[5] = {
        ImVec2(p0.x, p0.y), ImVec2(p0.x + size - fold, p0.y), ImVec2(p0.x + size, p0.y + fold),
        ImVec2(p0.x + size, p0.y + size), ImVec2(p0.x, p0.y + size)
    };
    dl->AddConvexPolyFilled(pts, 5, paper);
    // 方眼
    for(int k = 1; k < 4; k++){
        const float t = size * k / 4.0f;
        dl->AddLine(ImVec2(p0.x + t, p0.y + (t > size - fold ? fold : 0.0f)), ImVec2(p0.x + t, p0.y + size), line, 1.0f);
        dl->AddLine(ImVec2(p0.x, p0.y + t), ImVec2(p0.x + size - (t < fold ? fold - t : 0.0f), p0.y + t), line, 1.0f);
    }
    // 折れた角
    dl->AddTriangleFilled(ImVec2(p0.x + size - fold, p0.y), ImVec2(p0.x + size - fold, p0.y + fold),
                          ImVec2(p0.x + size, p0.y + fold), IM_COL32(150, 195, 255, 255));
    dl->AddPolyline(pts, 5, IM_COL32(220, 235, 255, 255), ImDrawFlags_Closed, 1.5f);
}

// 歯車のマーク：中心 c、外側の半径 rOut。歯は 8 枚
inline void drawGearIcon(ImDrawList* dl, ImVec2 c, float rOut, ImU32 col, ImU32 holeCol){
    const int teeth = 8;
    const float rBody = rOut * 0.74f;
    const float kPi = 3.14159265f;
    for(int i = 0; i < teeth; i++){
        const float a = i * 2.0f * kPi / teeth;
        const float hw = 0.22f;   // 歯の幅（角度）
        const ImVec2 q[4] = {
            ImVec2(c.x + std::cos(a - hw) * rBody * 0.95f, c.y + std::sin(a - hw) * rBody * 0.95f),
            ImVec2(c.x + std::cos(a - hw * 0.7f) * rOut,   c.y + std::sin(a - hw * 0.7f) * rOut),
            ImVec2(c.x + std::cos(a + hw * 0.7f) * rOut,   c.y + std::sin(a + hw * 0.7f) * rOut),
            ImVec2(c.x + std::cos(a + hw) * rBody * 0.95f, c.y + std::sin(a + hw) * rBody * 0.95f)
        };
        dl->AddConvexPolyFilled(q, 4, col);
    }
    dl->AddCircleFilled(c, rBody, col, 32);
    dl->AddCircleFilled(c, rOut * 0.32f, holeCol, 24);
}

// ブループリントの中身を小さな図にする（6 レーン、下が先頭のノーツ、上に行くほど後のノーツ）
//   speedEvents：一緒にコピーした A_SPEED・B_SPEED（横の線と、適用時間の薄い帯。A は黄色、B は赤）
inline void drawBlueprintPreview(ImDrawList* dl, ImVec2 p0, ImVec2 p1, const std::vector<EditorNote>& notes, int32_t lengthMs,
                                 const std::vector<EditorSpeedEvent>& speedEvents = {},
                                 const std::vector<EditorFalseNote>& falseNotes = {}){
    dl->AddRectFilled(p0, p1, IM_COL32(10, 25, 55, 255));
    const float w = p1.x - p0.x, h = p1.y - p0.y;
    const float laneW = w / 6.0f;
    for(int l = 1; l < 6; l++){
        dl->AddLine(ImVec2(p0.x + laneW * l, p0.y), ImVec2(p0.x + laneW * l, p1.y), IM_COL32(60, 90, 140, 255), 1.0f);
    }
    const float span = static_cast<float>(std::max<int32_t>(1, lengthMs));
    auto yAt = [&](int32_t t){ return p1.y - 3.0f - (h - 6.0f) * (static_cast<float>(t) / span); };
    for(const auto& s : speedEvents){
        const SDL_Color c = speedEventColor(s.isB);
        const float y = yAt(s.time);
        const float ye = std::max(p0.y, yAt(s.time + s.duration));
        dl->AddRectFilled(ImVec2(p0.x + 1.0f, ye), ImVec2(p1.x - 1.0f, y), toImU32(c, 40));
        dl->AddLine(ImVec2(p0.x + 1.0f, y), ImVec2(p1.x - 1.0f, y), toImU32(c, 230), 2.0f);
    }
    //   false ノーツ：出現〜消滅を、横の位置・幅の所にピンクの薄い帯で（下の端 = 出現）
    for(const auto& f : falseNotes){
        const float x0 = std::clamp(p0.x + laneW * static_cast<float>(f.x) + 1.0f, p0.x, p1.x);
        const float x1 = std::clamp(p0.x + laneW * static_cast<float>(f.x + f.width) - 1.0f, p0.x, p1.x);
        if(x1 <= x0) continue;
        const float y  = yAt(f.start);
        const float ye = std::max(p0.y, yAt(f.end));
        dl->AddRectFilled(ImVec2(x0, ye), ImVec2(x1, y), IM_COL32(255, 120, 200, 45));
        dl->AddRectFilled(ImVec2(x0, y - 1.5f), ImVec2(x1, y + 1.5f), IM_COL32(255, 120, 200, 255));
    }
    for(const auto& n : notes){
        const SDL_Color c = noteColor(n.noteTypeInt);
        const float x0 = p0.x + laneW * n.lane + 1.0f;
        const float x1 = p0.x + laneW * (n.lane + n.width) - 1.0f;
        const float y = yAt(n.time);
        if(n.isLong()){
            dl->AddRectFilled(ImVec2(x0 + 1.0f, yAt(n.time + n.duration)), ImVec2(x1 - 1.0f, y), toImU32(c, 110));
        }
        dl->AddRectFilled(ImVec2(x0, y - 1.5f), ImVec2(x1, y + 1.5f), toImU32(c));
    }
    dl->AddRect(p0, p1, IM_COL32(120, 170, 240, 255));
}

// パレットに並べるもの（上から順）。キーボードの 1〜5 もこの順
//   シアンのノーツ（通常C・通常C ロング）は使わないことにしたので並べない
struct PaletteItem{
    const char* name;
    int type;
    bool isLong;
};
constexpr PaletteItem PALETTE[] = {
    {"通常",   0, false},
    {"通常",   0, true },
    {"DRAG",   3, false},
    {"DRAG",   3, true },
    {"LANE",   4, false},
};
constexpr int PALETTE_COUNT = static_cast<int>(sizeof(PALETTE) / sizeof(PALETTE[0]));

// パレットの1マス。クリックされたら true
//   InvisibleButton で「押せる透明な四角」を置き、その上に背景・ノーツの絵・名前を自前で描く
inline bool paletteButton(int index, bool selected){
    const PaletteItem& it = PALETTE[index];
    ImGui::PushID(index);

    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 96.0f;
    const bool clicked = ImGui::InvisibleButton("##pal", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 p0 = ImGui::GetItemRectMin();
    const ImVec2 p1 = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // 背景：選択中はシアンを薄く敷いて枠を付ける（選曲画面の「選択中の項目」と同じ考え方）
    if(selected)      dl->AddRectFilled(p0, p1, IM_COL32(0, 200, 255, 45));
    else if(hovered)  dl->AddRectFilled(p0, p1, IM_COL32(45, 45, 80, 200));
    dl->AddRect(p0, p1, selected ? COL_ACCENT : IM_COL32(110, 110, 150, 255), 0.0f, 0, selected ? 3.0f : 1.0f);

    // ノーツの絵（上側 60px）
    drawNoteIcon(dl, ImVec2(p0.x + 6.0f, p0.y + 8.0f), ImVec2(p1.x - 6.0f, p0.y + 62.0f), it.type, it.isLong);

    // 名前（下側）。ロング版は「ロング」を添える
    char label[32];
    std::snprintf(label, sizeof(label), "%s%s", it.name, it.isLong ? " ロング" : "");
    const float fs = 15.0f;
    ImFont* f = ImGui::GetFont();
    ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, label);
    dl->AddText(f, fs, ImVec2((p0.x + p1.x) * 0.5f - ts.x * 0.5f, p0.y + 70.0f),
                selected ? IM_COL32(0, 255, 255, 255) : IM_COL32(235, 235, 245, 255), label);

    // 番号（左上）：キーボードの 1〜5 に対応
    char num[4];
    std::snprintf(num, sizeof(num), "%d", index + 1);
    dl->AddText(f, 13.0f, ImVec2(p0.x + 4.0f, p0.y + 2.0f), IM_COL32(150, 150, 170, 255), num);

    ImGui::PopID();
    return clicked;
}

// 範囲選択で「ノーツの種類を変える」ときの小さなパレット（5 マスを横に並べる）。押したマスの番号、押さなければ −1
//   idPrefix：同じ画面に 2 つ出すときに区別する名前
inline int paletteMiniRow(const char* idPrefix){
    int picked = -1;
    const float w = 54.0f, h = 50.0f;
    for(int i = 0; i < PALETTE_COUNT; i++){
        if(i > 0) ImGui::SameLine(0.0f, 4.0f);
        ImGui::PushID(idPrefix);
        ImGui::PushID(i);
        const bool clicked = ImGui::InvisibleButton("##mini", ImVec2(w, h));
        const bool hovered = ImGui::IsItemHovered();
        const ImVec2 p0 = ImGui::GetItemRectMin(), p1 = ImGui::GetItemRectMax();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p0, p1, hovered ? IM_COL32(45, 45, 80, 220) : IM_COL32(28, 28, 44, 220));
        dl->AddRect(p0, p1, hovered ? COL_ACCENT : IM_COL32(110, 110, 150, 255));
        drawNoteIcon(dl, ImVec2(p0.x + 4.0f, p0.y + 4.0f), ImVec2(p1.x - 4.0f, p1.y - 4.0f), PALETTE[i].type, PALETTE[i].isLong);
        if(hovered) ImGui::SetTooltip("%s%s に変える", PALETTE[i].name, PALETTE[i].isLong ? " ロング" : "");
        if(clicked) picked = i;
        ImGui::PopID();
        ImGui::PopID();
    }
    return picked;
}

// =====================================================================
//  イージングの画面（EASING）：プリセットから選ぶ・点で自分で作る・譜面のプレビュー
//
//  ■ 欄（ボタン）
//    A_SPEED・B_SPEED のイージングの欄は、今のイージングの名前と小さなグラフが付いたボタン。
//    クリックすると、その横に EASING のウィンドウが開く（選んだ・作った形は、その場でイベントに入る）
//
//  ■ ウィンドウの中（左から）
//    ① プリセット：今までの 3 つ（Straight・easeOutCubic・easeInCubic）と、増やした 28 個（Play/SpeedEasing.h）、
//       それと「マイプリセット」（自分で名前を付けて保存した曲線）をカードで並べる。カードの上を点が動く。
//       クリックで選ぶ。マイプリセットは右クリックで消す
//    ② 自分で作る：グラフの点をドラッグして形を作る（easing = 100。点は譜面の "easeCurve" に入る）
//         ・ダブルクリック：点を足す　・ドラッグ：動かす（Shift を押しながら：0.05 ごとにそろえる）　・右クリック：消す
//         ・選んだ点は「角」にできる（その点の両側がまっすぐな線になる。段々・途中で止まる形を作れる）
//         ・最初の点 (0, 0) と最後の点 (1, 1) は動かせない（イベントの終わりで、必ず目標の速さになる）
//         ・プリセットを選んでいるときにグラフを触ると、そのプリセットの形の点から作り始める
//       名前を付けて「マイプリセットに保存」すると config/easing_presets.json に入り、ほかの譜面でも使える
//    ③ プレビュー：このイベントの少し前（EASE_PREVIEW_PRE_MS）から、変化が終わった少し後（EASE_PREVIEW_POST_MS）までを、
//       小さなレーンで、譜面のノーツが今のイージングで流れるとおりにくり返し見せる（音なし）
//       ノーツの高さは EditorScroll（プレイの ScrollMap と同じ式）で出すので、プレイと同じ動きになる
//
//  ■ ウィンドウの出方（選曲画面の Cube のウィンドウ＝QuarryReveal.h と同じ流れ）
//    ① 光の線：クリックしたイージングの欄から、ウィンドウの一番近い角へ光の線が伸びる   （EASE_BEAM_MS）
//    ② 枠（縦）：その角から縦の辺が伸びる                                              （EASE_VERT_MS）
//    ③ 枠（横）：横へ広がってウィンドウの大きさの枠になる。中には薄い斜線              （EASE_HORZ_MS）
//    ④ 生成：上の端から下へ背景ができる。先頭に横の光の線、そのすぐ上はグリッチ       （EASE_BUILD_MS）
//    ⑤ 中身（ボタン・グラフ・プレビュー）が EASE_FADE_MS かけて濃くなる
// =====================================================================
inline constexpr double EASE_BEAM_MS  = 80.0;
inline constexpr double EASE_VERT_MS  = 70.0;
inline constexpr double EASE_HORZ_MS  = 90.0;
inline constexpr double EASE_BUILD_MS = 220.0;
inline constexpr double EASE_FADE_MS  = 120.0;
inline constexpr double EASE_LOOP_MS  = 1800.0;   // カードの点の動きの 1 回の長さ（始め・終わりで少し止まる）
inline constexpr float  EASE_WIN_W    = 1240.0f;  // ウィンドウの大きさ
inline constexpr float  EASE_WIN_H    = 640.0f;
inline constexpr float  EASE_LIST_W   = 440.0f;   // ① プリセットの欄の幅
inline constexpr float  EASE_EDIT_W   = 470.0f;   // ② 自分で作る欄の幅（③ プレビューは残り）
inline constexpr float  EASE_CARD_H   = 92.0f;    // カードの高さ（幅は 3 つ並ぶように決める）
inline constexpr float  EASE_CANVAS_H = 300.0f;   // ② のグラフの高さ
inline constexpr float  EASE_YMIN     = -0.5f;    // ② のグラフの縦の範囲（行き過ぎ・逆へ戻る形も作れるように）
inline constexpr float  EASE_YMAX     = 1.5f;
inline constexpr float  EASE_PICK_PX  = 9.0f;     // 点をつかめる距離(px)
inline constexpr double EASE_PREVIEW_PRE_MS  = 1000.0;   // ③ イベントの何 ms 前から見せるか
inline constexpr double EASE_PREVIEW_POST_MS = 1500.0;   // ③ 変化が終わってから何 ms 後まで見せるか
inline constexpr double EASE_PREVIEW_AHEAD_MS = 30000.0; // ③ これより先のノーツは調べない（画面の外）
inline constexpr const char* EASE_USER_PRESET_PATH = "config/easing_presets.json";

inline float easeHash01(uint32_t x){
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
    return (x & 0xFFFFFF) / static_cast<float>(0x1000000);
}

inline float easeValue(int easing, const EaseCurve* curve, float t){
    return static_cast<float>(speedease::value(easing, curve, t));
}

// イージングの名前（欄・ウィンドウの見出しに出す）
inline std::string easeName(int easing){
    if(easing == EASE_CUSTOM) return "Custom";
    if(const EasePresetInfo* p = easePresetInfo(easing)) return p->name;
    return "Instant";
}

// 曲線の縦の範囲（0〜1 と、はみ出す所を入れる）
inline void easeRange(int easing, const EaseCurve* curve, float& ymin, float& ymax){
    ymin = 0.0f; ymax = 1.0f;
    for(int i = 0; i <= 48; i++){
        const float v = easeValue(easing, curve, i / 48.0f);
        ymin = std::min(ymin, v);
        ymax = std::max(ymax, v);
    }
}

// グラフ（p0〜p1 の四角）にイージングの曲線を描く。縦は ymin〜ymax。dotT >= 0 なら、その位置に点
inline void drawEaseGraph(ImDrawList* dl, ImVec2 p0, ImVec2 p1, int easing, const EaseCurve* curve, ImU32 col, float thick,
                          float dotT = -1.0f, float ymin = 0.0f, float ymax = 1.0f){
    const int N = 96;
    ImVec2 pts[N + 1];
    const float span = std::max(1e-4f, ymax - ymin);
    auto mapY = [&](float v){ return p1.y - (p1.y - p0.y) * (v - ymin) / span; };
    for(int i = 0; i <= N; i++){
        const float t = static_cast<float>(i) / N;
        pts[i] = ImVec2(p0.x + (p1.x - p0.x) * t, mapY(easeValue(easing, curve, t)));
    }
    dl->AddPolyline(pts, N + 1, col, 0, thick);
    if(dotT >= 0.0f){
        const ImVec2 d(p0.x + (p1.x - p0.x) * dotT, mapY(easeValue(easing, curve, dotT)));
        dl->AddLine(ImVec2(d.x, p0.y), ImVec2(d.x, p1.y), IM_COL32(255, 255, 255, 50), 1.0f);   // 今の時間の縦線
        dl->AddCircleFilled(d, 4.0f, IM_COL32(255, 255, 255, 255));
        dl->AddCircle(d, 7.0f, IM_COL32(0, 200, 255, 160), 0, 2.0f);
    }
}

// ----- マイプリセット（config/easing_presets.json）-----
//   [{"name": "名前", "points": [[x, y, 角], ...]}, ...]
struct UserEasePreset{ std::string name; EaseCurve curve; };

inline std::vector<UserEasePreset>& userEasePresets(){
    static std::vector<UserEasePreset> list;
    static bool loaded = false;
    if(!loaded){
        loaded = true;
        std::ifstream in(EASE_USER_PRESET_PATH);
        if(in.is_open()){
            try{
                json j;
                in >> j;
                if(j.is_array()){
                    for(const auto& item : j){
                        UserEasePreset p;
                        p.name = item.value("name", std::string("preset"));
                        if(item.contains("points") && speedease::fromJson(item.at("points"), p.curve)) list.push_back(p);
                    }
                }
            }
            catch(const json::exception&){}
        }
    }
    return list;
}

inline void saveUserEasePresets(){
    std::error_code ec;
    std::filesystem::create_directories("config", ec);
    json j = json::array();
    for(const auto& p : userEasePresets()){
        json item;
        item["name"] = p.name;
        item["points"] = speedease::toJson(p.curve);
        j.push_back(item);
    }
    std::ofstream out(EASE_USER_PRESET_PATH);
    if(out.is_open()) out << j.dump(2);
}

// ----- ③ プレビュー -----
//   notes・events：今の難易度のノーツと速度イベント。selfIndex：今触っているイベントの番号（−1 = まだ足していない新しいイベント）
//   self：今触っているイベント（時刻・目標・時間・A か B か・レーン。イージングはウィンドウで選んでいるものに置きかえる）
struct EasePreview{
    const std::vector<EditorNote>*       notes  = nullptr;
    const std::vector<EditorSpeedEvent>* events = nullptr;
    int              selfIndex = -1;
    EditorSpeedEvent self;
};

// プレビューのレーン（p0 から size の四角）を、時刻 t の様子で描く
inline void drawEasePreviewLanes(ImDrawList* dl, ImVec2 p0, ImVec2 size, const EasePreview& pv, int easing, const EaseCurve& curve, double t){
    // 今のイージングにしたイベントで、レーンごとの流れ方を作る（プレイと同じく、レーンごとに効くイベントだけ）
    std::vector<EditorSpeedEvent> evs = pv.events ? *pv.events : std::vector<EditorSpeedEvent>{};
    EditorSpeedEvent self = pv.self;
    self.easing = easing;
    self.curve = curve;
    if(pv.selfIndex >= 0 && pv.selfIndex < static_cast<int>(evs.size())) evs[pv.selfIndex] = self;
    else evs.push_back(self);
    EditorScroll sc[6];
    for(int L = 0; L < 6; L++) sc[L].build(evs, L);

    const ImVec2 p1(p0.x + size.x, p0.y + size.y);
    const float laneW  = size.x / 6.0f;
    const float judgeY = p1.y - 26.0f;
    const float k      = (judgeY - p0.y) / 810.0f;   // プレイの 1px（判定ラインから上の端まで 810px）→ プレビューの何 px か
    const float noteH  = std::max(4.0f, 30.0f * k);

    dl->PushClipRect(p0, p1, true);
    dl->AddRectFilled(p0, p1, IM_COL32(8, 8, 16, 255));
    // このイベントが効くレーン：変化している間は濃く
    const SDL_Color ec = speedEventColor(self.isB);
    const bool during = (t >= self.time && t <= self.time + std::max(0, self.duration));
    {
        const float x0 = p0.x + laneW * self.lane, x1 = p0.x + laneW * (self.lane + self.width);
        dl->AddRectFilled(ImVec2(x0, p0.y), ImVec2(x1, judgeY), IM_COL32(ec.r, ec.g, ec.b, during ? 38 : 12));
    }
    for(int L = 1; L < 6; L++){
        dl->AddLine(ImVec2(p0.x + laneW * L, p0.y), ImVec2(p0.x + laneW * L, p1.y), IM_COL32(60, 60, 90, 255), 1.0f);
    }
    // イベントの始まり・終わりの線（ノーツと同じく流れてくる）
    for(int L = self.lane; L < self.lane + self.width && L < 6; L++){
        const float x0 = p0.x + laneW * L, x1 = x0 + laneW;
        const float yS = judgeY - static_cast<float>(sc[L].heightAt(self.time, t)) * k;
        const float yE = judgeY - static_cast<float>(sc[L].heightAt(self.time + std::max(0, self.duration), t)) * k;
        if(yS >= p0.y && yS <= judgeY) dl->AddLine(ImVec2(x0, yS), ImVec2(x1, yS), IM_COL32(ec.r, ec.g, ec.b, 220), 2.0f);
        if(self.duration > 0 && yE >= p0.y && yE <= judgeY){
            for(float x = x0; x < x1; x += 8.0f) dl->AddLine(ImVec2(x, yE), ImVec2(std::min(x1, x + 4.0f), yE), IM_COL32(ec.r, ec.g, ec.b, 160), 1.5f);
        }
    }
    // ノーツ
    if(pv.notes){
        for(const auto& n : *pv.notes){
            if(n.time + std::max(0, n.duration) < t - 50.0) continue;          // もう通り過ぎた
            if(n.time > t + EASE_PREVIEW_AHEAD_MS) continue;                    // ずっと先（画面の外）
            const int L = std::clamp(n.lane, 0, 5);
            const int W = std::clamp(n.width, 1, 6 - L);
            const float x0 = p0.x + laneW * L + 2.0f, x1 = p0.x + laneW * (L + W) - 2.0f;
            const SDL_Color c = noteColor(n.noteTypeInt);
            if(n.duration > 0){
                const float yH = (n.time <= t) ? judgeY : judgeY - static_cast<float>(sc[L].heightAt(n.time, t)) * k;
                const float yT = judgeY - static_cast<float>(sc[L].heightAt(n.time + n.duration, t)) * k;
                const float top = std::max(p0.y - 4.0f, std::min(yH, yT)), bot = std::min(judgeY, std::max(yH, yT));
                if(bot > top) dl->AddRectFilled(ImVec2(x0 + laneW * 0.15f, top), ImVec2(x1 - laneW * 0.15f, bot), IM_COL32(c.r, c.g, c.b, 90));
                if(n.time > t && yH >= p0.y - noteH && yH <= judgeY + noteH){
                    dl->AddRectFilled(ImVec2(x0, yH - noteH * 0.5f), ImVec2(x1, yH + noteH * 0.5f), IM_COL32(c.r, c.g, c.b, 255), 2.0f);
                }
                continue;
            }
            if(n.time < t) continue;
            const float y = judgeY - static_cast<float>(sc[L].heightAt(n.time, t)) * k;
            if(y < p0.y - noteH || y > judgeY + noteH) continue;
            dl->AddRectFilled(ImVec2(x0, y - noteH * 0.5f), ImVec2(x1, y + noteH * 0.5f), IM_COL32(c.r, c.g, c.b, 255), 2.0f);
        }
    }
    // 判定ライン
    dl->AddRectFilled(ImVec2(p0.x, judgeY - 1.5f), ImVec2(p1.x, judgeY + 1.5f), IM_COL32(0, 220, 255, 255));
    dl->PopClipRect();
    dl->AddRect(p0, p1, IM_COL32(80, 80, 110, 255), 0.0f, 0, 1.0f);
}

// イージングの欄。押すと EASING のウィンドウが開く。選び直した・形を変えたら true
//   label：右に出す名前（"イージング##ctxA" のように ## 以降で区別する）
//   curve：easing = 100（自分で作った曲線）のときの点（ウィンドウで作る）
//   preview：譜面のプレビューに使う（nullptr ならプレビューは出さない）
inline bool easingPicker(const char* label, int& easing, EaseCurve& curve, const EasePreview* preview = nullptr){
    struct OpenState{
        double openTime = 0.0;
        ImVec2 origin;
        int    selPt = -1;          // ② で選んでいる点
        bool   dragging = false;    // ② で点をドラッグしている
        char   name[64] = {};       // ② マイプリセットの名前
        double pvStart = 0.0;       // ③ プレビューを始めた時刻
        bool   scrollToSel = false; // ① 開いた最初に、選んでいるカードが見える所までスクロールする
    };
    static std::unordered_map<ImGuiID, OpenState> states;

    bool changed = false;
    ImGui::PushID(label);
    const ImGuiID key = ImGui::GetID("##easepick");

    // ----- 欄（ボタン）：小さなグラフ ＋ 名前 -----
    const float w = ImGui::CalcItemWidth();
    const float h = ImGui::GetFrameHeight();
    const ImVec2 b0 = ImGui::GetCursorScreenPos();
    if(ImGui::InvisibleButton("##easefield", ImVec2(w, h))){
        ImGui::OpenPopup("##easepick");
        OpenState& os = states[key];
        os.openTime = ImGui::GetTime();
        os.origin = ImVec2(b0.x + w, b0.y + h * 0.5f);
        os.selPt = -1;
        os.dragging = false;
        os.pvStart = ImGui::GetTime();
        os.scrollToSel = true;
    }
    const bool hov = ImGui::IsItemHovered();
    {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 b1(b0.x + w, b0.y + h);
        dl->AddRectFilled(b0, b1, hov ? IM_COL32(45, 45, 80, 255) : IM_COL32(30, 30, 50, 255), 3.0f);
        dl->AddRect(b0, b1, hov ? COL_ACCENT : IM_COL32(110, 110, 150, 255), 3.0f, 0, 1.0f);
        const float g = h - 8.0f;
        const ImVec2 g0(b0.x + 6.0f, b0.y + 4.0f), g1(b0.x + 6.0f + g * 1.4f, b0.y + 4.0f + g);
        float ymin, ymax;
        easeRange(easing, &curve, ymin, ymax);
        dl->PushClipRect(g0, g1, true);
        drawEaseGraph(dl, g0, g1, easing, &curve, COL_ACCENT, 1.5f, -1.0f, ymin, ymax);
        dl->PopClipRect();
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%s(%d)", easeName(easing).c_str(), easing);
        dl->AddText(ImVec2(b0.x + 14.0f + g * 1.4f, b0.y + (h - ImGui::GetTextLineHeight()) * 0.5f), IM_COL32(230, 230, 240, 255), buf);
    }
    // 右の名前（## より前だけ）
    {
        const char* end = std::strstr(label, "##");
        const std::string shown = end ? std::string(label, end) : std::string(label);
        if(!shown.empty()){
            ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
            ImGui::TextUnformatted(shown.c_str());
        }
    }

    // ----- EASING のウィンドウ -----
    const ImVec2 pad(18.0f, 16.0f);
    const float titleH = 30.0f;
    const ImVec2 winSize(EASE_WIN_W, EASE_WIN_H);
    OpenState& st = states[key];
    {
        // 欄の右に出す（画面からはみ出すなら左・上にずらす）
        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        ImVec2 pos(st.origin.x + 40.0f, st.origin.y - winSize.y * 0.5f);
        if(pos.x + winSize.x > disp.x - 8.0f) pos.x = st.origin.x - w - 40.0f - winSize.x;
        pos.x = std::clamp(pos.x, 8.0f, std::max(8.0f, disp.x - winSize.x - 8.0f));
        pos.y = std::clamp(pos.y, 8.0f, std::max(8.0f, disp.y - winSize.y - 8.0f));
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(winSize, ImGuiCond_Always);
    }
    ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(0, 0, 0, 0));   // 背景は自分で描く
    ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    if(ImGui::BeginPopup("##easepick", ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar)){
        const double ms = (ImGui::GetTime() - st.openTime) * 1000.0;
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        const float L = wp.x, T = wp.y, R = wp.x + ws.x, B = wp.y + ws.y;
        const double t1 = EASE_BEAM_MS, t2 = t1 + EASE_VERT_MS, t3 = t2 + EASE_HORZ_MS, t4 = t3 + EASE_BUILD_MS;

        // ===== 背景と出方（中身より先に描く。中身は上に重なる）=====
        {
            ImDrawList* fg = ImGui::GetForegroundDrawList();   // 光の線はウィンドウの外にも出るので、一番手前に描く
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRectFullScreen();
            // 欄に一番近い角
            const float cx = (std::fabs(st.origin.x - L) <= std::fabs(st.origin.x - R)) ? L : R;
            const float cy = (std::fabs(st.origin.y - T) <= std::fabs(st.origin.y - B)) ? T : B;
            const float ox = (cx == L) ? R : L;
            const float oy = (cy == T) ? B : T;
            auto ease3 = [](double t){ t = std::clamp(t, 0.0, 1.0); return static_cast<float>(1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t)); };
            const ImU32 lineCol = IM_COL32(200, 250, 255, 210);

            // ① 光の線（伸びきったら、枠ができる間にだんだん消える）
            if(ms < t3){
                const float e = ease3(ms / t1);
                const float fade = (ms < t1) ? 1.0f : static_cast<float>(1.0 - (ms - t1) / (t3 - t1));
                const ImVec2 tip(st.origin.x + (cx - st.origin.x) * e, st.origin.y + (cy - st.origin.y) * e);
                fg->AddLine(st.origin, tip, IM_COL32(200, 250, 255, static_cast<int>(210 * fade)), 2.0f);
                if(ms < t1) fg->AddRectFilled(ImVec2(tip.x - 3.0f, tip.y - 3.0f), ImVec2(tip.x + 3.0f, tip.y + 3.0f), IM_COL32(255, 255, 255, 220));
            }
            // ② 縦の辺
            if(ms >= t1 && ms < t2){
                const float e = ease3((ms - t1) / EASE_VERT_MS);
                dl->AddLine(ImVec2(cx, cy), ImVec2(cx, cy + (oy - cy) * e), lineCol, 2.0f);
            }
            if(ms >= t2){
                // ③ 横に広がる今の枠
                const float ex = (ms < t3) ? ease3((ms - t2) / EASE_HORZ_MS) : 1.0f;
                const float curX = cx + (ox - cx) * ex;
                const ImVec2 c0(std::min(cx, curX), T), c1(std::max(cx, curX), B);
                // ④ 生成の線（上 → 下）
                const float bp = (ms < t3) ? 0.0f : static_cast<float>(std::clamp((ms - t3) / EASE_BUILD_MS, 0.0, 1.0));
                const float scanY = T + (B - T) * bp;
                // まだできていない所：薄い斜線
                if(c1.x - c0.x > 1.0f && scanY < B){
                    dl->PushClipRect(ImVec2(c0.x, std::max(c0.y, scanY)), c1, true);
                    const float hh = c1.y - c0.y;
                    for(float kk = 0.0f; kk <= (c1.x - c0.x) + hh; kk += 16.0f){
                        dl->AddLine(ImVec2(c0.x + kk, c0.y), ImVec2(c0.x + kk - hh, c0.y + hh), IM_COL32(200, 250, 255, 40), 1.0f);
                    }
                    dl->PopClipRect();
                }
                // できた所：背景・枠
                if(bp > 0.0f){
                    dl->PushClipRect(ImVec2(L, T), ImVec2(R, scanY), true);
                    dl->AddRectFilled(ImVec2(L, T), ImVec2(R, B), IM_COL32(14, 14, 26, 245));
                    dl->AddRect(ImVec2(L + 1.5f, T + 1.5f), ImVec2(R - 1.5f, B - 1.5f), COL_ACCENT, 0.0f, 0, 3.0f);
                    dl->PopClipRect();
                    // 生成の先頭：横の光の線と、そのすぐ上のグリッチ（ずれた色の帯）
                    if(bp < 1.0f){
                        const uint32_t seed = static_cast<uint32_t>(ImGui::GetTime() * 1000.0 / 30.0);
                        for(int b = 0; b < 8; b++){
                            const uint32_t kk = seed * 977u + static_cast<uint32_t>(b) * 131u;
                            const float y0 = scanY - 4.0f - easeHash01(kk) * 46.0f;
                            if(y0 < T) continue;
                            const float hb = 2.0f + easeHash01(kk * 3u) * 6.0f;
                            const float x0 = L + easeHash01(kk * 5u) * (R - L) * 0.6f;
                            const float x1 = std::min(R, x0 + 40.0f + easeHash01(kk * 7u) * (R - L) * 0.5f);
                            const float sh = (easeHash01(kk * 11u) * 2.0f - 1.0f) * 14.0f;
                            dl->AddRectFilled(ImVec2(x0 + sh - 4.0f, y0), ImVec2(x1 + sh - 4.0f, y0 + hb), IM_COL32(255, 40, 60, 110));
                            dl->AddRectFilled(ImVec2(x0 + sh + 4.0f, y0), ImVec2(x1 + sh + 4.0f, y0 + hb), IM_COL32(40, 200, 255, 110));
                            dl->AddRectFilled(ImVec2(x0 + sh, y0), ImVec2(x1 + sh, y0 + hb), IM_COL32(200, 230, 255, 90));
                        }
                        dl->AddRectFilled(ImVec2(c0.x, scanY - 5.0f), ImVec2(c1.x, scanY + 5.0f), IM_COL32(200, 250, 255, 70));
                        dl->AddRectFilled(ImVec2(c0.x, scanY - 1.0f), ImVec2(c1.x, scanY + 1.0f), IM_COL32(255, 255, 255, 230));
                    }
                }
                // 生成が終わるまでは、枠を光の線で描く
                if(ms < t4) dl->AddRect(c0, c1, lineCol, 0.0f, 0, 2.0f);
            }
            dl->PopClipRect();
        }

        // ===== 中身（できあがってから、だんだん濃く）=====
        if(ms >= t4){
            const float fade = static_cast<float>(std::clamp((ms - t4) / EASE_FADE_MS, 0.0, 1.0));
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(0.01f, fade));
            const double loop = std::fmod(ImGui::GetTime() * 1000.0, EASE_LOOP_MS);
            const float dotT = static_cast<float>(std::clamp((loop - 200.0) / (EASE_LOOP_MS - 600.0), 0.0, 1.0));

            // ----- 見出し -----
            {
                ImGui::TextColored(ImVec4(0.0f, 0.86f, 1.0f, 1.0f), "EASING");
                ImGui::SameLine(0.0f, 16.0f);
                ImGui::Text("%s (%d)", easeName(easing).c_str(), easing);
                ImGui::SameLine(0.0f, 16.0f);
                ImGui::TextDisabled("選んだ形は、そのままイベントに入ります");
                ImGui::SameLine(EASE_WIN_W - pad.x - 90.0f);
                if(ImGui::Button("閉じる##ease", ImVec2(90.0f, 0.0f))) ImGui::CloseCurrentPopup();
            }
            const float contentH = EASE_WIN_H - pad.y * 2.0f - titleH - 6.0f;

            // ===== ① プリセット =====
            ImGui::BeginChild("##easelist", ImVec2(EASE_LIST_W, contentH), true);
            {
                const float gap = 8.0f;
                const float cardW = (ImGui::GetContentRegionAvail().x - gap * 2.0f) / 3.0f;
                auto card = [&](const char* id, const char* name, const char* desc, int ez, const EaseCurve* cv, bool sel) -> int{
                    // 戻り値：0 = 何もなし、1 = 左クリック、2 = 右クリック
                    int res = 0;
                    const ImVec2 q0 = ImGui::GetCursorScreenPos(), q1(q0.x + cardW, q0.y + EASE_CARD_H);
                    if(ImGui::InvisibleButton(id, ImVec2(cardW, EASE_CARD_H))) res = 1;   // 左クリック
                    if(ImGui::IsItemClicked(ImGuiMouseButton_Right)) res = 2;            // 右クリック
                    if(sel && st.scrollToSel) ImGui::SetScrollHereY(0.3f);               // 開いた最初：選んでいるカードまでスクロール
                    const bool h2 = ImGui::IsItemHovered();
                    if(h2 && desc && desc[0]) ImGui::SetTooltip("%s", desc);
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    dl->AddRectFilled(q0, q1, h2 ? IM_COL32(40, 40, 72, 255) : IM_COL32(24, 24, 40, 255), 4.0f);
                    dl->AddRect(q0, q1, sel ? COL_ACCENT : (h2 ? IM_COL32(150, 200, 255, 255) : IM_COL32(80, 80, 110, 255)), 4.0f, 0, sel ? 3.0f : 1.5f);
                    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.78f, ImVec2(q0.x + 7.0f, q0.y + 5.0f),
                                sel ? IM_COL32(0, 230, 255, 255) : IM_COL32(235, 235, 245, 255), name);
                    const ImVec2 g0(q0.x + 10.0f, q0.y + 26.0f), g1(q1.x - 10.0f, q1.y - 8.0f);
                    dl->AddRectFilled(g0, g1, IM_COL32(10, 10, 20, 255));
                    float ymin, ymax;
                    easeRange(ez, cv, ymin, ymax);
                    const float span = ymax - ymin;
                    const float y0l = g1.y - (g1.y - g0.y) * (0.0f - ymin) / span, y1l = g1.y - (g1.y - g0.y) * (1.0f - ymin) / span;
                    dl->AddLine(ImVec2(g0.x, y0l), ImVec2(g1.x, y0l), IM_COL32(70, 70, 100, 255), 1.0f);
                    dl->AddLine(ImVec2(g0.x, y1l), ImVec2(g1.x, y1l), IM_COL32(70, 70, 100, 255), 1.0f);
                    drawEaseGraph(dl, g0, g1, ez, cv, sel ? COL_ACCENT : IM_COL32(150, 200, 255, 255), 2.0f, (h2 || sel) ? dotT : -1.0f, ymin, ymax);
                    return res;
                };
                auto familyTitle = [&](const char* name){
                    ImGui::Spacing();
                    ImGui::TextColored(ImVec4(0.6f, 0.8f, 1.0f, 1.0f), "%s", name);
                };
                const char* lastFamily = "";
                int col = 0;
                for(const auto& p : EASE_PRESETS){
                    if(std::strcmp(p.family, lastFamily) != 0){
                        if(col != 0) col = 0;
                        familyTitle(p.family);
                        lastFamily = p.family;
                    }
                    if(col > 0) ImGui::SameLine(0.0f, gap);
                    char id[16];
                    std::snprintf(id, sizeof(id), "##pre%d", p.id);
                    char nm[48];
                    std::snprintf(nm, sizeof(nm), "%s (%d)", p.name, p.id);
                    if(card(id, nm, p.desc, p.id, nullptr, easing == p.id) == 1){
                        easing = p.id;
                        st.selPt = -1;
                        changed = true;
                    }
                    col = (col + 1) % 3;
                }
                // マイプリセット
                familyTitle("マイプリセット");
                auto& ups = userEasePresets();
                if(ups.empty()) ImGui::TextDisabled("まだありません（② で作って、名前を付けて保存）");
                int removeIdx = -1;
                col = 0;
                for(size_t i = 0; i < ups.size(); i++){
                    if(col > 0) ImGui::SameLine(0.0f, gap);
                    char id[40];
                    std::snprintf(id, sizeof(id), "##user%zu", i);
                    const bool sel = (easing == EASE_CUSTOM && curve == ups[i].curve);
                    const int r = card(id, ups[i].name.c_str(), "クリック：使う　右クリック：消す", EASE_CUSTOM, &ups[i].curve, sel);
                    if(r == 1){
                        easing = EASE_CUSTOM;
                        curve = ups[i].curve;
                        st.selPt = -1;
                        changed = true;
                    }
                    else if(r == 2){
                        removeIdx = static_cast<int>(i);
                    }
                    col = (col + 1) % 3;
                }
                if(removeIdx >= 0){
                    ups.erase(ups.begin() + removeIdx);
                    saveUserEasePresets();
                }
                st.scrollToSel = false;
            }
            ImGui::EndChild();

            // ===== ② 自分で作る =====
            ImGui::SameLine();
            ImGui::BeginChild("##easeedit", ImVec2(EASE_EDIT_W, contentH), true);
            {
                const bool custom = (easing == EASE_CUSTOM && curve.pts.size() >= 2);
                ImGui::TextColored(ImVec4(0.6f, 0.8f, 1.0f, 1.0f), "自分で作る");
                ImGui::TextDisabled("ダブルクリック：点を足す　ドラッグ：動かす　右クリック：消す");
                ImGui::TextDisabled("Shift を押しながらドラッグ：0.05 ごとにそろえる");

                const ImVec2 c0 = ImGui::GetCursorScreenPos();
                const ImVec2 csz(ImGui::GetContentRegionAvail().x, EASE_CANVAS_H);
                const ImVec2 c1(c0.x + csz.x, c0.y + csz.y);
                ImGui::InvisibleButton("##canvas", csz, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
                const bool cHov = ImGui::IsItemHovered();
                const bool cAct = ImGui::IsItemActivated();
                const bool cRight = ImGui::IsItemClicked(ImGuiMouseButton_Right);
                // グラフの内側（余白を少し取る）
                const ImVec2 g0(c0.x + 28.0f, c0.y + 10.0f), g1(c1.x - 12.0f, c1.y - 22.0f);
                auto toScreen = [&](double x, double y){
                    return ImVec2(g0.x + (g1.x - g0.x) * static_cast<float>(x),
                                  g1.y - (g1.y - g0.y) * (static_cast<float>(y) - EASE_YMIN) / (EASE_YMAX - EASE_YMIN));
                };
                auto toUnit = [&](ImVec2 m, double& x, double& y){
                    x = (m.x - g0.x) / (g1.x - g0.x);
                    y = EASE_YMIN + (g1.y - m.y) / (g1.y - g0.y) * (EASE_YMAX - EASE_YMIN);
                };
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(c0, c1, IM_COL32(10, 10, 20, 255), 4.0f);
                // 目盛り：横 0.1 ごと、縦 0.25 ごと（0 と 1 は明るく）
                for(int i = 0; i <= 10; i++){
                    const float x = g0.x + (g1.x - g0.x) * i / 10.0f;
                    dl->AddLine(ImVec2(x, g0.y), ImVec2(x, g1.y), IM_COL32(40, 40, 60, 255), 1.0f);
                }
                for(int i = 0; i <= 8; i++){
                    const float v = EASE_YMIN + (EASE_YMAX - EASE_YMIN) * i / 8.0f;
                    const float y = toScreen(0.0, v).y;
                    const bool main = std::fabs(v) < 1e-3f || std::fabs(v - 1.0f) < 1e-3f;
                    dl->AddLine(ImVec2(g0.x, y), ImVec2(g1.x, y), main ? IM_COL32(90, 90, 130, 255) : IM_COL32(40, 40, 60, 255), main ? 1.5f : 1.0f);
                    if(main){
                        char lb[8];
                        std::snprintf(lb, sizeof(lb), "%d", static_cast<int>(std::lround(v)));
                        dl->AddText(ImVec2(c0.x + 8.0f, y - ImGui::GetTextLineHeight() * 0.5f), IM_COL32(150, 150, 180, 255), lb);
                    }
                }
                dl->AddText(ImVec2(g0.x, g1.y + 4.0f), IM_COL32(120, 120, 150, 255), "始め");
                dl->AddText(ImVec2(g1.x - 30.0f, g1.y + 4.0f), IM_COL32(120, 120, 150, 255), "終わり");

                // 触った：プリセットなら、その形の点から作り始める
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                int hovPt = -1;
                if(custom){
                    float best = EASE_PICK_PX * EASE_PICK_PX;
                    for(size_t i = 0; i < curve.pts.size(); i++){
                        const ImVec2 q = toScreen(curve.pts[i].x, curve.pts[i].y);
                        const float d = (q.x - mouse.x) * (q.x - mouse.x) + (q.y - mouse.y) * (q.y - mouse.y);
                        if(d <= best){ best = d; hovPt = static_cast<int>(i); }
                    }
                }
                if(cAct && ImGui::IsMouseDown(ImGuiMouseButton_Left)){
                    if(!custom){
                        curve = speedease::presetToCurve(speedease::usable(easing, nullptr) ? easing : 1);
                        easing = EASE_CUSTOM;
                        changed = true;
                        st.selPt = -1;
                    }
                    else if(hovPt >= 0){
                        st.selPt = hovPt;
                        st.dragging = true;
                    }
                    else if(ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)){
                        double x, y;
                        toUnit(mouse, x, y);
                        x = std::clamp(x, 0.001, 0.999);
                        y = std::clamp(y, static_cast<double>(EASE_YMIN), static_cast<double>(EASE_YMAX));
                        size_t at = 1;
                        while(at < curve.pts.size() - 1 && curve.pts[at].x < x) at++;
                        curve.pts.insert(curve.pts.begin() + at, EasePoint{x, y, false});
                        st.selPt = static_cast<int>(at);
                        st.dragging = true;
                        changed = true;
                    }
                    else{
                        st.selPt = -1;
                    }
                }
                if(!ImGui::IsMouseDown(ImGuiMouseButton_Left)) st.dragging = false;
                if(easing == EASE_CUSTOM && st.dragging && st.selPt > 0 && st.selPt < static_cast<int>(curve.pts.size()) - 1){
                    double x, y;
                    toUnit(mouse, x, y);
                    if(ImGui::GetIO().KeyShift){ x = std::round(x * 20.0) / 20.0; y = std::round(y * 20.0) / 20.0; }
                    EasePoint& p = curve.pts[st.selPt];
                    const double lo = curve.pts[st.selPt - 1].x, hi = curve.pts[st.selPt + 1].x;
                    const double nx = std::clamp(x, lo, hi);
                    const double ny = std::clamp(y, static_cast<double>(EASE_YMIN), static_cast<double>(EASE_YMAX));
                    if(nx != p.x || ny != p.y){ p.x = nx; p.y = ny; changed = true; }
                }
                // 右クリック：点を消す（最初と最後の点は消さない）
                if(cRight && easing == EASE_CUSTOM && hovPt > 0 && hovPt < static_cast<int>(curve.pts.size()) - 1){
                    curve.pts.erase(curve.pts.begin() + hovPt);
                    st.selPt = -1;
                    st.dragging = false;
                    changed = true;
                }

                // 曲線と点
                dl->PushClipRect(c0, c1, true);
                if(easing == EASE_CUSTOM && curve.pts.size() >= 2){
                    drawEaseGraph(dl, g0, g1, EASE_CUSTOM, &curve, COL_ACCENT, 2.5f, dotT, EASE_YMIN, EASE_YMAX);
                    for(size_t i = 0; i < curve.pts.size(); i++){
                        const ImVec2 q = toScreen(curve.pts[i].x, curve.pts[i].y);
                        const bool fixed = (i == 0 || i + 1 == curve.pts.size());
                        const bool sel = static_cast<int>(i) == st.selPt;
                        const ImU32 pc = fixed ? IM_COL32(140, 140, 160, 255) : (sel ? IM_COL32(255, 220, 80, 255) : IM_COL32(255, 255, 255, 255));
                        if(curve.pts[i].corner){
                            dl->AddRectFilled(ImVec2(q.x - 5.0f, q.y - 5.0f), ImVec2(q.x + 5.0f, q.y + 5.0f), pc);   // 角の点は四角
                        }
                        else{
                            dl->AddCircleFilled(q, 5.5f, pc);
                        }
                        if(static_cast<int>(i) == hovPt || sel) dl->AddCircle(q, 9.0f, IM_COL32(0, 200, 255, 200), 0, 2.0f);
                    }
                }
                else{
                    float ymin = EASE_YMIN, ymax = EASE_YMAX;
                    drawEaseGraph(dl, g0, g1, easing, &curve, IM_COL32(150, 200, 255, 140), 2.0f, dotT, ymin, ymax);
                    if(cHov){
                        const char* msg = "クリックすると、この形の点から作り始めます";
                        const ImVec2 ts = ImGui::CalcTextSize(msg);
                        dl->AddRectFilled(ImVec2((c0.x + c1.x - ts.x) * 0.5f - 8.0f, c0.y + 14.0f), ImVec2((c0.x + c1.x + ts.x) * 0.5f + 8.0f, c0.y + 20.0f + ts.y),
                                          IM_COL32(0, 0, 0, 180), 4.0f);
                        dl->AddText(ImVec2((c0.x + c1.x - ts.x) * 0.5f, c0.y + 17.0f), IM_COL32(230, 230, 240, 255), msg);
                    }
                }
                dl->PopClipRect();
                dl->AddRect(c0, c1, IM_COL32(80, 80, 110, 255), 4.0f, 0, 1.0f);

                // 選んだ点の数値・角
                ImGui::Spacing();
                if(easing == EASE_CUSTOM && st.selPt >= 0 && st.selPt < static_cast<int>(curve.pts.size())){
                    EasePoint& p = curve.pts[st.selPt];
                    const bool fixed = (st.selPt == 0 || st.selPt + 1 == static_cast<int>(curve.pts.size()));
                    ImGui::Text("点 #%d", st.selPt);
                    ImGui::SameLine();
                    if(fixed) ImGui::TextDisabled("（最初・最後の点は動かせません）");
                    ImGui::PushItemWidth(120.0f);
                    float fx = static_cast<float>(p.x), fy = static_cast<float>(p.y);
                    ImGui::BeginDisabled(fixed);
                    if(ImGui::DragFloat("時間##ept", &fx, 0.002f, 0.0f, 1.0f, "%.3f")){
                        p.x = std::clamp(static_cast<double>(fx), curve.pts[st.selPt - 1].x, curve.pts[st.selPt + 1].x);
                        changed = true;
                    }
                    ImGui::SameLine();
                    if(ImGui::DragFloat("変化##ept", &fy, 0.005f, EASE_YMIN, EASE_YMAX, "%.3f")){
                        p.y = std::clamp(static_cast<double>(fy), static_cast<double>(EASE_YMIN), static_cast<double>(EASE_YMAX));
                        changed = true;
                    }
                    ImGui::EndDisabled();
                    ImGui::PopItemWidth();
                    if(ImGui::Checkbox("角（この点の両側をまっすぐな線にする）##ept", &p.corner)) changed = true;
                }
                else{
                    ImGui::TextDisabled("点をクリックで選ぶと、数値と「角」を変えられます");
                }
                if(ImGui::Button("直線から作り直す##ease")){
                    curve.pts = {{0.0, 0.0, true}, {1.0, 1.0, true}};
                    easing = EASE_CUSTOM;
                    st.selPt = -1;
                    changed = true;
                }
                ImGui::SameLine();
                ImGui::BeginDisabled(easing != EASE_CUSTOM);
                if(ImGui::Button("全部の点をなめらかに##ease")){
                    for(auto& p : curve.pts) p.corner = false;
                    changed = true;
                }
                ImGui::EndDisabled();

                // マイプリセットに保存（同じ名前があれば上書き）
                ImGui::Separator();
                ImGui::PushItemWidth(220.0f);
                ImGui::InputTextWithHint("##easename", "マイプリセットの名前", st.name, sizeof(st.name));
                ImGui::PopItemWidth();
                ImGui::SameLine();
                ImGui::BeginDisabled(easing != EASE_CUSTOM || st.name[0] == '\0');
                if(ImGui::Button("マイプリセットに保存##ease")){
                    auto& ups = userEasePresets();
                    auto it = std::find_if(ups.begin(), ups.end(), [&](const UserEasePreset& u){ return u.name == st.name; });
                    if(it != ups.end()) it->curve = curve;
                    else ups.push_back({st.name, curve});
                    saveUserEasePresets();
                }
                ImGui::EndDisabled();
            }
            ImGui::EndChild();

            // ===== ③ プレビュー =====
            ImGui::SameLine();
            ImGui::BeginChild("##easepv", ImVec2(0.0f, contentH), true);
            {
                ImGui::TextColored(ImVec4(0.6f, 0.8f, 1.0f, 1.0f), "プレビュー");
                if(preview && preview->notes && preview->events){
                    const EditorSpeedEvent& ev = preview->self;
                    const double tFrom = ev.time - EASE_PREVIEW_PRE_MS;
                    const double tTo   = ev.time + std::max(0, ev.duration) + EASE_PREVIEW_POST_MS;
                    const double len   = std::max(1.0, tTo - tFrom);
                    const double t     = tFrom + std::fmod((ImGui::GetTime() - st.pvStart) * 1000.0, len);
                    ImGui::TextDisabled("前後の譜面をくり返し流します（音なし）");
                    const ImVec2 p0 = ImGui::GetCursorScreenPos();
                    const ImVec2 sz(ImGui::GetContentRegionAvail().x, ImGui::GetContentRegionAvail().y - 84.0f);
                    ImGui::Dummy(sz);
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    drawEasePreviewLanes(dl, p0, sz, *preview, easing, curve, t);

                    // 時間のバー（イベントが変化している間を色で）
                    const ImVec2 q0 = ImGui::GetCursorScreenPos();
                    const float bw = ImGui::GetContentRegionAvail().x;
                    const ImVec2 q1(q0.x + bw, q0.y + 8.0f);
                    const SDL_Color ec = speedEventColor(ev.isB);
                    auto bx = [&](double tt){ return q0.x + bw * static_cast<float>((tt - tFrom) / len); };
                    dl->AddRectFilled(q0, q1, IM_COL32(30, 30, 50, 255), 3.0f);
                    dl->AddRectFilled(ImVec2(bx(ev.time), q0.y), ImVec2(std::max(bx(ev.time) + 2.0f, bx(ev.time + std::max(0, ev.duration))), q1.y),
                                      IM_COL32(ec.r, ec.g, ec.b, 160), 3.0f);
                    dl->AddLine(ImVec2(bx(t), q0.y - 3.0f), ImVec2(bx(t), q1.y + 3.0f), IM_COL32(255, 255, 255, 255), 2.0f);
                    ImGui::Dummy(ImVec2(bw, 12.0f));
                    ImGui::Text("%.2f s", t / 1000.0);
                    ImGui::SameLine();
                    ImGui::TextColored(ImVec4(ec.r / 255.0f, ec.g / 255.0f, ec.b / 255.0f, 1.0f), "%s → %.2f", speedEventName(ev.isB), ev.target);
                    if(ImGui::Button("最初から##easepv")) st.pvStart = ImGui::GetTime();
                }
                else{
                    ImGui::TextDisabled("ここではプレビューできません");
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    ImGui::PopID();
    return changed;
}

// =====================================================================
//  false ノーツのプレビュー（ヘッドをクリック／NOTE の「プレビュー」で開くウィンドウの中身）
//    プレイ画面（1920 × 1080）のレーンの部分を、そのまま縮めた絵にする（size は 16:9）。
//    レーンの傾け方は、プレイの LaneTilt.h・TiltProjection.h とまったく同じ式・同じ数（視点の距離 1400、
//    傾けるほど全体を大きくする zoom、ノーツの太さを保つ thicknessScale、手前で止める dMin）を使うので、
//    同じ傾きなら、ノーツの画面の上の y（と x・大きさ）はプレイと一致する（縮めた倍率 k を掛けただけ）
//    ・時刻 t に見えている false ノーツを、プレイと同じ式（Play/FalseNotes.h）の位置・見た目・出方で描く
//      highlight[i] が 1 のもの（範囲選択したもの・クリックしたもの）は濃く、それ以外は showAll のときだけ薄く
//    ・レーンの傾き tiltDeg（プレイと同じ式）：判定ラインからの高さ d、真ん中からの横のずれ dx の点は
//          s = C ÷ (C + d·sinθ)、zoom = 1 + 405·sinθ ÷ C
//          画面の x = 960 + dx·s·zoom、画面の y = 810 − d·cosθ·s·zoom
//          （d は手前で −0.7·C ÷ sinθ より小さくしない）
//      ノーツの太さは 30px × thicknessScale（傾けても幅との割合を変えない）。判定枠も同じ
//    ・レーンは奥（地平線まで）と手前（プレビューの下の端の外まで）の延長線上まで描く
// =====================================================================
//    ・平面描画（posMode = 2）のノーツは、プレイと同じく遠近を付けずに描く（x = 960 + dx·zoom、y = 810 − d·zoom、太さは 30px のまま）
//    ・baseH(f, t)：その false ノーツの、時刻 t の「出現した位置の高さ」（px 固定なら y、スナップなら流れていく高さ）
inline void drawFalsePreview(ImDrawList* dl, ImVec2 p0, ImVec2 size, const std::vector<EditorFalseNote>& fns,
                             const std::vector<char>& highlight, bool showAll, double t, float tiltDeg,
                             const std::function<double(const EditorFalseNote&, double)>& baseH){
    constexpr float PLAY_JUDGE_Y = 810.0f, PLAY_CENTER_X = 960.0f, PLAY_LANE_W = 120.0f, PLAY_HEAD_H = 30.0f;
    constexpr float CAM = 1400.0f;
    const float k  = size.x / 1920.0f;                       // プレイの 1px → プレビューの何 px か（size は 16:9）
    const float cx = p0.x + PLAY_CENTER_X * k;
    const float jy = p0.y + PLAY_JUDGE_Y * k;
    const float th = tiltDeg * 3.14159265f / 180.0f;
    const float sn = std::sin(th), cs = std::cos(th);
    const bool  tilted = tiltDeg >= 0.05f;                                   // LaneTilt::active と同じ
    const float zoom = tilted ? 1.0f + 405.0f * sn / CAM : 1.0f;             // LaneTilt::zoomFor と同じ
    const float dMin = tilted ? -0.7f * CAM / std::max(sn, 1e-6f) : -1e9f;  // TiltProjection の dMin と同じ
    // プレイの座標 (x, y) → プレビューの画面の位置（TiltProjection::map と同じ式 × k）
    //   flatNow：今描いているのが平面描画のノーツ（遠近を付けない。zoom だけ掛ける）
    bool flatNow = false;
    auto proj = [&](float px, float py) -> ImVec2{
        if(!tilted) return ImVec2(cx + (px - PLAY_CENTER_X) * k, jy - (PLAY_JUDGE_Y - py) * k);
        if(flatNow) return ImVec2(cx + (px - PLAY_CENTER_X) * zoom * k, jy - (PLAY_JUDGE_Y - py) * zoom * k);
        const float d = std::max(PLAY_JUDGE_Y - py, dMin);
        const float s = CAM / (CAM + d * sn);
        return ImVec2(cx + (px - PLAY_CENTER_X) * s * zoom * k, jy - d * cs * s * zoom * k);
    };
    // ノーツ・判定枠の太さ（LaneTilt::thicknessScale と同じ）：判定ラインからの高さ d の所
    auto headHAt = [&](float d) -> float{
        if(!tilted) return PLAY_HEAD_H;
        const float s = CAM / (CAM + d * sn);
        return PLAY_HEAD_H / std::max(cs * s, 0.01f);
    };
    auto quad = [&](float x0, float y0, float x1, float y1, ImU32 c){   // プレイの座標の四角を描く
        dl->AddQuadFilled(proj(x0, y0), proj(x1, y0), proj(x1, y1), proj(x0, y1), c);
    };

    dl->PushClipRect(p0, ImVec2(p0.x + size.x, p0.y + size.y), true);
    dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + size.y), IM_COL32(58, 58, 82, 255));

    // レーンの奥と手前の端（プレイの y）
    //   奥：とても遠く（傾けると地平線の近くまで、傾けないとプレビューの上の外まで）
    //   手前：プレビューの下の端より外。傾けたときは視点の手前で止める（それより手前は視点の後ろになる）
    const float farY  = PLAY_JUDGE_Y - 200000.0f;   // 判定ラインから 200000px 奥
    const float nearY = PLAY_JUDGE_Y + 20000.0f;   // 手前（傾けたときは dMin で止まる）
    const float laneLeft = PLAY_CENTER_X - PLAY_LANE_W * 3.0f;
    quad(laneLeft, farY, laneLeft + PLAY_LANE_W * 6.0f, nearY, IM_COL32(4, 4, 10, 255));
    for(int i = 0; i <= 6; i++){
        const float x = laneLeft + PLAY_LANE_W * i;
        dl->AddLine(proj(x, farY), proj(x, nearY), IM_COL32(140, 200, 230, 120), 1.0f);
    }
    dl->AddLine(proj(laneLeft, PLAY_JUDGE_Y), proj(laneLeft + PLAY_LANE_W * 6.0f, PLAY_JUDGE_Y), IM_COL32(150, 220, 255, 230), 2.0f);

    // 判定枠（レーンごとの枠。太さはプレイと同じく判定ラインの所の thicknessScale）
    {
        const float jh = headHAt(0.0f);
        for(int i = 0; i < 6; i++){
            const float bx0 = laneLeft + PLAY_LANE_W * i + 2.0f, bx1 = bx0 + PLAY_LANE_W - 4.0f;
            const float by0 = PLAY_JUDGE_Y - jh * 0.5f, by1 = PLAY_JUDGE_Y + jh * 0.5f;
            dl->AddQuad(proj(bx0, by0), proj(bx1, by0), proj(bx1, by1), proj(bx0, by1), IM_COL32(150, 220, 255, 200), 1.2f);
        }
    }

    // false ノーツ
    const uint32_t slot = static_cast<uint32_t>(ImGui::GetTime() * 1000.0 / 70.0);   // プレイと同じく 70ms ごとに形が変わる
    for(size_t ni = 0; ni < fns.size(); ni++){
        const bool isSel = ni < highlight.size() && highlight[ni];
        if(!showAll && !isSel) continue;
        const EditorFalseNote& f = fns[ni];
        if(t < f.start || t >= f.end) continue;
        const double e = t - f.start;
        flatNow = (f.posMode == 2);
        int type = f.type;
        bool isLong = f.isLong;
        for(const auto& l : f.changes){
            if(l.time > t) break;
            type = l.type;
            isLong = l.isLong;
        }
        SDL_Color c = noteColor(type);
        const int baseA = isSel ? 255 : 110;   // 選んでいないものは薄く
        const double a = f.dirDeg * 3.14159265358979 / 180.0;
        const float ncx = laneLeft + static_cast<float>(f.x) * PLAY_LANE_W + static_cast<float>(std::sin(a) * f.speed * e);
        const float ncy = PLAY_JUDGE_Y - static_cast<float>(baseH(f, t)) - static_cast<float>(std::cos(a) * f.speed * e);
        const float x0 = ncx + 8.0f, x1 = ncx + f.width * PLAY_LANE_W - 8.0f;
        const float noteH = flatNow ? PLAY_HEAD_H : headHAt(PLAY_JUDGE_Y - ncy);   // プレイと同じ太さ
        const float headTop = ncy - noteH * 0.5f, headBot = ncy + noteH * 0.5f;
        const float top = (isLong && f.longPx > 0.0) ? headTop - static_cast<float>(f.longPx) : headTop;

        double vis = 1.0;
        if(f.appear == 1 && f.appearMs > 0 && e < f.appearMs) vis = e / f.appearMs;
        const double left = f.end - t;
        if(f.disappear == 1 && f.disappearMs > 0 && left < f.disappearMs) vis = std::min(vis, left / f.disappearMs);

        if(vis >= 1.0){
            // ブラウン管を通したような見た目（Play/FalseNotes.h と同じ）：赤・青のにじみ → 少し薄い本体 → 走査線
            const int ca = baseA * 82 / 100;
            quad(x0 - 2.0f, top, x1 - 2.0f, headBot, IM_COL32(255, 60, 90, baseA * 22 / 100));
            quad(x0 + 2.0f, top, x1 + 2.0f, headBot, IM_COL32(60, 200, 255, baseA * 22 / 100));
            if(top < headTop){
                quad(x0, top, x1, ncy, IM_COL32(c.r, c.g, c.b, ca));
                const float iw = (x1 - x0) * 0.3f, ix = x0 + (x1 - x0 - iw) * 0.5f;
                quad(ix, top + 8.0f, ix + iw, headTop - 8.0f, IM_COL32(c.r * 6 / 10, c.g * 6 / 10, c.b * 6 / 10, ca));
            }
            quad(x0, headTop, x1, headBot, IM_COL32(c.r, c.g, c.b, ca));
            const float off = static_cast<float>(std::fmod(ImGui::GetTime() * 6.0, 3.0));
            for(float ly = top + off; ly < headBot; ly += 3.0f) quad(x0, ly, x1, ly + 1.0f, IM_COL32(0, 0, 0, baseA * 30 / 100));
            continue;
        }
        // グリッチ：横の太い帯に切って、ばらばらに出す・大きくずらす・赤と青に分ける（プレイと同じ）
        const float strength = static_cast<float>(1.0 - vis);
        const int bands = std::max(3, static_cast<int>((headBot - top) / (noteH / 3.0f)));
        const float bh = (headBot - top) / bands;
        for(int b = 0; b < bands; b++){
            const uint32_t kk = slot * 977u + static_cast<uint32_t>(ni) * 7919u + static_cast<uint32_t>(b) * 131u;
            if(easeHash01(kk) >= vis) continue;
            const float y0 = top + bh * b;
            const float sh = (easeHash01(kk * 3u + 1u) < 0.7f) ? (easeHash01(kk * 7u + 5u) * 2.0f - 1.0f) * 46.0f * strength : 0.0f;
            const float d = 14.0f * strength;
            const int ra = static_cast<int>(170 * strength * baseA / 255);
            quad(x0 + sh - d, y0, x1 + sh - d, y0 + bh + 0.5f, IM_COL32(255, 40, 60, ra));
            quad(x0 + sh + d, y0, x1 + sh + d, y0 + bh + 0.5f, IM_COL32(40, 200, 255, ra));
            quad(x0 + sh, y0, x1 + sh, y0 + bh + 0.5f, IM_COL32(c.r, c.g, c.b, static_cast<int>(baseA * (0.6f + 0.4f * easeHash01(kk * 13u + 3u)))));
        }
    }
    dl->PopClipRect();
}

// =====================================================================
//  高さ(px) の欄
//    欄（今の値のボタン）をクリックすると、横にウィンドウが開く。中身は
//    ・レーンの小さな図：判定ラインと、その高さの所にノーツ（幅・横の位置もそのノーツのもの）と目盛り。
//      図の上をクリック・ドラッグしても高さが変わる
//    ・バー（0 〜 FALSE_HEIGHT_MAX）、−・＋ ボタン（10px ずつ。Shift を押しながらは 1px ずつ）
//    ・px の数の欄：クリックするとキーボードで打てる
//    変えた値はすぐノーツに入る（ウィンドウを閉じる必要はない）
// =====================================================================
inline constexpr double FALSE_HEIGHT_MAX = 1500.0;
inline constexpr double FALSE_HEIGHT_MIN = -500.0;    // 高さのウィンドウの図の下の端（マイナス = 判定ラインより下）
inline constexpr double FALSE_PX_MIN     = -2000.0;   // px 固定で置ける一番下（配置のウィンドウ・ドラッグ）

inline bool heightPicker(const char* label, EditorFalseNote& f){
    bool changed = false;
    ImGui::PushID(label);
    const float w = ImGui::CalcItemWidth();
    const float h = ImGui::GetFrameHeight();
    const ImVec2 b0 = ImGui::GetCursorScreenPos();
    if(ImGui::InvisibleButton("##hfield", ImVec2(w, h))){
        ImGui::OpenPopup("##hpick");
        ImGui::SetNextWindowPos(ImVec2(b0.x + w + 30.0f, std::max(8.0f, b0.y - 200.0f)), ImGuiCond_Always);
    }
    {
        const bool hov = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 b1(b0.x + w, b0.y + h);
        dl->AddRectFilled(b0, b1, hov ? IM_COL32(45, 45, 80, 255) : IM_COL32(30, 30, 50, 255), 3.0f);
        dl->AddRect(b0, b1, hov ? COL_ACCENT : IM_COL32(110, 110, 150, 255), 3.0f, 0, 1.0f);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.0f px", f.y);
        dl->AddText(ImVec2(b0.x + 8.0f, b0.y + (h - ImGui::GetTextLineHeight()) * 0.5f), IM_COL32(230, 230, 240, 255), buf);
        // 右の小さな印：レーンの中の高さの位置
        const float mx0 = b1.x - 22.0f, mx1 = b1.x - 6.0f;
        dl->AddRectFilled(ImVec2(mx0, b0.y + 3.0f), ImVec2(mx1, b1.y - 3.0f), IM_COL32(10, 10, 20, 255));
        const float r = static_cast<float>(std::clamp((f.y - FALSE_HEIGHT_MIN) / (FALSE_HEIGHT_MAX - FALSE_HEIGHT_MIN), 0.0, 1.0));
        const float my = (b1.y - 4.0f) - (h - 8.0f) * r;
        dl->AddLine(ImVec2(mx0, my), ImVec2(mx1, my), IM_COL32(255, 120, 200, 255), 2.0f);
    }
    {
        const char* end = std::strstr(label, "##");
        const std::string shown = end ? std::string(label, end) : std::string(label);
        if(!shown.empty()){
            ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
            ImGui::TextUnformatted(shown.c_str());
        }
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 12.0f));
    if(ImGui::BeginPopup("##hpick", ImGuiWindowFlags_AlwaysAutoResize)){
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
            dl->PushClipRectFullScreen();
            dl->AddRect(ImVec2(wp.x + 1.5f, wp.y + 1.5f), ImVec2(wp.x + ws.x - 1.5f, wp.y + ws.y - 1.5f), IM_COL32(255, 120, 200, 255), 0.0f, 0, 3.0f);
            dl->PopClipRect();
        }
        ImGui::TextColored(ImVec4(1.0f, 0.47f, 0.78f, 1.0f), "出現する高さ");
        ImGui::Separator();

        // レーンの小さな図（プレイの y = 810 − 高さ の所。上の端 = 判定ラインから FALSE_HEIGHT_MAX）
        const ImVec2 cs(260.0f, 300.0f);
        const ImVec2 c0 = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##hcanvas", cs);
        const float topPad = 10.0f, botPad = 40.0f;
        //   図の下の端 = FALSE_HEIGHT_MIN（判定ラインより下）、上の端 = FALSE_HEIGHT_MAX
        const float perPx = (cs.y - topPad - botPad) / static_cast<float>(FALSE_HEIGHT_MAX - FALSE_HEIGHT_MIN);
        const float judgeYc = c0.y + cs.y - botPad + static_cast<float>(FALSE_HEIGHT_MIN) * perPx;   // 高さ 0（判定ライン）の所
        if(ImGui::IsItemActive()){   // 図の上をクリック・ドラッグ：その高さにする（10px ごとに丸める）
            const float my = ImGui::GetIO().MousePos.y;
            f.y = std::clamp(std::round((judgeYc - my) / perPx / 10.0f) * 10.0, FALSE_HEIGHT_MIN, FALSE_HEIGHT_MAX);
            changed = true;
        }
        {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 c1(c0.x + cs.x, c0.y + cs.y);
            dl->AddRectFilled(c0, c1, IM_COL32(55, 55, 70, 255));
            const float laneW = (cs.x - 60.0f) / 6.0f, lx = c0.x + 30.0f;
            dl->AddRectFilled(ImVec2(lx, c0.y), ImVec2(lx + laneW * 6.0f, c1.y), IM_COL32(4, 4, 10, 255));
            for(int i = 0; i <= 6; i++) dl->AddLine(ImVec2(lx + laneW * i, c0.y), ImVec2(lx + laneW * i, c1.y), IM_COL32(140, 200, 230, 110));
            // 目盛り（250px ごと）
            for(int v = static_cast<int>(FALSE_HEIGHT_MIN); v <= static_cast<int>(FALSE_HEIGHT_MAX); v += 250){
                const float y = judgeYc - v * perPx;
                dl->AddLine(ImVec2(lx - 6.0f, y), ImVec2(lx, y), IM_COL32(160, 160, 190, 255));
                char t[16];
                std::snprintf(t, sizeof(t), "%d", v);
                dl->AddText(ImGui::GetFont(), ImGui::GetFontSize() * 0.75f, ImVec2(c0.x + 2.0f, y - 7.0f), IM_COL32(160, 160, 190, 255), t);
            }
            dl->AddLine(ImVec2(lx, judgeYc), ImVec2(lx + laneW * 6.0f, judgeYc), IM_COL32(150, 220, 255, 230), 2.0f);
            // ノーツ（高さの所）と、そこへの横線
            const float ny = judgeYc - static_cast<float>(f.y) * perPx;
            dl->AddLine(ImVec2(c0.x, ny), ImVec2(c1.x, ny), IM_COL32(255, 120, 200, 160), 1.0f);
            const float nx0 = lx + static_cast<float>(f.x) * laneW + 2.0f, nx1 = nx0 + laneW * f.width - 4.0f;
            const SDL_Color nc = noteColor(f.type);
            dl->PushClipRect(c0, c1, true);
            dl->AddRectFilled(ImVec2(nx0, ny - 4.0f), ImVec2(nx1, ny + 4.0f), IM_COL32(nc.r, nc.g, nc.b, 255), 2.0f);
            dl->PopClipRect();
            char t[24];
            std::snprintf(t, sizeof(t), "%.0f px", f.y);
            dl->AddText(ImVec2(c1.x - 64.0f, std::clamp(ny - 20.0f, c0.y + 2.0f, c1.y - 20.0f)), IM_COL32(255, 200, 235, 255), t);
        }

        // バー・−／＋・数の欄
        const float step = ImGui::GetIO().KeyShift ? 1.0f : 10.0f;
        float yv = static_cast<float>(f.y);
        ImGui::SetNextItemWidth(cs.x);
        if(ImGui::SliderFloat("##hbar", &yv, static_cast<float>(FALSE_HEIGHT_MIN), static_cast<float>(FALSE_HEIGHT_MAX), "%.0f px")){ f.y = std::round(yv); changed = true; }
        if(ImGui::Button("-##hm", ImVec2(40.0f, 0.0f))){ f.y = std::max(FALSE_PX_MIN, f.y - step); changed = true; }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(cs.x - 40.0f * 2.0f - ImGui::GetStyle().ItemSpacing.x * 2.0f);
        if(ImGui::InputDouble("##hnum", &f.y, 0.0, 0.0, "%.0f")){ changed = true; }   // クリックするとキーボードで打てる
        ImGui::SameLine();
        if(ImGui::Button("+##hp", ImVec2(40.0f, 0.0f))){ f.y += step; changed = true; }
        ImGui::TextDisabled("- / + は 10px（Shift で 1px）、数の欄は打って変えられる");
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    return changed;
}

} // namespace editorui

//譜面エディター
GameScene chartCreateScene(SDL_Window* window, SDL_Renderer* renderer, std::string& scorePath, SDL_Texture* targetTex){
    if(targetTex != nullptr){
        return GameScene::ChartCreate;
    }

    //Dear ImGui 初期化
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;   // パネルは固定なので imgui.ini に位置を保存しない

    ImFontConfig font_cfg;
    font_cfg.OversampleH = 2;
    font_cfg.OversampleV = 2;

    io.Fonts->AddFontFromFileTTF(
        "fonts/prac.ttf",
        20.0f,
        &font_cfg,
        io.Fonts->GetGlyphRangesJapanese()
    );

    // 譜面のプロパティの「情報」で使う大きい文字（リザルト画面と同じ 56px / 36px）
    //   日本語を全部入れると文字の画像がとても大きくなるので、使う文字だけを入れる
    //   （英数字 ＋ 下の文字列に出てくる日本語）。ranges は文字の画像を作り終えるまで残しておく必要がある
    ImVector<ImWchar> infoGlyphRanges;
    {
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
        builder.AddText("単発ドラッグレーンロング合計ノーツ数個最大コンボ");
        builder.BuildRanges(&infoGlyphRanges);
    }
    ImFont* infoFontBig = io.Fonts->AddFontFromFileTTF("fonts/prac.ttf", 56.0f, &font_cfg, infoGlyphRanges.Data);
    ImFont* infoFontRow = io.Fonts->AddFontFromFileTTF("fonts/prac.ttf", 36.0f, &font_cfg, infoGlyphRanges.Data);

    // キーボードでの ImGui 操作（Nav）は使わない。
    // これを有効にすると、ウィンドウを一度触っただけで「ImGui がキーボードを使う」状態になり、
    // Space で再生できなくなる／Space がフォーカス中のボタンを押してしまう。
    io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;

    editorui::applyStyle();
    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);

    //譜面データ
    ChartMeta meta;
    std::vector<EditorDifficulty> difficulties;
    int currentDiffIndex = 0;
    std::vector<FlashEffect> flashEffects;

    if(!scorePath.empty()){
        loadChartForEdit(scorePath, meta, difficulties);
    }

    if(difficulties.empty()){
        difficulties.push_back(EditorDifficulty{});
    }

    auto currentDiff = [&]() -> EditorDifficulty& { return difficulties[currentDiffIndex]; };

    char savePathBuf[256];
    snprintf(savePathBuf, sizeof(savePathBuf), "%s", scorePath.empty() ? "scores/new_chart.json" : scorePath.c_str());
    char bgmBuf[256];
    char composerBuf[128];
    char diffNameBuf[128];
    char diffLevelBuf[32];
    char diffCreatorBuf[128];

    auto syncMetaBuffers = [&](){
        snprintf(bgmBuf, sizeof(bgmBuf), "%s", meta.bgm.c_str());
        snprintf(composerBuf, sizeof(composerBuf), "%s", meta.composer.c_str());
    };

    auto syncDifficultyBuffers = [&](){
        snprintf(diffNameBuf, sizeof(diffNameBuf), "%s", currentDiff().name.c_str());
        snprintf(diffLevelBuf, sizeof(diffLevelBuf), "%s", currentDiff().level.c_str());
        snprintf(diffCreatorBuf, sizeof(diffCreatorBuf), "%s", currentDiff().chartCreator.c_str());
    };
    syncMetaBuffers();
    syncDifficultyBuffers();

    Mix_Music* bgm = nullptr;
    // 曲を選ぶ一覧（FILE の「曲ファイル名」の欄をクリックで開く）
    std::vector<std::string> bgmPickFiles;   // sounds フォルダの曲のファイル名
    std::string bgmPickFolder;               // 一覧を作ったフォルダ
    char bgmPickFilter[128] = "";            // 絞り込みの文字
    bool bgmPickFocus = false;               // 開いた直後に、絞り込みの欄へ文字を打てるようにする
    bool isPlaying = false;
    int32_t scrollTimeMs = 0;
    // 表示だけの 1ms より細かいずれ（ズームでマウスの所を動かさないため。scrollTimeMs は 1ms 単位なので）
    //   画面の位置 ⇔ 時刻 の変換は「scrollTimeMs + scrollSubMs」を使う。scrollTimeMs がほかの操作（再生・スクロールなど）で
    //   変わったら 0 に戻す（scrollSubBase と比べる）
    double  scrollSubMs = 0.0;
    int32_t scrollSubBase = 0;
    uint32_t lastFrameticks = SDL_GetTicks();
    uint32_t lastDriftCheckTicks = 0;

    int editorAudioLatencyMs = 40;
    int32_t pendingAudioLatencyMs = 0;
    bool musicNeedsStart = true;

    // メトロノーム（再生中に、拍子に合わせて鳴らす）
    MetronomeSounds metronome;
    if(!metronome.create()) printf("[譜面エディタ] メトロノームの音を作れませんでした\n");
    bool metronomeOn = false;
    int metronomeVolume = 70;     // 0〜100
    double metronomePrevMs = 0.0; // 前のフレームの再生位置（ここから今の位置までに過ぎた拍で鳴らす）

    Mix_Chunk* tap_sound = Mix_LoadWAV("sounds/tapsound_2.wav");
    if(!tap_sound){
        printf("効果音読込失敗\n");
    }

    // 曲の音を、譜面の時刻 chartTimeMs の所へ合わせる（曲ファイル上の位置 = 譜面の時刻 + オフセット）
    //   🌟 修正：前は「曲ファイル上の位置が 0 秒より後のときだけ」動かしていたので、0ms へ戻しても音が前の位置のまま残り、
    //     そのあと「ずれの補正」が少しずつ譜面の位置を音のほうへ引っぱって、大きくずれていた（「先頭へ」は曲を止めて最初から
    //     鳴らし直すので、ずれなかった）。今はいつでも動かす
    //   曲ファイル上の位置がマイナス（オフセットがマイナスで、曲が始まる前）のときは、音を 0 秒で待たせておき、
    //     譜面の時刻が曲の始まりに来たら鳴らし始める（audioStartDelayMs）
    int32_t audioStartDelayMs = 0;
    auto seekMusicIfNeeded = [&](int32_t chartTimeMs){
        if(!bgm) return;
        const double audioPosMs = chartTimeMs + meta.offsetMs;
        if(audioPosMs >= 0.0){
            Mix_SetMusicPosition(audioPosMs / 1000.0);
            if(audioStartDelayMs > 0 && isPlaying) Mix_ResumeMusic();
            audioStartDelayMs = 0;
        }
        else{
            Mix_SetMusicPosition(0.0);
            audioStartDelayMs = static_cast<int32_t>(std::lround(-audioPosMs));
            if(isPlaying) Mix_PauseMusic();
        }
    };

    // 曲の長さ（譜面の ms。曲ファイルの長さ − オフセット）。曲を選び直したときだけ読み直す
    //   再生用の bgm とは別に読んで長さだけ調べる（鳴っている曲には触らない）。読めなければ −1
    std::string durationBgmName;
    double bgmDurationMs = -1.0;
    auto songEndChartMs = [&]() -> double{
        if(meta.bgm != durationBgmName){
            durationBgmName = meta.bgm;
            bgmDurationMs = -1.0;
            if(!meta.bgm.empty()){
                if(Mix_Music* m = Mix_LoadMUS(("sounds/" + meta.bgm).c_str())){
                    bgmDurationMs = Mix_MusicDuration(m) * 1000.0;
                    Mix_FreeMusic(m);
                }
            }
        }
        return bgmDurationMs > 0.0 ? bgmDurationMs - meta.offsetMs : -1.0;
    };

    auto getCurrentBpm = [&](int32_t timeMs) -> double {
        double result = currentDiff().bpm;
        int32_t bestTime = std::numeric_limits<int32_t>::min();
        for(const auto& b : currentDiff().bpmEvents){
            if(b.time <= timeMs && b.time > bestTime){
                bestTime = b.time;
                result = b.bpm;
            }
        }
        return (result > 0.0) ? result : currentDiff().bpm;
    };

    auto togglePlayback = [&](){
        isPlaying = !isPlaying;

        if(isPlaying){
            // 再生を始めた位置ちょうどに拍があれば、その拍のメトロノームも鳴らす（「前の位置」を少しだけ手前にしておく）
            metronomePrevMs = static_cast<double>(scrollTimeMs) - 0.5;

            if(!bgm && !meta.bgm.empty()){
                std::string fullPath = "sounds/" + meta.bgm;
                bgm = Mix_LoadMUS(fullPath.c_str());
                if(!bgm) printf("[譜面エディタ] BGM読込失敗 : %s\n", fullPath.c_str());
            }

            if(bgm){
                // 一時停止しているだけ（曲がまだ残っている）なら続きから。鳴り終わっていたら鳴らし直す
                if(!musicNeedsStart && Mix_PausedMusic() == 1 && Mix_PlayingMusic() == 1){
                    Mix_ResumeMusic();
                }
                else{
                    Mix_PlayMusic(bgm, 1);
                    musicNeedsStart = false;

                    if(editorAudioLatencyMs > 0) pendingAudioLatencyMs = editorAudioLatencyMs;
                    else if(editorAudioLatencyMs < 0){
                        scrollTimeMs += -editorAudioLatencyMs;
                        pendingAudioLatencyMs = 0;
                    }
                    else{
                        pendingAudioLatencyMs = 0;
                    }
                }
                seekMusicIfNeeded(scrollTimeMs);
            }
        }
        else{
            if(bgm) Mix_PauseMusic();
        }
    };

    double pixelsPerMs = 0.3;
    // ズーム：Ctrl + ホイール。マウスの所にある時刻が、ズームの前と後で同じ画面の位置に残るように伸び縮みする
    //   （マウスがレーンの外・再生中は、判定ラインの所を中心にする）
    //   上限 ZOOM_MAX：1920 分の間隔（120BPM で約 1ms）が、ノーツの太さ（30px）より十分に広く見えるまで
    static constexpr double ZOOM_MIN = 0.02, ZOOM_MAX = 100.0;
    static constexpr double ZOOM_STEP = 1.18;        // ホイール 1 目盛りで何倍か
    int judgeY = static_cast<int>(SCREEN_H * (3.0 / 4.0));
    int laneWidth = SCREEN_W / 16;
    int startX = SCREEN_W / 2 - (laneWidth * 3);
    int laneX[6];
    for(int i = 0; i < 6; i++) laneX[i] = startX + laneWidth * i;
    const int lanesRight = startX + laneWidth * 6;   // レーン全体の右端

    int gridDivisor = 16; //標準で16分

    auto currentTempoMap = [&]() -> TempoMap {
        std::vector<TempoPoint> pts;
        for(const auto& b : currentDiff().bpmEvents) pts.push_back({static_cast<double>(b.time), b.bpm});
        return makeTempoMap(currentDiff().bpm, pts);
    };
    // 最も近いグリッド線へ吸着（区切りごとに原点を置き直したグリッド）
    auto snapToGrid = [&](double rawTimeMs) -> int32_t {
        const TempoMap tm = currentTempoMap();
        const std::vector<SigSeg> segs = buildSigSegs(currentDiff(), tm);
        const double b = gridSnapBeat(segs, tempoBeatAt(tm, rawTimeMs), 4.0 / gridDivisor);
        return static_cast<int32_t>(std::lround(tempoTimeAt(tm, b)));
    };
    // 次(+1)/前(-1)のグリッド線へ
    auto stepGrid = [&](int32_t fromMs, int dir) -> int32_t {
        const TempoMap tm = currentTempoMap();
        const std::vector<SigSeg> segs = buildSigSegs(currentDiff(), tm);
        const double gb = 4.0 / gridDivisor;
        // 時刻は整数 ms に丸められているので、0.6ms 以内のずれは「線の上」とみなす（細かいグリッドではマスの 1/4 まで）
        const double eps = std::min(tempoBpmAt(tm, fromMs) / 60000.0 * 0.6, gb * 0.25);

        double b = tempoBeatAt(tm, static_cast<double>(fromMs));
        int32_t result = fromMs;
        for(int guard = 0; guard < 4 && result == fromMs; guard++){   // 丸めで同じ ms に戻ったら、もう1マス進む
            b = gridStepBeat(segs, b, gb, dir, eps);
            result = static_cast<int32_t>(std::lround(tempoTimeAt(tm, b)));
        }
        return result;
    };
    // その時刻付近のグリッド1マスの長さ(ms)。当たり判定の許容幅に使う
    auto localGridMs = [&](double atMs) -> double {
        return 60000.0 / tempoBpmAt(currentTempoMap(), atMs) * (4.0 / gridDivisor);
    };

    //ツールバー設定
    int paletteIndex = 0;                 // パレットで選んでいるマス（editorui::PALETTE の番号）
    bool paletteScrollToSelected = false; // キーで選んだとき、そのマスが見える位置までパレットを送る

    // 右クリックメニュー（SPEED / BPM イベントの追加）
    bool    eventMenuRequest = false;       // 次の ImGui フレームで開く
    bool    eventMenuOpen = false;          // 今開いているか（Esc の扱いに使う）
    bool    eventMenuCloseRequest = false;  // Esc で閉じる
    int32_t eventMenuTime = 0;              // 追加する時刻（右クリックした位置に一番近いグリッド線）
    ImVec2  eventMenuPos(0.0f, 0.0f);       // メニューを出す位置（マウスの位置）
    double  eventMenuSpeed = 1.0;           // SPEED の目標値
    int     eventMenuSpeedEasing = 1;       // SPEED のイージング
    EaseCurve eventMenuSpeedCurve;          // SPEED のイージングが 100（自分で作った曲線）のときの点
    int     eventMenuSpeedDuration = 500;   // SPEED の変化にかける時間
    double  eventMenuBSpeed = 0.0;          // B_SPEED の目標の速度（A と同じ単位。0 = 止める）
    int     eventMenuBSpeedEasing = 1;      // B_SPEED のイージング
    EaseCurve eventMenuBSpeedCurve;         // B_SPEED のイージングが 100 のときの点
    int     eventMenuBSpeedDuration = 500;  // B_SPEED の変化にかける時間
    double  eventMenuBpm = 120.0;           // BPM の値
    int     eventMenuSigNum = 4;            // 拍子の分子
    int     eventMenuSigDen = 4;            // 拍子の分母

    // SPEED イベントの編集ウィンドウ（レーンの左の「SPD 1.00x」の枠をクリックで開く）
    bool    speedEditRequest = false;
    bool    speedEditOpen = false;
    bool    speedEditCloseRequest = false;
    int     speedEditIndex = -1;            // 編集する SPEED イベントの番号（currentDiff().speedEvents）
    // Ctrl + 左クリックで掴んだ SPEED（ノーツのように、左右でレーン・上下で時刻を動かし、◀ ▶ で幅を変える）
    int     speedPickIndex = -1;            // 掴んでいる（幅の矢印を出している）SPEED の番号。−1 = なし
    int     speedLaneAnchor = 0;            // 掴んだ瞬間のマウスのレーン
    int     speedLaneOrigin = 0;            // 掴んだ瞬間の SPEED の左端のレーン
    ImVec2  speedEditPos(0.0f, 0.0f);
    struct LabelHit{ SDL_Rect rect; int index; };
    std::vector<LabelHit> speedLabelHits;   // 前のフレームで描いた SPEED の枠（クリックの当たり判定に使う）

    // テストプレイ（右クリックメニューから）
    int     testPlayFrom = 0;               // 0 = 右クリックした位置から、1 = 最初から
    bool    testPlayAutoplay = false;       // オートプレイで確認する
    bool    testPlayRequest = false;        // このフレームの描画が終わったら開始する
    int32_t testPlayStartMs = 0;            // 開始する譜面上の時刻

    // 保存したときの通知（画面上部に少しの間「保存しました」を出す）
    uint32_t saveToastTicks = 0;          // 保存した時刻（0 = まだ保存していない）

    // 保存していない変更の確認
    //   最後に読んだ・保存したときの譜面の中身（文字）を覚えておき、エディタを離れるときに今の中身と比べる。
    //   違えば「保存しますか」のウィンドウを出す（保存して離れる／保存しないで離れる／やめる）
    std::string savedChartText;           // 最後に読んだ・保存したときの中身
    bool    savedChartPending = true;     // 次のフレームの終わりで savedChartText を取り直す（読み込んだ直後など）
    bool    unsavedAskRequest = false;    // 次の ImGui のフレームで確認のウィンドウを開く
    GameScene unsavedAskNext = GameScene::Select;   // 離れた後に行く画面
    bool    closePopupsRequest = false;   // Esc：開いているポップアップ（プレビューなど）を閉じる
    bool saveToastOk = false;             // 保存できたか
    constexpr uint32_t SAVE_TOAST_MS = 1500;
    int toolNotetype = 0;
    int toolWidth = 1;
    bool toolIsLong = false;
    int toolDurationMs = 500;
    bool toolHasCustomSpeed = false;
    double toolCustomSpeed = 1.8;

    int selectedNoteIndex = -1;
    bool moveNotesOnBpmChange = true;

    enum class DragMode{ None, MoveNote, ResizeTail, MoveSpeedEvent, MoveBpmEvent, ResizeSpeedDuration, MoveSelection,
                         CreateFalse, MoveFalse, ResizeFalseEnd, ResizeFalseLong, ResizeWidth, MoveSpeedLane };
    DragMode dragMode = DragMode::None;
    int dragNoteIndex = -1;
    int dragEventIndex = -1;

    // =================================================================
    //  false ノーツ編集（Ctrl+N で ON/OFF）
    //    ・ふつうのノーツを薄く（FALSE_MODE_NOTE_ALPHA）して、false ノーツだけを置く・選ぶ・動かす・消す
    //    ・左クリック：何もない所 → 置く（そのまま上へドラッグで消滅の時刻を決める＝ロングと同じ置き方）
    //                  false ノーツの上 → 選ぶ（ドラッグで時刻・位置ごと動かす）、上の端（消滅）→ ドラッグで長さを変える
    //    ・右クリック：false ノーツの上 → 消す、何もない所 → イベントのメニュー
    //    ・Delete：選んでいる false ノーツを消す
    //    ・Shift + ドラッグの範囲選択：出現（ヘッド）が入ったもの → まとめて動かす・消す。
    //      消滅（小さな帯の上の端）だけが入ったもの → つまみが水色になり、どれか 1 つをドラッグすると全部の消滅の時刻が同じだけ動く
    //    ・Ctrl を押しながら時刻の線をダブルクリック：その時刻に出る false ノーツの配置のウィンドウ
    //      （縦の位置を「px 固定」か「何分の何マス先のノーツと同じ位置（スナップ）」で決める）
    //    ・TOOL の欄が false ノーツの設定に変わり、DIFFICULTY の欄は隠れる。パレット（ノーツの種類）はそのまま使う
    // =================================================================
    bool falseMode = false;
    int  selectedFalseIndex = -1;             // 選んでいる false ノーツ（currentDiff().falseNotes の番号）
    EditorFalseNote falseTool;                // 次に置く false ノーツの設定
    int32_t falseToolLengthMs = 1000;         // 次に置く false ノーツの長さ（クリックしただけのとき）
    EditorFalseNote falseDragOrigin;          // 動かし始めたときの false ノーツ（ずれ量を足して毎回計算し直す）
    int32_t falseDragAnchorTime = 0;          // 動かし始めたときのマウスの時刻
    int     falseDragAnchorY = 0;             // ドラッグを始めたときのマウスの y（ロングの長さを変えるとき用）
    int     falseDragAnchorX = 0;             // ドラッグを始めたときのマウスの x
    int     falseDragAnchorLane = 0;          // ドラッグを始めたときのマウスのレーン（左右に動かすとき用）
    bool    falsePreviewPending = false;      // 出現の位置（ヘッド）を押した：動かさずに離したらプレビューを開く
    bool    falseDragMoved = false;           // 押してから実際に動かしたか
    // false ノーツのプレビューのウィンドウ（ヘッドをクリックで開く）
    bool    falsePreviewRequest = false;
    int     falsePreviewIndex = -1;
    ImVec2  falsePreviewPos(0.0f, 0.0f);
    double  falsePreviewOpenTime = 0.0;
    float   falsePreviewTiltDeg = 0.0f;       // プレビューのレーンの傾き（バーで変える）
    bool    falsePreviewShowAll = true;       // 同じ時刻に見えているほかの false ノーツも出す（お絵描きの確認用）
    std::vector<char> falsePreviewSet;        // プレビューで濃く描く false ノーツ（番号ごとに 1/0。範囲選択したもの全部など）
    // 範囲選択した false ノーツをまとめて動かすときの、掴んだ瞬間の値
    struct FalseOrigin{ size_t index; int32_t start, end; std::vector<int32_t> changeTimes; double x = 0.0; };
    std::vector<FalseOrigin> falseGroupOrigins;
    int     falseMultiLenMs = 1000;         // 範囲選択した false ノーツの長さを、まとめてそろえるときの値
    EditorFalseNote falseMulti;             // 範囲選択した false ノーツの位置・出現と消滅・動き方を、まとめてそろえるときの値
    bool    falseMultiLoaded = false;       // falseMulti に、選んだものの値を読み込んだか（選び直したら読み込み直す）
    int     falseMultiLongDiv = 4;          // 範囲選択した false ロングの長さを、まとめてそろえるときの何分・何マス
    int     falseMultiLongCount = 1;

    // false ノーツの配置のウィンドウ（Ctrl を押しながら時刻の線をダブルクリックで開く）
    //   その時刻に出現する false ノーツを、小さなレーンの図の上で置く・動かす・消す
    bool    falsePlaceRequest = false;      // 次の ImGui のフレームで開く
    bool    falsePlaceOpen = false;         // 開いているか
    int32_t falsePlaceTime = 0;             // 出現の時刻（ダブルクリックした所に一番近いグリッドの線）
    ImVec2  falsePlacePos(0.0f, 0.0f);      // ウィンドウを出す位置
    int     falsePlaceMode = 1;             // 置くときの縦の決め方（0 = px 描画、1 = スナップ描画、2 = 平面描画）
    int     falsePlaceDiv = 16;             // スナップの何分
    float   falsePlaceRangePx = 1200.0f;    // px 固定の図：見える高さ(px)。Ctrl + ホイールで変える
    float   falsePlaceBasePx = 0.0f;        // px 固定の図：下の端の高さ(px)。ホイールで動かす
    float   falsePlaceRangeBeats = 4.0f;    // スナップの図：見える長さ（拍）。Ctrl + ホイールで変える
    float   falsePlaceBaseBeat = 0.0f;      // スナップの図：下の端が何拍先か。ホイールで 1 マスずつ動かす
    int     falsePlaceDrag = -1;            // 図の上でドラッグしている false ノーツの番号
    // 配置のウィンドウの範囲選択（Shift + ドラッグ）と、選んだものをまとめて動かすドラッグ
    bool    falsePlaceBoxing = false;       // 四角を描いている最中か
    ImVec2  falsePlaceBoxStart(0.0f, 0.0f); // 四角を描き始めた所（画面の座標）
    bool    falsePlaceGroupDrag = false;    // 選んだものをまとめて動かしている最中か
    struct PlaceOrigin{ size_t index; double x; double unit; };   // 掴んだ瞬間の横の位置・縦の位置（図の単位）
    std::vector<PlaceOrigin> falsePlaceOrigins;
    float   falsePlaceAnchorX = 0.0f;       // 掴んだ瞬間のマウスの x
    double  falsePlaceAnchorUnit = 0.0;     // 掴んだ瞬間のマウスの縦の位置（図の単位）
    constexpr float FALSE_MODE_NOTE_ALPHA = 0.2f;   // false ノーツ編集中の、ふつうのノーツの濃さ（透明度 8 割）

    // =================================================================
    //  範囲選択（Shift + ドラッグ）
    // =================================================================
    bool    boxSelecting = false;      // 四角を描いている最中か
    double  boxStartTime = 0.0;        // 始点の譜面上の時刻（スクロールしてもずれないように時刻で持つ）
    int     boxStartX = 0;             // 始点の x（レーンは横に動かないので画面座標でよい）
    int     boxNowX = 0, boxNowY = 0;  // 今のマウス位置

    // まとめて移動：掴んだ瞬間の状態
    struct MoveOrigin{
        size_t index;
        int32_t time;
        int lane;
    };
    std::vector<MoveOrigin> moveOrigins;
    int32_t moveAnchorTime = 0;   // 掴んだ位置の時刻
    int     moveAnchorLane = 0;   // 掴んだ位置のレーン

    // 終端だけを選んだロングの長さをまとめて変える：掴んだ瞬間の長さ
    struct TailOrigin{
        size_t index;
        int32_t duration;
    };
    std::vector<TailOrigin> tailOrigins;
    // 範囲選択した A_SPEED・B_SPEED も、選んだノーツと一緒に時刻だけ動かす：掴んだ瞬間の時刻
    struct SpeedOrigin{ size_t index; int32_t time; };
    std::vector<SpeedOrigin> speedMoveOrigins;
    bool selectionLaneLocked = false;   // true = 終端を掴んで動かしている（横には動かさない）

    // =================================================================
    //  ブループリント：コピーしたノーツの履歴
    //    ・コピーするたびに、先頭（一番新しい所）に足していく。並びはいつも「新しい → 古い」
    //    ・Ctrl+V・メニューの「貼り付け」で貼られるのは、先頭（最前）のブループリント
    //    ・NOTES の欄の下のブループリントのマークから一覧を開き、選んだものを先頭に出せる
    // =================================================================
    struct Blueprint{
        std::vector<EditorNote> notes;   // 先頭のノーツを 0ms とした相対時刻
        std::vector<EditorSpeedEvent> speedEvents;   // 一緒にコピーした A_SPEED・B_SPEED（同じく相対時刻）
        std::vector<EditorFalseNote> falseNotes;     // false ノーツ編集中にコピーした false ノーツ（出現の時刻が一番早いものを 0ms）
        std::string copiedAt;            // コピーした時刻（"13:05:42"）
        int32_t lengthMs = 0;            // 最初のノーツ（か SPEED）から、最後のノーツ（ロングは終点）・SPEED の適用時間の終わりまで
    };
    std::vector<Blueprint> blueprints;
    constexpr size_t MAX_BLUEPRINTS = 30;   // これより古いものは消す
    bool   blueprintOpen = false;               // 一覧を出しているか（画面の下からスライドして出る）
    double blueprintAnim = 0.0;                 // 0 = 隠れている、1 = 出きっている

    // 譜面のプロパティ（右上の歯車から開く。画面の真ん中に、設定ウィンドウと同じようにアニメーションで出す）
    bool   propsOpen = false;
    double propsAnim = 0.0;                     // 0 = 隠れている、1 = 出きっている
    int    propsCategory = 0;                   // 選んでいる分類（PROPS_CATEGORY_NAMES の番号）
    bool   propsJustOpened = false;             // 開いた最初のフレーム（ウィンドウを一番手前にする）

    // 範囲選択のメニュー（右クリックメニューと同じく、マウスの位置にポップアップで出す）
    bool    selectMenuRequest = false;      // 次の ImGui フレームで開く
    bool    selectMenuOpen = false;         // 今開いているか（Esc の扱いに使う）
    bool    selectMenuCloseRequest = false; // Esc で閉じる
    ImVec2  selectMenuPos(0.0f, 0.0f);      // メニューを出す位置（マウスの位置）
    ImVec2  selectMenuMin(0.0f, 0.0f), selectMenuMax(0.0f, 0.0f);   // 開いているメニューの範囲（外をクリックしたかの判定用）

    // 画面の x → レーン番号（レーンの外は端のレーンに丸める）
    auto laneAtX = [&](int x) -> int {
        int l = static_cast<int>(std::floor(static_cast<double>(x - startX) / laneWidth));
        return std::clamp(l, 0, 5);
    };

    // ----- false ノーツの、エディタの画面での形（描くのと、クリックの当たりで同じものを使う） -----
    //   ・ヘッド：出現の時刻の所。見た目はプレイと同じノーツの形
    //   ・ロングの形なら、ヘッドから上へ「出現 ＋ ロングの長さ（何分の何マス）」の時刻までの帯（終端のつまみをドラッグで長さを変える。グリッドに吸着）
    //   ・小さな帯：ノーツの左の外に、出現〜消滅の時刻の細い帯（上の端のつまみをドラッグで消滅の時刻を変える）
    struct FalseGeom{ float fx, fw, headY, endY, tailY, stripX; };
    constexpr float FALSE_STRIP_W   = 6.0f;    // 小さな帯の太さ
    constexpr float FALSE_STRIP_GAP = 5.0f;    // ノーツの左の端から、帯までのすき間
    constexpr float FALSE_GRAB_PX   = 8.0f;    // つまみを掴める上下の幅
    auto falseGeom = [&](const EditorFalseNote& f, double pxPerMs) -> FalseGeom{
        FalseGeom g;
        g.fx = static_cast<float>(laneX[0]) + static_cast<float>(f.x) * laneWidth + NOTE_SIDE_MARGIN;
        g.fw = static_cast<float>(f.width * laneWidth) - NOTE_SIDE_MARGIN * 2.0f;
        g.headY = static_cast<float>(judgeY - (f.start - (scrollTimeMs + scrollSubMs)) * pxPerMs);
        g.endY  = static_cast<float>(judgeY - (f.end   - (scrollTimeMs + scrollSubMs)) * pxPerMs);
        g.tailY = f.isLong ? static_cast<float>(judgeY - (f.start + falseLongMs(f, currentTempoMap()) - (scrollTimeMs + scrollSubMs)) * pxPerMs) : g.headY;   // ロングの終端：出現 ＋ ロングの長さ の時刻
        g.stripX = g.fx - FALSE_STRIP_GAP - FALSE_STRIP_W;
        return g;
    };

    // false ノーツの範囲選択
    auto clearFalseSelection = [&](){
        for(auto& d : difficulties) for(auto& f : d.falseNotes){ f.selected = false; f.endSelected = false; }
    };
    auto falseSelectedCount = [&]() -> int{
        int c = 0;
        for(const auto& f : currentDiff().falseNotes) if(f.selected) c++;
        return c;
    };

    // =================================================================
    //  ノーツの幅を矢印で変える（ふつうのノーツ・false ノーツ共通）
    //    ・選んでいるノーツ（クリックで 1 個／範囲選択で何個も）のヘッドのまわりに、一回り大きな枠と、
    //      左右に矢印（◀ ▶）を出す。矢印をドラッグすると、そちら側の端がレーン 1 本ずつ動いて幅が変わる
    //    ・何個も選んでいるときは、全部の幅が同じだけ変わる。
    //      1 個でもレーンからはみ出しそうなら、その向きにはそれ以上広げない。
    //      1 個でも幅が 1（一番小さい）になったら、その向きにはそれ以上狭めない
    //    ・幅の単位はレーン（ふつうのノーツは lane / width、false ノーツは x / width）
    // =================================================================
    constexpr float WIDTH_FRAME_PAD = 6.0f;    // 枠をヘッドよりどれだけ大きくするか
    constexpr float WIDTH_ARROW_W   = 14.0f;   // 矢印の横の大きさ
    constexpr float WIDTH_ARROW_H   = 18.0f;   // 矢印の縦の大きさ
    constexpr float WIDTH_ARROW_GAP = 3.0f;    // 枠から矢印までのすき間
    struct WidthTarget{ size_t index; float x0, x1, yc; };   // ヘッドの左右の端と、縦の真ん中（画面の座標）
    struct WidthOrigin{ size_t index; double x; int width; };
    std::vector<WidthOrigin> widthOrigins;     // ドラッグを始めたときの位置と幅
    int  widthAnchorX = 0;                     // ドラッグを始めたときのマウスの x
    bool widthLeftSide = false;                // 左の矢印を掴んだか
    bool widthOfFalse = false;                 // false ノーツの幅を変えているか
    bool widthOfSpeed = false;                 // SPEED の効くレーンの幅を変えているか（Ctrl + 左クリックで掴んだもの）

    // 今、幅の矢印を出すノーツ（範囲選択したもの。なければクリックで選んだ 1 個）
    auto widthTargets = [&](double ppm) -> std::vector<WidthTarget>{
        std::vector<WidthTarget> out;
        // Ctrl + 左クリックで掴んだ SPEED があれば、その線だけ（効くレーンの左右の端に矢印）
        if(!falseMode && speedPickIndex >= 0 && speedPickIndex < static_cast<int>(currentDiff().speedEvents.size())){
            const auto& s = currentDiff().speedEvents[speedPickIndex];
            const float x0 = static_cast<float>(laneX[s.lane]) + NOTE_SIDE_MARGIN;
            out.push_back({static_cast<size_t>(speedPickIndex), x0, x0 + s.width * laneWidth - NOTE_SIDE_MARGIN * 2.0f,
                           static_cast<float>(judgeY - (s.time - (scrollTimeMs + scrollSubMs)) * ppm)});
            return out;
        }
        if(falseMode){
            const auto& fns = currentDiff().falseNotes;
            bool any = false;
            for(const auto& f : fns) any = any || f.selected;
            for(size_t i = 0; i < fns.size(); i++){
                if(any ? !fns[i].selected : static_cast<int>(i) != selectedFalseIndex) continue;
                const auto& f = fns[i];
                const float x0 = static_cast<float>(laneX[0]) + static_cast<float>(f.x) * laneWidth + NOTE_SIDE_MARGIN;
                out.push_back({i, x0, x0 + f.width * laneWidth - NOTE_SIDE_MARGIN * 2.0f,
                               static_cast<float>(judgeY - (f.start - (scrollTimeMs + scrollSubMs)) * ppm)});
            }
        }
        else{
            const auto& ns = currentDiff().notes;
            bool any = false;
            for(const auto& n : ns) any = any || n.selected;
            for(size_t i = 0; i < ns.size(); i++){
                if(any ? !ns[i].selected : static_cast<int>(i) != selectedNoteIndex) continue;
                const auto& n = ns[i];
                const float x0 = static_cast<float>(laneX[n.lane]) + NOTE_SIDE_MARGIN;
                out.push_back({i, x0, x0 + n.width * laneWidth - NOTE_SIDE_MARGIN * 2.0f,
                               static_cast<float>(judgeY - (n.time - (scrollTimeMs + scrollSubMs)) * ppm)});
            }
        }
        return out;
    };
    // 矢印の当たり：-1 = なし、0 = 左、1 = 右
    auto widthArrowHit = [&](const WidthTarget& t, int mx, int my) -> int{
        if(std::fabs(my - t.yc) > WIDTH_ARROW_H * 0.5f + 3.0f) return -1;
        const float l1 = t.x0 - WIDTH_FRAME_PAD - WIDTH_ARROW_GAP, l0 = l1 - WIDTH_ARROW_W;
        const float r0 = t.x1 + WIDTH_FRAME_PAD + WIDTH_ARROW_GAP, r1 = r0 + WIDTH_ARROW_W;
        if(mx >= l0 - 3.0f && mx <= l1 + 2.0f) return 0;
        if(mx >= r0 - 2.0f && mx <= r1 + 3.0f) return 1;
        return -1;
    };
    // 矢印を押したか調べて、押していたら幅のドラッグを始める
    auto tryStartWidthDrag = [&](int mx, int my, double ppm) -> bool{
        const auto targets = widthTargets(ppm);
        for(const auto& t : targets){
            const int side = widthArrowHit(t, mx, my);
            if(side < 0) continue;
            widthOrigins.clear();
            widthOfSpeed = !falseMode && speedPickIndex >= 0;
            for(const auto& u : targets){
                if(widthOfSpeed){
                    const auto& sp = currentDiff().speedEvents[u.index];
                    widthOrigins.push_back({u.index, static_cast<double>(sp.lane), sp.width});
                }
                else if(falseMode){
                    const auto& f = currentDiff().falseNotes[u.index];
                    widthOrigins.push_back({u.index, f.x, f.width});
                }
                else{
                    const auto& n = currentDiff().notes[u.index];
                    widthOrigins.push_back({u.index, static_cast<double>(n.lane), n.width});
                }
            }
            widthAnchorX = mx;
            widthLeftSide = (side == 0);
            widthOfFalse = falseMode;
            dragMode = DragMode::ResizeWidth;
            return true;
        }
        return false;
    };
    // 幅のドラッグ中：マウスが動いたレーンの数だけ、全部の幅を同じだけ変える（はみ出し・幅 1 で止める）
    auto applyWidthDrag = [&](int mx){
        int d = static_cast<int>(std::lround(static_cast<double>(mx - widthAnchorX) / laneWidth));
        // 動かせる範囲を、選んだ全部で一番きついものに合わせる
        int dMin = -1000, dMax = 1000;
        for(const auto& o : widthOrigins){
            const double leftRoom  = std::max(0.0, o.x);                        // 左の端（レーン 0）までの余り
            const double rightRoom = std::max(0.0, 6.0 - (o.x + o.width));     // 右の端（レーン 6）までの余り
            if(widthLeftSide){
                dMin = std::max(dMin, -static_cast<int>(std::floor(leftRoom + 1e-6)));   // 左へ広げる：はみ出さない
                dMax = std::min(dMax, o.width - 1);                                       // 右へ狭める：幅 1 まで
            }
            else{
                dMin = std::max(dMin, -(o.width - 1));                                    // 左へ狭める：幅 1 まで
                dMax = std::min(dMax, static_cast<int>(std::floor(rightRoom + 1e-6)));    // 右へ広げる：はみ出さない
            }
        }
        d = std::clamp(d, dMin, dMax);
        for(const auto& o : widthOrigins){
            const double nx = widthLeftSide ? o.x + d : o.x;
            const int nw = widthLeftSide ? o.width - d : o.width + d;
            if(widthOfSpeed){
                if(o.index >= currentDiff().speedEvents.size()) continue;
                auto& sp = currentDiff().speedEvents[o.index];
                sp.lane = static_cast<int>(std::lround(nx));
                sp.width = nw;
            }
            else if(widthOfFalse){
                if(o.index >= currentDiff().falseNotes.size()) continue;
                auto& f = currentDiff().falseNotes[o.index];
                f.x = nx;
                f.width = nw;
            }
            else{
                if(o.index >= currentDiff().notes.size()) continue;
                auto& n = currentDiff().notes[o.index];
                n.lane = static_cast<int>(std::lround(nx));
                n.width = nw;
            }
        }
    };

    auto clearSelection = [&](){
        for(auto& d : difficulties){
            for(auto& n : d.notes){
                n.selected = false;
                n.tailSelected = false;
            }
            for(auto& s : d.speedEvents) s.selected = false;
        }
    };

    // 終端だけが選ばれているロングの数
    auto countTailSelected = [&]() -> int {
        int c = 0;
        for(const auto& n : currentDiff().notes){
            if(n.tailSelected) c++;
        }
        return c;
    };

    // 範囲選択で選んでいる A_SPEED・B_SPEED の数
    auto countSelectedSpeed = [&]() -> int {
        int c = 0;
        for(const auto& s : currentDiff().speedEvents) if(s.selected) c++;
        return c;
    };

    // 選んでいるものの数（ノーツ ＋ A_SPEED・B_SPEED）
    auto countSelected = [&]() -> int {
        int c = 0;
        for(const auto& n : currentDiff().notes){
            if(n.selected) c++;
        }
        c += countSelectedSpeed();
        return c;
    };

    // 範囲選択がないときは、クリックで選んでいる1個を対象にする
    // （1個だけでも Ctrl+C / Ctrl+R / Delete が効くように）
    auto promoteSingleSelection = [&](){
        if(countSelected() == 0 && selectedNoteIndex >= 0 &&
           selectedNoteIndex < static_cast<int>(currentDiff().notes.size())){
            currentDiff().notes[selectedNoteIndex].selected = true;
        }
    };

    // 四角に入っているノーツに旗を立てる（時間とレーンの両方で判定。時間はヘッドの位置で見る）
    auto updateBoxSelection = [&](double ppm){
        const double t0 = boxStartTime;
        const double t1 = (scrollTimeMs + scrollSubMs) + (judgeY - boxNowY) / ppm;
        const double tMin = std::min(t0, t1);
        const double tMax = std::max(t0, t1);
        const int l0 = laneAtX(boxStartX);
        const int l1 = laneAtX(boxNowX);
        const int lMin = std::min(l0, l1);
        const int lMax = std::max(l0, l1);

        // false ノーツ編集中：false ノーツを選ぶ（出現の時刻が四角に入っていて、横が一部でも重なるもの）
        //   出現の時刻は入っていないが、消滅の時刻（小さな帯の上の端）だけが入っている → 帯の上の端だけを選ぶ
        //   （ふつうのロングの終端だけを選ぶのと同じ。つまみをドラッグすると、選んだもの全部の消滅の時刻が同じだけ動く）
        if(falseMode){
            for(auto& f : currentDiff().falseNotes){
                const bool laneHit = (f.x < lMax + 1) && (f.x + f.width > lMin);
                const bool timeHit = (f.start >= tMin) && (f.start <= tMax);
                const bool endHit  = (f.end >= tMin) && (f.end <= tMax);
                f.selected = laneHit && timeHit;
                f.endSelected = !f.selected && laneHit && endHit;
            }
            return;
        }

        // 四角がレーンにかかっていないとき（レーンの左の SPEED の枠だけを囲んだときなど）は、ノーツは選ばない
        const int xMin = std::min(boxStartX, boxNowX), xMax = std::max(boxStartX, boxNowX);
        const bool overLanes = xMax >= laneX[0] && xMin < laneX[0] + laneWidth * 6;

        // A_SPEED・B_SPEED：レーンの左の枠（「A_SPD 1.00x」の箱）が、四角と重なっているものを選ぶ
        //   枠の位置は、前のフレームで描いた所（speedLabelHits）。画面の外の枠は、時刻が四角に入っていれば選ぶ
        {
            const float yA = static_cast<float>(judgeY - (boxStartTime - (scrollTimeMs + scrollSubMs)) * ppm);
            const float yMin = std::min(yA, static_cast<float>(boxNowY)), yMax = std::max(yA, static_cast<float>(boxNowY));
            auto& evs = currentDiff().speedEvents;
            std::vector<char> onScreen(evs.size(), 0);
            for(auto& ev : evs) ev.selected = false;
            for(const auto& h : speedLabelHits){
                if(h.index < 0 || h.index >= static_cast<int>(evs.size())) continue;
                onScreen[h.index] = 1;
                const bool hit = h.rect.x < xMax && h.rect.x + h.rect.w > xMin && h.rect.y < yMax && h.rect.y + h.rect.h > yMin;
                if(hit) evs[h.index].selected = true;
            }
            const bool overLabels = xMin < laneX[0] - 10;   // 四角が枠の並ぶ所（レーンの左）にかかっている
            for(size_t i = 0; i < evs.size(); i++){
                if(!onScreen[i] && overLabels && evs[i].time >= tMin && evs[i].time <= tMax) evs[i].selected = true;
            }
        }

        for(auto& n : currentDiff().notes){
            const bool laneHit = overLanes && (n.lane <= lMax) && (n.lane + n.width - 1 >= lMin);   // 幅のあるノーツは一部でも重なればOK
            const bool timeHit = (n.time >= tMin) && (n.time <= tMax);
            n.selected = laneHit && timeHit;

            // ロングの終端だけが四角に入っている（ヘッドは入っていない）→ 終端だけを選ぶ
            //   ドラッグすると、終端を選んだロング全部の長さが、同じだけ伸び縮みする
            const int32_t tailTime = n.time + n.duration;
            n.tailSelected = !n.selected && laneHit && n.isLong() && tailTime >= tMin && tailTime <= tMax;
        }
    };

    // false ノーツ編集中のコピー：範囲選択したもの＋クリックで選んでいるもの
    //   出現・消滅・途中の見た目の変わる時刻を、出現が一番早いものからの相対時刻にして入れる
    auto copyFalseSelection = [&](){
        auto& fns = currentDiff().falseNotes;
        if(selectedFalseIndex >= 0 && selectedFalseIndex < static_cast<int>(fns.size())) fns[selectedFalseIndex].selected = true;
        int32_t base = std::numeric_limits<int32_t>::max();
        for(const auto& f : fns) if(f.selected) base = std::min(base, f.start);
        if(base == std::numeric_limits<int32_t>::max()) return;   // 何も選ばれていない

        Blueprint bp;
        for(const auto& f : fns){
            if(!f.selected) continue;
            EditorFalseNote c = f;
            c.start -= base;
            c.end   -= base;
            for(auto& l : c.changes) l.time -= base;
            c.selected = false;
            c.endSelected = false;
            bp.falseNotes.push_back(c);
            bp.lengthMs = std::max(bp.lengthMs, c.end);
        }
        std::stable_sort(bp.falseNotes.begin(), bp.falseNotes.end(),
                         [](const EditorFalseNote& a, const EditorFalseNote& b){ return a.start < b.start; });

        char tbuf[16] = "--:--:--";
        const std::time_t now = std::time(nullptr);
        if(const std::tm* lt = std::localtime(&now)) std::strftime(tbuf, sizeof(tbuf), "%H:%M:%S", lt);
        bp.copiedAt = tbuf;

        blueprints.insert(blueprints.begin(), bp);
        if(blueprints.size() > MAX_BLUEPRINTS) blueprints.resize(MAX_BLUEPRINTS);
    };

    auto copySelection = [&](){
        if(falseMode){ copyFalseSelection(); return; }
        promoteSingleSelection();
        int32_t base = std::numeric_limits<int32_t>::max();
        for(const auto& n : currentDiff().notes){
            if(n.selected) base = std::min(base, n.time);
        }
        for(const auto& sp : currentDiff().speedEvents){
            if(sp.selected) base = std::min(base, sp.time);
        }
        if(base == std::numeric_limits<int32_t>::max()) return;   // 何も選ばれていない

        Blueprint bp;
        for(const auto& n : currentDiff().notes){
            if(!n.selected) continue;
            EditorNote c = n;
            c.time -= base;
            c.selected = false;
            c.tailSelected = false;
            bp.notes.push_back(c);
            bp.lengthMs = std::max(bp.lengthMs, c.time + c.duration);
        }
        // A_SPEED・B_SPEED も、同じ基準の相対時刻で入れる（適用時間の終わりまでを長さに入れる）
        for(const auto& sp : currentDiff().speedEvents){
            if(!sp.selected) continue;
            EditorSpeedEvent c = sp;
            c.time -= base;
            c.selected = false;
            bp.speedEvents.push_back(c);
            bp.lengthMs = std::max(bp.lengthMs, c.time + c.duration);
        }
        // 時刻順に並べておく（一覧の小さな図と、貼り付けの順番のため）
        std::stable_sort(bp.notes.begin(), bp.notes.end(),
                         [](const EditorNote& a, const EditorNote& b){ return a.time < b.time; });

        char tbuf[16] = "--:--:--";
        const std::time_t now = std::time(nullptr);
        if(const std::tm* lt = std::localtime(&now)) std::strftime(tbuf, sizeof(tbuf), "%H:%M:%S", lt);
        bp.copiedAt = tbuf;

        blueprints.insert(blueprints.begin(), bp);                 // 一番新しいものを先頭（最前）に
        if(blueprints.size() > MAX_BLUEPRINTS) blueprints.resize(MAX_BLUEPRINTS);
    };

    // ブループリント index を、判定ライン（今の再生位置）に一番近いグリッド線へ貼り付ける
    //   グリッド線は今のスナップ（16 分なら 16 分の線）。貼ったノーツが選ばれた状態になる（そのままドラッグで動かせる）
    auto pasteBlueprint = [&](size_t index){
        if(index >= blueprints.size()) return;
        clearSelection();
        const int32_t base = std::max<int32_t>(0, snapToGrid(scrollTimeMs));
        for(const auto& c : blueprints[index].notes){
            EditorNote n = c;
            n.time += base;
            n.selected = true;
            n.tailSelected = false;
            currentDiff().notes.push_back(n);
        }
        // A_SPEED・B_SPEED：同じずれで貼り、時刻の順に並べ直す（番号が変わるので、SPEED の編集ウィンドウは閉じる）
        if(!blueprints[index].speedEvents.empty()){
            for(const auto& c : blueprints[index].speedEvents){
                EditorSpeedEvent sp = c;
                sp.time += base;
                sp.selected = true;
                currentDiff().speedEvents.push_back(sp);
            }
            std::stable_sort(currentDiff().speedEvents.begin(), currentDiff().speedEvents.end(),
                             [](const EditorSpeedEvent& a, const EditorSpeedEvent& b){ return a.time < b.time; });
            speedEditOpen = false;
            speedEditIndex = -1;
        }
        // false ノーツ：同じずれで貼る（出現・消滅・途中の見た目の時刻をまとめてずらす）。貼ったものが選ばれた状態になる
        if(!blueprints[index].falseNotes.empty()){
            clearFalseSelection();
            selectedFalseIndex = -1;
            for(const auto& c : blueprints[index].falseNotes){
                EditorFalseNote f = c;
                f.start += base;
                f.end   += base;
                for(auto& l : f.changes) l.time += base;
                f.selected = true;
                f.endSelected = false;
                currentDiff().falseNotes.push_back(f);
            }
        }
        selectedNoteIndex = -1;
    };
    // Ctrl+V・メニューの「貼り付け」：最前（一番新しい）のブループリントを貼る
    auto pasteClipboard = [&](){ pasteBlueprint(0); };

    // 左右反転：レーン 0⇔5, 1⇔4, 2⇔3。幅のあるノーツは右端が左端になるように 6 - lane - width
    auto mirrorSelection = [&](){
        promoteSingleSelection();
        for(auto& n : currentDiff().notes){
            if(n.selected) n.lane = 6 - n.lane - n.width;
        }
        for(auto& sp : currentDiff().speedEvents){
            if(sp.selected) sp.lane = 6 - sp.lane - sp.width;   // SPEED の効くレーンも左右反転
        }
    };

    auto deleteSelection = [&](){
        promoteSingleSelection();
        std::erase_if(currentDiff().notes, [](const EditorNote& n){ return n.selected; });
        if(countSelectedSpeed() > 0){
            std::erase_if(currentDiff().speedEvents, [](const EditorSpeedEvent& sp){ return sp.selected; });
            speedEditOpen = false;   // 番号がずれるので、SPEED の編集ウィンドウは閉じる
            speedEditIndex = -1;
        }
        selectedNoteIndex = -1;   // 番号がずれるので、クリック選択は解除する
        speedPickIndex = -1;
        dragMode = DragMode::None;
        dragNoteIndex = -1;
    };

    // =================================================================
    //  キーボード配置モード（Ctrl+K で ON/OFF）
    //    ・プレイと同じキー設定（PlayerSettings::laneBindings）のキーを押すと、
    //      判定ライン（今の再生位置）に一番近いグリッド線へ、パレットで選んだノーツを置く
    //    ・ロングは「押した位置が始点」。押している間、終点が判定ラインに一番近いグリッド線まで伸び、
    //      離したところで決まる（再生中なら曲に合わせて伸びる／止めているならホイールで伸ばせる）
    //    ・キーの「押した瞬間」は、SDL のイベントではなく毎フレームの状態の変化で見る
    //      （プレイ画面と同じ isBindingPressed を使うので、コントローラーのボタンでも置ける）
    // =================================================================
    PlayerSettings editorSettings;
    loadPlayerSettings(editorSettings);   // キー設定を読むためだけに使う（エディタからは保存しない）

    std::string kbKeyNames[6];            // レーンの下に出すキーの名前
    for(int i = 0; i < 6; i++) kbKeyNames[i] = bindingName(editorSettings.laneBindings[i]);

    bool     keyboardMode = false;
    bool     kbPrev[6] = {};              // 前のフレームで押していたか（「押した瞬間」を見つける用）
    bool     kbHeld[6] = {};              // 今押しているか（キービームの描画用）
    uint32_t kbReleaseTicks[6] = {};      // 離した時刻（キービームを少しずつ消す用。0 = まだ離していない）
    constexpr uint32_t KEY_BEAM_FADE_MS = 150;

    // 押している間に伸ばしているロングノーツ（レーンのキーごと）
    //   ノーツは vector の番号で覚えるが、削除・移動などで番号がずれることがあるので、
    //   使う前に「置いたときの時刻・レーン・難易度」と一致するかを必ず確かめる
    struct KeyHold{
        bool    active = false;
        int     diff = 0;       // どの難易度に置いたか
        size_t  index = 0;      // currentDiff().notes の番号
        int32_t start = 0;      // 始点の時刻
        int     lane = 0;       // 左端のレーン
    };
    KeyHold keyHolds[6];

    // その入力（スキャンコード）がレーンのキーか
    auto isLaneKey = [&](SDL_Scancode sc) -> bool {
        const InputBinding b = InputBinding::key(sc);
        for(int i = 0; i < 6; i++){
            if(editorSettings.laneBindings[i] == b) return true;
        }
        return false;
    };

    auto setKeyboardMode = [&](bool on){
        keyboardMode = on;
        // 切り替えた瞬間に押しっぱなしのキー（Ctrl+K の K など）を「押した瞬間」と数えないように、今の状態で埋めておく
        const Uint8* ks = SDL_GetKeyboardState(nullptr);
        for(int i = 0; i < 6; i++){
            kbPrev[i] = on && isBindingPressed(editorSettings.laneBindings[i], ks);
            kbHeld[i] = false;
            kbReleaseTicks[i] = 0;
            keyHolds[i].active = false;
        }
    };

    // 重なってはいけないノーツか：DRAG(3) 以外（通常・通常C・それらのロング・LANE）
    //   DRAG はどのノーツとも重ねてよい（単発+DRAG、DRAG+DRAG など）
    auto isSolidType = [](int type) -> bool { return type != 3; };

    // 2つのノーツのレーンが重なっているか（幅のあるノーツは一部でも重なれば重なり）
    auto lanesOverlap = [](int laneA, int widthA, int laneB, int widthB) -> bool {
        return laneA <= laneB + widthB - 1 && laneB <= laneA + widthA - 1;
    };

    // 時刻 t・レーン lane〜lane+width-1 に type のノーツを置くと、ほかのノーツと重なるか
    //   既存のロングは [始点, 終点] の全体を占めているとみなす
    auto keyPlaceBlocked = [&](int lane, int width, int type, int32_t t) -> bool {
        if(!isSolidType(type)) return false;
        for(const auto& n : currentDiff().notes){
            if(!isSolidType(n.noteTypeInt)) continue;
            if(!lanesOverlap(lane, width, n.lane, n.width)) continue;
            if(t >= n.time && t <= n.time + n.duration) return true;
        }
        return false;
    };

    // ロングを伸ばすとき、ぶつかる相手：start より後にある、同じレーンの重なってはいけないノーツの始点のうち一番近いもの
    //   なければ int32_t の最大値
    auto nextBlockingHead = [&](int lane, int width, int type, int32_t start, size_t selfIndex) -> int32_t {
        int32_t best = std::numeric_limits<int32_t>::max();
        if(!isSolidType(type)) return best;
        const auto& notes = currentDiff().notes;
        for(size_t j = 0; j < notes.size(); j++){
            if(j == selfIndex) continue;
            const auto& n = notes[j];
            if(!isSolidType(n.noteTypeInt)) continue;
            if(!lanesOverlap(lane, width, n.lane, n.width)) continue;
            if(n.time > start) best = std::min(best, n.time);
        }
        return best;
    };

    // keyHolds[k] が指しているノーツ。もう同じノーツでなければ nullptr
    auto holdNote = [&](const KeyHold& h) -> EditorNote* {
        if(!h.active || h.diff != currentDiffIndex) return nullptr;
        auto& notes = currentDiff().notes;
        if(h.index >= notes.size()) return nullptr;
        EditorNote& n = notes[h.index];
        if(n.time != h.start || n.lane != h.lane || !n.isLong()) return nullptr;
        return &n;
    };

    // レーンのキー keyLane が押された：ノーツを置く
    auto keyPlaceNote = [&](int keyLane, uint32_t nowTicks){
        const editorui::PaletteItem& pal = editorui::PALETTE[paletteIndex];
        const int width = std::clamp(toolWidth, 1, 6);
        const int lane = std::min(keyLane, 6 - width);   // 右にはみ出すときは左にずらす

        const int32_t t = std::max<int32_t>(0, snapToGrid(scrollTimeMs));
        if(keyPlaceBlocked(lane, width, pal.type, t)) return;   // 重なるなら置かない

        EditorNote n;
        n.noteTypeInt = pal.type;
        n.lane = lane;
        n.width = width;
        n.time = t;
        n.duration = 0;
        n.hasCustomSpeed = toolHasCustomSpeed;
        n.customSpeed = toolCustomSpeed;

        if(pal.isLong){
            // まずは 1 マス分の長さで置き、押している間に伸ばす
            n.duration = std::max<int32_t>(1, stepGrid(t, +1) - t);
        }

        currentDiff().notes.push_back(n);
        const size_t idx = currentDiff().notes.size() - 1;
        selectedNoteIndex = static_cast<int>(idx);

        if(pal.isLong){
            KeyHold& h = keyHolds[keyLane];
            h.active = true;
            h.diff = currentDiffIndex;
            h.index = idx;
            h.start = t;
            h.lane = lane;
        }

        // 手応え：置いた音と判定ボックスの光
        //   再生中で、置いた位置がまだ判定ラインより先（未来）なら、そこを通るときにプレビューが鳴らすので鳴らさない
        if(!(isPlaying && t > scrollTimeMs)){
            FlashEffect fx;
            fx.lane = lane;
            fx.width = width;
            fx.spawnTime = nowTicks;
            flashEffects.push_back(fx);
            if(tap_sound) Mix_PlayChannel(-1, tap_sound, 0);
        }
    };

    // 押している間のロングを、判定ラインに一番近いグリッド線まで伸ばす（毎フレーム）
    auto updateKeyHolds = [&](){
        for(int k = 0; k < 6; k++){
            KeyHold& h = keyHolds[k];
            if(!h.active) continue;
            EditorNote* n = holdNote(h);
            if(!n){ h.active = false; continue; }   // 消された・動かされた・難易度を変えた

            const int32_t minEnd = std::max<int32_t>(h.start + 1, stepGrid(h.start, +1));   // 最低 1 マス
            int32_t end = std::max(minEnd, snapToGrid(scrollTimeMs));

            // 前にある重なってはいけないノーツの手前（1 マス前）で止める
            const int32_t limit = nextBlockingHead(n->lane, n->width, n->noteTypeInt, h.start, h.index);
            if(limit != std::numeric_limits<int32_t>::max()){
                const int32_t cap = stepGrid(limit, -1);
                end = (cap >= minEnd) ? std::min(end, cap) : minEnd;
            }
            n->duration = end - h.start;
        }
    };

    MusicAnalysis musicResult;          // Music Settings の結果（画面に出す用）
    bool hasMusicResult = false;
    BpmAnalysisResult bpmResult;
    bool hasBpmResult = false;
    TempoMapResult tempoMap;
    bool hasTempoMap = false;
    bool replaceBpmEvents = true;

    bool running = true;
    SDL_Event e;
    GameScene nextScene = GameScene::Select;

    while(running){
        uint32_t nowTicks = SDL_GetTicks();
        uint32_t frameDeltaMs = nowTicks - lastFrameticks;
        lastFrameticks = nowTicks;

        if(scrollTimeMs != scrollSubBase){ scrollSubMs = 0.0; scrollSubBase = scrollTimeMs; }   // 再生などで動いた → 細かいずれは無し

        if(currentDiffIndex < 0) currentDiffIndex = 0;
        if(currentDiffIndex >= static_cast<int>(difficulties.size())) currentDiffIndex = static_cast<int>(difficulties.size()) - 1;

        if(isPlaying){
            if(pendingAudioLatencyMs > 0){
                int32_t consumed = std::min(pendingAudioLatencyMs, static_cast<int32_t>(frameDeltaMs));
                pendingAudioLatencyMs -= consumed;
                int32_t remaining = static_cast<int32_t>(frameDeltaMs) - consumed;
                scrollTimeMs += remaining;
            }
            else{
                scrollTimeMs += static_cast<int32_t>(frameDeltaMs);
            }
        }

        // 曲が始まる前（オフセットがマイナス）を再生中：待つ時間が終わったら、曲を 0 秒から鳴らし始める
        if(isPlaying && bgm && audioStartDelayMs > 0 && pendingAudioLatencyMs == 0){
            audioStartDelayMs -= static_cast<int32_t>(frameDeltaMs);
            if(audioStartDelayMs <= 0){
                audioStartDelayMs = 0;
                Mix_SetMusicPosition(0.0);
                Mix_ResumeMusic();
            }
        }

        // 曲の終わり：曲が最後まで鳴り終わったら、再生を止める
        //   musicNeedsStart を true にしておくと、次に再生したとき「続きから（Resume）」ではなく
        //   「最初から鳴らし直して（PlayMusic）、今の位置まで飛ぶ（seek）」になる。
        //   ※ 鳴り終わった曲に Pause → Resume をしても音は出ない（前はそのせいで、戻して再生しても無音だった）
        if(isPlaying && bgm && !musicNeedsStart && pendingAudioLatencyMs == 0 && Mix_PlayingMusic() == 0){
            isPlaying = false;
            Mix_HaltMusic();
            musicNeedsStart = true;
        }

        if(isPlaying && bgm && pendingAudioLatencyMs == 0 &&
        Mix_PlayingMusic() && Mix_PausedMusic() == 0 &&
        (nowTicks - lastDriftCheckTicks) >= 200){
            lastDriftCheckTicks = nowTicks;

            double actualAudioMs = Mix_GetMusicPosition(bgm) * 1000.0;
            if(actualAudioMs >= 0.0){
                // seekMusicIfNeededの「音声位置 = chartTime - offset」という関係式の逆算
                double predictedAudioMs = static_cast<double>(scrollTimeMs) + meta.offsetMs;
                double drift = actualAudioMs - predictedAudioMs;

                if(std::abs(drift) > 5.0){
                    scrollTimeMs += static_cast<int32_t>(drift * 0.2);
                }
            }
        }

        double currentBpmAtPlayhead = getCurrentBpm(scrollTimeMs);
        if(scrollTimeMs != scrollSubBase){ scrollSubMs = 0.0; scrollSubBase = scrollTimeMs; }   // 再生で動いた
        double effectivePixelsPerMs = pixelsPerMs * (currentBpmAtPlayhead / currentDiff().bpm);

        // =================================================================
        //  範囲選択したものを、マウスの位置 (mx, my) で掴めるか調べて、掴めたらまとめて動かし始める
        //    当たり判定は画面の px で見る（拡大率やグリッドの細かさに関係なく、ノーツのあたりを押せば掴める）
        //    ・選んだノーツ：ヘッドの上下 HIT_PAD_PX まで。ロングは帯（ヘッド〜終点）のどこでもよい
        //    ・終端だけ選んだロング：終点の上下 HIT_PAD_PX まで
        //    ・どちらを掴んでも、選んだもの全部を一緒に動かす（ヘッドごと選んだもの → 位置、終端だけ → 長さ）
        //  戻り値：掴めたら true
        // =================================================================
        // 選んでいる A_SPEED・B_SPEED の、掴んだ瞬間の時刻を覚える（MoveSelection で一緒に動かす）
        auto collectSpeedOrigins = [&](){
            speedMoveOrigins.clear();
            const auto& evs = currentDiff().speedEvents;
            for(size_t j = 0; j < evs.size(); j++){
                if(evs[j].selected) speedMoveOrigins.push_back({j, evs[j].time});
            }
        };

        auto grabSelectionAt = [&](int mx, int my) -> bool {
            // 選んでいる SPEED の枠（レーンの左）を掴んだ → 選んだもの全部を、時刻だけ動かす（レーンは変えない）
            for(const auto& h : speedLabelHits){
                if(h.index < 0 || h.index >= static_cast<int>(currentDiff().speedEvents.size())) continue;
                if(!currentDiff().speedEvents[h.index].selected) continue;
                if(mx < h.rect.x || mx >= h.rect.x + h.rect.w || my < h.rect.y || my >= h.rect.y + h.rect.h) continue;
                const double rawTime = (scrollTimeMs + scrollSubMs) + (judgeY - my) / effectivePixelsPerMs;
                dragMode = DragMode::MoveSelection;
                moveOrigins.clear();
                tailOrigins.clear();
                const auto& notes = currentDiff().notes;
                for(size_t j = 0; j < notes.size(); j++){
                    if(notes[j].selected){
                        MoveOrigin o;
                        o.index = j;
                        o.time = notes[j].time;
                        o.lane = notes[j].lane;
                        moveOrigins.push_back(o);
                    }
                    else if(notes[j].tailSelected){
                        tailOrigins.push_back({j, notes[j].duration});
                    }
                }
                collectSpeedOrigins();
                moveAnchorTime = std::max<int32_t>(0, snapToGrid(rawTime));
                moveAnchorLane = 0;
                selectionLaneLocked = true;
                selectedNoteIndex = -1;
                return true;
            }

            int lane = -1;
            for(int l = 0; l < 6; l++){
                if(mx >= laneX[l] && mx < laneX[l] + laneWidth){ lane = l; break; }
            }
            if(lane < 0) return false;

            const float HIT_PAD_PX = NOTE_HEAD_H * 0.5f + 10.0f;
            auto yOf = [&](double t){ return static_cast<float>(judgeY - (t - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs); };
            const float fy = static_cast<float>(my);
            auto& notes = currentDiff().notes;

            bool grabbed = false, grabbedTail = false;
            for(const auto& n : notes){
                if(lane < n.lane || lane > n.lane + n.width - 1) continue;
                if(n.tailSelected && std::abs(fy - yOf(n.time + n.duration)) <= HIT_PAD_PX){
                    grabbed = grabbedTail = true;   // 終端を先に見る（終端を掴みやすくするため）
                    break;
                }
            }
            if(!grabbed){
                for(const auto& n : notes){
                    if(!n.selected || lane < n.lane || lane > n.lane + n.width - 1) continue;
                    const float headY = yOf(n.time);
                    const float topY  = n.isLong() ? yOf(n.time + n.duration) : headY;   // ロングは帯も当たり
                    if(fy >= topY - HIT_PAD_PX && fy <= headY + HIT_PAD_PX){ grabbed = true; break; }
                }
            }
            if(!grabbed) return false;

            const double rawTime = (scrollTimeMs + scrollSubMs) + (judgeY - my) / effectivePixelsPerMs;
            dragMode = DragMode::MoveSelection;
            moveOrigins.clear();
            tailOrigins.clear();
            for(size_t j = 0; j < notes.size(); j++){
                if(notes[j].selected){
                    MoveOrigin o;
                    o.index = j;
                    o.time = notes[j].time;
                    o.lane = notes[j].lane;
                    moveOrigins.push_back(o);
                }
                else if(notes[j].tailSelected){
                    tailOrigins.push_back({j, notes[j].duration});
                }
            }
            collectSpeedOrigins();
            moveAnchorTime = std::max<int32_t>(0, snapToGrid(rawTime));
            moveAnchorLane = lane;
            selectionLaneLocked = grabbedTail;   // 終端を掴んだときは、横（レーン）には動かさない
            selectedNoteIndex = -1;
            return true;
        };

        //イベント処理
        while(SDL_PollEvent(&e) != 0){
            ImGui_ImplSDL2_ProcessEvent(&e);

            // エディタを離れる：保存していない変更があれば、先に確認のウィンドウを出す
            auto requestLeave = [&](GameScene next){
                if(!savedChartPending && buildChartText(meta, difficulties) != savedChartText){
                    unsavedAskRequest = true;
                    unsavedAskNext = next;
                }
                else{
                    running = false;
                    nextScene = next;
                }
            };

            if(e.type == SDL_QUIT){
                requestLeave(GameScene::Shutdown);
            }

            if(e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE && e.key.repeat == 0){
                if(eventMenuOpen){
                    eventMenuCloseRequest = true;   // メニューが開いているときは、メニューを閉じるだけ
                }
                else if(selectMenuOpen){
                    selectMenuCloseRequest = true;  // 範囲選択のメニューも同じく、閉じるだけ
                }
                else if(speedEditOpen){
                    speedEditCloseRequest = true;   // SPEED の編集ウィンドウも閉じるだけ
                }
                else if(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)){
                    closePopupsRequest = true;      // プレビュー・高さ・イージング・保存の確認などのポップアップを閉じるだけ
                }
                else if(falsePlaceOpen){
                    falsePlaceOpen = false;         // false ノーツの配置のウィンドウも閉じるだけ
                    falsePlaceDrag = -1;
                }
                else if(propsOpen){
                    propsOpen = false;              // 譜面のプロパティを閉じる
                }
                else if(blueprintOpen){
                    blueprintOpen = false;          // ブループリントの一覧をしまう
                }
                else{
                    requestLeave(GameScene::Select);
                }
            }

            // ----- キーボード配置モード -----
            //   Ctrl+K：モードの ON/OFF（入力欄で文字を打っている最中でも切り替えられる）
            //   モード中は、レーンのキーを最優先にする。
            //   レーンのキーに W・S・M・1〜7・Space などが入っていても、下のショートカットには流さない
            //   （Ctrl 付きの操作と Esc はそのまま使える。ノーツを置く処理はイベントループの後で行う）
            if(e.type == SDL_KEYDOWN){
                const bool ctrlNow = (SDL_GetModState() & KMOD_CTRL) != 0;
                if(ctrlNow && e.key.repeat == 0 && e.key.keysym.sym == SDLK_k){
                    setKeyboardMode(!keyboardMode);
                    continue;
                }
                // Ctrl+N：false ノーツ編集の ON/OFF
                if(ctrlNow && e.key.repeat == 0 && e.key.keysym.sym == SDLK_n){
                    falseMode = !falseMode;
                    selectedFalseIndex = -1;
                    clearFalseSelection();
                    selectedNoteIndex = -1;
                    clearSelection();
                    dragMode = DragMode::None;
                    dragNoteIndex = -1;
                    boxSelecting = false;
                    continue;
                }
                if(keyboardMode && !ctrlNow && !io.WantTextInput &&
                   e.key.keysym.sym != SDLK_ESCAPE && isLaneKey(e.key.keysym.scancode)){
                    continue;
                }
            }

            // 「文字を入力している最中」だけキーを ImGui に譲る。
            //   WantCaptureKeyboard は、ウィンドウを触っただけでも true になることがあるので使わない。
            //   WantTextInput は、入力欄（名前・BPM など）にカーソルがあるときだけ true になる。
            bool imguiWantsKeyBoard = io.WantTextInput;

            if(!imguiWantsKeyBoard && e.type == SDL_KEYDOWN && e.key.repeat == 0 && e.key.keysym.sym == SDLK_SPACE){
                togglePlayback();
            }

            // M キー：メトロノームの ON/OFF
            if(!imguiWantsKeyBoard && e.type == SDL_KEYDOWN && e.key.repeat == 0 && e.key.keysym.sym == SDLK_m &&
               (SDL_GetModState() & KMOD_CTRL) == 0){
                metronomeOn = !metronomeOn;
            }

            // 1〜5 キー：パレットのマスを選ぶ
            if(!imguiWantsKeyBoard && e.type == SDL_KEYDOWN && e.key.repeat == 0 &&
               e.key.keysym.sym >= SDLK_1 && e.key.keysym.sym < SDLK_1 + editorui::PALETTE_COUNT){
                paletteIndex = e.key.keysym.sym - SDLK_1;
                paletteScrollToSelected = true;
            }

            // Ctrl + S：保存（入力欄で文字を打っている最中でも保存できるように、imguiWantsKeyBoard は見ない）
            //   入力欄の中身は毎フレーム meta / difficulties に書き戻しているので、打ちかけの値もそのまま保存される
            const bool ctrlDown = (SDL_GetModState() & KMOD_CTRL) != 0;
            if(e.type == SDL_KEYDOWN && e.key.repeat == 0 && ctrlDown && e.key.keysym.sym == SDLK_s){
                saveToastOk = saveChart(savePathBuf, meta, difficulties);
                if(saveToastOk) savedChartText = buildChartText(meta, difficulties);
                saveToastTicks = SDL_GetTicks();
                continue;   // 下の「S = 1マス戻る」には流さない
            }

            // 範囲選択の操作
            //   入力欄で文字を打っている最中は、ImGui 側の Ctrl+C / V（文字のコピペ）を優先する
            //   ドラッグ中に押されるとノーツの番号がずれるので、ドラッグしていないときだけ
            if(!imguiWantsKeyBoard && e.type == SDL_KEYDOWN && e.key.repeat == 0 &&
               dragMode == DragMode::None && !boxSelecting){
                const SDL_Keycode key = e.key.keysym.sym;
                if(falseMode){
                    // false ノーツ編集中：Delete で選んでいる false ノーツを消す（ふつうのノーツのコピー等は使わない）
                    if(key == SDLK_DELETE){
                        // 範囲選択したもの全部と、クリックで選んだものを消す
                        auto& fns = currentDiff().falseNotes;
                        if(selectedFalseIndex >= 0 && selectedFalseIndex < static_cast<int>(fns.size())) fns[selectedFalseIndex].selected = true;
                        std::erase_if(fns, [](const EditorFalseNote& f){ return f.selected; });
                        selectedFalseIndex = -1;
                        continue;
                    }
                    // Ctrl+C：選んでいる false ノーツをブループリントへ　Ctrl+V：最前のブループリントを判定ラインの位置へ
                    if(ctrlDown && key == SDLK_c){ copyFalseSelection(); continue; }
                    if(ctrlDown && key == SDLK_v){ pasteClipboard();     continue; }
                    if(ctrlDown && key == SDLK_r) continue;   // 左右反転は false ノーツでは使わない
                }
                if(ctrlDown && key == SDLK_c){ copySelection();   continue; }
                if(ctrlDown && key == SDLK_v){ pasteClipboard();  continue; }
                if(ctrlDown && key == SDLK_r){ mirrorSelection(); continue; }
                if(key == SDLK_DELETE){        deleteSelection(); continue; }
            }

            if(!imguiWantsKeyBoard && !ctrlDown && e.type == SDL_KEYDOWN && e.key.repeat == 0 && (e.key.keysym.sym == SDLK_w || e.key.keysym.sym == SDLK_s)){
                scrollTimeMs = stepGrid(scrollTimeMs, (e.key.keysym.sym == SDLK_w) ? +1 : -1);

                if(scrollTimeMs < 0) scrollTimeMs = 0;

                if(bgm /*&& isPlaying*/){
                    seekMusicIfNeeded(scrollTimeMs);
                }
            }

            //ImGuiパネル操作中はエディタ本体のクリック処理を無効化
            bool imguiWantsMouse = io.WantCaptureMouse;

            if(!imguiWantsMouse && e.type == SDL_MOUSEWHEEL){
                SDL_Keymod mod = SDL_GetModState();
                bool ctrlHeld = (mod & KMOD_CTRL) != 0;

                if(ctrlHeld){
                    // 目盛りの細かいホイール・タッチパッドでも、回した量に合わせて少しずつ（preciseY）
                    const double notches = (e.wheel.preciseY != 0.0f) ? static_cast<double>(e.wheel.preciseY) : static_cast<double>(e.wheel.y);
                    const double newPpm = std::clamp(pixelsPerMs * std::pow(ZOOM_STEP, notches), ZOOM_MIN, ZOOM_MAX);
                    // マウスの所の時刻を、ズームの後も同じ画面の位置に残す
                    //   時刻 = 表示の時刻 ＋ (判定ライン − y) ÷ 拡大率 → ズームの後の表示の時刻を逆に求める
                    int wmx = 0, wmy = 0;
                    SDL_GetMouseState(&wmx, &wmy);
                    if(scrollTimeMs != scrollSubBase){ scrollSubMs = 0.0; scrollSubBase = scrollTimeMs; }
                    const bool anchorMouse = !isPlaying && wmx >= laneX[0] - 40 && wmx < laneX[5] + laneWidth + 40 && wmy >= 0 && wmy < SCREEN_H;
                    const double ratio = effectivePixelsPerMs / pixelsPerMs;   // BPM の変化ぶん（表示の拡大率 = 拡大率 × これ）
                    const double dy = anchorMouse ? static_cast<double>(judgeY - wmy) : 0.0;
                    const double view = scrollTimeMs + scrollSubMs;
                    const double anchorT = view + dy / effectivePixelsPerMs;
                    pixelsPerMs = newPpm;
                    effectivePixelsPerMs = newPpm * ratio;   // 同じフレームのあとの操作も、新しい拡大率で
                    const double newView = std::max(0.0, anchorT - dy / (newPpm * ratio));
                    scrollTimeMs = static_cast<int32_t>(std::floor(newView + 0.5));
                    scrollSubMs = newView - scrollTimeMs;
                    scrollSubBase = scrollTimeMs;
                    if(bgm && scrollTimeMs != static_cast<int32_t>(std::floor(view + 0.5))) seekMusicIfNeeded(scrollTimeMs);
                }
                else{
                    if(e.wheel.y < 0) scrollTimeMs = stepGrid(scrollTimeMs, -1);
                    else if(e.wheel.y > 0) scrollTimeMs = stepGrid(scrollTimeMs, +1);

                    if(scrollTimeMs < 0) scrollTimeMs = 0;

                    if(bgm) seekMusicIfNeeded(scrollTimeMs);
                }
            }

            // 範囲選択のメニューが開いているときに、メニューの外を左クリック
            //   ・選んだノーツのあたり → メニューを閉じて、そのままドラッグで動かせる
            //   ・それ以外             → 選択を解除するだけ（ノーツは置かない）
            //   メニュー（ポップアップ）が開いている間は ImGui がマウスを使う（WantCaptureMouse）ので、下の処理には来ない。
            //   そのため、ここで先に「メニューの外か」を自分で調べる
            if(e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && selectMenuOpen){
                const float fx = static_cast<float>(e.button.x), fy = static_cast<float>(e.button.y);
                const bool insideMenu = fx >= selectMenuMin.x && fx < selectMenuMax.x && fy >= selectMenuMin.y && fy < selectMenuMax.y;
                if(!insideMenu){
                    if(!grabSelectionAt(e.button.x, e.button.y)) clearSelection();
                    selectMenuCloseRequest = true;
                    continue;
                }
            }

            if(!imguiWantsMouse && e.type == SDL_MOUSEBUTTONDOWN){
                int mx = e.button.x;
                int my = e.button.y;

                // レーンの左の「SPD ○x」の枠を左クリック → その SPEED イベントの編集ウィンドウを開く
                //   ・Shift を押しているとき → 範囲選択を始める（下の Shift + 左ドラッグへ）
                //   ・範囲選択で選んでいる枠 → 選んだもの全部をドラッグで動かす（grabSelectionAt）
                if(e.button.button == SDL_BUTTON_LEFT && (SDL_GetModState() & KMOD_SHIFT) == 0){
                    if(countSelectedSpeed() > 0 && grabSelectionAt(mx, my)) continue;
                    int hit = -1;
                    for(const auto& h : speedLabelHits){
                        if(mx >= h.rect.x && mx < h.rect.x + h.rect.w && my >= h.rect.y && my < h.rect.y + h.rect.h){
                            hit = h.index;
                            break;
                        }
                    }
                    if(hit >= 0){
                        speedEditIndex = hit;
                        speedEditRequest = true;
                        speedEditPos = ImVec2(static_cast<float>(mx + 12), static_cast<float>(my));
                        continue;
                    }
                }

                // ----- false ノーツ編集中：レーンの上のクリックは、全部 false ノーツの操作にする -----
                //   当たりは画面の上の形（falseGeom）で調べる。優先する順：
                //     ① 小さな帯の上の端のつまみ → 消滅の時刻を変える（帯にさわったときだけ。ロングの終端と重なっても帯が優先）
                //     ② ロングの終端のつまみ     → ロングの長さを変える
                //     ③ ヘッド（出現の位置）     → 選んで、上下に動かす。動かさずに離したらプレビューを開く
                //     ④ 小さな帯・ロングの帯     → 選んで、上下に動かす
                //     どれでもない               → 新しく置く（そのまま上へドラッグで消滅の時刻）
                // 幅の矢印（選んでいるノーツのヘッドの左右）を押した → 幅のドラッグ（ほかの操作より先に調べる）
                if(e.button.button == SDL_BUTTON_LEFT && !(SDL_GetModState() & KMOD_SHIFT) &&
                   tryStartWidthDrag(mx, my, effectivePixelsPerMs)){
                    continue;
                }
                // 掴んでいた SPEED は、ほかの所を押したら離す（Ctrl + 左クリックで線を押し直すと、また掴む）
                if(e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT) speedPickIndex = -1;

                if(falseMode && mx >= laneX[0] - 20 && mx < laneX[0] + laneWidth * 6 &&
                   (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT)){
                    auto& fns = currentDiff().falseNotes;
                    // Ctrl + 左ダブルクリック：その時刻（一番近いグリッドの線）の配置のウィンドウを開く
                    //   Ctrl を押しながらの左クリックでは、ノーツを置かない（1 回目のクリックで置かれないように）
                    if(e.button.button == SDL_BUTTON_LEFT && (SDL_GetModState() & KMOD_CTRL)){
                        if(e.button.clicks >= 2){
                            const double rawT = (scrollTimeMs + scrollSubMs) + (judgeY - my) / effectivePixelsPerMs;
                            falsePlaceTime = std::max<int32_t>(0, snapToGrid(rawT));
                            for(int k = 0; k < FALSE_PLACE_DIV_COUNT; k++) if(FALSE_PLACE_DIVS[k] == gridDivisor) falsePlaceDiv = gridDivisor;
                            falsePlaceRequest = true;
                            falsePlacePos = ImVec2(static_cast<float>(mx) + 30.0f, static_cast<float>(my) - 300.0f);
                        }
                        continue;
                    }
                    // Shift + 左ドラッグ：false ノーツの範囲選択（四角の描き方はふつうのノーツと同じ）
                    if(e.button.button == SDL_BUTTON_LEFT && (SDL_GetModState() & KMOD_SHIFT)){
                        boxSelecting = true;
                        falseMultiLoaded = false;   // 選び直したら、まとめて変える値を読み込み直す
                        boxStartTime = (scrollTimeMs + scrollSubMs) + (judgeY - my) / effectivePixelsPerMs;
                        boxStartX = mx;
                        boxNowX = mx;
                        boxNowY = my;
                        selectedFalseIndex = -1;
                        continue;
                    }
                    const double rawTime = (scrollTimeMs + scrollSubMs) + (judgeY - my) / effectivePixelsPerMs;
                    const double gridMs = localGridMs(rawTime);
                    int32_t snappedTime = snapToGrid(rawTime);
                    if(snappedTime < 0) snappedTime = 0;
                    const float fmx = static_cast<float>(mx), fmy = static_cast<float>(my);

                    enum class FHit{ None, StripEnd, LongTail, Head, Body };
                    int hit = -1;
                    FHit kind = FHit::None;
                    for(int pass = 0; pass < 4 && hit < 0; pass++){
                        for(int i = static_cast<int>(fns.size()) - 1; i >= 0; i--){   // 後から置いた（手前に描く）ものから
                            const FalseGeom g = falseGeom(fns[i], effectivePixelsPerMs);
                            const bool inNoteX  = fmx >= g.fx && fmx <= g.fx + g.fw;
                            const bool inStripX = fmx >= g.stripX - 4.0f && fmx <= g.stripX + FALSE_STRIP_W + 4.0f;
                            bool ok = false;
                            if(pass == 0) ok = inStripX && std::fabs(fmy - g.endY) <= FALSE_GRAB_PX;
                            if(pass == 1) ok = fns[i].isLong && inNoteX && std::fabs(fmy - g.tailY) <= FALSE_GRAB_PX;
                            if(pass == 2) ok = inNoteX && std::fabs(fmy - g.headY) <= NOTE_HEAD_H * 0.5f + 4.0f;
                            if(pass == 3) ok = (inStripX && fmy >= g.endY && fmy <= g.headY) ||
                                               (fns[i].isLong && inNoteX && fmy >= g.tailY && fmy <= g.headY);
                            if(ok){
                                hit = i;
                                kind = (pass == 0) ? FHit::StripEnd : (pass == 1) ? FHit::LongTail : (pass == 2) ? FHit::Head : FHit::Body;
                                break;
                            }
                        }
                    }

                    if(e.button.button == SDL_BUTTON_LEFT){
                        falseDragMoved = false;
                        falsePreviewPending = false;
                        if(hit >= 0){
                            // 範囲選択に入っていないものを押した → 範囲選択は外して、それだけを選ぶ
                            //   範囲選択に入っているものを押した → 選んだもの全部を一緒に動かす
                            //   帯の上の端だけを範囲選択したものの、つまみを押した → 帯の上の端を選んだもの全部の、消滅の時刻を一緒に動かす
                            const bool endGroup = (kind == FHit::StripEnd) && fns[hit].endSelected;
                            if(!fns[hit].selected && !endGroup) clearFalseSelection();
                            falseGroupOrigins.clear();
                            if(endGroup){
                                for(size_t i = 0; i < fns.size(); i++){
                                    if(!fns[i].endSelected || static_cast<int>(i) == hit) continue;
                                    FalseOrigin o{i, fns[i].start, fns[i].end, {}};
                                    falseGroupOrigins.push_back(o);
                                }
                            }
                            else if(fns[hit].selected){
                                for(size_t i = 0; i < fns.size(); i++){
                                    if(!fns[i].selected || static_cast<int>(i) == hit) continue;
                                    FalseOrigin o{i, fns[i].start, fns[i].end, {}, fns[i].x};
                                    for(const auto& c : fns[i].changes) o.changeTimes.push_back(c.time);
                                    falseGroupOrigins.push_back(o);
                                }
                            }
                            selectedFalseIndex = hit;
                            falseDragOrigin = fns[hit];
                            falseDragAnchorTime = snappedTime;
                            falseDragAnchorY = my;
                            falseDragAnchorX = mx;
                            falseDragAnchorLane = laneAtX(mx);
                            if(kind == FHit::StripEnd)      dragMode = DragMode::ResizeFalseEnd;
                            else if(kind == FHit::LongTail) dragMode = DragMode::ResizeFalseLong;
                            else                            dragMode = DragMode::MoveFalse;
                            if(kind == FHit::Head){
                                falsePreviewPending = true;
                                falsePreviewPos = ImVec2(fmx + 16.0f, fmy - 200.0f);
                            }
                        }
                        else if(mx >= laneX[0]){
                            // 何もない所：置く（見た目はパレットで選んでいるマス、ほかは TOOL の設定）
                            clearFalseSelection();
                            EditorFalseNote f = falseTool;
                            f.selected = false;
                            f.changes.clear();
                            f.type   = editorui::PALETTE[paletteIndex].type;
                            f.isLong = editorui::PALETTE[paletteIndex].isLong;
                            f.width  = std::clamp(f.width, 1, 6);
                            f.x      = std::clamp(static_cast<double>(laneAtX(mx)), 0.0, 6.0 - f.width);
                            f.start  = snappedTime;
                            f.end    = snappedTime + std::max<int32_t>(falseToolLengthMs, static_cast<int32_t>(std::max(1.0, gridMs)));
                            fns.push_back(f);
                            selectedFalseIndex = static_cast<int>(fns.size()) - 1;
                            falseDragOrigin = f;
                            falseDragAnchorTime = snappedTime;
                            falseDragAnchorY = my;
                            dragMode = DragMode::CreateFalse;   // そのまま上へドラッグ → 消滅の時刻
                        }
                    }
                    else{
                        if(hit >= 0){
                            falseGroupOrigins.clear();
                            fns.erase(fns.begin() + hit);
                            if(selectedFalseIndex == hit) selectedFalseIndex = -1;
                            else if(selectedFalseIndex > hit) selectedFalseIndex--;
                        }
                        else{
                            // 何もない所の右クリック：ふつうの編集と同じイベントのメニュー
                            eventMenuRequest = true;
                            eventMenuTime = snappedTime;
                            eventMenuPos = ImVec2(fmx, fmy);
                            eventMenuBpm = getCurrentBpm(snappedTime);
                            timeSigAt(currentDiff(), snappedTime, eventMenuSigNum, eventMenuSigDen);
                        }
                    }
                    continue;   // ふつうのノーツ・イベント線の操作には流さない
                }

                // Shift + 左ドラッグ：範囲選択を始める（イベント線を掴む・ノーツを置くより優先）
                const bool shiftHeld = (SDL_GetModState() & KMOD_SHIFT) != 0;
                if(shiftHeld && e.button.button == SDL_BUTTON_LEFT){
                    boxSelecting = true;
                    falseMultiLoaded = false;   // 選び直したら、まとめて変える値を読み込み直す
                    boxStartTime = (scrollTimeMs + scrollSubMs) + (judgeY - my) / effectivePixelsPerMs;
                    boxStartX = mx;
                    boxNowX = mx;
                    boxNowY = my;
                    selectedNoteIndex = -1;
                    continue;   // このクリックではノーツを置かない
                }

                // ----- 範囲選択があるときの左クリック（grabSelectionAt）-----
                //   ・選んだノーツのあたり（ロングは帯も） → 選んだノーツをまとめて動かす
                //   ・選んだロングの終端のあたり           → 終端を選んだロングの長さをまとめて変える
                //   ・それ以外の場所（空いているレーン・選ばれていないノーツ・レーンの外）→ 選択を解除するだけ
                //     （このクリックでは、ノーツを置かない・ほかのノーツを掴まない・イベントの線を掴まない）
                if(e.button.button == SDL_BUTTON_LEFT && (countSelected() > 0 || countTailSelected() > 0)){
                    if(!grabSelectionAt(mx, my)) clearSelection();   // 選んだもの以外の場所 → 解除だけ
                    selectedNoteIndex = -1;
                    continue;
                }

                bool grabbedEventLine = false;
                if(e.button.button == SDL_BUTTON_LEFT){
                    const int LINE_HIT_PX = 10;

                    SDL_Keymod mod = SDL_GetModState();
                    bool ctrlHeld = (mod & KMOD_CTRL) != 0;

                    auto& speedEvents = currentDiff().speedEvents;
                    // 線の横の当たり：効くレーンの範囲の上（レーンの外＝左右の余白で押したときは、どのレーンの線でも当たる）
                    const bool outsideLanes = mx < laneX[0] || mx >= laneX[5] + laneWidth;
                    auto spanHit = [&](const EditorSpeedEvent& s){
                        return outsideLanes || (mx >= laneX[s.lane] - 4 && mx <= laneX[s.lane + s.width - 1] + laneWidth + 4);
                    };

                    if(ctrlHeld){
                        // Ctrl + 左クリック：
                        //   ・始まりの線 → 掴む。ノーツのように、左右でレーン・上下で時刻を動かす。◀ ▶ の矢印で幅を変える
                        //   ・終わりの線 → ドラッグで変化にかける時間を変える（今まで通り）
                        //   両方近いときは近い方。同じ位置（時間 0）のときは、線の上を押したら終わり、線の上〜下なら始まり
                        int best = -1;
                        bool bestEnd = false;
                        int bestD = LINE_HIT_PX + 1;
                        for(size_t si = 0; si < speedEvents.size(); si++){
                            if(!spanHit(speedEvents[si])) continue;
                            const int ly = judgeY - static_cast<int>((speedEvents[si].time - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);
                            const int ey = judgeY - static_cast<int>((speedEvents[si].time + speedEvents[si].duration - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);
                            const int dE = std::abs(my - ey), dS = std::abs(my - ly);
                            if(dE < bestD){ best = static_cast<int>(si); bestEnd = true; bestD = dE; }
                            if(dS < bestD || (dS == bestD && best == static_cast<int>(si) && my >= ly)){
                                best = static_cast<int>(si); bestEnd = false; bestD = dS;
                            }
                        }
                        if(best >= 0 && bestEnd){
                            dragMode = DragMode::ResizeSpeedDuration;
                            dragEventIndex = best;
                            grabbedEventLine = true;
                        }
                        else if(best >= 0){
                            dragMode = DragMode::MoveSpeedLane;
                            dragEventIndex = best;
                            speedPickIndex = best;
                            speedLaneAnchor = std::clamp(laneAtX(mx), 0, 5);
                            speedLaneOrigin = speedEvents[best].lane;
                            grabbedEventLine = true;
                        }
                    }

                    if(!grabbedEventLine){
                        for(size_t si = 0; si < speedEvents.size(); si++){
                            if(!spanHit(speedEvents[si])) continue;
                            int ly = judgeY - static_cast<int>((speedEvents[si].time - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);
                            if(std::abs(my - ly) <= LINE_HIT_PX){
                                dragMode = DragMode::MoveSpeedEvent;
                                dragEventIndex = static_cast<int>(si);
                                grabbedEventLine = true;
                                break;
                            }
                        }
                    }
                }

                if(!grabbedEventLine){
                    int clickedLane = -1;
                    for(int l = 0; l < 6; l++){
                        if(mx >= laneX[l] && mx < laneX[l] + laneWidth){
                            clickedLane = l;
                            break;
                        }
                    }

                    if(clickedLane >= 0){
                        double rawTime = (scrollTimeMs + scrollSubMs) + (judgeY - my) / effectivePixelsPerMs;

                        double gridMs = localGridMs(rawTime);
                        int32_t snappedTime = snapToGrid(rawTime);
                        if(snappedTime < 0) snappedTime = 0;

                        if(e.button.button == SDL_BUTTON_LEFT){
                            int tailHitIndex = -1;
                            for(size_t idx = 0; idx < currentDiff().notes.size(); idx++){
                                const auto& n = currentDiff().notes[idx];
                                if(!n.isLong()) continue;
                                if(clickedLane < n.lane || clickedLane > n.lane + n.width - 1) continue;

                                int32_t tailTime = n.time + n.duration;
                                if(std::abs(static_cast<double>(tailTime) - rawTime) < gridMs / 2){
                                    tailHitIndex = static_cast<int>(idx);
                                    break;
                                }
                            }

                            if(tailHitIndex >= 0){
                                selectedNoteIndex = tailHitIndex;
                                dragMode = DragMode::ResizeTail;
                                dragNoteIndex = tailHitIndex;
                            }
                            else{
                                int hitIndex = -1;
                                for(size_t idx = 0; idx < currentDiff().notes.size(); idx++){
                                    const auto& n = currentDiff().notes[idx];
                                    if(clickedLane >= n.lane && clickedLane <= n.lane + n.width - 1 && std::abs(n.time - snappedTime) < gridMs / 2){
                                        hitIndex = static_cast<int>(idx);
                                        break;
                                    }
                                }

                                if(hitIndex >= 0){
                                    const auto& notesRef = currentDiff().notes;
                                    if(notesRef[hitIndex].selected && countSelected() >= 2){
                                        // 範囲選択に入っているノーツを掴んだ → 選んだもの全部を動かす
                                        dragMode = DragMode::MoveSelection;
                                        moveOrigins.clear();
                                        tailOrigins.clear();
                                        selectionLaneLocked = false;
                                        for(size_t i = 0; i < notesRef.size(); i++){
                                            if(!notesRef[i].selected) continue;
                                            MoveOrigin o;
                                            o.index = i;
                                            o.time = notesRef[i].time;
                                            o.lane = notesRef[i].lane;
                                            moveOrigins.push_back(o);
                                        }
                                        collectSpeedOrigins();
                                        moveAnchorTime = snappedTime;
                                        moveAnchorLane = clickedLane;
                                        selectedNoteIndex = -1;
                                    }
                                    else{
                                        // 選ばれていないノーツを普通にクリック → 範囲選択は解除して、今までどおり1個だけ動かす
                                        clearSelection();
                                        selectedNoteIndex = hitIndex;
                                        dragMode = DragMode::MoveNote;
                                        dragNoteIndex = hitIndex;
                                    }
                                }
                                else{
                                    clearSelection();   // 空いている場所をクリック → 範囲選択は外す

                                    EditorNote newNote;
                                    // 置くノーツの種類・ロングかどうかはパレットで選んだマスで決まる
                                    toolNotetype = editorui::PALETTE[paletteIndex].type;
                                    toolIsLong = editorui::PALETTE[paletteIndex].isLong;

                                    newNote.noteTypeInt = toolNotetype;
                                    newNote.lane = clickedLane;
                                    newNote.width = toolWidth;
                                    newNote.time = snappedTime;
                                    newNote.duration = toolIsLong ? toolDurationMs : 0;
                                    newNote.hasCustomSpeed = toolHasCustomSpeed;
                                    newNote.customSpeed = toolCustomSpeed;

                                    currentDiff().notes.push_back(newNote);
                                    selectedNoteIndex = static_cast<int>(currentDiff().notes.size()) - 1;
                                }
                            }
                        }
                        else if(e.button.button == SDL_BUTTON_RIGHT){
                            bool erasedNote = false;   // ノーツの上を右クリックした（＝イベントメニューは出さない）
                            for(size_t idx = 0; idx < currentDiff().notes.size(); idx++){
                                const auto& n = currentDiff().notes[idx];
                                if(clickedLane >= n.lane && clickedLane <= n.lane + n.width - 1 && std::abs(n.time - snappedTime) < gridMs / 2){
                                    // 範囲選択に入っているノーツを右クリック → 消さずに、範囲選択のメニューを開き直す
                                    if(n.selected){
                                        selectMenuRequest = true;
                                        selectMenuPos = ImVec2(static_cast<float>(mx), static_cast<float>(my));
                                        erasedNote = true;
                                        break;
                                    }
                                    currentDiff().notes.erase(currentDiff().notes.begin() + idx);
                                    if(selectedNoteIndex == static_cast<int>(idx)) selectedNoteIndex = -1;
                                    else if(selectedNoteIndex > static_cast<int>(idx)) selectedNoteIndex--;   // 前が消えたら番号を詰める
                                    erasedNote = true;
                                    break;
                                }
                            }

                            // ノーツがない場所の右クリック → 一番近いグリッド線にイベントを追加するメニューを開く
                            //   ここ（SDL のイベント処理）は ImGui のフレームの外なので、開くのは「予約」だけにして、
                            //   実際の OpenPopup は ImGui のフレームの中で行う
                            if(!erasedNote){
                                eventMenuRequest = true;
                                eventMenuTime = snappedTime;
                                eventMenuPos = ImVec2(static_cast<float>(mx), static_cast<float>(my));
                                eventMenuBpm = getCurrentBpm(snappedTime);   // 入力欄の初期値：その位置の今の BPM
                                timeSigAt(currentDiff(), snappedTime, eventMenuSigNum, eventMenuSigDen);   // 拍子も今のもの
                            }
                        }
                    }
                }
            }

            // 範囲選択中：今のマウス位置を覚えておく（判定は毎フレーム updateBoxSelection で行う）
            if(e.type == SDL_MOUSEMOTION && boxSelecting){
                boxNowX = e.motion.x;
                boxNowY = e.motion.y;
            }

            if(e.type == SDL_MOUSEMOTION && dragMode != DragMode::None){

                int my = e.motion.y;
                double rawTime = (scrollTimeMs + scrollSubMs) + (judgeY - my) / effectivePixelsPerMs;
                double gridMs = localGridMs(rawTime);
                int32_t snappedTime = snapToGrid(rawTime);
                if(snappedTime < 0) snappedTime = 0;

                if(dragMode == DragMode::MoveNote || dragMode == DragMode::ResizeTail){
                    if(dragNoteIndex >= 0 && dragNoteIndex < static_cast<int>(currentDiff().notes.size())){
                        int mx = e.motion.x;
                        int hoverLane = -1;
                        for(int l = 0; l < 6; l++){
                            if(mx >= laneX[l] && mx < laneX[l] + laneWidth){
                                hoverLane = l;
                                break;
                            }
                        }

                        EditorNote& n = currentDiff().notes[dragNoteIndex];

                        if(dragMode == DragMode::MoveNote){
                            n.time = snappedTime;
                            if(hoverLane >= 0){
                                int maxLane = 6 - n.width;
                                n.lane = std::clamp(hoverLane, 0, maxLane);
                            }
                        }
                        else if(dragMode == DragMode::ResizeTail){
                            int32_t newDuration = snappedTime - n.time;
                            int32_t minDuration = static_cast<int32_t>(std::max(1.0, gridMs));
                            if(newDuration < minDuration) newDuration = minDuration;
                            n.duration = newDuration;
                        }
                    }
                }
                else if(dragMode == DragMode::ResizeWidth){
                    applyWidthDrag(e.motion.x);
                }
                else if(dragMode == DragMode::CreateFalse || dragMode == DragMode::ResizeFalseEnd ||
                        dragMode == DragMode::MoveFalse || dragMode == DragMode::ResizeFalseLong){
                    auto& fns = currentDiff().falseNotes;
                    if(selectedFalseIndex >= 0 && selectedFalseIndex < static_cast<int>(fns.size())){
                        EditorFalseNote& f = fns[selectedFalseIndex];
                        const int32_t minLen = static_cast<int32_t>(std::max(1.0, gridMs));
                        if(std::abs(e.motion.y - falseDragAnchorY) >= 3 || std::abs(e.motion.x - falseDragAnchorX) >= 3) falseDragMoved = true;   // 少しでも動かした → プレビューは開かない
                        if(dragMode == DragMode::MoveFalse){
                            // ふつうのノーツと同じように、上下で時刻・左右でレーン（1 レーンずつ）を動かす
                            //   掴んだときの値 ＋ ずれ量で毎回計算し直す。長さ・見た目の変更の時刻も一緒に動く
                            //   範囲選択したものは全部一緒に動く。どれかがレーンの外に出るなら、そこで止める（並びは崩さない）
                            //   小数の横の位置（TOOL の「横」で決めたもの）は、そのずれを保ったまま動く
                            int32_t dt = falseDragMoved ? snappedTime - falseDragAnchorTime : 0;
                            if(falseDragOrigin.start + dt < 0) dt = -falseDragOrigin.start;
                            for(const auto& o : falseGroupOrigins){   // 範囲選択したほかのものも、0ms より前に出ないように
                                if(o.start + dt < 0) dt = -o.start;
                            }
                            int dl = falseDragMoved ? laneAtX(e.motion.x) - falseDragAnchorLane : 0;
                            {
                                double lo = falseDragOrigin.x, hi = falseDragOrigin.x + f.width;
                                for(const auto& o : falseGroupOrigins){
                                    if(o.index >= fns.size()) continue;
                                    lo = std::min(lo, o.x);
                                    hi = std::max(hi, o.x + fns[o.index].width);
                                }
                                const int dlMin = static_cast<int>(std::ceil(-lo - 1e-9));
                                const int dlMax = static_cast<int>(std::floor(6.0 - hi + 1e-9));
                                dl = (dlMin <= dlMax) ? std::clamp(dl, dlMin, dlMax) : 0;
                            }
                            f.x     = falseDragOrigin.x + dl;
                            f.start = falseDragOrigin.start + dt;
                            f.end   = falseDragOrigin.end + dt;
                            for(size_t c = 0; c < f.changes.size() && c < falseDragOrigin.changes.size(); c++){
                                f.changes[c].time = falseDragOrigin.changes[c].time + dt;
                            }
                            for(const auto& o : falseGroupOrigins){
                                if(o.index >= fns.size()) continue;
                                EditorFalseNote& g = fns[o.index];
                                g.x     = o.x + dl;
                                g.start = o.start + dt;
                                g.end   = o.end + dt;
                                for(size_t c = 0; c < g.changes.size() && c < o.changeTimes.size(); c++) g.changes[c].time = o.changeTimes[c] + dt;
                            }
                        }
                        else if(dragMode == DragMode::ResizeFalseLong){
                            // ロングの長さ：出現の時刻から、マウスの所に一番近いグリッドの線まで（今のグリッドの何マスか）
                            const TempoMap tm = currentTempoMap();
                            const double beats = tempoBeatAt(tm, static_cast<double>(snappedTime)) - tempoBeatAt(tm, static_cast<double>(f.start));
                            f.longDiv = gridDivisor;
                            f.longCount = std::max(1, static_cast<int>(std::lround(beats * gridDivisor / 4.0)));
                            for(const auto& o : falseGroupOrigins){   // 範囲選択したほかのロングも、同じ長さにする
                                if(o.index >= fns.size() || !fns[o.index].isLong) continue;
                                fns[o.index].longDiv = f.longDiv;
                                fns[o.index].longCount = f.longCount;
                            }
                        }
                        else if(dragMode == DragMode::CreateFalse){
                            // 置いた直後のドラッグ：出現より上へ動かしたときだけ、消滅の時刻をマウスの位置にする
                            //   （前は少し動かしただけで消滅が「出現 ＋ 1 マス」に縮んでいた。
                            //     出現より下・同じ所にいる間は、TOOL の「長さ」のままにする）
                            f.end = (snappedTime > f.start) ? std::max(f.start + minLen, snappedTime) : falseDragOrigin.end;
                        }
                        else{
                            // 小さな帯の上の端（消滅の時刻）を動かす：出現より最低 1 マス後
                            f.end = std::max(f.start + minLen, snappedTime);
                            // 範囲選択したほかのものも、同じだけ長く・短くする（それぞれ出現より最低 1 マス後）
                            const int32_t dEnd = f.end - falseDragOrigin.end;
                            for(const auto& o : falseGroupOrigins){
                                if(o.index >= fns.size()) continue;
                                fns[o.index].end = std::max(o.start + minLen, o.end + dEnd);
                            }
                        }
                    }
                }
                else if(dragMode == DragMode::MoveSpeedEvent){
                    auto& speedEvents = currentDiff().speedEvents;
                    if(dragEventIndex >= 0 && dragEventIndex < static_cast<int>(speedEvents.size())){
                        speedEvents[dragEventIndex].time = snappedTime;
                    }
                }
                else if(dragMode == DragMode::MoveSpeedLane){
                    // Ctrl + 左クリックで掴んだ SPEED：上下で時刻、左右でレーン（幅はそのまま、はみ出さない）
                    auto& speedEvents = currentDiff().speedEvents;
                    if(dragEventIndex >= 0 && dragEventIndex < static_cast<int>(speedEvents.size())){
                        auto& ev = speedEvents[dragEventIndex];
                        ev.time = std::max<int32_t>(0, snappedTime);
                        ev.lane = std::clamp(speedLaneOrigin + laneAtX(e.motion.x) - speedLaneAnchor, 0, 6 - ev.width);
                    }
                }
                else if(dragMode == DragMode::MoveBpmEvent){
                    auto& bpmEvents = currentDiff().bpmEvents;
                    if(dragEventIndex >= 0 && dragEventIndex < static_cast<int>(bpmEvents.size())){
                        bpmEvents[dragEventIndex].time = snappedTime;
                    }
                }
                else if(dragMode == DragMode::ResizeSpeedDuration){
                    auto& speedEvents = currentDiff().speedEvents;
                    if(dragEventIndex >= 0 && dragEventIndex < static_cast<int>(speedEvents.size())){
                        auto& ev = speedEvents[dragEventIndex];
                        int32_t newDuration = snappedTime - ev.time;
                        int32_t minDuration = static_cast<int32_t>(std::max(1.0, gridMs));   // 最低1グリッド分は確保
                        ev.duration = std::max(minDuration, newDuration);
                    }
                }
                else if(dragMode == DragMode::MoveSelection){
                    // 選んだノーツの位置と、終端だけ選んだロングの長さを、同じずれ量（dt）で一緒に変える
                    auto& notes = currentDiff().notes;
                    int32_t dt = snappedTime - moveAnchorTime;
                    int dl = selectionLaneLocked ? 0 : laneAtX(e.motion.x) - moveAnchorLane;

                    // 1個でもはみ出す・短くなりすぎるなら、ずれ量を減らす → 全体が形を保ったまま端で止まる
                    for(const auto& o : moveOrigins){
                        if(o.index >= notes.size()) continue;
                        const int w = notes[o.index].width;
                        dl = std::clamp(dl, -o.lane, (6 - w) - o.lane);
                        if(o.time + dt < 0) dt = -o.time;                       // 0ms より前には出さない
                    }
                    for(const auto& o : speedMoveOrigins){
                        if(o.time + dt < 0) dt = -o.time;                       // SPEED も 0ms より前には出さない
                    }
                    const int32_t minDuration = static_cast<int32_t>(std::max(1.0, gridMs));
                    for(const auto& o : tailOrigins){
                        if(o.index >= notes.size()) continue;
                        dt = std::max(dt, minDuration - o.duration);            // ロングは最低 1 マス
                    }
                    // ※ 上の2つがぶつかる（片方は前へ、片方は後ろへ止めたい）ときは、ロングの最低の長さを優先する

                    // 「掴んだ瞬間の値 + ずれ量」で毎回計算し直す（足し続けないので誤差がたまらない）
                    for(const auto& o : moveOrigins){
                        if(o.index >= notes.size()) continue;
                        EditorNote& n = notes[o.index];
                        n.time = std::max<int32_t>(0, o.time + dt);
                        n.lane = o.lane + dl;
                    }
                    for(const auto& o : tailOrigins){
                        if(o.index >= notes.size()) continue;
                        notes[o.index].duration = o.duration + dt;
                    }
                    auto& evs = currentDiff().speedEvents;
                    for(const auto& o : speedMoveOrigins){
                        if(o.index >= evs.size()) continue;
                        evs[o.index].time = std::max<int32_t>(0, o.time + dt);
                    }
                }
            }

            if(e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT){
                // false ノーツのヘッドを押して、動かさずに離した → プレビューのウィンドウを開く
                if(falseMode && falsePreviewPending && !falseDragMoved && selectedFalseIndex >= 0){
                    // 範囲選択したものを押したときは、選んだもの全部をプレビューに描く
                    const auto& fns = currentDiff().falseNotes;
                    falsePreviewSet.assign(fns.size(), 0);
                    for(size_t i = 0; i < fns.size(); i++) if(fns[i].selected) falsePreviewSet[i] = 1;
                    if(selectedFalseIndex < static_cast<int>(fns.size())) falsePreviewSet[selectedFalseIndex] = 1;
                    falsePreviewRequest = true;
                    falsePreviewIndex = selectedFalseIndex;
                }
                falseGroupOrigins.clear();
                falsePreviewPending = false;
                if(dragMode == DragMode::MoveSpeedEvent){
                    std::stable_sort(currentDiff().speedEvents.begin(), currentDiff().speedEvents.end(),
                        [](const EditorSpeedEvent& a, const EditorSpeedEvent& b){ return a.time < b.time; });
                }
                else if(dragMode == DragMode::MoveSpeedLane){
                    // 時刻の順に並べ直し、掴んでいる SPEED の番号を付け直す（幅の矢印をそのまま出しておく）
                    auto& evs = currentDiff().speedEvents;
                    if(dragEventIndex >= 0 && dragEventIndex < static_cast<int>(evs.size())){
                        std::vector<size_t> order(evs.size());
                        for(size_t k = 0; k < order.size(); k++) order[k] = k;
                        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b){ return evs[a].time < evs[b].time; });
                        std::vector<EditorSpeedEvent> sorted;
                        sorted.reserve(evs.size());
                        for(size_t k = 0; k < order.size(); k++){
                            if(static_cast<int>(order[k]) == dragEventIndex) speedPickIndex = static_cast<int>(k);
                            sorted.push_back(evs[order[k]]);
                        }
                        evs = std::move(sorted);
                    }
                    speedEditOpen = false;   // 番号が変わるので、SPEED の編集ウィンドウは閉じる
                    speedEditIndex = -1;
                }
                else if(dragMode == DragMode::MoveBpmEvent){
                    std::sort(currentDiff().bpmEvents.begin(), currentDiff().bpmEvents.end(),
                        [](const EditorBpmEvent& a, const EditorBpmEvent& b){ return a.time < b.time; });
                }
                else if(dragMode == DragMode::MoveSelection && !speedMoveOrigins.empty()){
                    // 動かした SPEED を時刻の順に並べ直す（番号が変わるので、SPEED の編集ウィンドウは閉じる）
                    std::stable_sort(currentDiff().speedEvents.begin(), currentDiff().speedEvents.end(),
                        [](const EditorSpeedEvent& a, const EditorSpeedEvent& b){ return a.time < b.time; });
                    speedEditOpen = false;
                    speedEditIndex = -1;
                }

                // 範囲選択を終えた → 何か選べていたら、離した位置にメニューを出す
                //   ここは ImGui のフレームの外なので「予約」だけして、開くのは ImGui のフレームの中で行う
                if(boxSelecting){
                    boxNowX = e.button.x;
                    boxNowY = e.button.y;
                    updateBoxSelection(effectivePixelsPerMs);   // 離した瞬間の位置で選び直す（最後の1フレーム分のずれを防ぐ）
                    if(countSelected() > 0){
                        selectMenuRequest = true;
                        selectMenuPos = ImVec2(static_cast<float>(e.button.x), static_cast<float>(e.button.y));
                    }
                }

                boxSelecting = false;
                moveOrigins.clear();
                tailOrigins.clear();
                speedMoveOrigins.clear();
                dragMode = DragMode::None;
                dragNoteIndex = -1;
                dragEventIndex = -1;
            }
        }
        if(selectedNoteIndex >= static_cast<int>(currentDiff().notes.size())) selectedNoteIndex = -1;

        // 範囲選択中は毎フレーム判定し直す（マウスを止めたままホイールでスクロールしても追いかける）
        if(boxSelecting) updateBoxSelection(effectivePixelsPerMs);

        // =================================================================
        //  キーボード配置モード：レーンのキーの状態を見て、置く・伸ばす・離す
        //    ・入力欄で文字を打っている最中、Ctrl / Alt を押している間、メニューが開いている間は置かない
        //      （Ctrl+K の K がレーンのキーでも、ノーツが置かれないように）
        //    ・状態（kbPrev）は置かないときも毎フレーム更新する。こうしないと、Ctrl を離した瞬間に
        //      押しっぱなしのキーが「今押された」と判定されてしまう
        // =================================================================
        if(keyboardMode){
            InputDevices::get().refresh();   // コントローラーの抜き差しに合わせる（プレイ画面と同じ）
            const Uint8* ks = SDL_GetKeyboardState(nullptr);
            const bool modBlocked = (SDL_GetModState() & (KMOD_CTRL | KMOD_ALT)) != 0;
            const bool canPlace = !io.WantTextInput && !modBlocked && !eventMenuOpen && !selectMenuOpen && !speedEditOpen && !propsOpen
                                  && !falseMode;   // false ノーツ編集中は、キーでふつうのノーツを置かない

            for(int i = 0; i < 6; i++){
                const bool pressed = !io.WantTextInput && isBindingPressed(editorSettings.laneBindings[i], ks);

                if(pressed && !kbPrev[i] && canPlace){
                    keyPlaceNote(i, nowTicks);               // 押した瞬間：置く
                }
                if(!pressed && kbPrev[i]){
                    kbReleaseTicks[i] = nowTicks;            // 離した瞬間：ビームを消し始める
                    keyHolds[i].active = false;              // ロングはここで長さが決まる
                }
                kbPrev[i] = pressed;
                kbHeld[i] = pressed;
            }

            updateKeyHolds();   // 押している間のロングを伸ばす
        }

        //オートプレイ : プレビュー
        if(isPlaying){
            for(const auto& n : currentDiff().notes){
                if(scrollTimeMs >= n.time && scrollTimeMs - static_cast<int32_t>(frameDeltaMs) < n.time){
                    FlashEffect fx;
                    fx.lane = n.lane;
                    fx.width = n.width;
                    fx.spawnTime = nowTicks;
                    flashEffects.push_back(fx);
                    if(tap_sound) Mix_PlayChannel(-1, tap_sound, 0);
                }
            }
        }
        // ----- メトロノーム：前のフレームから今のフレームまでに過ぎた拍で鳴らす -----
        //   拍 = 拍子の分母の音符（4/4 なら 4 分、7/8 なら 8 分）。区切り（曲の始まり・BPM イベント）ごとに小節を数え直す
        if(isPlaying && metronomeOn){
            const double t0 = metronomePrevMs;
            const double t1 = static_cast<double>(scrollTimeMs);
            // 進んでいない、または大きく飛んだ（再生中にホイールで動かした）ときは鳴らさない
            if(t1 > t0 && t1 - t0 < 250.0){
                const TempoMap tm = currentTempoMap();
                const std::vector<SigSeg> segs = buildSigSegs(currentDiff(), tm);
                const double b0 = tempoBeatAt(tm, t0);
                const double b1 = tempoBeatAt(tm, t1);
                for(size_t si = 0; si < segs.size(); si++){
                    const SigSeg& sg = segs[si];
                    const double segEnd = (si + 1 < segs.size()) ? segs[si + 1].beat : std::numeric_limits<double>::infinity();
                    if(segEnd <= b0 || sg.beat > b1) continue;

                    const double unit = 4.0 / sg.den;   // 1 拍が 4 分音符いくつ分か
                    // (b0, b1] に入る拍だけ
                    long j = std::max(0L, static_cast<long>(std::floor((b0 - sg.beat) / unit + 1.0e-9)) + 1);
                    if(b0 < sg.beat) j = 0;
                    for(; ; j++){
                        const double beat = sg.beat + j * unit;
                        if(beat > b1 + 1.0e-9 || beat >= segEnd - 1.0e-9) break;
                        if(beat <= b0 + 1.0e-9) continue;
                        const bool barHead = (j % sg.num) == 0;
                        metronome.play(MetronomeSounds::kindFor(sg.den), barHead, metronomeVolume);
                    }
                }
            }
        }
        metronomePrevMs = static_cast<double>(scrollTimeMs);

        std::erase_if(flashEffects, [nowTicks](const FlashEffect& fx){
            return (nowTicks - fx.spawnTime) > 200;
        });

        //ImGuiフレーム
        if(scrollTimeMs != scrollSubBase){ scrollSubMs = 0.0; scrollSubBase = scrollTimeMs; }   // 操作で動いた → 細かいずれは無し
        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();

        // Esc：開いているポップアップを全部閉じる（イベントの処理は ImGui のフレームの外なので、ここで閉じる）
        if(closePopupsRequest){
            ImGui::ClosePopupToLevel(0, true);
            closePopupsRequest = false;
        }

        // =================================================================
        //  保存していない変更の確認（エディタを離れようとしたとき）
        // =================================================================
        if(unsavedAskRequest){
            ImGui::OpenPopup("##unsaved");
            unsavedAskRequest = false;
        }
        {
            const ImVec2 disp = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowPos(ImVec2(disp.x * 0.5f, disp.y * 0.45f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 20.0f));
            const bool askOpen = ImGui::BeginPopupModal("##unsaved", nullptr,
                                                        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
            ImGui::PopStyleVar();
            if(askOpen){
                {
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
                    dl->PushClipRectFullScreen();
                    dl->AddRect(ImVec2(wp.x + 1.5f, wp.y + 1.5f), ImVec2(wp.x + ws.x - 1.5f, wp.y + ws.y - 1.5f), IM_COL32(255, 170, 60, 255), 0.0f, 0, 3.0f);
                    dl->PopClipRect();
                }
                ImGui::TextColored(ImVec4(1.0f, 0.67f, 0.24f, 1.0f), "保存していない変更があります");
                ImGui::Separator();
                ImGui::Text("エディタを離れる前に保存しますか？");
                ImGui::TextDisabled("保存先：%s", savePathBuf);
                ImGui::Spacing();
                if(ImGui::Button("保存して離れる##us", ImVec2(180.0f, 0.0f))){
                    saveToastOk = saveChart(savePathBuf, meta, difficulties);
                    saveToastTicks = SDL_GetTicks();
                    if(saveToastOk){
                        savedChartText = buildChartText(meta, difficulties);
                        running = false;
                        nextScene = unsavedAskNext;
                    }
                    ImGui::CloseCurrentPopup();   // 保存に失敗したら、エディタに残る（失敗の通知が出る）
                }
                ImGui::SameLine();
                if(ImGui::Button("保存しないで離れる##us", ImVec2(180.0f, 0.0f))){
                    running = false;
                    nextScene = unsavedAskNext;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if(ImGui::Button("やめる##us", ImVec2(120.0f, 0.0f))){
                    ImGui::CloseCurrentPopup();
                }
                ImGui::TextDisabled("Esc：やめる");
                ImGui::EndPopup();
            }
        }

        // =================================================================
        //  右クリックメニュー：SPEED / BPM イベントを追加する
        // =================================================================
        if(eventMenuRequest){
            ImGui::OpenPopup("##eventmenu");
            ImGui::SetNextWindowPos(eventMenuPos, ImGuiCond_Always);   // 右クリックした場所に出す
            eventMenuRequest = false;
        }
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
        eventMenuOpen = ImGui::BeginPopup("##eventmenu");
        ImGui::PopStyleVar();
        if(eventMenuOpen){
            // 選曲画面と同じシアンの枠
            {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 wp = ImGui::GetWindowPos();
                const ImVec2 ws = ImGui::GetWindowSize();
                dl->PushClipRectFullScreen();
                dl->AddRect(ImVec2(wp.x + 1.5f, wp.y + 1.5f), ImVec2(wp.x + ws.x - 1.5f, wp.y + ws.y - 1.5f),
                            editorui::COL_ACCENT, 0.0f, 0, 3.0f);
                dl->PopClipRect();
            }

            if(eventMenuCloseRequest){
                ImGui::CloseCurrentPopup();
            }

            ImGui::Text("%d ms に追加", eventMenuTime);
            ImGui::Separator();
            ImGui::PushItemWidth(200.0f);

            // ----- A_SPEED / B_SPEED（同じ形の入力。追加するときに A か B かを付ける） -----
            //   同じ時刻・同じ種類のイベントがもうあれば、新しく作らずに上書きする（重なって見えなくなるのを防ぐ）
            auto speedInputs = [&](bool isB, double& target, int& easing, EaseCurve& curve, int& duration){
                const char* sfx = isB ? "##ctxB" : "##ctxA";
                const SDL_Color c = speedEventColor(isB);
                ImGui::TextColored(ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f), "%s", speedEventName(isB));
                if(isB) ImGui::TextDisabled("ノーツが動く速さ（A_SPEED と同じ値の感覚。1.8 = ふつう、0 = 止まる）");
                ImGui::InputDouble((std::string("目標の速度") + sfx).c_str(), &target, 0.1, 1.0, "%.2f");
                {
                    // EASING のウィンドウのプレビュー：これから足すイベント（同じ時刻・同じ種類があれば、それを置きかえる）
                    editorui::EasePreview pv;
                    pv.notes = &currentDiff().notes;
                    pv.events = &currentDiff().speedEvents;
                    const auto& evs0 = currentDiff().speedEvents;
                    for(size_t i = 0; i < evs0.size(); i++){
                        if(evs0[i].time == eventMenuTime && evs0[i].isB == isB){ pv.selfIndex = static_cast<int>(i); break; }
                    }
                    pv.self.time = eventMenuTime;
                    pv.self.target = target;
                    pv.self.duration = duration;
                    pv.self.isB = isB;
                    editorui::easingPicker((std::string("イージング") + sfx).c_str(), easing, curve, &pv);   // クリックで EASING のウィンドウ
                }
                ImGui::InputInt((std::string("変化にかける時間(ms)") + sfx).c_str(), &duration, 10, 100);
                if(duration < 0) duration = 0;
                if(ImGui::Button((std::string(speedEventName(isB)) + " を追加" + sfx).c_str(), ImVec2(200.0f, 0.0f))){
                    auto& evs = currentDiff().speedEvents;
                    auto it = std::find_if(evs.begin(), evs.end(), [&](const EditorSpeedEvent& s){ return s.time == eventMenuTime && s.isB == isB; });
                    EditorSpeedEvent ev;
                    ev.time = eventMenuTime;
                    ev.target = target;
                    ev.easing = easing;
                    if(easing == EASE_CUSTOM) ev.curve = curve;
                    ev.duration = duration;
                    ev.isB = isB;
                    if(it != evs.end()) *it = ev;
                    else evs.push_back(ev);
                    std::stable_sort(evs.begin(), evs.end(), [](const EditorSpeedEvent& a, const EditorSpeedEvent& b){ return a.time < b.time; });
                    ImGui::CloseCurrentPopup();
                }
            };
            speedInputs(false, eventMenuSpeed, eventMenuSpeedEasing, eventMenuSpeedCurve, eventMenuSpeedDuration);
            ImGui::Separator();
            speedInputs(true, eventMenuBSpeed, eventMenuBSpeedEasing, eventMenuBSpeedCurve, eventMenuBSpeedDuration);   // SPEED の下に B_SPEED

            ImGui::Separator();

            // ----- BPM -----
            ImGui::TextColored(ImVec4(0.31f, 0.86f, 1.0f, 1.0f), "BPM");
            ImGui::InputDouble("BPM##ctx", &eventMenuBpm, 1.0, 10.0, "%.3f");
            if(eventMenuBpm <= 0.0) eventMenuBpm = 1.0;
            timeSigInput("sig##ctx", eventMenuSigNum, eventMenuSigDen);

            if(ImGui::Button("BPM を追加", ImVec2(200.0f, 0.0f))){
                auto& evs = currentDiff().bpmEvents;
                auto it = std::find_if(evs.begin(), evs.end(), [&](const EditorBpmEvent& b){ return b.time == eventMenuTime; });
                if(it != evs.end()){
                    it->bpm = eventMenuBpm;
                    it->sigNum = eventMenuSigNum;
                    it->sigDen = eventMenuSigDen;
                }
                else{
                    EditorBpmEvent b;
                    b.time = eventMenuTime;
                    b.bpm = eventMenuBpm;
                    b.sigNum = eventMenuSigNum;
                    b.sigDen = eventMenuSigDen;
                    evs.push_back(b);
                }
                std::sort(evs.begin(), evs.end(), [](const EditorBpmEvent& a, const EditorBpmEvent& b){ return a.time < b.time; });
                ImGui::CloseCurrentPopup();
            }

            ImGui::Separator();

            // ----- TEST PLAY -----
            ImGui::TextColored(ImVec4(0.55f, 1.0f, 0.55f, 1.0f), "TEST PLAY");
            ImGui::RadioButton("ここから##test", &testPlayFrom, 0);
            ImGui::SameLine();
            ImGui::RadioButton("最初から##test", &testPlayFrom, 1);
            ImGui::Checkbox("オートプレイ##test", &testPlayAutoplay);

            if(ImGui::Button("テストプレイ (編集中の難易度)", ImVec2(-1.0f, 0.0f))){
                testPlayRequest = true;
                testPlayStartMs = (testPlayFrom == 0) ? eventMenuTime : 0;
                ImGui::CloseCurrentPopup();
            }
            ImGui::TextDisabled("Esc → リタイアでエディタに戻ります");

            ImGui::PopItemWidth();
            ImGui::EndPopup();
        }
        eventMenuCloseRequest = false;

        // =================================================================
        //  レーンの左：NOTES（ノーツのパレット）
        //    中身が欄より縦に長いので、ImGui が自動でスクロールできる窓にしてくれる。
        //    マウスがこの欄の上にあるときは io.WantCaptureMouse が true になるので、
        //    ホイールはパレットを送るだけで、譜面の時間は動かない。
        // =================================================================
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f, 6.0f));
        editorui::beginPanel("##palette", "NOTES", editorui::PALETTE_RECT);
        {
            for(int i = 0; i < editorui::PALETTE_COUNT; i++){
                const bool selected = (i == paletteIndex);
                if(editorui::paletteButton(i, selected)){
                    paletteIndex = i;
                }
                // キーで選んだときだけ、そのマスが欄の真ん中に来るように送る
                if(selected && paletteScrollToSelected){
                    ImGui::SetScrollHereY(0.5f);
                    paletteScrollToSelected = false;
                }
            }
        }
        ImGui::End();

        // ----- NOTES の下：ブループリントのマーク（押すと、画面の下から一覧が出る／しまう） -----
        editorui::beginPanel("##bpbutton", "BLUEPRINT", editorui::BLUEPRINT_RECT);
        {
            const ImVec2 avail = ImGui::GetContentRegionAvail();
            if(ImGui::InvisibleButton("##blueprint", avail)) blueprintOpen = !blueprintOpen;
            const bool hovered = ImGui::IsItemHovered();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if(blueprintOpen)  dl->AddRectFilled(p0, p1, IM_COL32(0, 200, 255, 45));
            else if(hovered)   dl->AddRectFilled(p0, p1, IM_COL32(45, 45, 80, 200));

            const float icon = 54.0f;
            editorui::drawBlueprintIcon(dl, ImVec2((p0.x + p1.x - icon) * 0.5f, p0.y + 4.0f), icon);

            ImFont* f = ImGui::GetFont();
            char cnt[24];
            std::snprintf(cnt, sizeof(cnt), "%zu 件", blueprints.size());
            const ImVec2 ts = f->CalcTextSizeA(17.0f, FLT_MAX, 0.0f, cnt);
            dl->AddText(f, 17.0f, ImVec2((p0.x + p1.x - ts.x) * 0.5f, p0.y + icon + 10.0f),
                        blueprintOpen ? IM_COL32(0, 255, 255, 255) : IM_COL32(235, 235, 245, 255), cnt);
            if(hovered) ImGui::SetTooltip("ブループリント（コピーの履歴）");
        }
        ImGui::End();
        ImGui::PopStyleVar(2);

        // =================================================================
        //  ブループリントの一覧（コピーの履歴。新しい順）
        //    ・画面の下 BP_SHEET_RATIO（3割）の高さで、下からスライドして出る（設定ウィンドウと同じ近づき方）
        //    ・左（最前）が Ctrl+V で貼られるもの。カードを押すと、そのブループリントを判定ラインの位置に貼り付ける。× で消す
        //    ・出る／しまうの速さは BP_SHEET_SPEED（毎フレーム、残りの何割だけ近づくか。小さいほどゆっくり）
        // =================================================================
        constexpr double BP_SHEET_SPEED = 0.08;   // 前は 0.18（設定ウィンドウと同じ）。約半分の速さ
        blueprintAnim += ((blueprintOpen ? 1.0 : 0.0) - blueprintAnim) * BP_SHEET_SPEED;
        if(std::abs(blueprintAnim - (blueprintOpen ? 1.0 : 0.0)) < 0.001) blueprintAnim = blueprintOpen ? 1.0 : 0.0;
        if(blueprintAnim > 0.001){
            const float e = static_cast<float>(1.0 - std::pow(1.0 - blueprintAnim, 3.0));   // 最後はゆっくり止まる
            const int sheetH = static_cast<int>(SCREEN_H * editorui::BP_SHEET_RATIO);
            const int sheetY = SCREEN_H - static_cast<int>(sheetH * e);
            const SDL_Rect sheet = {20, sheetY, SCREEN_W - 40, sheetH - 10};

            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::clamp(e * 1.4f, 0.0f, 1.0f));
            if(blueprintOpen && blueprintAnim < 0.2) ImGui::SetNextWindowFocus();   // 出始めに一番手前へ
            editorui::beginPanel("##bpsheet", "BLUEPRINT", sheet);
            {
                ImGui::TextColored(ImVec4(0.47f, 0.75f, 1.0f, 1.0f), "コピーの履歴（左ほど新しい）");
                ImGui::SameLine();
                ImGui::TextDisabled("カードを押すと判定ラインの位置（一番近いグリッド線）に貼り付け ／ Ctrl+V は一番左（最前）");
                ImGui::SameLine(ImGui::GetWindowWidth() - 120.0f);
                if(ImGui::Button("しまう", ImVec2(96.0f, 0.0f))) blueprintOpen = false;
                ImGui::Separator();

                if(blueprints.empty()){
                    ImGui::TextDisabled("まだコピーしていません（範囲選択して Ctrl+C でここに増えます）");
                }

                // カードを横に並べる。入りきらないときは横にスクロール
                ImGui::BeginChild("##bpcards", ImVec2(0.0f, 0.0f), false, ImGuiWindowFlags_HorizontalScrollbar);
                int toPaste = -1, toRemove = -1;
                const float cardW = 210.0f;
                const float cardH = std::max(120.0f, ImGui::GetContentRegionAvail().y - 14.0f);
                for(size_t i = 0; i < blueprints.size(); i++){
                    const Blueprint& bp = blueprints[i];
                    ImGui::PushID(static_cast<int>(i) + 600000);
                    if(i > 0) ImGui::SameLine();

                    const ImVec2 c0 = ImGui::GetCursorScreenPos();
                    const ImVec2 c1(c0.x + cardW, c0.y + cardH);
                    // 右上の × の範囲（カードと重なる2つのボタンは ImGui では扱いにくいので、押した位置で分ける）
                    const ImVec2 x0(c1.x - 30.0f, c0.y + 4.0f), x1(c1.x - 4.0f, c0.y + 30.0f);
                    if(ImGui::InvisibleButton("##bpcard", ImVec2(cardW, cardH))){
                        const ImVec2 m = ImGui::GetMousePos();
                        const bool onX = m.x >= x0.x && m.x < x1.x && m.y >= x0.y && m.y < x1.y;
                        if(onX) toRemove = static_cast<int>(i);
                        else    toPaste  = static_cast<int>(i);
                    }
                    const bool hov = ImGui::IsItemHovered();
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    const bool front = (i == 0);
                    dl->AddRectFilled(c0, c1, front ? IM_COL32(0, 200, 255, 45) : hov ? IM_COL32(45, 45, 80, 200) : IM_COL32(25, 25, 45, 200));
                    dl->AddRect(c0, c1, front ? editorui::COL_ACCENT : IM_COL32(110, 110, 150, 255), 0.0f, 0, front ? 3.0f : 1.0f);

                    // 上：小さな図（下が先頭のノーツ）
                    const float textH = 54.0f;
                    editorui::drawBlueprintPreview(dl, ImVec2(c0.x + 10.0f, c0.y + 10.0f), ImVec2(c1.x - 10.0f, c1.y - textH),
                                                   bp.notes, bp.lengthMs, bp.speedEvents, bp.falseNotes);
                    // 下：番号・時刻・中身
                    char line1[64], line2[64];
                    std::snprintf(line1, sizeof(line1), "#%zu  %s%s", i + 1, bp.copiedAt.c_str(), front ? " 最前" : "");
                    if(!bp.falseNotes.empty() && bp.notes.empty() && bp.speedEvents.empty())
                        std::snprintf(line2, sizeof(line2), "false %zu 個 / %d ms", bp.falseNotes.size(), bp.lengthMs);
                    else if(bp.speedEvents.empty()) std::snprintf(line2, sizeof(line2), "%zu 個 / %d ms", bp.notes.size(), bp.lengthMs);
                    else std::snprintf(line2, sizeof(line2), "%zu 個 + SPD %zu / %d ms", bp.notes.size(), bp.speedEvents.size(), bp.lengthMs);
                    ImFont* f = ImGui::GetFont();
                    dl->AddText(f, 16.0f, ImVec2(c0.x + 10.0f, c1.y - textH + 6.0f),
                                front ? IM_COL32(0, 255, 255, 255) : IM_COL32(235, 235, 245, 255), line1);
                    dl->AddText(f, 14.0f, ImVec2(c0.x + 10.0f, c1.y - textH + 28.0f), IM_COL32(150, 150, 170, 255), line2);

                    // 右上の ×
                    {
                        const ImVec2 m = ImGui::GetMousePos();
                        const bool onX = hov && m.x >= x0.x && m.x < x1.x && m.y >= x0.y && m.y < x1.y;
                        dl->AddRectFilled(x0, x1, onX ? IM_COL32(200, 60, 60, 255) : IM_COL32(40, 40, 60, 230));
                        dl->AddRect(x0, x1, IM_COL32(150, 150, 170, 255));
                        const ImVec2 ts = ImGui::CalcTextSize("×");
                        dl->AddText(ImVec2((x0.x + x1.x - ts.x) * 0.5f, (x0.y + x1.y - ts.y) * 0.5f), IM_COL32(235, 235, 245, 255), "×");
                    }

                    ImGui::PopID();
                }
                if(toRemove >= 0){
                    blueprints.erase(blueprints.begin() + toRemove);
                }
                else if(toPaste >= 0){
                    // 押したカードを、判定ラインに一番近いグリッド線へ貼り付ける（並び順は変えない）
                    pasteBlueprint(static_cast<size_t>(toPaste));
                }
                ImGui::EndChild();
            }
            ImGui::End();
            ImGui::PopStyleVar();
        }

        // =================================================================
        //  SPEED イベントの編集ウィンドウ（レーンの左の「SPD ○x」の枠をクリックで開く）
        // =================================================================
        if(speedEditRequest){
            ImGui::OpenPopup("##speededit");
            ImGui::SetNextWindowPos(speedEditPos, ImGuiCond_Always);
            speedEditRequest = false;
        }
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
        speedEditOpen = ImGui::BeginPopup("##speededit");
        ImGui::PopStyleVar();
        if(speedEditOpen){
            {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 wp = ImGui::GetWindowPos();
                const ImVec2 ws = ImGui::GetWindowSize();
                dl->PushClipRectFullScreen();
                dl->AddRect(ImVec2(wp.x + 1.5f, wp.y + 1.5f), ImVec2(wp.x + ws.x - 1.5f, wp.y + ws.y - 1.5f),
                            (speedEditIndex >= 0 && speedEditIndex < static_cast<int>(currentDiff().speedEvents.size())
                             && currentDiff().speedEvents[speedEditIndex].isB) ? IM_COL32(255, 80, 80, 255) : IM_COL32(255, 220, 80, 255),
                            0.0f, 0, 3.0f);
                dl->PopClipRect();
            }
            auto& evs = currentDiff().speedEvents;
            if(speedEditCloseRequest || speedEditIndex < 0 || speedEditIndex >= static_cast<int>(evs.size())){
                ImGui::CloseCurrentPopup();
            }
            else{
                EditorSpeedEvent& ev = evs[speedEditIndex];
                {
                    const SDL_Color c = speedEventColor(ev.isB);
                    ImGui::TextColored(ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f), "%s EVENT #%d", speedEventName(ev.isB), speedEditIndex);
                }
                ImGui::Separator();
                ImGui::PushItemWidth(200.0f);
                ImGui::InputInt("時刻(ms)##spedit", &ev.time, 1, 10);
                ImGui::InputDouble("目標の速度##spedit", &ev.target, 0.1, 1.0, "%.2f");
                {
                    editorui::EasePreview pv;   // EASING のウィンドウのプレビュー：このイベント
                    pv.notes = &currentDiff().notes;
                    pv.events = &evs;
                    pv.selfIndex = speedEditIndex;
                    pv.self = ev;
                    editorui::easingPicker("イージング##spedit", ev.easing, ev.curve, &pv);   // クリックで EASING のウィンドウ
                }
                ImGui::InputInt("変化にかける時間(ms)##spedit", &ev.duration, 10, 100);
                if(ev.duration < 0) ev.duration = 0;
                // 効くレーン（1〜6 で表示）。Ctrl + 左クリックで線を掴んで、ノーツのように動かす・◀ ▶ で幅を変えることもできる
                {
                    int left = ev.lane + 1;
                    ImGui::SliderInt("効くレーン（左端）##spedit", &left, 1, 6);
                    ev.lane = std::clamp(left - 1, 0, 5);
                    ImGui::SliderInt("効くレーンの数##spedit", &ev.width, 1, 6);
                    ev.width = std::clamp(ev.width, 1, 6 - ev.lane);
                    if(ImGui::SmallButton("全部のレーンにする##spedit")){ ev.lane = 0; ev.width = 6; }
                }
                ImGui::PopItemWidth();
                ImGui::Separator();
                if(ImGui::Button("削除##spedit", ImVec2(120.0f, 0.0f))){
                    evs.erase(evs.begin() + speedEditIndex);
                    speedEditIndex = -1;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if(ImGui::Button("閉じる##spedit", ImVec2(120.0f, 0.0f))){
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }
        else if(speedEditIndex >= 0){
            // 閉じたあと：時刻を変えたかもしれないので、時刻の順に並べ直す
            auto& evs = currentDiff().speedEvents;
            std::sort(evs.begin(), evs.end(), [](const EditorSpeedEvent& a, const EditorSpeedEvent& b){ return a.time < b.time; });
            speedEditIndex = -1;
        }
        speedEditCloseRequest = false;

        // =================================================================
        //  false ノーツのプレビュー（ヘッドを動かさずにクリックすると開く）
        //    そのノーツの出現〜消滅を、プレイ画面と同じ動き・出方でくり返し見せる。
        //    レーンの傾きはバーで変えられる（プレビューの中だけ。設定は変えない）
        // =================================================================
        if(falsePreviewRequest){
            ImGui::OpenPopup("##falsepreview");
            const ImVec2 disp = ImGui::GetIO().DisplaySize;
            ImVec2 pos = falsePreviewPos;
            pos.x = std::clamp(pos.x, 8.0f, std::max(8.0f, disp.x - 690.0f));
            pos.y = std::clamp(pos.y, 8.0f, std::max(8.0f, disp.y - 560.0f));
            ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
            falsePreviewOpenTime = ImGui::GetTime();
            falsePreviewRequest = false;
        }
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
        const bool falsePreviewOpen = ImGui::BeginPopup("##falsepreview", ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::PopStyleVar();
        if(falsePreviewOpen){
            {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 wp = ImGui::GetWindowPos();
                const ImVec2 ws = ImGui::GetWindowSize();
                dl->PushClipRectFullScreen();
                dl->AddRect(ImVec2(wp.x + 1.5f, wp.y + 1.5f), ImVec2(wp.x + ws.x - 1.5f, wp.y + ws.y - 1.5f),
                            IM_COL32(255, 120, 200, 255), 0.0f, 0, 3.0f);
                dl->PopClipRect();
            }
            auto& fns = currentDiff().falseNotes;
            // 描くもの：falsePreviewSet の 1 のもの（範囲選択したもの全部、またはクリックしたもの）
            if(falsePreviewSet.size() != fns.size()) falsePreviewSet.resize(fns.size(), 0);
            int32_t pStart = std::numeric_limits<int32_t>::max(), pEnd = std::numeric_limits<int32_t>::min();
            int pCount = 0;
            for(size_t i = 0; i < fns.size(); i++){
                if(!falsePreviewSet[i]) continue;
                pStart = std::min(pStart, fns[i].start);
                pEnd = std::max(pEnd, fns[i].end);
                pCount++;
            }
            if(!falseMode || pCount == 0){
                ImGui::CloseCurrentPopup();
            }
            else{
                if(pCount == 1) ImGui::TextColored(ImVec4(1.0f, 0.47f, 0.78f, 1.0f), "FALSE ノーツ #%d のプレビュー", falsePreviewIndex);
                else            ImGui::TextColored(ImVec4(1.0f, 0.47f, 0.78f, 1.0f), "FALSE ノーツ %d 個のプレビュー", pCount);
                ImGui::Separator();

                // 一番早い出現 〜 一番遅い消滅 をくり返す（終わりで少し止まる）
                const double life = std::max(1, pEnd - pStart);
                const double loopMs = life + 500.0;
                const double el = std::fmod((ImGui::GetTime() - falsePreviewOpenTime) * 1000.0, loopMs);
                const double t = pStart + std::min(el, life - 1.0);

                const ImVec2 canvas(640.0f, 360.0f);   // プレイ画面（16:9）を縮めた大きさ
                const ImVec2 c0 = ImGui::GetCursorScreenPos();
                ImGui::InvisibleButton("##fpcanvas", canvas);
                {
                    const TempoMap tm = currentTempoMap();
                    std::array<EditorScroll, 6> scs;   // レーンごと（そのレーンに効く速度イベントで）
                    for(int l = 0; l < 6; l++) scs[l].build(currentDiff().speedEvents, l);
                    std::vector<EditorFalseNote> pv = fns;   // ロングの帯の長さを、今の BPM・スピードで計算して入れたもの
                    for(auto& f : pv) f.longPx = falseLongPx(f, tm, scs[falseSpeedLane(f)]);
                    editorui::drawFalsePreview(ImGui::GetWindowDrawList(), c0, canvas, pv, falsePreviewSet,
                                               falsePreviewShowAll, t, falsePreviewTiltDeg,
                                               [&](const EditorFalseNote& f, double tt){ return falseBaseHeight(f, tt, tm, scs[falseSpeedLane(f)]); });
                }

                // 進み具合のバー
                {
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    const ImVec2 b0 = ImGui::GetCursorScreenPos();
                    const float bw = canvas.x;
                    dl->AddRectFilled(b0, ImVec2(b0.x + bw, b0.y + 4.0f), IM_COL32(60, 60, 80, 255));
                    dl->AddRectFilled(b0, ImVec2(b0.x + bw * static_cast<float>((t - pStart) / life), b0.y + 4.0f), IM_COL32(255, 120, 200, 255));
                    ImGui::Dummy(ImVec2(bw, 8.0f));
                }
                ImGui::Text("%d ms（%d 〜 %d）", static_cast<int>(t), pStart, pEnd);

                ImGui::PushItemWidth(260.0f);
                ImGui::SliderFloat("レーンの傾き##fp", &falsePreviewTiltDeg, 0.0f, 60.0f, "%.0f 度");
                ImGui::PopItemWidth();
                ImGui::Checkbox("同じ時刻のほかの false ノーツも出す##fp", &falsePreviewShowAll);
                if(ImGui::Button("閉じる##fp", ImVec2(120.0f, 0.0f))) ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        // =================================================================
        //  false ノーツの配置のウィンドウ（Ctrl + 時刻の線をダブルクリック／NOTE の「配置のウィンドウを開く」）
        //    ・図の下の端の太い線が判定ライン（＝出現の時刻）。上へ行くほど先
        //    ・スナップ：譜面エディタと同じく、時間（拍）を縦にとった図。4 分の線（太い）の間を、選んだ分（8・16 分など）で区切った線を引く
        //      線の上にだけ置ける（クリックした所に一番近い線）。線 = 「出現の時刻から n マス先のノーツ」と同じ位置に出る
        //      （プレイの画面の上の高さは、BPM・A_SPEED・B_SPEED を入れて計算する。下に px で出す）
        //    ・px 固定：高さ(px)を縦にとった図。10px ごとに置く（線は 50px ごと、太い線は 250px ごと）
        //    ・左クリック：何もない所 → 置く（見た目はパレット、ほかは TOOL の設定）／ノーツの上 → 選んで、ドラッグで動かす
        //    ・右クリック：ノーツの上 → 消す
        //    ・ホイール：図を上下に動かす（スナップは 1 マスずつ、px 固定は 50px ずつ）
        //    ・Ctrl + ホイール：拡大・縮小
        // =================================================================
        if(falsePlaceRequest){
            const ImVec2 disp = ImGui::GetIO().DisplaySize;
            ImVec2 pos = falsePlacePos;
            pos.x = std::clamp(pos.x, 8.0f, std::max(8.0f, disp.x - 460.0f));
            pos.y = std::clamp(pos.y, 8.0f, std::max(8.0f, disp.y - 760.0f));
            ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
            ImGui::SetNextWindowFocus();   // ほかのパネルより手前に出す
            falsePlaceOpen = true;
            falsePlaceRequest = false;
            falsePlaceDrag = -1;
            falsePlaceBoxing = false;
            falsePlaceGroupDrag = false;
        }
        if(falsePlaceOpen && !falseMode) falsePlaceOpen = false;
        if(falsePlaceOpen){
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
            ImGui::Begin("##falseplace", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                         ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::PopStyleVar();
            // パネル（TOOL・NOTE など）を押しても、その奥に隠れないように（ポップアップが開いている間は、ポップアップを手前のままにする）
            if(!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
            {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
                dl->PushClipRectFullScreen();
                dl->AddRect(ImVec2(wp.x + 1.5f, wp.y + 1.5f), ImVec2(wp.x + ws.x - 1.5f, wp.y + ws.y - 1.5f), IM_COL32(255, 120, 200, 255), 0.0f, 0, 3.0f);
                dl->PopClipRect();
            }
            auto& fns = currentDiff().falseNotes;
            const TempoMap tm = currentTempoMap();
            EditorScroll sc;
            sc.build(currentDiff().speedEvents);
            const double T = static_cast<double>(falsePlaceTime);

            ImGui::TextColored(ImVec4(1.0f, 0.47f, 0.78f, 1.0f), "FALSE ノーツの配置   出現 %d ms", static_cast<int>(falsePlaceTime));
            ImGui::Separator();
            ImGui::RadioButton("スナップ描画##fpl", &falsePlaceMode, 1);
            ImGui::SameLine();
            ImGui::RadioButton("px 描画##fpl", &falsePlaceMode, 0);
            ImGui::SameLine();
            ImGui::RadioButton("平面描画##fpl", &falsePlaceMode, 2);
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("px 描画と同じく高さ(px)で置くが、レーンを傾けても潰れない（遠近を付けずに描く）");
            if(falsePlaceMode == 1){
                ImGui::SameLine(0.0f, 20.0f);
                int di = 0;
                for(int k = 0; k < FALSE_PLACE_DIV_COUNT; k++) if(FALSE_PLACE_DIVS[k] == falsePlaceDiv) di = k;
                ImGui::SetNextItemWidth(110.0f);
                if(ImGui::Combo("##fpldiv", &di, FALSE_PLACE_DIV_NAMES, FALSE_PLACE_DIV_COUNT)) falsePlaceDiv = FALSE_PLACE_DIVS[di];
            }

            // ----- 図 -----
            const ImVec2 cs(400.0f, 600.0f);
            const float padL = 64.0f, padR = 16.0f, padT = 12.0f, padB = 34.0f;
            const ImVec2 c0 = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##fplcanvas", cs, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
            const bool hovered = ImGui::IsItemHovered();
            const float laneL = c0.x + padL, laneR = c0.x + cs.x - padR;
            const float laneW = (laneR - laneL) / 6.0f;
            const float bottomY = c0.y + cs.y - padB;       // 図の下の端（スクロールしていなければ判定ライン）
            const float topY = c0.y + padT;
            const bool snapView = (falsePlaceMode == 1);
            const double stepBeats = 4.0 / falsePlaceDiv;    // 1 マスの拍数

            // ホイール：上下に動かす / Ctrl + ホイール：拡大・縮小
            if(hovered && ImGui::GetIO().MouseWheel != 0.0f){
                const float w = ImGui::GetIO().MouseWheel;
                if(ImGui::GetIO().KeyCtrl){
                    const float z = (w > 0.0f) ? (1.0f / 1.2f) : 1.2f;
                    if(snapView) falsePlaceRangeBeats = std::clamp(falsePlaceRangeBeats * z, 0.5f, 64.0f);
                    else         falsePlaceRangePx    = std::clamp(falsePlaceRangePx * z, 100.0f, 10000.0f);
                }
                else{
                    const float notches = (w > 0.0f) ? 1.0f : -1.0f;
                    if(snapView) falsePlaceBaseBeat = std::clamp(falsePlaceBaseBeat + notches * static_cast<float>(stepBeats), -FALSE_PLACE_NEG_BEATS, 256.0f);
                    else         falsePlaceBasePx   = std::clamp(falsePlaceBasePx + notches * 50.0f, static_cast<float>(editorui::FALSE_PX_MIN), 20000.0f);
                }
            }
            if(snapView) falsePlaceBaseBeat = static_cast<float>(std::round(falsePlaceBaseBeat / stepBeats) * stepBeats);   // 分を変えても線の上にそろえる

            // 縦の位置 ⇔ 図の y
            //   スナップ：何拍先か（beats）を縦にとる / px 固定：高さ(px)を縦にとる
            const float perUnit = (bottomY - topY) / (snapView ? falsePlaceRangeBeats : falsePlaceRangePx);
            const double base = snapView ? falsePlaceBaseBeat : falsePlaceBasePx;
            auto yOfUnit = [&](double v){ return bottomY - static_cast<float>(v - base) * perUnit; };
            auto unitOfY = [&](float y){ return base + (bottomY - y) / perUnit; };

            const double b0 = tempoBeatAt(tm, T);
            auto timeOfBeats = [&](double beats){ return tempoTimeAt(tm, b0 + beats); };
            // 何拍先のノーツが、出現の瞬間に見える高さ(px)
            auto heightOfBeats = [&](double beats){ return sc.heightAt(timeOfBeats(beats), T); };
            // 高さ(px) → 何拍先か（スナップの図に px 固定のノーツを描くため。1/64 拍ずつ探す）
            auto beatsOfHeight = [&](double h) -> double{
                if(h < 0.0){   // 判定ラインより下：前へ探す
                    double prevB = 0.0;
                    for(double bb = -1.0 / 64.0; bb >= -64.0; bb -= 1.0 / 64.0){
                        if(heightOfBeats(bb) <= h) return bb;
                        prevB = bb;
                    }
                    return prevB;
                }
                double prev = 0.0;
                for(double bb = 0.0; bb <= 256.0; bb += 1.0 / 64.0){
                    const double hh = heightOfBeats(bb);
                    if(hh >= h) return (bb > 0.0 && hh > prev) ? bb - (hh - h) / (hh - prev) / 64.0 : bb;
                    prev = hh;
                }
                return 256.0;
            };
            // ノーツの縦の位置（今の図の単位）
            auto noteUnit = [&](const EditorFalseNote& f) -> double{
                if(snapView){
                    if(f.posMode == 1) return f.aheadCount * 4.0 / std::max(1, f.aheadDiv);
                    return beatsOfHeight(f.y);
                }
                return falseBaseHeight(f, T, tm, sc);
            };
            // マウスの y → 置く値（スナップ：一番近い線のマス、px 固定：10px ごと）
            auto snapCountOfY = [&](float y){
                return std::clamp(static_cast<int>(std::lround(unitOfY(y) / stepBeats)), -FALSE_PLACE_COUNT_MAX, FALSE_PLACE_COUNT_MAX);
            };
            auto pxOfY = [&](float y){ return std::clamp(std::round(unitOfY(y) / 10.0) * 10.0, editorui::FALSE_PX_MIN, 20000.0); };

            auto laneOfMouse = [&](float mxp, int width){
                const int lane = static_cast<int>(std::floor((mxp - laneL) / laneW));
                return std::clamp(lane - (width - 1) / 2, 0, 6 - width);
            };
            auto hitNote = [&](ImVec2 m) -> int{
                for(int i = static_cast<int>(fns.size()) - 1; i >= 0; i--){
                    const EditorFalseNote& f = fns[i];
                    if(f.start != falsePlaceTime) continue;
                    const float y = yOfUnit(noteUnit(f));
                    const float x0 = laneL + static_cast<float>(f.x) * laneW, x1 = x0 + laneW * f.width;
                    if(m.x >= x0 && m.x <= x1 && std::fabs(m.y - y) <= 9.0f) return i;
                }
                return -1;
            };
            auto applyVertical = [&](EditorFalseNote& f, float my){
                f.posMode = falsePlaceMode;
                if(snapView){
                    f.aheadDiv = falsePlaceDiv;
                    f.aheadCount = snapCountOfY(my);
                }
                else{
                    f.y = pxOfY(my);
                }
            };

            const ImVec2 mouse = ImGui::GetIO().MousePos;
            // この時刻に出る false ノーツで、範囲選択で選ばれているものの数
            auto placeSelectedCount = [&](){
                int c = 0;
                for(const auto& f : fns) if(f.selected && f.start == falsePlaceTime) c++;
                return c;
            };
            const bool shiftDown = ImGui::GetIO().KeyShift;
            const int clickHit = ImGui::IsItemClicked(ImGuiMouseButton_Left) ? hitNote(mouse) : -1;
            if(ImGui::IsItemClicked(ImGuiMouseButton_Left) && shiftDown){
                // Shift + 左ドラッグ：範囲選択を始める（離したときに、四角に入ったものを選ぶ）
                clearFalseSelection();
                selectedFalseIndex = -1;
                falsePlaceBoxing = true;
                falsePlaceBoxStart = mouse;
            }
            else if(ImGui::IsItemClicked(ImGuiMouseButton_Left) && clickHit >= 0 && fns[clickHit].selected && placeSelectedCount() >= 2){
                // 選んでいるものを掴んだ → 選んだもの全部を、横（レーン）・縦にまとめて動かす
                falsePlaceGroupDrag = true;
                falsePlaceOrigins.clear();
                for(size_t i = 0; i < fns.size(); i++){
                    if(fns[i].selected && fns[i].start == falsePlaceTime) falsePlaceOrigins.push_back({i, fns[i].x, noteUnit(fns[i])});
                }
                falsePlaceAnchorX = mouse.x;
                falsePlaceAnchorUnit = unitOfY(mouse.y);
                falsePlaceDrag = -1;
            }
            else if(ImGui::IsItemClicked(ImGuiMouseButton_Left)){
                const int h = clickHit;
                clearFalseSelection();
                if(h >= 0){
                    selectedFalseIndex = h;
                    falsePlaceDrag = h;
                }
                else{
                    EditorFalseNote f = falseTool;
                    f.selected = false;
                    f.changes.clear();
                    f.type   = editorui::PALETTE[paletteIndex].type;
                    f.isLong = editorui::PALETTE[paletteIndex].isLong;
                    f.width  = std::clamp(f.width, 1, 6);
                    f.x      = laneOfMouse(mouse.x, f.width);
                    f.start  = falsePlaceTime;
                    f.end    = falsePlaceTime + std::max<int32_t>(1, falseToolLengthMs);
                    applyVertical(f, mouse.y);
                    fns.push_back(f);
                    selectedFalseIndex = static_cast<int>(fns.size()) - 1;
                    falsePlaceDrag = selectedFalseIndex;
                }
            }
            if(ImGui::IsItemClicked(ImGuiMouseButton_Right)){
                const int h = hitNote(mouse);
                if(h >= 0){
                    fns.erase(fns.begin() + h);
                    if(selectedFalseIndex == h) selectedFalseIndex = -1;
                    else if(selectedFalseIndex > h) selectedFalseIndex--;
                    falsePlaceDrag = -1;
                }
            }
            if(falsePlaceDrag >= 0 && falsePlaceDrag < static_cast<int>(fns.size()) && ImGui::IsMouseDown(ImGuiMouseButton_Left)){
                EditorFalseNote& f = fns[falsePlaceDrag];
                f.x = laneOfMouse(mouse.x, f.width);
                applyVertical(f, std::clamp(mouse.y, topY, bottomY));
            }
            else{
                falsePlaceDrag = -1;
            }

            // 範囲選択：離したときに、ヘッドが四角と重なっているもの（この時刻に出るもの）を選ぶ
            if(falsePlaceBoxing && !ImGui::IsMouseDown(ImGuiMouseButton_Left)){
                const float bx0 = std::min(falsePlaceBoxStart.x, mouse.x), bx1 = std::max(falsePlaceBoxStart.x, mouse.x);
                const float by0 = std::min(falsePlaceBoxStart.y, mouse.y), by1 = std::max(falsePlaceBoxStart.y, mouse.y);
                int picked = 0, last = -1;
                for(size_t i = 0; i < fns.size(); i++){
                    EditorFalseNote& f = fns[i];
                    if(f.start != falsePlaceTime) continue;
                    const float y = yOfUnit(noteUnit(f));
                    const float x0 = laneL + static_cast<float>(f.x) * laneW, x1 = x0 + laneW * f.width;
                    if(x1 >= bx0 && x0 <= bx1 && y + 5.0f >= by0 && y - 5.0f <= by1){
                        f.selected = true;
                        picked++;
                        last = static_cast<int>(i);
                    }
                }
                selectedFalseIndex = (picked == 1) ? last : -1;   // 1 個だけなら、そのまま NOTE で直せるように
                falsePlaceBoxing = false;
            }

            // まとめて動かす：横はレーン 1 つずつ、縦はスナップの 1 マス（px 固定なら 10px）ずつ。
            //   はみ出すものが出ないよう、ずれ量を全体で制限する（形がくずれない）
            if(falsePlaceGroupDrag){
                if(!ImGui::IsMouseDown(ImGuiMouseButton_Left)){
                    falsePlaceGroupDrag = false;
                    falsePlaceOrigins.clear();
                }
                else{
                    double dLane = std::round((mouse.x - falsePlaceAnchorX) / laneW);
                    const double rawD = unitOfY(std::clamp(mouse.y, topY, bottomY)) - falsePlaceAnchorUnit;
                    double dUnit = snapView ? std::round(rawD / stepBeats) * stepBeats : std::round(rawD / 10.0) * 10.0;
                    for(const auto& o : falsePlaceOrigins){
                        if(o.index >= fns.size()) continue;
                        const int w = std::clamp(fns[o.index].width, 1, 6);
                        dLane = std::clamp(dLane, -o.x, static_cast<double>(6 - w) - o.x);
                        if(!snapView && o.unit + dUnit < editorui::FALSE_PX_MIN) dUnit = editorui::FALSE_PX_MIN - o.unit;   // px 固定はマイナス（判定ラインより下）も可。下の限りまで
                    }
                    for(const auto& o : falsePlaceOrigins){
                        if(o.index >= fns.size()) continue;
                        EditorFalseNote& f = fns[o.index];
                        f.x = o.x + dLane;
                        const double u = snapView ? o.unit + dUnit : std::max(editorui::FALSE_PX_MIN, o.unit + dUnit);
                        f.posMode = falsePlaceMode;
                        if(snapView){
                            f.aheadDiv = falsePlaceDiv;
                            f.aheadCount = std::clamp(static_cast<int>(std::lround(u / stepBeats)), -FALSE_PLACE_COUNT_MAX, FALSE_PLACE_COUNT_MAX);
                        }
                        else{
                            f.y = std::clamp(std::round(u), editorui::FALSE_PX_MIN, 20000.0);
                        }
                    }
                }
            }

            // ----- 図を描く（譜面エディタのレーンと同じ色） -----
            {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 c1(c0.x + cs.x, c0.y + cs.y);
                dl->PushClipRect(c0, c1, true);
                dl->AddRectFilled(c0, c1, IM_COL32(58, 58, 82, 255));
                dl->AddRectFilled(ImVec2(laneL, c0.y), ImVec2(laneR, c1.y), IM_COL32(4, 4, 10, 255));
                for(int i = 0; i <= 6; i++){
                    dl->AddLine(ImVec2(laneL + laneW * i, c0.y), ImVec2(laneL + laneW * i, c1.y), IM_COL32(140, 200, 230, 110));
                }
                const float fsz = ImGui::GetFontSize() * 0.8f;
                if(snapView){
                    // 線：1 マスごと。4 分（拍の頭）の線は太く明るく、文字は「n 拍」、間の線は「+k/分」
                    const int kFirst = static_cast<int>(std::floor(falsePlaceBaseBeat / stepBeats));
                    const int kLast  = static_cast<int>(std::ceil((falsePlaceBaseBeat + falsePlaceRangeBeats) / stepBeats)) + 1;
                    const float stepPx = static_cast<float>(stepBeats) * perUnit;
                    const int perBeat = std::max(1, falsePlaceDiv / 4);
                    for(int k = kFirst; k <= kLast; k++){
                        const float y = yOfUnit(k * stepBeats);
                        const bool onBeat = (k * 4) % falsePlaceDiv == 0;
                        if(!onBeat && stepPx < 3.0f) continue;   // 縮めすぎて線が詰まるときは、拍の線だけ
                        if(k == 0) continue;
                        dl->AddLine(ImVec2(laneL, y), ImVec2(laneR, y),
                                    onBeat ? IM_COL32(210, 210, 240, 220) : IM_COL32(110, 110, 150, 150), onBeat ? 2.0f : 1.0f);
                        char t[32];
                        if(onBeat){
                            std::snprintf(t, sizeof(t), "%d 拍", k * 4 / falsePlaceDiv);
                            dl->AddText(ImGui::GetFont(), fsz, ImVec2(c0.x + 4.0f, y - fsz * 0.5f), IM_COL32(230, 230, 250, 255), t);
                        }
                        else if(stepPx >= fsz + 2.0f){
                            std::snprintf(t, sizeof(t), "+%d/%d", ((k % perBeat) + perBeat) % perBeat, falsePlaceDiv);
                            dl->AddText(ImGui::GetFont(), fsz, ImVec2(c0.x + 10.0f, y - fsz * 0.5f), IM_COL32(150, 150, 180, 255), t);
                        }
                    }
                }
                else{
                    const int v0 = static_cast<int>(std::ceil(falsePlaceBasePx / 50.0f)) * 50;
                    for(int v = v0; v <= static_cast<int>(falsePlaceBasePx + falsePlaceRangePx) + 50; v += 50){
                        if(v == 0) continue;   // 0 は判定ライン（別に描く）
                        const float y = yOfUnit(v);
                        const bool big = v % 250 == 0;
                        if(!big && 50.0f * perUnit < 4.0f) continue;
                        dl->AddLine(ImVec2(laneL, y), ImVec2(laneR, y), big ? IM_COL32(210, 210, 240, 200) : IM_COL32(110, 110, 150, 120), big ? 2.0f : 1.0f);
                        if(big || 50.0f * perUnit >= fsz + 2.0f){
                            char t[24];
                            std::snprintf(t, sizeof(t), "%d px", v);
                            dl->AddText(ImGui::GetFont(), fsz, ImVec2(c0.x + 4.0f, y - fsz * 0.5f), big ? IM_COL32(230, 230, 250, 255) : IM_COL32(150, 150, 180, 255), t);
                        }
                    }
                }
                // 判定ライン（出現の瞬間）。スクロールして見えないときは、下の端に「↓ 判定ライン」
                const float jy = yOfUnit(0.0);
                if(jy <= bottomY + 1.0f){
                    dl->AddLine(ImVec2(laneL, jy), ImVec2(laneR, jy), IM_COL32(150, 220, 255, 255), 3.0f);
                    dl->AddText(ImGui::GetFont(), fsz, ImVec2(laneL, jy + 6.0f), IM_COL32(150, 220, 255, 255), "判定ライン（出現の瞬間）");
                }
                else{
                    dl->AddText(ImGui::GetFont(), fsz, ImVec2(laneL, bottomY + 8.0f), IM_COL32(150, 220, 255, 255), "↓ 判定ライン（ホイールで戻る）");
                }

                // ノーツ（この時刻に出るもの）
                const float headH = 10.0f;
                for(size_t i = 0; i < fns.size(); i++){
                    const EditorFalseNote& f = fns[i];
                    if(f.start != falsePlaceTime) continue;
                    const float y = yOfUnit(noteUnit(f));
                    const float x0 = laneL + static_cast<float>(f.x) * laneW + 3.0f, x1 = x0 + laneW * f.width - 6.0f;
                    const SDL_Color c = editorui::noteColor(f.type);
                    const bool otherMode = ((f.posMode == 1) != snapView);   // 今の図と違う決め方（スナップと px）のノーツは薄く
                    const int al = otherMode ? 110 : 255;
                    if(f.isLong && f.longCount > 0){   // ロングの形の帯（スナップの図は拍、px 固定の図は px で）
                        const double top = snapView ? noteUnit(f) + f.longCount * 4.0 / std::max(1, f.longDiv)
                                                    : noteUnit(f) + falseLongPx(f, tm, sc);
                        dl->AddRectFilled(ImVec2(x0, yOfUnit(top)), ImVec2(x1, y), IM_COL32(c.r, c.g, c.b, al * 35 / 100), 3.0f);
                    }
                    dl->AddRectFilled(ImVec2(x0, y - headH * 0.5f), ImVec2(x1, y + headH * 0.5f), IM_COL32(c.r, c.g, c.b, al), 3.0f);
                    const bool sel = static_cast<int>(i) == selectedFalseIndex || f.selected;
                    if(sel) dl->AddRect(ImVec2(x0 - 3.0f, y - headH * 0.5f - 3.0f), ImVec2(x1 + 3.0f, y + headH * 0.5f + 3.0f), IM_COL32(255, 120, 200, 255), 3.0f, 0, 2.0f);
                    if(f.speed > 0.0){   // 進む方向の短い線
                        const double a = f.dirDeg * 3.14159265358979 / 180.0;
                        const float len = static_cast<float>(std::min(40.0, 12.0 + f.speed * 10.0));
                        const ImVec2 pc((x0 + x1) * 0.5f, y);
                        dl->AddLine(pc, ImVec2(pc.x + static_cast<float>(std::sin(a)) * len, pc.y - static_cast<float>(std::cos(a)) * len), IM_COL32(255, 200, 235, 220), 2.0f);
                    }
                }

                // マウスの所に、置く位置の目安（スナップは一番近い線の上）
                if(falsePlaceBoxing){
                    const ImVec2 a(std::min(falsePlaceBoxStart.x, mouse.x), std::min(falsePlaceBoxStart.y, mouse.y));
                    const ImVec2 b(std::max(falsePlaceBoxStart.x, mouse.x), std::max(falsePlaceBoxStart.y, mouse.y));
                    dl->AddRectFilled(a, b, IM_COL32(0, 200, 255, 40));
                    dl->AddRect(a, b, IM_COL32(0, 255, 255, 255), 0.0f, 0, 1.5f);
                }
                if(hovered && falsePlaceDrag < 0 && !falsePlaceBoxing && !falsePlaceGroupDrag && !shiftDown && hitNote(mouse) < 0){
                    const int w = std::clamp(falseTool.width, 1, 6);
                    const float x0 = laneL + laneOfMouse(mouse.x, w) * laneW + 3.0f, x1 = x0 + laneW * w - 6.0f;
                    const float gy = snapView ? yOfUnit(snapCountOfY(mouse.y) * stepBeats) : yOfUnit(pxOfY(mouse.y));
                    dl->AddRect(ImVec2(x0, gy - 5.0f), ImVec2(x1, gy + 5.0f), IM_COL32(255, 120, 200, 220), 3.0f, 0, 1.5f);
                }
                dl->PopClipRect();
            }

            // ----- 選んでいるノーツの説明 -----
            if(selectedFalseIndex >= 0 && selectedFalseIndex < static_cast<int>(fns.size()) && fns[selectedFalseIndex].start == falsePlaceTime){
                const EditorFalseNote& f = fns[selectedFalseIndex];
                if(f.posMode == 1){
                    const int32_t ams = falseAheadMs(f, tm);
                    ImGui::Text("#%d：%d 分の %d マス先（%d ms 先・出現の瞬間の高さ %.0f px）", selectedFalseIndex, f.aheadDiv, f.aheadCount,
                                static_cast<int>(ams), sc.heightAt(T + ams, T));
                }
                else{
                    ImGui::Text("#%d：高さ %.0f px（固定）", selectedFalseIndex, f.y);
                }
            }
            else{
                ImGui::TextDisabled("クリックで置く（見た目はパレット、ほかは TOOL）");
            }
            if(placeSelectedCount() >= 2) ImGui::TextColored(ImVec4(0.0f, 0.86f, 1.0f, 1.0f), "%d 個を選択中（ドラッグでまとめて動かす / Delete で消す）", placeSelectedCount());
            ImGui::TextDisabled("ドラッグで動かす / 右クリックで消す");
            ImGui::TextDisabled("Shift + ドラッグで範囲選択 → 選んだものをドラッグで、まとめて動かす");
            ImGui::TextDisabled("ホイールで上下に動かす / Ctrl + ホイールで拡大・縮小");
            if(ImGui::Button("閉じる##fpl", ImVec2(120.0f, 0.0f))){
                falsePlaceOpen = false;
                falsePlaceDrag = -1;
                falsePlaceBoxing = false;
                falsePlaceGroupDrag = false;
            }
            ImGui::End();
        }

        toolNotetype = editorui::PALETTE[paletteIndex].type;
        toolIsLong = editorui::PALETTE[paletteIndex].isLong;

        // =================================================================
        //  範囲選択のメニュー（右クリックメニューと同じ出方）
        //    ・Shift+ドラッグを離した位置／選んだノーツを右クリックした位置にポップアップで出る
        //    ・メニューの外をクリックする、Esc を押す、ボタンを押すと閉じる
        //    ※ ImGui のウィンドウなので、必ず NewFrame 〜 Render の間（ここ）で作る
        // =================================================================
        if(selectMenuRequest){
            ImGui::OpenPopup("##selectmenu");
            ImGui::SetNextWindowPos(selectMenuPos, ImGuiCond_Always);   // マウスの位置に出す
            selectMenuRequest = false;
        }
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
        selectMenuOpen = ImGui::BeginPopup("##selectmenu");
        ImGui::PopStyleVar();
        if(selectMenuOpen){
            // 右クリックメニューと同じシアンの枠
            {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 wp = ImGui::GetWindowPos();
                const ImVec2 ws = ImGui::GetWindowSize();
                dl->PushClipRectFullScreen();
                dl->AddRect(ImVec2(wp.x + 1.5f, wp.y + 1.5f), ImVec2(wp.x + ws.x - 1.5f, wp.y + ws.y - 1.5f),
                            editorui::COL_ACCENT, 0.0f, 0, 3.0f);
                dl->PopClipRect();
            }

            // メニューの範囲を覚えておく（メニューの外をクリックしたら選択を解除するため）
            selectMenuMin = ImGui::GetWindowPos();
            selectMenuMax = ImVec2(selectMenuMin.x + ImGui::GetWindowSize().x, selectMenuMin.y + ImGui::GetWindowSize().y);

            const int selCount = countSelected();
            const int tailCount = countTailSelected();

            // Esc が押された／キー操作（Delete など）で選択がなくなった → 閉じる
            if(selectMenuCloseRequest || selCount == 0){
                ImGui::CloseCurrentPopup();
            }

            if(countSelectedSpeed() > 0) ImGui::Text("%d 個を選択中（SPEED %d 個）", selCount, countSelectedSpeed());
            else ImGui::Text("%d 個を選択中", selCount);
            if(tailCount > 0) ImGui::TextDisabled("ロングの終端 %d 個（ドラッグで長さを変更）", tailCount);
            ImGui::Separator();

            ImGui::TextColored(ImVec4(0.0f, 0.86f, 1.0f, 1.0f), "SELECT");

            // ボタン＋右にキーの説明。押せないときは灰色にする。押したらメニューを閉じる
            auto opButton = [&](const char* label, const char* keyHint, bool enabled) -> bool {
                if(!enabled) ImGui::BeginDisabled();
                const bool pressed = ImGui::Button(label, ImVec2(200.0f, 0.0f));
                if(!enabled) ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::TextDisabled("%s", keyHint);
                if(pressed) ImGui::CloseCurrentPopup();
                return pressed;
            };

            if(opButton("コピー",   "Ctrl+C", true))               copySelection();
            if(opButton("貼り付け", "Ctrl+V", !blueprints.empty())) pasteClipboard();
            if(opButton("左右反転", "Ctrl+R", true))               mirrorSelection();
            if(opButton("削除",     "Delete", true))               deleteSelection();

            // ノーツの種類をまとめて変える（パレットと同じ 5 マス）
            //   ロング → ロング：長さはそのまま　ふつう → ロング：TOOL の「長さ」のロングになる　→ ふつう：長さを無くす
            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.0f, 0.86f, 1.0f, 1.0f), "ノーツの種類を変える");
            {
                const int picked = editorui::paletteMiniRow("selmenu");
                if(picked >= 0){
                    const editorui::PaletteItem& pi = editorui::PALETTE[picked];
                    for(auto& n : currentDiff().notes){
                        if(!n.selected) continue;
                        n.noteTypeInt = pi.type;
                        if(!pi.isLong){
                            n.duration = 0;
                            n.tailSelected = false;
                        }
                        else if(n.duration <= 0){
                            n.duration = std::max<int32_t>(1, toolDurationMs);
                        }
                    }
                }
            }
            ImGui::TextDisabled("ロングにするとき、ふつうのノーツは TOOL の長さになります");

            ImGui::Separator();
            if(ImGui::Button("選択解除", ImVec2(200.0f, 0.0f))){
                clearSelection();
                ImGui::CloseCurrentPopup();
            }

            ImGui::TextDisabled("貼り付けは判定ラインの位置に入ります（最前のブループリント）");
            ImGui::TextDisabled("選んだノーツはドラッグでまとめて移動");
            ImGui::TextDisabled("SPEED の枠も Shift+ドラッグで囲むと一緒に選べます（左右反転では変わりません）");
            ImGui::TextDisabled("選んだノーツを右クリックで再表示");
            ImGui::TextDisabled("選んだもの以外をクリックで選択解除");

            ImGui::EndPopup();
        }
        selectMenuCloseRequest = false;

        // =================================================================
        //  左上：TOOL（新しく置くノーツの設定）
        // =================================================================
        //   false ノーツ編集中は、TOOL を DIFFICULTY の所まで伸ばして、false ノーツの設定を出す（DIFFICULTY は隠す）
        const SDL_Rect falseToolRect = {editorui::TOOL_RECT.x, editorui::TOOL_RECT.y, editorui::TOOL_RECT.w,
                                        editorui::DIFF_RECT.y + editorui::DIFF_RECT.h - editorui::TOOL_RECT.y};
        editorui::beginPanel("##tool", falseMode ? "TOOL : FALSE NOTE" : "TOOL", falseMode ? falseToolRect : editorui::TOOL_RECT);
        // ----- false ノーツの欄（TOOL と NOTE で同じものを使う） -----
        //   欄の区切りの見出し（古い ImGui でも使えるよう、SeparatorText の代わりに自前で）
        auto falseSection = [](const char* title){
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.70f, 0.88f, 1.0f), "%s", title);
            ImGui::Separator();
        };
        //   パレットのマス（見た目）の名前と、番号 ⇔ 見た目
        const char* lookNames[editorui::PALETTE_COUNT];
        std::string lookNameStore[editorui::PALETTE_COUNT];
        for(int li = 0; li < editorui::PALETTE_COUNT; li++){
            lookNameStore[li] = std::string(editorui::PALETTE[li].name) + (editorui::PALETTE[li].isLong ? " ロング" : "");
            lookNames[li] = lookNameStore[li].c_str();
        }
        auto lookIndexOf = [&](int type, bool isLong){
            for(int li = 0; li < editorui::PALETTE_COUNT; li++){
                if(editorui::PALETTE[li].type == type && editorui::PALETTE[li].isLong == isLong) return li;
            }
            return 0;
        };
        //   出現する位置・進む方向・出現と消滅・ロングの長さ（sfx は欄の名前の区別：TOOL と NOTE で別にする）
        auto falseCommonFields = [&](EditorFalseNote& f, const std::string& sfx){
            falseSection("出現する位置");
            ImGui::InputDouble(("横（レーン）##" + sfx).c_str(), &f.x, 0.25, 1.0, "%.2f");
            ImGui::SliderInt(("幅（レーン数）##" + sfx).c_str(), &f.width, 1, 6);
            f.x = std::clamp(f.x, -6.0, 12.0);   // 画面の外から入ってくる演出もできるよう、少しはみ出せる
            {
                const char* posNames[] = {"px 描画", "スナップ描画（何分先）", "平面描画（px・傾けても潰れない）"};
                ImGui::Combo(("縦の決め方##" + sfx).c_str(), &f.posMode, posNames, 3);
            }
            if(f.posMode == 1){
                int di = 0;
                for(int k = 0; k < FALSE_PLACE_DIV_COUNT; k++) if(FALSE_PLACE_DIVS[k] == f.aheadDiv) di = k;
                if(ImGui::Combo(("何分##" + sfx).c_str(), &di, FALSE_PLACE_DIV_NAMES, FALSE_PLACE_DIV_COUNT)){
                    // 分を変えても、なるべく同じ長さ（拍）のままにする
                    const double beats = f.aheadCount * 4.0 / std::max(1, f.aheadDiv);
                    f.aheadDiv = FALSE_PLACE_DIVS[di];
                    f.aheadCount = static_cast<int>(std::lround(beats * f.aheadDiv / 4.0));
                }
                ImGui::InputInt(("何マス先##" + sfx).c_str(), &f.aheadCount, 1, 4);
                f.aheadCount = std::clamp(f.aheadCount, -FALSE_PLACE_COUNT_MAX, FALSE_PLACE_COUNT_MAX);
                if(sfx == "fn"){
                    const int32_t ms = falseAheadMs(f, currentTempoMap());
                    ImGui::TextDisabled("= %d ms 先のノーツの位置（出現の瞬間）に出る", static_cast<int>(ms));
                }
                else{
                    ImGui::TextDisabled("出現の瞬間の、その先のノーツの位置に出る");
                }
            }
            else{
                editorui::heightPicker(("高さ (px)##" + sfx).c_str(), f);   // クリックで高さのウィンドウ
                ImGui::TextDisabled("高さ = 判定ラインから上へ（0 = 判定ライン、マイナス = 判定ラインより下）");
            }
            if(sfx == "fn" && ImGui::Button(("配置のウィンドウを開く##" + sfx).c_str())){
                falsePlaceTime = f.start;
                falsePlaceMode = f.posMode;
                if(f.posMode == 1) falsePlaceDiv = f.aheadDiv;
                falsePlaceRequest = true;
                falsePlacePos = ImVec2(static_cast<float>(editorui::NOTE_RECT.x) - 460.0f, static_cast<float>(editorui::NOTE_RECT.y));
            }

            falseSection("進む方向・速さ");
            float dir = static_cast<float>(f.dirDeg);
            if(ImGui::SliderFloat(("方向 (度)##" + sfx).c_str(), &dir, 0.0f, 360.0f, "%.0f")) f.dirDeg = dir;
            if(ImGui::SmallButton(("上##d" + sfx).c_str())) f.dirDeg = 0.0;
            ImGui::SameLine();
            if(ImGui::SmallButton(("右##d" + sfx).c_str())) f.dirDeg = 90.0;
            ImGui::SameLine();
            if(ImGui::SmallButton(("下##d" + sfx).c_str())) f.dirDeg = 180.0;
            ImGui::SameLine();
            if(ImGui::SmallButton(("左##d" + sfx).c_str())) f.dirDeg = 270.0;
            ImGui::InputDouble(("速さ##" + sfx).c_str(), &f.speed, 0.1, 1.0, "%.2f");
            ImGui::TextDisabled("A_SPEED と同じ単位（1.8 = ふつう、0 = 止まる）");

            falseSection("出現・消滅");
            const char* modeNames[] = {"すぐ", "グリッチ"};
            ImGui::Combo(("出現の方法##" + sfx).c_str(), &f.appear, modeNames, 2);
            if(f.appear == 1){ ImGui::InputInt(("出現のグリッチ (ms)##" + sfx).c_str(), &f.appearMs, 10, 100); f.appearMs = std::max(0, f.appearMs); }
            ImGui::Combo(("消滅の方法##" + sfx).c_str(), &f.disappear, modeNames, 2);
            if(f.disappear == 1){ ImGui::InputInt(("消滅のグリッチ (ms)##" + sfx).c_str(), &f.disappearMs, 10, 100); f.disappearMs = std::max(0, f.disappearMs); }

            falseSection("ロングの形");
            {
                int di = 0;
                for(int k = 0; k < FALSE_PLACE_DIV_COUNT; k++) if(FALSE_PLACE_DIVS[k] == f.longDiv) di = k;
                if(ImGui::Combo(("ロングの何分##" + sfx).c_str(), &di, FALSE_PLACE_DIV_NAMES, FALSE_PLACE_DIV_COUNT)){
                    const double beats = f.longCount * 4.0 / std::max(1, f.longDiv);   // 分を変えても長さ（拍）はなるべく同じ
                    f.longDiv = FALSE_PLACE_DIVS[di];
                    f.longCount = std::max(1, static_cast<int>(std::lround(beats * f.longDiv / 4.0)));
                }
                ImGui::InputInt(("ロングの何マス##" + sfx).c_str(), &f.longCount, 1, 4);
                f.longCount = std::clamp(f.longCount, 1, FALSE_PLACE_COUNT_MAX);
                ImGui::TextDisabled("ふつうのロングと同じ長さ（4 分 × 1 = 4 分のロング）");
                ImGui::TextDisabled("譜面の上で終端をドラッグしても変えられる");
            }
        };

        //   TOOL：今から置く false ノーツの設定だけ（置いたノーツの中身は NOTE で直す）
        if(falseMode){
            ImGui::TextColored(ImVec4(1.0f, 0.47f, 0.78f, 1.0f), "今から置く false ノーツ");
            ImGui::PushItemWidth(170.0f);
            // タイミングのスナップ（出現・消滅の時刻をそろえる間隔）。ふつうの編集の「スナップ（分）」と同じ値を使う
            {
                int gi = 0;
                for(int k = 0; k < FALSE_PLACE_DIV_COUNT; k++) if(FALSE_PLACE_DIVS[k] == gridDivisor) gi = k;
                if(ImGui::Combo("スナップ（分）##ft", &gi, FALSE_PLACE_DIV_NAMES, FALSE_PLACE_DIV_COUNT)) gridDivisor = FALSE_PLACE_DIVS[gi];
                ImGui::TextDisabled("出現・消滅の時刻のスナップ（ふつうの編集と共通）");
            }
            falseSection("長さ");
            ImGui::InputInt("長さ (ms)##ft", &falseToolLengthMs, 10, 100);
            falseToolLengthMs = std::max(1, falseToolLengthMs);
            ImGui::TextDisabled("クリックで置き、上へドラッグで消滅の時刻");
            ImGui::TextDisabled("見た目はパレットで選んでいるマス");
            falseCommonFields(falseTool, "ft");
            ImGui::PopItemWidth();

            ImGui::Separator();
            ImGui::TextDisabled("左:置く/選ぶ/上下に動かす 右:消す");
            ImGui::TextDisabled("Shift+ドラッグ:範囲選択 Delete:消す");
            ImGui::TextDisabled("Ctrl+C:コピー Ctrl+V:判定ラインの位置に貼り付け");
            ImGui::TextDisabled("左の細い帯の上の端:消滅の時刻");
            ImGui::TextDisabled("帯の上の端だけを範囲選択→ドラッグ:まとめて消滅の時刻");
            ImGui::TextDisabled("ロングの終端:長さ ヘッドをクリック:プレビュー");
            ImGui::TextDisabled("Ctrl+N：ふつうの編集に戻る");
        }
        else
        {
            ImGui::SliderInt("幅（レーン数）##tool", &toolWidth, 1, 6);

            if(toolIsLong){
                ImGui::SliderInt("長さ(ms)##tool", &toolDurationMs, 100, 5000);
            }
            else{
                ImGui::TextDisabled("長さ: ロングを選ぶと設定できます");
            }
            ImGui::Checkbox("個別の速度##tool", &toolHasCustomSpeed);
            if(toolHasCustomSpeed){
                ImGui::InputDouble("速度##tool", &toolCustomSpeed, 0.1, 1.0, "%.2f");
            }

            const char* gridNames[] = {"4", "6", "8", "12", "16","24", "32", "48", "64", "96", "128", "1920"};
            int gridValue[] = {4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 1920};
            int gridComboIndex = 0;
            for(int gi = 0; gi < 12; gi++) if(gridValue[gi] == gridDivisor) gridComboIndex = gi;
            if(ImGui::Combo("スナップ（分）##tool", &gridComboIndex, gridNames, 12)){
                gridDivisor = gridValue[gridComboIndex];
            }

            // キーボード配置モード（Ctrl+K と同じ）
            bool kbModeCheck = keyboardMode;
            if(ImGui::Checkbox("キーボード配置 (Ctrl+K)##tool", &kbModeCheck)){
                setKeyboardMode(kbModeCheck);
            }

            ImGui::TextDisabled("左:置く/選ぶ 右:消す 1〜5:ノーツ");
            ImGui::TextDisabled("Shift+ドラッグ:範囲選択 Ctrl+ホイール:拡大");
            ImGui::TextDisabled("終端だけ囲む→ドラッグでロングの長さ変更");
        }
        ImGui::End();

        // =================================================================
        //  左中：DIFFICULTY（難易度の切替と情報）
        // =================================================================
        //   false ノーツ編集中は出さない（TOOL がこの場所まで伸びている）
        if(!falseMode){
        editorui::beginPanel("##diff", "DIFFICULTY", editorui::DIFF_RECT);
        {
            if(ImGui::Button("追加##diff")){
                EditorDifficulty newDiff;
                newDiff.name = "NEW";
                newDiff.level = "0";
                newDiff.chartCreator = currentDiff().chartCreator;
                newDiff.bpm = currentDiff().bpm;
                difficulties.push_back(newDiff);

                currentDiffIndex = static_cast<int>(difficulties.size()) - 1;
                selectedNoteIndex = -1;
                dragMode = DragMode::None;
                dragNoteIndex = -1;
                syncDifficultyBuffers();
            }
            ImGui::SameLine();

            bool canDelete = difficulties.size() > 1;
            if(!canDelete) ImGui::BeginDisabled();
                if(ImGui::Button("削除##diff")){
                    difficulties.erase(difficulties.begin() + currentDiffIndex);
                    if(currentDiffIndex >= static_cast<int>(difficulties.size())){
                        currentDiffIndex = static_cast<int>(difficulties.size()) - 1;
                    }
                    selectedNoteIndex = -1;
                    dragMode = DragMode::None;
                    dragNoteIndex = -1;
                    syncDifficultyBuffers();
                }
            if(!canDelete) ImGui::EndDisabled();

            ImGui::Separator();

            for(size_t i = 0; i < difficulties.size(); i++){
                ImGui::PushID(static_cast<int>(i) + 200000);
                bool isSelected = (static_cast<int>(i) == currentDiffIndex);
                std::string label = difficulties[i].name + " (Lv." + difficulties[i].level + ")";
                if(ImGui::Selectable(label.c_str(), isSelected)){
                    if(currentDiffIndex != static_cast<int>(i)){
                        currentDiffIndex = static_cast<int>(i);
                        selectedNoteIndex = -1;
                        dragMode = DragMode::None;
                        dragNoteIndex = -1;
                        syncDifficultyBuffers();
                    }
                }
                ImGui::PopID();
            }

            ImGui::Separator();

            ImGui::InputText("名前##diff", diffNameBuf, sizeof(diffNameBuf));
            currentDiff().name = diffNameBuf;

            ImGui::InputText("レベル##diff", diffLevelBuf, sizeof(diffLevelBuf));
            currentDiff().level = diffLevelBuf;

            ImGui::InputText("譜面製作者##diff", diffCreatorBuf, sizeof(diffCreatorBuf));
            currentDiff().chartCreator = diffCreatorBuf;

            ImGui::InputDouble("BPM##diff", &currentDiff().bpm, 1.0, 10.0, "%.3f");
            if(currentDiff().bpm <= 0.0) currentDiff().bpm = 1.0;
            timeSigInput("sig##diff", currentDiff().sigNum, currentDiff().sigDen);
        }
        ImGui::End();
        }   // if(!falseMode)

        // =================================================================
        //  左下：PLAYBACK（再生・位置・拡大率）
        // =================================================================
        editorui::beginPanel("##play", "PLAYBACK", editorui::PLAY_RECT);
        {
            if(ImGui::Button((isPlaying) ? "停止 (Space)" : "再生 (Space)")){
                togglePlayback();
            }

            ImGui::SameLine();
            if(ImGui::Button("先頭へ")){
                scrollTimeMs = 0;
                if(bgm) Mix_HaltMusic();
                isPlaying = false;
                musicNeedsStart = true;
                audioStartDelayMs = 0;
            }

            ImGui::SameLine();
            ImGui::Text("%d ms", scrollTimeMs);

            // 位置のゲージの右端：曲の終わり（曲が読めないときは 60000ms）。それより後ろにノーツがあれば、そこ ＋ 5000ms まで
            const double songEnd = songEndChartMs();
            int32_t maxScrubMs = songEnd > 0.0 ? static_cast<int32_t>(std::ceil(songEnd)) : 60000;
            for(const auto& n : currentDiff().notes){
                int32_t noteEnd = n.time + n.duration;
                if(noteEnd + 5000 > maxScrubMs) maxScrubMs = noteEnd + 5000;
            }

            int scrubValue = scrollTimeMs;
            if(ImGui::SliderInt("位置##play", &scrubValue, 0, maxScrubMs)){
                scrollTimeMs = scrubValue;
                if(bgm){
                    seekMusicIfNeeded(scrollTimeMs);
                }
            }

            {
                // 拡大率（px/ms）：つまみは対数（小さい所も大きい所も同じ感覚で動く）
                double z = pixelsPerMs;
                if(ImGui::SliderScalar("拡大率##play", ImGuiDataType_Double, &z, &ZOOM_MIN, &ZOOM_MAX, "%.3f", ImGuiSliderFlags_Logarithmic)){
                    pixelsPerMs = std::clamp(z, ZOOM_MIN, ZOOM_MAX);   // つまみ：判定ラインの所を中心に
                }
            }

            ImGui::Checkbox("メトロノーム (M)##play", &metronomeOn);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(140.0f);
            ImGui::SliderInt("音量##metronome", &metronomeVolume, 0, 100);

            ImGui::InputInt("再生開始の遅れ(ms)##play", &editorAudioLatencyMs, 1, 10);
            ImGui::TextDisabled("「先頭へ」から再生したときだけ使います");
        }
        ImGui::End();

        // =================================================================
        //  右上：NOTE（選択中のノーツ）
        // =================================================================
        editorui::beginPanel("##note", falseMode ? "NOTE : FALSE NOTE" : "NOTE", editorui::NOTE_RECT);
        if(falseMode){
            // ===== false ノーツ編集中：選んでいる false ノーツの中身 =====
            auto& fns = currentDiff().falseNotes;
            if(selectedFalseIndex >= static_cast<int>(fns.size())) selectedFalseIndex = -1;
            const int multi = falseSelectedCount();
            if(selectedFalseIndex < 0 && multi == 1){   // 範囲選択で 1 個だけ選んだ → それを直せるようにする
                for(size_t i = 0; i < fns.size(); i++) if(fns[i].selected) selectedFalseIndex = static_cast<int>(i);
            }
            auto openPreview = [&](){
                falsePreviewSet.assign(fns.size(), 0);
                for(size_t i = 0; i < fns.size(); i++) if(fns[i].selected) falsePreviewSet[i] = 1;
                if(selectedFalseIndex >= 0) falsePreviewSet[selectedFalseIndex] = 1;
                falsePreviewIndex = selectedFalseIndex;
                falsePreviewRequest = true;
                falsePreviewPos = ImVec2(static_cast<float>(editorui::NOTE_RECT.x) - 690.0f, static_cast<float>(editorui::NOTE_RECT.y));
            };

            if(multi < 2) falseMultiLoaded = false;   // 次に何個も選んだときに、そのときの値を読み込み直す
            if(multi >= 2){
                // 範囲選択で何個も選んでいる
                ImGui::TextColored(ImVec4(1.0f, 0.47f, 0.78f, 1.0f), "false ノーツを %d 個選んでいます", multi);
                ImGui::Separator();
                if(ImGui::Button("選んだものをプレビュー##fn", ImVec2(260.0f, 0.0f))) openPreview();
                if(ImGui::Button("コピー (Ctrl+C)##fn", ImVec2(127.0f, 0.0f))) copyFalseSelection();
                ImGui::SameLine();
                if(blueprints.empty()) ImGui::BeginDisabled();
                if(ImGui::Button("貼り付け (Ctrl+V)##fn", ImVec2(127.0f, 0.0f))) pasteClipboard();
                if(blueprints.empty()) ImGui::EndDisabled();
                if(ImGui::Button("選んだものを消す (Delete)##fn", ImVec2(260.0f, 0.0f))){
                    std::erase_if(fns, [](const EditorFalseNote& f){ return f.selected; });
                    selectedFalseIndex = -1;
                }
                if(ImGui::Button("選択を外す##fn", ImVec2(260.0f, 0.0f))){ clearFalseSelection(); selectedFalseIndex = -1; }

                // 見た目（ノーツの種類）をまとめて変える：パレットと同じ 5 マス
                //   ロングにするとき、長さ（何分の何マス）はそれぞれのノーツの値のまま。途中で見た目が変わる設定はそのまま残る
                falseSection("見た目（ノーツの種類）をまとめて変える");
                {
                    const int picked = editorui::paletteMiniRow("fmtype");
                    if(picked >= 0){
                        for(auto& f : fns){
                            if(!f.selected) continue;
                            f.type = editorui::PALETTE[picked].type;
                            f.isLong = editorui::PALETTE[picked].isLong;
                            if(f.isLong && f.longCount <= 0) f.longCount = 1;
                        }
                    }
                }

                // 長さをまとめて変える
                falseSection("長さをまとめて変える");
                ImGui::PushItemWidth(150.0f);
                ImGui::InputInt("出現〜消滅 (ms)##fmlen", &falseMultiLenMs, 10, 100);
                falseMultiLenMs = std::max(1, falseMultiLenMs);
                ImGui::PopItemWidth();
                ImGui::SameLine();
                if(ImGui::Button("そろえる##fmlen")){
                    for(auto& f : fns) if(f.selected) f.end = f.start + falseMultiLenMs;
                }
                if(ImGui::Button("1 マス長く##fmlen")){   // 今のグリッドの 1 マスずつ（それぞれの消滅の時刻から）
                    for(auto& f : fns) if(f.selected) f.end = stepGrid(f.end, +1);
                }
                ImGui::SameLine();
                if(ImGui::Button("1 マス短く##fmlen")){
                    for(auto& f : fns) if(f.selected) f.end = std::max(f.start + 1, stepGrid(f.end, -1));
                }
                {
                    int di = 0;
                    for(int k = 0; k < FALSE_PLACE_DIV_COUNT; k++) if(FALSE_PLACE_DIVS[k] == falseMultiLongDiv) di = k;
                    ImGui::SetNextItemWidth(100.0f);
                    if(ImGui::Combo("##fmldiv", &di, FALSE_PLACE_DIV_NAMES, FALSE_PLACE_DIV_COUNT)) falseMultiLongDiv = FALSE_PLACE_DIVS[di];
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(100.0f);
                    ImGui::InputInt("マス##fmlcnt", &falseMultiLongCount, 1, 4);
                    falseMultiLongCount = std::clamp(falseMultiLongCount, 1, FALSE_PLACE_COUNT_MAX);
                    ImGui::SameLine();
                    if(ImGui::Button("ロングの長さをそろえる##fml")){
                        for(auto& f : fns) if(f.selected && f.isLong){ f.longDiv = falseMultiLongDiv; f.longCount = falseMultiLongCount; }
                    }
                }
                ImGui::TextDisabled("譜面の上で、選んだものの消滅のつまみ・ロングの終端をドラッグしても、まとめて変わる");

                // ----- 位置・出現と消滅・動き方を、まとめて同じ値にする -----
                //   値は falseMulti に入れておき、「そろえる」を押した欄だけを、選んだもの全部に書き込む
                //   選び始めた最初のフレームで、選んだものの先頭（時刻が一番早いもの）の値を読み込んでおく
                if(!falseMultiLoaded){
                    const EditorFalseNote* first = nullptr;
                    for(const auto& f : fns) if(f.selected && (!first || f.start < first->start)) first = &f;
                    if(first) falseMulti = *first;
                    falseMultiLoaded = true;
                }
                ImGui::PushItemWidth(170.0f);

                falseSection("描画方法だけ変える（位置はそのまま）");
                {
                    // px 描画と平面描画は、どちらも高さ(px)の y で位置を決めるので、決め方の番号を入れ替えるだけで位置は変わらない
                    //   スナップ描画のノーツは触らない
                    int pxCount = 0, flatCount = 0;
                    for(const auto& f : fns){
                        if(!f.selected) continue;
                        if(f.posMode == 0) pxCount++;
                        else if(f.posMode == 2) flatCount++;
                    }
                    ImGui::BeginDisabled(pxCount == 0);
                    if(ImGui::Button(("px 描画 → 平面描画 (" + std::to_string(pxCount) + ")##fmconv").c_str(), ImVec2(260.0f, 0.0f))){
                        for(auto& f : fns) if(f.selected && f.posMode == 0) f.posMode = 2;
                    }
                    ImGui::EndDisabled();
                    ImGui::BeginDisabled(flatCount == 0);
                    if(ImGui::Button(("平面描画 → px 描画 (" + std::to_string(flatCount) + ")##fmconv").c_str(), ImVec2(260.0f, 0.0f))){
                        for(auto& f : fns) if(f.selected && f.posMode == 2) f.posMode = 0;
                    }
                    ImGui::EndDisabled();
                    ImGui::TextDisabled("選んだものの中の px 描画・平面描画のノーツだけ。高さ(px)はそのまま");
                }

                falseSection("縦の位置をそろえる");
                {
                    const char* posNames[] = {"px 描画", "スナップ描画（何分先）", "平面描画（px・傾けても潰れない）"};
                    ImGui::Combo("縦の決め方##fmpos", &falseMulti.posMode, posNames, 3);
                }
                if(falseMulti.posMode == 1){
                    int di = 0;
                    for(int k = 0; k < FALSE_PLACE_DIV_COUNT; k++) if(FALSE_PLACE_DIVS[k] == falseMulti.aheadDiv) di = k;
                    if(ImGui::Combo("何分##fmpos", &di, FALSE_PLACE_DIV_NAMES, FALSE_PLACE_DIV_COUNT)) falseMulti.aheadDiv = FALSE_PLACE_DIVS[di];
                    ImGui::InputInt("何マス先##fmpos", &falseMulti.aheadCount, 1, 4);
                    falseMulti.aheadCount = std::clamp(falseMulti.aheadCount, -FALSE_PLACE_COUNT_MAX, FALSE_PLACE_COUNT_MAX);
                }
                else{
                    editorui::heightPicker("高さ (px)##fmpos", falseMulti);
                }
                if(ImGui::Button("縦の位置をそろえる##fmpos", ImVec2(260.0f, 0.0f))){
                    for(auto& f : fns){
                        if(!f.selected) continue;
                        f.posMode = falseMulti.posMode;
                        if(falseMulti.posMode == 1){ f.aheadDiv = falseMulti.aheadDiv; f.aheadCount = falseMulti.aheadCount; }
                        else f.y = falseMulti.y;
                    }
                }

                falseSection("出現・消滅をそろえる");
                {
                    const char* modeNames[] = {"すぐ", "グリッチ"};
                    ImGui::Combo("出現の方法##fmap", &falseMulti.appear, modeNames, 2);
                    if(falseMulti.appear == 1){
                        ImGui::InputInt("出現のグリッチ (ms)##fmap", &falseMulti.appearMs, 10, 100);
                        falseMulti.appearMs = std::max(0, falseMulti.appearMs);
                    }
                    ImGui::Combo("消滅の方法##fmap", &falseMulti.disappear, modeNames, 2);
                    if(falseMulti.disappear == 1){
                        ImGui::InputInt("消滅のグリッチ (ms)##fmap", &falseMulti.disappearMs, 10, 100);
                        falseMulti.disappearMs = std::max(0, falseMulti.disappearMs);
                    }
                }
                if(ImGui::Button("出現をそろえる##fmap")){
                    for(auto& f : fns) if(f.selected){ f.appear = falseMulti.appear; f.appearMs = falseMulti.appearMs; }
                }
                ImGui::SameLine();
                if(ImGui::Button("消滅をそろえる##fmap")){
                    for(auto& f : fns) if(f.selected){ f.disappear = falseMulti.disappear; f.disappearMs = falseMulti.disappearMs; }
                }

                falseSection("動き方（進む方向・速さ）をそろえる");
                {
                    float dir = static_cast<float>(falseMulti.dirDeg);
                    if(ImGui::SliderFloat("方向 (度)##fmmv", &dir, 0.0f, 360.0f, "%.0f")) falseMulti.dirDeg = dir;
                    if(ImGui::SmallButton("上##fmmv")) falseMulti.dirDeg = 0.0;
                    ImGui::SameLine();
                    if(ImGui::SmallButton("右##fmmv")) falseMulti.dirDeg = 90.0;
                    ImGui::SameLine();
                    if(ImGui::SmallButton("下##fmmv")) falseMulti.dirDeg = 180.0;
                    ImGui::SameLine();
                    if(ImGui::SmallButton("左##fmmv")) falseMulti.dirDeg = 270.0;
                    ImGui::InputDouble("速さ##fmmv", &falseMulti.speed, 0.1, 1.0, "%.2f");
                }
                if(ImGui::Button("動き方をそろえる##fmmv", ImVec2(260.0f, 0.0f))){
                    for(auto& f : fns) if(f.selected){ f.dirDeg = falseMulti.dirDeg; f.speed = falseMulti.speed; }
                }

                ImGui::Spacing();
                if(ImGui::Button("3 つ全部をそろえる##fmall", ImVec2(260.0f, 0.0f))){
                    for(auto& f : fns){
                        if(!f.selected) continue;
                        f.posMode = falseMulti.posMode;
                        if(falseMulti.posMode == 1){ f.aheadDiv = falseMulti.aheadDiv; f.aheadCount = falseMulti.aheadCount; }
                        else f.y = falseMulti.y;
                        f.appear = falseMulti.appear; f.appearMs = falseMulti.appearMs;
                        f.disappear = falseMulti.disappear; f.disappearMs = falseMulti.disappearMs;
                        f.dirDeg = falseMulti.dirDeg; f.speed = falseMulti.speed;
                    }
                }
                if(ImGui::Button("先頭のノーツの値を読み込む##fmall", ImVec2(260.0f, 0.0f))) falseMultiLoaded = false;
                ImGui::PopItemWidth();
                ImGui::TextDisabled("値を変えて「そろえる」を押した欄だけが、選んだもの全部に入る");
                ImGui::Spacing();
                ImGui::TextDisabled("選んだものをドラッグでまとめて上下に動かす");
                ImGui::TextDisabled("1 個だけクリックすると、その中身をここで直せる");
            }
            else if(selectedFalseIndex >= 0){
                EditorFalseNote& f = fns[selectedFalseIndex];
                ImGui::TextColored(ImVec4(1.0f, 0.47f, 0.78f, 1.0f), "false ノーツ #%d", selectedFalseIndex);
                ImGui::SameLine();
                if(ImGui::SmallButton("プレビュー##fn")) openPreview();
                ImGui::SameLine();
                if(ImGui::SmallButton("選択を外す##fn")){ selectedFalseIndex = -1; clearFalseSelection(); }
                if(selectedFalseIndex >= 0){
                    if(ImGui::SmallButton("コピー (Ctrl+C)##fn1")) copyFalseSelection();
                    ImGui::SameLine();
                    if(blueprints.empty()) ImGui::BeginDisabled();
                    if(ImGui::SmallButton("貼り付け (Ctrl+V)##fn1")) pasteClipboard();
                    if(blueprints.empty()) ImGui::EndDisabled();
                }
                if(selectedFalseIndex >= 0){
                    ImGui::PushItemWidth(200.0f);

                    falseSection("見た目");
                    ImGui::Text("最初の見た目：%s", lookNames[lookIndexOf(f.type, f.isLong)]);
                    if(ImGui::Button("パレットの見た目にする##fn")){
                        f.type = editorui::PALETTE[paletteIndex].type;
                        f.isLong = editorui::PALETTE[paletteIndex].isLong;
                    }

                    falseSection("時刻");
                    int st = f.start, en = f.end, len = f.end - f.start;
                    if(ImGui::InputInt("出現 (ms)##fn", &st, 10, 100)){ const int32_t l = f.end - f.start; f.start = std::max(0, st); f.end = f.start + l; }
                    if(ImGui::InputInt("消滅 (ms)##fn", &en, 10, 100)) f.end = std::max(f.start + 1, en);
                    if(ImGui::InputInt("長さ (ms)##fn", &len, 10, 100)) f.end = f.start + std::max(1, len);

                    falseCommonFields(f, "fn");

                    falseSection("途中で見た目を変える");
                    if(ImGui::Button("今の位置に追加（パレットの見た目）##fn")){
                        EditorFalseLook l;
                        l.time = std::clamp(scrollTimeMs, f.start, f.end - 1);
                        l.type = editorui::PALETTE[paletteIndex].type;
                        l.isLong = editorui::PALETTE[paletteIndex].isLong;
                        f.changes.push_back(l);
                    }
                    int removeAt = -1;
                    for(size_t c = 0; c < f.changes.size(); c++){
                        ImGui::PushID(static_cast<int>(c) + 9000);
                        ImGui::SetNextItemWidth(100.0f);
                        ImGui::InputInt("##fct", &f.changes[c].time, 0, 0);
                        ImGui::SameLine();
                        int li = lookIndexOf(f.changes[c].type, f.changes[c].isLong);
                        ImGui::SetNextItemWidth(150.0f);
                        if(ImGui::Combo("##fcl", &li, lookNames, editorui::PALETTE_COUNT)){
                            f.changes[c].type = editorui::PALETTE[li].type;
                            f.changes[c].isLong = editorui::PALETTE[li].isLong;
                        }
                        ImGui::SameLine();
                        if(ImGui::SmallButton("削除")) removeAt = static_cast<int>(c);
                        ImGui::PopID();
                    }
                    if(removeAt >= 0) f.changes.erase(f.changes.begin() + removeAt);
                    std::stable_sort(f.changes.begin(), f.changes.end(),
                                     [](const EditorFalseLook& a, const EditorFalseLook& b){ return a.time < b.time; });
                    ImGui::TextDisabled("時刻(ms) から、その見た目になる");
                    ImGui::PopItemWidth();

                    ImGui::Separator();
                    if(ImGui::Button("この false ノーツを消す (Delete)##fn")){
                        fns.erase(fns.begin() + selectedFalseIndex);
                        selectedFalseIndex = -1;
                    }
                }
            }
            else{
                ImGui::TextDisabled("false ノーツをクリックすると、ここで中身を直せます");
                ImGui::TextDisabled("Shift+ドラッグで何個も選べます");
                ImGui::TextDisabled("Ctrl+C でコピー、Ctrl+V で判定ラインの位置に貼り付け");
                if(!blueprints.empty() && ImGui::Button("貼り付け (Ctrl+V)##fn0", ImVec2(260.0f, 0.0f))) pasteClipboard();
            }
        }
        else if(selectedNoteIndex >= 0){
            EditorNote& n = currentDiff().notes[selectedNoteIndex];

            // 種類：ノーツの絵のボタンを4つ横に並べ、押したものに変える
            {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                for(int ti = 0; ti < kNoteTypeCount; ti++){
                    const int typeValue = kNoteTypeValues[ti];
                    ImGui::PushID(ti + 500000);
                    if(ti > 0) ImGui::SameLine();
                    if(ImGui::InvisibleButton("##type", ImVec2(110.0f, 44.0f))){
                        n.noteTypeInt = typeValue;
                    }
                    const bool hovered = ImGui::IsItemHovered();
                    const bool selected = (n.noteTypeInt == typeValue);
                    const ImVec2 p0 = ImGui::GetItemRectMin();
                    const ImVec2 p1 = ImGui::GetItemRectMax();
                    if(selected)      dl->AddRectFilled(p0, p1, IM_COL32(0, 200, 255, 45));
                    else if(hovered)  dl->AddRectFilled(p0, p1, IM_COL32(45, 45, 80, 200));
                    dl->AddRect(p0, p1, selected ? editorui::COL_ACCENT : IM_COL32(110, 110, 150, 255),
                                0.0f, 0, selected ? 3.0f : 1.0f);
                    editorui::drawNoteIcon(dl, ImVec2(p0.x + 6.0f, p0.y + 6.0f), ImVec2(p1.x - 6.0f, p1.y - 6.0f),
                                           typeValue, false);
                    if(hovered) ImGui::SetTooltip("%s", kNoteTypeNames[ti]);
                    ImGui::PopID();
                }
            }

            ImGui::SliderInt("レーン##inspector", &n.lane, 0, 5);
            ImGui::SliderInt("幅##inspector", &n.width, 1, 6 - n.lane);

            ImGui::InputInt("時刻(ms)##inspector", &n.time);

            bool isLongFlag = n.isLong();
            // LANE にはロングがないので、ロングにはできないようにする（すでにロングのものは外すことだけできる）
            const bool longLocked = (n.noteTypeInt == 4 && !isLongFlag);
            if(longLocked) ImGui::BeginDisabled();
            if(ImGui::Checkbox("ロングノーツ##inspector", &isLongFlag)){
                n.duration = isLongFlag ? std::max(100, static_cast<int>(n.duration)) : 0;
            }
            if(longLocked) ImGui::EndDisabled();
            if(isLongFlag){
                ImGui::InputInt("長さ(ms)##inspector", &n.duration);
                if(n.duration < 1) n.duration = 1;
            }

            ImGui::Checkbox("個別の速度##inspector", &n.hasCustomSpeed);
            if(n.hasCustomSpeed){
                ImGui::InputDouble("速度##inspector", &n.customSpeed, 0.1, 1.0, "%.2f");
            }

            ImGui::Separator();
            if(ImGui::Button("このノーツを削除")){
                currentDiff().notes.erase(currentDiff().notes.begin() + selectedNoteIndex);
                selectedNoteIndex = -1;
            }
        }
        else{
            ImGui::TextDisabled("ノーツをクリックすると、ここで編集できます");
        }
        ImGui::End();

        // =================================================================
        //  右上：歯車（押すと譜面のプロパティを開く／閉じる）
        // =================================================================
        {
            const SDL_Rect g = editorui::GEAR_RECT;
            ImGui::SetNextWindowPos(ImVec2(static_cast<float>(g.x), static_cast<float>(g.y)), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(static_cast<float>(g.w), static_cast<float>(g.h)), ImGuiCond_Always);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
            ImGui::Begin("##gear", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground);
            if(ImGui::InvisibleButton("##gearbtn", ImVec2(static_cast<float>(g.w), static_cast<float>(g.h)))){
                propsOpen = !propsOpen;
                if(propsOpen) propsJustOpened = true;
            }
            const bool hov = ImGui::IsItemHovered();
            const ImVec2 p0 = ImGui::GetItemRectMin();
            const ImVec2 p1 = ImGui::GetItemRectMax();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const bool lit = hov || propsOpen;
            if(lit) dl->AddRectFilled(p0, p1, IM_COL32(45, 45, 80, 200));
            editorui::drawGearIcon(dl, ImVec2((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f), 20.0f,
                                   lit ? editorui::COL_ACCENT : IM_COL32(200, 200, 220, 255),
                                   lit ? IM_COL32(45, 45, 80, 255) : IM_COL32(15, 15, 25, 255));
            if(hov) ImGui::SetTooltip("譜面のプロパティ");
            ImGui::End();
            ImGui::PopStyleVar();
        }

        // =================================================================
        //  譜面のプロパティ（Settingspanel.h の設定ウィンドウと同じ作り）
        //    ・後ろを暗くして、画面の真ん中にウィンドウを出す。開くと下から少し上がりながら、だんだん見えてくる
        //      （近づき方は Settingspanel と同じ「毎フレーム、残りの 18% だけ近づく」）
        //    ・上に分類のタブ（選んでいる分類だけシアンで塗る）。押すと中身が切り替わる
        //    ・Esc・歯車・「閉じる」・ウィンドウの外（暗いところ）のクリックで閉じる
        // =================================================================
        propsAnim += ((propsOpen ? 1.0 : 0.0) - propsAnim) * 0.18;
        if(std::abs(propsAnim - (propsOpen ? 1.0 : 0.0)) < 0.001) propsAnim = propsOpen ? 1.0 : 0.0;
        if(propsAnim > 0.001){
            const float e = static_cast<float>(1.0 - std::pow(1.0 - propsAnim, 3.0));

            // 1. 後ろを暗くする（ここを押したら閉じる）
            ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(static_cast<float>(SCREEN_W), static_cast<float>(SCREEN_H)), ImGuiCond_Always);
            ImGui::SetNextWindowBgAlpha(0.55f * e);
            if(propsJustOpened) ImGui::SetNextWindowFocus();
            ImGui::Begin("##propsdim", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);   // 押しても本体より手前に来ない
            if(propsOpen && ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) propsOpen = false;
            ImGui::End();

            // 2. 本体：画面の真ん中。下から 40px 上がりながら出る
            const SDL_Rect pr = {(SCREEN_W - editorui::PROPS_W) / 2,
                                 (SCREEN_H - editorui::PROPS_H) / 2 + static_cast<int>((1.0f - e) * 40.0f),
                                 editorui::PROPS_W, editorui::PROPS_H};
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, e);
            if(propsJustOpened) ImGui::SetNextWindowFocus();   // 開いたときに、暗い幕より手前に置く
            editorui::beginPanel("##props", "CHART PROPERTIES", pr);
            propsJustOpened = false;
            {
                // ----- 分類のタブ -----
                static constexpr const char* PROPS_CATEGORY_NAMES[] = {"SPEED", "BPM", "PREVIEW", "情報", "FILE"};
                constexpr int PROPS_CATEGORY_COUNT = 5;
                const float tabGap = 10.0f;
                const float tabW = (ImGui::GetContentRegionAvail().x - tabGap * (PROPS_CATEGORY_COUNT - 1)) / PROPS_CATEGORY_COUNT;
                const float tabH = 40.0f;
                for(int c = 0; c < PROPS_CATEGORY_COUNT; c++){
                    if(c > 0) ImGui::SameLine(0.0f, tabGap);
                    ImGui::PushID(c + 700000);
                    if(ImGui::InvisibleButton("##ptab", ImVec2(tabW, tabH))) propsCategory = c;
                    const bool active = (c == propsCategory);
                    const bool hov = ImGui::IsItemHovered();
                    const ImVec2 t0 = ImGui::GetItemRectMin();
                    const ImVec2 t1 = ImGui::GetItemRectMax();
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    dl->AddRectFilled(t0, t1, active ? IM_COL32(0, 200, 255, 230) : hov ? IM_COL32(45, 45, 80, 220) : IM_COL32(30, 30, 50, 170));
                    dl->AddRect(t0, t1, active ? IM_COL32(0, 255, 255, 255) : IM_COL32(110, 110, 150, 255), 0.0f, 0, active ? 2.0f : 1.0f);
                    const ImVec2 ts = ImGui::CalcTextSize(PROPS_CATEGORY_NAMES[c]);
                    dl->AddText(ImVec2((t0.x + t1.x - ts.x) * 0.5f, (t0.y + t1.y - ts.y) * 0.5f),
                                active ? IM_COL32(15, 15, 25, 255) : IM_COL32(200, 200, 220, 255), PROPS_CATEGORY_NAMES[c]);
                    ImGui::PopID();
                }
                ImGui::Spacing();

                // ----- 中身（下に「閉じる」の分だけ空けて、はみ出したらスクロール） -----
                ImGui::BeginChild("##propsbody", ImVec2(0.0f, -46.0f), false);
                if(propsCategory == 0){
                    // ===== SPEED：速度イベント（A_SPEED・B_SPEED） =====
                    if(ImGui::Button("A_SPEED を追加##speed")){
                        EditorSpeedEvent ev;
                        ev.time = scrollTimeMs;
                        currentDiff().speedEvents.push_back(ev);
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("B_SPEED を追加##speed")){
                        EditorSpeedEvent ev;
                        ev.time = scrollTimeMs;
                        ev.target = 0.0;   // B は「止める」を最初の値に
                        ev.isB = true;
                        currentDiff().speedEvents.push_back(ev);
                    }

                    int removeIndex = -1;
                    for(size_t idx = 0; idx < currentDiff().speedEvents.size(); idx++){
                        ImGui::PushID(static_cast<int>(idx));
                        auto& ev = currentDiff().speedEvents[idx];

                        {
                            const SDL_Color c = speedEventColor(ev.isB);
                            ImGui::TextColored(ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f), "#%zu  %s", idx, speedEventName(ev.isB));
                        }
                        ImGui::InputInt("時刻(ms)##speed", &ev.time);
                        ImGui::InputDouble("目標の速度##speed", &ev.target, 0.1, 1.0, "%.2f");

                        {
                            editorui::EasePreview pv;   // EASING のウィンドウのプレビュー：このイベント
                            pv.notes = &currentDiff().notes;
                            pv.events = &currentDiff().speedEvents;
                            pv.selfIndex = static_cast<int>(idx);
                            pv.self = ev;
                            editorui::easingPicker("イージング##speed", ev.easing, ev.curve, &pv);   // クリックで EASING のウィンドウ
                        }

                        ImGui::InputInt("変化にかける時間(ms)##speed", &ev.duration);

                        if(ImGui::Button("削除##speed")){
                            removeIndex = static_cast<int>(idx);
                        }

                        ImGui::Separator();
                        ImGui::PopID();
                    }
                    if(removeIndex >= 0){
                        currentDiff().speedEvents.erase(currentDiff().speedEvents.begin() + removeIndex);
                    }
                }
                else if(propsCategory == 1){
                    // ===== BPM：BPM 変化イベント =====
                    ImGui::Checkbox("BPM を変えたらノーツも追従", &moveNotesOnBpmChange);
                    ImGui::TextDisabled("入力を確定（Enter / 欄の外をクリック）したときに動きます");

                    if(ImGui::Button("追加##bpm")){
                        EditorBpmEvent b;
                        b.time = scrollTimeMs;
                        b.bpm = getCurrentBpm(scrollTimeMs);                        // 今の位置の BPM と拍子を初期値に
                        timeSigAt(currentDiff(), scrollTimeMs, b.sigNum, b.sigDen);
                        currentDiff().bpmEvents.push_back(b);
                    }

                    int removeBpmIndex = -1;
                    for(size_t idx = 0; idx < currentDiff().bpmEvents.size(); idx++){
                        ImGui::PushID(static_cast<int>(idx) + 100000);
                        auto& b = currentDiff().bpmEvents[idx];

                        ImGui::Text("#%zu", idx);
                        ImGui::InputInt("時刻(ms)##bpm", &b.time);
                        ImGui::InputDouble("BPM##bpm", &b.bpm, 1.0, 10.0, "%.3f");
                        if(b.bpm <= 0.0) b.bpm = 1.0;
                        timeSigInput("sig##bpm", b.sigNum, b.sigDen);
                        if(ImGui::Button("削除##bpm")){
                            removeBpmIndex = static_cast<int>(idx);
                        }

                        ImGui::Separator();
                        ImGui::PopID();
                    }
                    if(removeBpmIndex >= 0){
                        currentDiff().bpmEvents.erase(currentDiff().bpmEvents.begin() + removeBpmIndex);
                    }
                }
                else if(propsCategory == 2){
                    // ===== PREVIEW：選曲画面の試聴を始める位置 =====
                    ImGui::TextColored(ImVec4(0.0f, 0.86f, 1.0f, 1.0f), "選曲画面の試聴");
                    ImGui::TextDisabled("曲ファイルのこの位置から、フェードしながらくり返し流します（譜面ファイルの \"previewStart\"）");
                    ImGui::Separator();
                    ImGui::PushItemWidth(240.0f);
                    ImGui::InputDouble("開始位置（曲ファイル上の ms）##preview", &meta.previewStartMs, 100.0, 1000.0, "%.0f");
                    if(meta.previewStartMs < 0.0) meta.previewStartMs = 0.0;
                    ImGui::PopItemWidth();

                    // 曲ファイル上の位置 = 譜面の時刻 + オフセット（seekMusicIfNeeded と同じ関係）
                    const double nowAudioMs = std::max(0.0, scrollTimeMs + meta.offsetMs);
                    ImGui::Text("今の判定ラインの位置：譜面 %d ms ／ 曲ファイル %.0f ms", scrollTimeMs, nowAudioMs);
                    if(ImGui::Button("今の位置を試聴の開始にする##preview", ImVec2(320.0f, 0.0f))){
                        meta.previewStartMs = std::round(nowAudioMs);
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("試聴の開始位置へ移動##preview", ImVec2(260.0f, 0.0f))){
                        scrollTimeMs = std::max<int32_t>(0, static_cast<int32_t>(std::lround(meta.previewStartMs - meta.offsetMs)));
                        if(bgm) seekMusicIfNeeded(scrollTimeMs);
                    }
                    ImGui::TextDisabled("保存すると譜面ファイルに書き込まれ、選曲画面の試聴に使われます");
                }
                else if(propsCategory == 3){
                    // ===== 情報：ジャンル（曲ごと。何個でも選べる） =====
                    //   SongGenre.h の一覧を箱にして横に並べる。押すたびに付ける／外すが切り替わる（何個でも）
                    //   付いている箱は、そのジャンルの色で塗って ✓ を付ける。保存すると譜面の "genres" に入る
                    {
                        ImGui::TextColored(ImVec4(0.0f, 0.86f, 1.0f, 1.0f), "ジャンル");
                        ImGui::SameLine();
                        ImGui::TextDisabled("（曲ごと・何個でも選べる。押すたびに付ける／外す）");
                        ImDrawList* gdl = ImGui::GetWindowDrawList();
                        const ImVec2 boxSize(150.0f, 46.0f);
                        for(int gi = 0; gi < SONG_GENRE_COUNT; gi++){
                            const SongGenreInfo& gInfo = SONG_GENRES[gi];
                            auto it = std::find(meta.genres.begin(), meta.genres.end(), gInfo.name);
                            const bool on = (it != meta.genres.end());
                            ImGui::PushID(gi + 700000);
                            if(gi > 0) ImGui::SameLine(0.0f, 10.0f);
                            if(ImGui::InvisibleButton("##genre", boxSize)){
                                if(on) meta.genres.erase(it);
                                else   meta.genres.push_back(gInfo.name);
                                meta.genres = normalizeSongGenres(meta.genres);
                            }
                            const bool hov = ImGui::IsItemHovered();
                            const ImVec2 b0 = ImGui::GetItemRectMin(), b1 = ImGui::GetItemRectMax();
                            const SDL_Color c = gInfo.color;
                            if(on)       gdl->AddRectFilled(b0, b1, IM_COL32(c.r, c.g, c.b, 70), 4.0f);
                            else if(hov) gdl->AddRectFilled(b0, b1, IM_COL32(45, 45, 80, 200), 4.0f);
                            gdl->AddRect(b0, b1, on ? IM_COL32(c.r, c.g, c.b, 255) : IM_COL32(110, 110, 150, 255), 4.0f, 0, on ? 3.0f : 1.0f);
                            // チェックの小さな箱（左）と名前
                            const ImVec2 k0(b0.x + 10.0f, (b0.y + b1.y) * 0.5f - 9.0f), k1(k0.x + 18.0f, k0.y + 18.0f);
                            gdl->AddRect(k0, k1, on ? IM_COL32(c.r, c.g, c.b, 255) : IM_COL32(150, 150, 180, 255), 3.0f, 0, 2.0f);
                            if(on){
                                gdl->AddLine(ImVec2(k0.x + 4.0f, k0.y + 9.0f), ImVec2(k0.x + 8.0f, k0.y + 13.0f), IM_COL32(255, 255, 255, 255), 2.5f);
                                gdl->AddLine(ImVec2(k0.x + 8.0f, k0.y + 13.0f), ImVec2(k0.x + 14.0f, k0.y + 5.0f), IM_COL32(255, 255, 255, 255), 2.5f);
                            }
                            const ImVec2 ts = ImGui::CalcTextSize(gInfo.name);
                            gdl->AddText(ImVec2(k1.x + 10.0f, (b0.y + b1.y) * 0.5f - ts.y * 0.5f),
                                         on ? IM_COL32(255, 255, 255, 255) : IM_COL32(190, 190, 210, 255), gInfo.name);
                            ImGui::PopID();
                        }
                        // 一覧にない名前（手で書いたものなど）が付いていれば、消さずに出しておく
                        for(const auto& g : meta.genres){
                            if(songGenreIndex(g) >= 0) continue;
                            ImGui::TextDisabled("一覧にないジャンル：%s", g.c_str());
                            ImGui::SameLine();
                            ImGui::PushID(g.c_str());
                            if(ImGui::SmallButton("外す")){
                                meta.genres.erase(std::find(meta.genres.begin(), meta.genres.end(), g));
                                ImGui::PopID();
                                break;
                            }
                            ImGui::PopID();
                        }
                        ImGui::Spacing();
                        ImGui::Separator();
                        ImGui::Spacing();
                    }

                    // ===== 情報：SHOP での値段（曲ごと。譜面の "price"）=====
                    //   チェックを外すと決めない（shop.json の "songPrices"・"songPrice" の値段になる）
                    {
                        ImGui::TextColored(ImVec4(0.0f, 0.86f, 1.0f, 1.0f), "SHOP の値段");
                        ImGui::SameLine();
                        ImGui::TextDisabled("（この曲を 1 曲だけ買うときの Cube。ALL BUY はジャンルの曲の合計になる）");
                        bool setPrice = meta.price >= 0;
                        if(ImGui::Checkbox("値段を決める##price", &setPrice)) meta.price = setPrice ? 100 : -1;
                        if(setPrice){
                            ImGui::SameLine();
                            ImGui::PushItemWidth(200.0f);
                            int p = static_cast<int>(std::min<long long>(meta.price, 1000000000LL));
                            if(ImGui::InputInt("Cube##price", &p, 10, 100)) meta.price = std::max(0, p);
                            ImGui::PopItemWidth();
                            if(meta.price == 0){
                                ImGui::SameLine();
                                ImGui::TextDisabled("（0 = 無料。買わなくても遊べる）");
                            }
                        }
                        else{
                            ImGui::SameLine();
                            ImGui::TextDisabled("決めていない：shop.json の値段");
                        }
                        ImGui::Spacing();
                        ImGui::Separator();
                        ImGui::Spacing();
                    }

                    // ===== 情報：コンボ数・ノーツの数（編集中の難易度） =====
                    //   コンボ数はプレイ画面と同じ数え方：
                    //     ・単発（通常・ドラッグ・レーン）：1
                    //     ・ロング（ドラッグロングも）：始点 1 ＋ 中継点 ＋ 終点 1
                    //       中継点は loadScore.h の buildLongTicks と同じ計算（16 分のグリッド、始点・終点から半マス以内は使わない）
                    const TempoMap tm = currentTempoMap();
                    int cNormal = 0, cDrag = 0, cLane = 0, cLong = 0, cDragLong = 0;
                    long combo = 0;
                    for(const auto& n : currentDiff().notes){
                        if(n.isLong()){
                            if(n.noteTypeInt == 3) cDragLong++; else cLong++;
                            const double grid = 1.0 / 4.0;   // LONG_TICKS_PER_BEAT = 4（16 分）
                            const double startK = tempoBeatAt(tm, static_cast<double>(n.time)) / grid;
                            const double endK   = tempoBeatAt(tm, static_cast<double>(n.time) + n.duration) / grid;
                            long ticks = 0;
                            for(long k = static_cast<long>(std::floor(startK + 0.5)) + 1; k < endK - 0.5 && ticks < 100000; k++) ticks++;
                            combo += 2 + ticks;
                        }
                        else{
                            if(n.noteTypeInt == 3)      cDrag++;
                            else if(n.noteTypeInt == 4) cLane++;
                            else                        cNormal++;
                            combo += 1;
                        }
                    }
                    ImGui::TextColored(ImVec4(0.0f, 0.86f, 1.0f, 1.0f), "%s（Lv.%s）", currentDiff().name.c_str(), currentDiff().level.c_str());
                    ImGui::TextDisabled("ロングは 始点 ＋ 中継点（16 分ごと） ＋ 終点 で数えます");
                    ImGui::Spacing();

                    // ----- リザルト画面の SCORE ウィンドウと同じ並び -----
                    //   一番上に大きく「MAX COMBO」、区切り線、種類ごとの数（左：名前を色付き、右：数）、細い区切り、合計
                    //   ImGui の部品は使わず、場所を取って（Dummy）その中に自分で描く
                    {
                        ImFont* fBig = infoFontBig ? infoFontBig : ImGui::GetFont();
                        ImFont* fRow = infoFontRow ? infoFontRow : ImGui::GetFont();
                        const float bigSize = 56.0f, rowSize = 36.0f;
                        const float rowStep = 54.0f;   // 1行の高さ（リザルトは 32px の文字で 48px）

                        struct Row{ const char* label; int value; ImU32 color; };
                        const Row rows[] = {
                            {"単発",           cNormal,   IM_COL32(255, 255, 255, 255)},
                            {"ドラッグ",       cDrag,     IM_COL32(250, 250, 150, 255)},
                            {"レーン",         cLane,     IM_COL32(255,  80,  80, 255)},
                            {"ロング",         cLong,     IM_COL32(200, 200, 225, 255)},
                            {"ドラッグロング", cDragLong, IM_COL32(220, 220, 120, 255)},
                        };
                        constexpr int ROW_COUNT = 5;

                        const float w = std::min(720.0f, ImGui::GetContentRegionAvail().x);
                        const float h = 40.0f + 70.0f + 30.0f + rowStep * ROW_COUNT + 24.0f + rowStep + 30.0f;
                        const ImVec2 p0 = ImGui::GetCursorScreenPos();
                        ImGui::Dummy(ImVec2(w, h));
                        const ImVec2 p1(p0.x + w, p0.y + h);
                        ImDrawList* dl = ImGui::GetWindowDrawList();

                        // ウィンドウ（リザルトと同じ：半透明の塗り＋シアン 3px の枠）
                        dl->AddRectFilled(p0, p1, IM_COL32(10, 10, 20, 190));
                        dl->AddRect(ImVec2(p0.x + 1.5f, p0.y + 1.5f), ImVec2(p1.x - 1.5f, p1.y - 1.5f), editorui::COL_ACCENT, 0.0f, 0, 3.0f);

                        const float left = p0.x + 40.0f, right = p1.x - 40.0f;
                        // y は文字の縦の中心で考えて、描くときに文字の高さの半分だけ上にずらす
                        auto textL = [&](ImFont* f, float size, float cy, ImU32 col, const char* t){
                            dl->AddText(f, size, ImVec2(left, cy - size * 0.5f), col, t);
                        };
                        auto textR = [&](ImFont* f, float size, float cy, ImU32 col, const char* t){
                            const ImVec2 ts = f->CalcTextSizeA(size, FLT_MAX, 0.0f, t);
                            dl->AddText(f, size, ImVec2(right - ts.x, cy - size * 0.5f), col, t);
                        };
                        const ImU32 gray = IM_COL32(150, 150, 170, 255);
                        const ImU32 white = IM_COL32(255, 255, 255, 255);
                        char buf[32];

                        // 1. MAX COMBO（大きく）
                        float y = p0.y + 40.0f + 35.0f;
                        textL(fRow, rowSize, y, gray, "MAX COMBO");
                        std::snprintf(buf, sizeof(buf), "%ld", combo);
                        textR(fBig, bigSize, y, white, buf);

                        // 2. 区切り線
                        y += 50.0f;
                        dl->AddRectFilled(ImVec2(left, y), ImVec2(right, y + 2.0f), IM_COL32(110, 110, 150, 255));

                        // 3. 種類ごとの数
                        y += 30.0f + rowStep * 0.5f;
                        for(int i = 0; i < ROW_COUNT; i++){
                            textL(fRow, rowSize, y, rows[i].color, rows[i].label);
                            std::snprintf(buf, sizeof(buf), "%d", rows[i].value);
                            textR(fRow, rowSize, y, white, buf);
                            y += rowStep;
                        }

                        // 4. 細い区切り ＋ 合計
                        const float sepY = y - rowStep * 0.5f + 6.0f;
                        dl->AddRectFilled(ImVec2(left, sepY), ImVec2(right, sepY + 1.0f), IM_COL32(70, 70, 90, 255));
                        y += 24.0f;
                        textL(fRow, rowSize, y, gray, "合計");
                        std::snprintf(buf, sizeof(buf), "%zu", currentDiff().notes.size());
                        textR(fRow, rowSize, y, white, buf);
                    }

                    ImGui::Spacing();
                    {
                        const auto& sev = currentDiff().speedEvents;
                        const size_t bCount = static_cast<size_t>(std::count_if(sev.begin(), sev.end(), [](const EditorSpeedEvent& s){ return s.isB; }));
                        ImGui::TextDisabled("A_SPEED %zu 個 ／ B_SPEED %zu 個 ／ BPM イベント %zu 個",
                                            sev.size() - bCount, bCount, currentDiff().bpmEvents.size());
                    }
                }
                else{
                    // ===== FILE：曲・作曲者・オフセット・保存／読込・BPM 解析 =====
                    // 曲ファイル名：欄をクリックすると、sounds フォルダの曲の一覧が開く（そこから選ぶ）
                    ImGui::InputText("曲ファイル名##file", bgmBuf, sizeof(bgmBuf), ImGuiInputTextFlags_ReadOnly);
                    if(ImGui::IsItemClicked()){
                        // 一覧を作り直す：エディタは bin_w_static の中で動くので、まず sounds/、なければ bin_w_static/sounds/
                        bgmPickFiles.clear();
                        bgmPickFolder.clear();
                        for(const char* dir : {"sounds", "bin_w_static/sounds"}){
                            std::error_code ec;
                            if(!std::filesystem::is_directory(toUtf8Path(dir), ec)) continue;
                            bgmPickFolder = dir;
                            for(const auto& ent : std::filesystem::directory_iterator(toUtf8Path(dir), ec)){
                                if(!ent.is_regular_file(ec)) continue;
                                std::string ext = ent.path().extension().string();
                                std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch){ return static_cast<char>(std::tolower(ch)); });
                                if(ext != ".mp3" && ext != ".ogg" && ext != ".wav" && ext != ".flac" && ext != ".opus") continue;
                                const std::u8string u8 = ent.path().filename().u8string();
                                bgmPickFiles.emplace_back(reinterpret_cast<const char*>(u8.data()), u8.size());
                            }
                            break;
                        }
                        std::sort(bgmPickFiles.begin(), bgmPickFiles.end());
                        bgmPickFilter[0] = '\0';
                        bgmPickFocus = true;
                        ImGui::OpenPopup("##bgmpick");
                    }
                    ImGui::TextDisabled("欄をクリックで sounds フォルダの曲から選ぶ");

                    // ----- 曲の一覧 -----
                    //   上の欄に文字を打つと、名前にその文字が入っている曲だけに絞る
                    //   クリックで選ぶ（今の曲は水色）。選ぶと、エディタで鳴らす曲も入れ替える
                    ImGui::SetNextWindowSize(ImVec2(520.0f, 0.0f), ImGuiCond_Always);
                    if(ImGui::BeginPopup("##bgmpick")){
                        ImGui::TextColored(ImVec4(0.0f, 0.86f, 1.0f, 1.0f), "曲を選ぶ   %s/",
                                           bgmPickFolder.empty() ? "sounds（見つからない）" : bgmPickFolder.c_str());
                        ImGui::Separator();
                        if(bgmPickFocus){ ImGui::SetKeyboardFocusHere(); bgmPickFocus = false; }
                        ImGui::SetNextItemWidth(-1.0f);
                        ImGui::InputTextWithHint("##bgmfilter", "名前で絞り込む", bgmPickFilter, sizeof(bgmPickFilter));
                        ImGui::BeginChild("##bgmlist", ImVec2(0.0f, 420.0f), true);
                        if(bgmPickFiles.empty()){
                            ImGui::TextDisabled("曲のファイル（mp3 / ogg / wav / flac / opus）がありません");
                        }
                        std::string filter = bgmPickFilter;
                        std::transform(filter.begin(), filter.end(), filter.begin(), [](unsigned char ch){ return static_cast<char>(std::tolower(ch)); });
                        for(const auto& name : bgmPickFiles){
                            if(!filter.empty()){
                                std::string low = name;
                                std::transform(low.begin(), low.end(), low.begin(), [](unsigned char ch){ return static_cast<char>(std::tolower(ch)); });
                                if(low.find(filter) == std::string::npos) continue;
                            }
                            const bool cur = (name == meta.bgm);
                            if(cur) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 1.0f, 1.0f, 1.0f));
                            if(ImGui::Selectable(name.c_str(), cur)){
                                if(name != meta.bgm){
                                    // 鳴らしている曲を止めて捨てる（次に再生したときに新しい曲を読む）
                                    if(bgm){
                                        Mix_HaltMusic();
                                        Mix_FreeMusic(bgm);
                                        bgm = nullptr;
                                    }
                                    isPlaying = false;
                                    musicNeedsStart = true;
                                    snprintf(bgmBuf, sizeof(bgmBuf), "%s", name.c_str());
                                }
                                ImGui::CloseCurrentPopup();
                            }
                            if(cur){
                                ImGui::PopStyleColor();
                                if(ImGui::IsWindowAppearing()) ImGui::SetScrollHereY(0.5f);   // 開いたとき、今の曲が見える所まで送る
                            }
                        }
                        ImGui::EndChild();
                        ImGui::TextDisabled("クリックで選ぶ / Esc で閉じる");
                        ImGui::EndPopup();
                    }
                    meta.bgm = bgmBuf;

                    ImGui::InputText("作曲者##file", composerBuf, sizeof(composerBuf));
                    meta.composer = composerBuf;

                    ImGui::InputDouble("オフセット(ms)##file", &meta.offsetMs, 1.0, 10.0, "%.1f");
                    ImGui::TextDisabled("- : 遅く  + : 早く");

                    ImGui::Separator();
                    ImGui::InputText("保存先##file", savePathBuf, sizeof(savePathBuf));

                    if(ImGui::Button("保存##file")){
                        saveToastOk = saveChart(savePathBuf, meta, difficulties);
                        if(saveToastOk) savedChartText = buildChartText(meta, difficulties);
                        saveToastTicks = SDL_GetTicks();
                    }
                    ImGui::SameLine();
                    if(ImGui::Button("読込##file")){
                        loadChartForEdit(savePathBuf, meta, difficulties);
                        savedChartPending = true;   // 読み直した中身を「保存してある状態」にする
                        if(difficulties.empty()) difficulties.push_back(EditorDifficulty{});
                        currentDiffIndex = 0;
                        syncMetaBuffers();
                        syncDifficultyBuffers();
                        selectedNoteIndex = -1;
                        dragMode = DragMode::None;
                        dragNoteIndex = -1;
                    }

                    // ----- Music Settings：オフセット → 曲全体の BPM → 途中の BPM 変化 を自動で設定（拍子は変えない） -----
                    ImGui::Separator();
                    ImGui::TextColored(ImVec4(0.0f, 0.86f, 1.0f, 1.0f), "MUSIC SETTINGS");
                    if(ImGui::Button("Music Settings（オフセットと BPM を自動設定）", ImVec2(-1.0f, 0.0f))){
                        if(meta.bgm.empty()){
                            musicResult = MusicAnalysis{};
                            musicResult.error = "曲ファイル名が空です";
                        }
                        else{
                            musicResult = analyzeMusic("sounds/" + meta.bgm);
                            if(musicResult.ok){
                                applyMusicAnalysis(musicResult, meta, difficulties);
                                selectedNoteIndex = -1;
                                dragMode = DragMode::None;
                                dragNoteIndex = -1;
                            }
                        }
                        hasMusicResult = true;
                    }
                    ImGui::TextDisabled("曲全体を解析します（数秒止まります）");
                    ImGui::TextDisabled("すべての難易度に反映され、元に戻せません");

                    if(hasMusicResult){
                        if(!musicResult.ok){
                            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", musicResult.error.c_str());
                        }
                        else{
                            ImGui::Text("オフセット: %.1f ms", meta.offsetMs);
                            ImGui::Text("BPM: %.3f（拍のはっきりさ %.0f%%）", currentDiff().bpm, musicResult.clarity * 100.0);
                            ImGui::TextDisabled("拍子は変えていません（今: %d/%d）", currentDiff().sigNum, currentDiff().sigDen);
                            ImGui::TextDisabled("拍の間の音の型: %s", musicResult.pattern.c_str());
                            if(currentDiff().bpmEvents.empty()){
                                ImGui::Text("BPM の変化: なし");
                            }
                            else{
                                ImGui::Text("BPM の変化: %zu か所", currentDiff().bpmEvents.size());
                                for(const auto& b : currentDiff().bpmEvents){
                                    ImGui::Text("  %7d ms : %.3f BPM  %d/%d", b.time, b.bpm, b.sigNum, b.sigDen);
                                }
                            }

                            // 倍テン・半テンの直し：ノーツの位置（ms）は変えずに、BPM の数え方だけ変える
                            if(ImGui::SmallButton("BPM をすべて x2##music")) scaleAllBpm(2.0, difficulties);
                            ImGui::SameLine();
                            if(ImGui::SmallButton("BPM をすべて /2##music")) scaleAllBpm(0.5, difficulties);
                        }
                    }

                    ImGui::Separator();
                    if(ImGui::Button("BPM を解析")){
                        if(meta.bgm.empty()){
                            bpmResult = BpmAnalysisResult{};
                            bpmResult.error = "BGM File Name is empty";
                        }
                        else{
                            bpmResult = detectBpmFromFile("sounds/" + meta.bgm);
                        }
                        hasBpmResult = true;
                    }
                    ImGui::SameLine();
                    ImGui::TextDisabled("（1秒ほど止まります）");

                    if(hasBpmResult){
                        if(!bpmResult.ok){
                            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", bpmResult.error.c_str());
                        }
                        else{
                            ImGui::Text("推定: %.2f BPM（確からしさ %.0f%%）", bpmResult.bpm, bpmResult.confidence * 100.0);
                            ImGui::Text("拍の位置: 約 %.0f ms", bpmResult.beatPhaseMs);

                            char lbl[3][48];
                            snprintf(lbl[0], sizeof(lbl[0]), "%.2f", bpmResult.bpm);
                            snprintf(lbl[1], sizeof(lbl[1]), "x2 = %.2f", bpmResult.bpm * 2.0);
                            snprintf(lbl[2], sizeof(lbl[2]), "/2 = %.2f", bpmResult.bpm / 2.0);

                            if(ImGui::Button(lbl[0])) currentDiff().bpm = bpmResult.bpm;
                            ImGui::SameLine();
                            if(ImGui::Button(lbl[1])) currentDiff().bpm = bpmResult.bpm * 2.0;
                            ImGui::SameLine();
                            if(ImGui::Button(lbl[2])) currentDiff().bpm = bpmResult.bpm / 2.0;
                            ImGui::TextDisabled("編集中の難易度に反映されます");
                        }
                    }

                    ImGui::Separator();
                    if(ImGui::Button("BPM の変化を解析")){
                        if(meta.bgm.empty()){
                            tempoMap = TempoMapResult{};
                            tempoMap.error = "BGM File Name is empty";
                        }
                        else{
                            tempoMap = detectTempoMapFromFile("sounds/" + meta.bgm);
                        }
                        hasTempoMap = true;
                    }
                    ImGui::SameLine();
                    ImGui::TextDisabled("（1秒ほど止まります）");

                    if(hasTempoMap){
                        if(!tempoMap.ok){
                            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", tempoMap.error.c_str());
                        }
                        else{
                            ImGui::Text("%zu 区間を検出:", tempoMap.segments.size());
                            for(size_t i = 0; i < tempoMap.segments.size(); i++){
                                ImGui::PushID(static_cast<int>(i) + 400000);
                                auto& sg = tempoMap.segments[i];
                                ImGui::Text("%7.0f ms : %.2f BPM", sg.startMs, sg.bpm);
                                ImGui::SameLine();
                                if(ImGui::SmallButton("x2")) sg.bpm *= 2.0;
                                ImGui::SameLine();
                                if(ImGui::SmallButton("/2")) sg.bpm /= 2.0;
                                ImGui::PopID();
                            }
                            if(ImGui::SmallButton("すべて x2##tempo")){
                                for(auto& sg : tempoMap.segments) sg.bpm *= 2.0;
                            }
                            ImGui::SameLine();
                            if(ImGui::SmallButton("すべて /2##tempo")){
                                for(auto& sg : tempoMap.segments) sg.bpm /= 2.0;
                            }

                            ImGui::Checkbox("今の BPM イベントを置き換える", &replaceBpmEvents);
                            if(ImGui::Button("編集中の難易度に反映")){
                                EditorDifficulty& d = currentDiff();
                                if(replaceBpmEvents) d.bpmEvents.clear();

                                d.bpm = tempoMap.segments[0].bpm;
                                for(size_t i = 1; i < tempoMap.segments.size(); i++){
                                    EditorBpmEvent b;
                                    // 音源上の位置 → 譜面上の時刻(音声位置 = 譜面時刻 + Offset の関係に合わせる)
                                    b.time = std::max(0, static_cast<int>(std::lround(tempoMap.segments[i].startMs - meta.offsetMs)));
                                    b.bpm = tempoMap.segments[i].bpm;
                                    d.bpmEvents.push_back(b);
                                }
                                std::sort(d.bpmEvents.begin(), d.bpmEvents.end(),
                                    [](const EditorBpmEvent& a, const EditorBpmEvent& b){ return a.time < b.time; });
                            }
                            ImGui::TextDisabled("元に戻せません。残したいときは「置き換える」を外してください");
                        }
                    }
                }
                ImGui::EndChild();

                ImGui::Separator();
                ImGui::TextDisabled("Esc・歯車・外側のクリックでも閉じます");
                ImGui::SameLine(ImGui::GetWindowWidth() - 150.0f);
                if(ImGui::Button("閉じる##props", ImVec2(120.0f, 0.0f))) propsOpen = false;
            }
            ImGui::End();
            ImGui::PopStyleVar();
        }

        {
            EditorDifficulty& d = currentDiff();
            const TempoMap nowMap = currentTempoMap();

            if(!d.tempoAligned){
                d.alignedMap = nowMap;
                d.tempoAligned = true;
            }
            else if(!tempoEqual(d.alignedMap, nowMap)){
                const bool stillEditing = ImGui::IsAnyItemActive() || dragMode != DragMode::None;
                if(!stillEditing){
                    if(moveNotesOnBpmChange){
                        // 1. BPM イベント自身を、拍の位置を保ったまま動かし、変えたあとのテンポ表を作る
                        //    （値を変えた・追加した・時刻を直接変えた、のどの場合も同じ計算でよい）
                        const TempoMap newMap = realignBpmEvents(d.alignedMap, d.bpm, d.bpmEvents);

                        // 2. ノーツ：変える前の拍の位置 → 変えたあとのテンポ表での時刻
                        for(auto& n : d.notes){
                            const int32_t newStart = remapTime(d.alignedMap, newMap, n.time);
                            if(n.duration > 0){
                                const int32_t newEnd = remapTime(d.alignedMap, newMap, n.time + n.duration);
                                n.duration = std::max<int32_t>(1, newEnd - newStart);
                            }
                            n.time = newStart;
                        }

                        // 3. SPEED イベントも同じように拍の位置を保って動かす
                        for(auto& sev : d.speedEvents){
                            sev.time = remapTime(d.alignedMap, newMap, sev.time);
                        }
                        // 4. false ノーツも同じように（出現・消滅・見た目の変更の時刻）
                        for(auto& f : d.falseNotes){
                            f.start = remapTime(d.alignedMap, newMap, f.start);
                            f.end   = std::max(f.start + 1, remapTime(d.alignedMap, newMap, f.end));
                            for(auto& c : f.changes) c.time = remapTime(d.alignedMap, newMap, c.time);
                        }
                    }

                    // 実際に書き換えた後の現在のデータから作り直す。
                    // これを怠ると、次のフレームで「まだズレている」と誤検出され、意図せず再度動いてしまう。
                    d.alignedMap = currentTempoMap();
                }
            }
            else{
                d.alignedMap = nowMap;
            }
        }

        // =================================================================
        //  タイムライン（中央のレーン）の描画
        // =================================================================
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 15, 15, 25, 255);   // 選曲画面と同じ背景色
        SDL_RenderClear(renderer);

        for(int i = 0; i < 6; i++){
            SDL_Rect laneRect = {laneX[i], 0, laneWidth, SCREEN_H};
            if(i % 2 == 0) SDL_SetRenderDrawColor(renderer, 0, 0, 5, 255);       // プレイ画面と同じレーン色
            else SDL_SetRenderDrawColor(renderer, 25, 25, 35, 255);
            SDL_RenderFillRect(renderer, &laneRect);
        }
        // 幕（レーンが隠れている区間）は、レーンの背景のすぐ上・グリッド線の下に描く
        //   → 幕の上にも、グリッド線・拍の線・小節線・区切り線が見えるので、拍子が分かる
        // ----- レーンノーツで消えている区間を暗くする -----
        //   プレイ中は、レーンノーツ（type 4・ロングでないもの）を叩く／見逃すたびに、
        //   そのノーツが乗っているレーンの「表示 ⇔ 非表示」が切り替わる（noteJudge.h の toggleLaneActive）。
        //   そこで、レーンごとに切り替わる時刻を並べ、非表示になっている時間の範囲だけを暗く塗る。
        //   ノーツはこの後に描くので、消えた区間の上でもノーツの色と種類マークはそのまま見える。
        {
            std::vector<int32_t> toggles[6];
            for(const auto& n : currentDiff().notes){
                if(n.noteTypeInt != 4 || n.isLong()) continue;
                for(int l = n.lane; l < n.lane + n.width; l++){
                    if(l >= 0 && l < 6) toggles[l].push_back(n.time);
                }
            }

            // 時刻 → 画面の y（範囲外は画面の少し外に丸める。int のあふれ防止）
            auto timeToY = [&](double t) -> int {
                double y = judgeY - (t - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs;
                return static_cast<int>(std::clamp(y, -20.0, static_cast<double>(SCREEN_H + 20)));
            };

            // 閉じている区間の色：開いているレーン（0,0,5 / 25,25,35）より少し明るい灰色
            const SDL_Color CLOSED_LANE_COLOR = {55, 55, 62, 255};

            const int HATCH_STEP = 24;   // 斜線の間隔(px)
            // 斜線を譜面と一緒に流すためのずれ（スクロールしても斜線が止まって見えないように）
            const int hatchPhase = static_cast<int>(std::fmod((scrollTimeMs + scrollSubMs) * effectivePixelsPerMs, static_cast<double>(HATCH_STEP)));

            // 曲の始まりの状態：W(0) と O(5) のレーンは最初から閉じている（PlayScene の laneActive の初期値と同じ）
            const bool INITIAL_ACTIVE[6] = {false, true, true, true, true, false};

            for(int l = 0; l < 6; l++){
                auto& t = toggles[l];
                std::sort(t.begin(), t.end());

                // 非表示の区間 [開始, 終了) を作る。
                //   最初から閉じているレーンは「曲の始まり〜最初のレーンノーツ」も非表示。
                //   その後はレーンノーツごとに表示⇔非表示を入れ替える。
                std::vector<std::pair<double, double>> hidden;   // (開始時刻, 終了時刻)
                const double INF = 1.0e12;
                bool active = INITIAL_ACTIVE[l];
                double hiddenFrom = -INF;                       // 閉じている区間の開始（始まりから閉じているなら -∞）
                for(size_t k = 0; k < t.size(); k++){
                    if(!active) hidden.push_back({hiddenFrom, static_cast<double>(t[k])});   // ここで開く
                    active = !active;
                    if(!active) hiddenFrom = t[k];                                          // ここで閉じる
                }
                if(!active) hidden.push_back({hiddenFrom, INF});   // 最後まで閉じたまま

                for(const auto& seg : hidden){
                    const bool startsFromBeginning = (seg.first <= -INF);
                    const int yBottom = startsFromBeginning ? SCREEN_H + 20 : timeToY(seg.first);
                    const int yTop = (seg.second >= INF) ? -20 : timeToY(seg.second);
                    if(yBottom <= yTop) continue;   // 画面外 or 長さ0

                    SDL_Rect r = {laneX[l], yTop, laneWidth, yBottom - yTop};

                    // 少しだけ灰色に塗って、開いているレーン（ほぼ黒・濃紺）と見分けられるようにする
                    SDL_SetRenderDrawColor(renderer, CLOSED_LANE_COLOR.r, CLOSED_LANE_COLOR.g, CLOSED_LANE_COLOR.b, CLOSED_LANE_COLOR.a);
                    SDL_RenderFillRect(renderer, &r);

                    // 斜線：はみ出さないように、この区間の四角で切り抜いて描く
                    SDL_RenderSetClipRect(renderer, &r);
                    SDL_SetRenderDrawColor(renderer, 90, 90, 110, 60);   // グリッド線と見分けやすいよう薄めに
                    const int h = r.h;
                    for(int x0 = -h - HATCH_STEP + hatchPhase; x0 < r.w; x0 += HATCH_STEP){
                        SDL_RenderDrawLine(renderer, r.x + x0, r.y + r.h, r.x + x0 + h, r.y);
                    }
                    SDL_RenderSetClipRect(renderer, nullptr);

                    // 消え始めの位置に線を引いて、どこから消えるか分かるようにする（始まりから閉じている区間は引かない）
                    if(!startsFromBeginning && yBottom < SCREEN_H + 20){
                        SDL_SetRenderDrawColor(renderer, 255, 50, 50, 200);   // レーンノーツと同じ赤
                        SDL_Rect edge = {laneX[l], yBottom - 1, laneWidth, 2};
                        SDL_RenderFillRect(renderer, &edge);
                    }
                }
            }
        }

        for(int i = 0; i <= 6; i++){
            SDL_SetRenderDrawColor(renderer, 80, 80, 90, 255);
            int lx = startX + laneWidth * i;
            SDL_RenderDrawLine(renderer, lx, 0, lx, SCREEN_H);
        }

        // グリッド線・小節線
        //   どちらも区切り（曲の始まり・各 BPM イベント）ごとに、その先頭から数え直す
        {
            const TempoMap tm = currentTempoMap();
            const std::vector<SigSeg> segs = buildSigSegs(currentDiff(), tm);
            const double gb = 4.0 / gridDivisor;   // グリッド1マスの拍数

            const double viewStartTime = (scrollTimeMs + scrollSubMs) - (SCREEN_H - judgeY) / effectivePixelsPerMs;
            const double viewEndTime   = (scrollTimeMs + scrollSubMs) + judgeY / effectivePixelsPerMs;
            const double beat0 = tempoBeatAt(tm, viewStartTime);
            const double beat1 = tempoBeatAt(tm, viewEndTime);

            // ----- グリッド線（拍の線は明るく） -----
            long drawn = 0;
            for(size_t si = 0; si < segs.size(); si++){
                const SigSeg& sg = segs[si];
                const double segEnd = sigSegEnd(segs, si);
                if(segEnd <= beat0) continue;             // この区切りは画面より下（過去）
                if(si > 0 && sg.beat > beat1) break;      // ここから先は画面より上（未来）

                const double unit = 4.0 / sg.den;         // 拍子の 1 拍（4/4 なら 4 分、3/8 なら 8 分）
                long kFirst = static_cast<long>(std::floor((beat0 - sg.beat) / gb));
                if(si > 0) kFirst = std::max(0L, kFirst); // 曲の始まりより前（負の拍）は最初の区切りだけで描く
                const long kLast = static_cast<long>(std::ceil((std::min(beat1, segEnd) - sg.beat) / gb));

                for(long k = kFirst; k <= kLast; k++){
                    if(++drawn > 20000) break;            // 拡大しすぎたときの保険
                    const double beat = sg.beat + k * gb;
                    if(beat >= segEnd - 1.0e-9) break;    // 境目の線は次の区切りが引く

                    const double t = tempoTimeAt(tm, beat);
                    const int gy = judgeY - static_cast<int>((t - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);

                    const double r = (beat - sg.beat) / unit;   // 区切りの先頭から何拍目か
                    const bool isBeatLine = std::abs(r - std::round(r)) < 1.0e-6;
                    if(isBeatLine) SDL_SetRenderDrawColor(renderer, 120, 120, 140, 255);
                    else SDL_SetRenderDrawColor(renderer, 68, 68, 82, 255);   // 幕（灰色）の上でも見えるよう、少し明るく

                    SDL_RenderDrawLine(renderer, startX, gy, lanesRight, gy);
                }
            }

            // ----- 小節線（拍の線より明るく太く、左に小節番号） -----
            {
                ImFont* f = ImGui::GetFont();
                long measureNo = 1;   // その区切りの最初の小節の番号
                for(size_t si = 0; si < segs.size(); si++){
                    const SigSeg& sg = segs[si];
                    const double len = sg.num * 4.0 / sg.den;                    // 1 小節が 4 分音符いくつ分か
                    const bool last = (si + 1 == segs.size());
                    const double segEnd = last ? std::numeric_limits<double>::infinity() : segs[si + 1].beat;

                    // この区切りに入る小節の数（最後の区切りは終わりなし）
                    long count = last ? std::numeric_limits<long>::max()
                                      : static_cast<long>(std::ceil((segEnd - sg.beat) / len - 1.0e-6));
                    if(count < 1) count = 1;

                    const long kMin = std::max(0L, static_cast<long>(std::floor((beat0 - sg.beat) / len)));
                    const long kMax = std::min(count - 1, static_cast<long>(std::ceil((beat1 - sg.beat) / len)));
                    if(kMax - kMin <= 5000){
                        for(long k = kMin; k <= kMax; k++){
                            const double beat = sg.beat + k * len;
                            if(beat >= segEnd - 1.0e-9) break;
                            const double t = tempoTimeAt(tm, beat);
                            const int gy = judgeY - static_cast<int>((t - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);
                            if(gy < -30 || gy > SCREEN_H + 30) continue;

                            SDL_SetRenderDrawColor(renderer, 200, 200, 235, 255);
                            SDL_Rect bar = {startX, gy - 1, lanesRight - startX, 2};
                            SDL_RenderFillRect(renderer, &bar);

                            // 小節番号。区切りの最初の小節には拍子も書く
                            char label[32];
                            if(k == 0) std::snprintf(label, sizeof(label), "%ld  %d/%d", measureNo + k, sg.num, sg.den);
                            else       std::snprintf(label, sizeof(label), "%ld", measureNo + k);
                            ImGui::GetBackgroundDrawList()->AddText(f, 15.0f,
                                ImVec2(static_cast<float>(startX + 4), static_cast<float>(gy - 18)),
                                IM_COL32(170, 170, 205, 255), label);
                        }
                    }
                    if(!last) measureNo += count;
                }
            }
        }

        // イベントの線と帯（レーンの範囲だけに描く。文字は後で ImGui の背景に描く）
        ImDrawList* bgDraw = ImGui::GetBackgroundDrawList();   // パネルより奥に描く文字用

        // SPEED・BPM の文字はレーンの左の外に、右端をそろえて出す（パネルより奥 = 一番奥の層に描く）
        //   SPEED は線の上、BPM は線の下に出すので、同じ時刻にあっても重ならない
        //   SPEED の文字には枠を付け、クリックするとその SPEED イベントの編集ウィンドウが開く
        speedLabelHits.clear();
        const float labelRight = static_cast<float>(startX) - 10.0f;
        //   A_SPEED は黄色、B_SPEED は赤（形は同じ）。同じ時刻に A と B があるときは、B の枠を A の枠の左に並べる
        //   帯と線は、効くレーンの範囲だけに描く（全部のレーンなら今まで通り）
        auto speedLabelText = [](const EditorSpeedEvent& s, char* buf, size_t n){
            if(s.lane == 0 && s.width >= 6) snprintf(buf, n, "%s %.2fx", s.isB ? "B_SPD" : "A_SPD", s.target);
            else if(s.width == 1) snprintf(buf, n, "%s %.2fx  L%d", s.isB ? "B_SPD" : "A_SPD", s.target, s.lane + 1);
            else snprintf(buf, n, "%s %.2fx  L%d-%d", s.isB ? "B_SPD" : "A_SPD", s.target, s.lane + 1, s.lane + s.width);
        };
        for(size_t si = 0; si < currentDiff().speedEvents.size(); si++){
            const auto& s = currentDiff().speedEvents[si];
            const SDL_Color c = speedEventColor(s.isB);
            int ly = judgeY - static_cast<int>((s.time - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);
            int ey = judgeY - static_cast<int>((s.time + s.duration - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);
            const int spanL = laneX[std::clamp(s.lane, 0, 5)];
            const int spanR = laneX[std::clamp(s.lane + s.width - 1, 0, 5)] + laneWidth;

            // 適用時間を薄い色の帯で表現する(画面内に一部でも重なっていれば描画)
            if(!(ly < -20 && ey < -20) && !(ly > SCREEN_H + 20 && ey > SCREEN_H + 20)){
                int yTop = std::min(ly, ey);
                int yBottom = std::max(ly, ey);
                if(s.isB) SDL_SetRenderDrawColor(renderer, 255, 130, 130, 40);
                else      SDL_SetRenderDrawColor(renderer, 255, 240, 150, 40);
                SDL_Rect bandRect = {spanL, yTop, spanR - spanL, yBottom - yTop};
                SDL_RenderFillRect(renderer, &bandRect);

                // 終端にも薄い線を引き、Ctrl+ドラッグで掴める位置を視覚的に示す
                SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, 100);
                SDL_RenderDrawLine(renderer, spanL, ey, spanR, ey);
            }

            if(ly < -20 || ly > SCREEN_H + 20) continue;

            SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, 200);
            SDL_Rect thick = {spanL, ly - 1, spanR - spanL, 3};
            SDL_RenderFillRect(renderer, &thick);
            if(spanL > startX){   // レーンの一部だけに効くとき：左のレーンの端までは細い点線でつなぐ（どの枠の線か分かるように）
                SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, 110);
                for(int x = startX; x < spanL; x += 8) SDL_RenderDrawLine(renderer, x, ly, std::min(x + 4, spanL), ly);
            }

            char buf[64];
            speedLabelText(s, buf, sizeof(buf));
            const ImVec2 ts = ImGui::CalcTextSize(buf);
            const float padX = 8.0f, padY = 3.0f;
            // 同じ時刻の SPEED が前にあれば、その枠の左に並べる（A と B、レーン違いの SPEED が重ならないように）
            float right = labelRight;
            for(size_t oi = 0; oi < si; oi++){
                const auto& o = currentDiff().speedEvents[oi];
                if(o.time != s.time) continue;
                char ob[64];
                speedLabelText(o, ob, sizeof(ob));
                right -= ImGui::CalcTextSize(ob).x + padX * 2.0f + 6.0f;
            }
            const ImVec2 b0(right - ts.x - padX * 2.0f, static_cast<float>(ly) - ts.y - padY * 2.0f - 2.0f);
            const ImVec2 b1(right, static_cast<float>(ly) - 2.0f);
            const bool editing = speedEditOpen && speedEditIndex == static_cast<int>(si);
            const ImU32 col  = IM_COL32(c.r, c.g, c.b, 255);
            const bool picked = s.selected;   // 範囲選択で選ばれている
            const ImU32 fill = s.isB ? (editing ? IM_COL32(90, 25, 25, 230) : IM_COL32(32, 10, 10, 220))
                                     : (editing ? IM_COL32(90, 70, 20, 230) : IM_COL32(30, 26, 10, 220));
            bgDraw->AddRectFilled(b0, b1, fill);
            bgDraw->AddRect(b0, b1, col, 0.0f, 0, editing ? 2.5f : 1.5f);
            if(picked){
                // 選ばれている枠：ノーツの範囲選択と同じ水色の太い枠を、外側に重ねる
                bgDraw->AddRectFilled(b0, b1, IM_COL32(0, 200, 255, 50));
                bgDraw->AddRect(ImVec2(b0.x - 3.0f, b0.y - 3.0f), ImVec2(b1.x + 3.0f, b1.y + 3.0f), IM_COL32(0, 255, 255, 255), 0.0f, 0, 2.5f);
            }
            bgDraw->AddText(ImVec2(b0.x + padX, b0.y + padY), col, buf);
            // 枠から線までを短くつなぐ（どの線の数字か分かるように）
            bgDraw->AddLine(ImVec2(right, static_cast<float>(ly)), ImVec2(static_cast<float>(startX), static_cast<float>(ly)),
                            IM_COL32(c.r, c.g, c.b, 200), 2.0f);
            speedLabelHits.push_back({SDL_Rect{static_cast<int>(b0.x), static_cast<int>(b0.y),
                                               static_cast<int>(b1.x - b0.x), static_cast<int>(b1.y - b0.y)},
                                      static_cast<int>(si)});
        }

        for(const auto& b : currentDiff().bpmEvents){
            int ly = judgeY - static_cast<int>((b.time - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);
            if(ly < -20 || ly > SCREEN_H + 20) continue;

            SDL_SetRenderDrawColor(renderer, 80, 220, 255, 200);
            SDL_Rect thick = {startX, ly - 1, lanesRight - startX, 3};
            SDL_RenderFillRect(renderer, &thick);

            char buf[64];
            snprintf(buf, sizeof(buf), "BPM %.1f  %d/%d", b.bpm, b.sigNum, b.sigDen);
            ImVec2 textSize = ImGui::CalcTextSize(buf);
            bgDraw->AddText(ImVec2(labelRight - textSize.x, static_cast<float>(ly + 4)),
                            IM_COL32(80, 220, 255, 255), buf);
            bgDraw->AddLine(ImVec2(labelRight, static_cast<float>(ly)), ImVec2(static_cast<float>(startX), static_cast<float>(ly)),
                            IM_COL32(80, 220, 255, 200), 2.0f);
        }

        // ----- キーボード配置モード：キービーム -----
        //   押している間、そのレーンの判定ラインから上へ、下が濃く上に行くほど透明になる光の柱を出す
        //   離したら KEY_BEAM_FADE_MS かけて消える
        //   色を頂点ごとに変えて GPU に混ぜてもらうため、SDL_RenderGeometry（4頂点＝2つの三角形）で描く
        if(keyboardMode){
            const float beamH = 420.0f;
            for(int l = 0; l < 6; l++){
                float a = 0.0f;
                if(kbHeld[l]) a = 1.0f;
                else if(kbReleaseTicks[l] != 0 && nowTicks - kbReleaseTicks[l] < KEY_BEAM_FADE_MS){
                    a = 1.0f - static_cast<float>(nowTicks - kbReleaseTicks[l]) / KEY_BEAM_FADE_MS;
                }
                if(a <= 0.0f) continue;

                const float x0 = static_cast<float>(laneX[l]) + NOTE_SIDE_MARGIN;
                const float x1 = static_cast<float>(laneX[l] + laneWidth) - NOTE_SIDE_MARGIN;
                const float yBottom = static_cast<float>(judgeY);
                const float yTop = yBottom - beamH;
                const Uint8 bottomAlpha = static_cast<Uint8>(90.0f * a);   // 「薄い」ビーム：一番濃いところでも 90/255

                const SDL_Color top = {150, 230, 255, 0};
                const SDL_Color bottom = {150, 230, 255, bottomAlpha};
                SDL_Vertex v[4] = {
                    {SDL_FPoint{x0, yTop},    top,    SDL_FPoint{0.0f, 0.0f}},
                    {SDL_FPoint{x1, yTop},    top,    SDL_FPoint{0.0f, 0.0f}},
                    {SDL_FPoint{x0, yBottom}, bottom, SDL_FPoint{0.0f, 0.0f}},
                    {SDL_FPoint{x1, yBottom}, bottom, SDL_FPoint{0.0f, 0.0f}},
                };
                const int idx[6] = {0, 1, 2, 2, 1, 3};
                SDL_RenderGeometry(renderer, nullptr, v, 4, idx, 6);
            }
        }

        // ----- 右クリックメニューが開いている間、追加先の線を光らせる -----
        if(eventMenuOpen){
            const int my = judgeY - static_cast<int>((eventMenuTime - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);
            if(my > -10 && my < SCREEN_H + 10){
                SDL_SetRenderDrawColor(renderer, 0, 255, 255, 230);
                SDL_Rect mark = {startX, my - 2, lanesRight - startX, 4};
                SDL_RenderFillRect(renderer, &mark);
            }
        }

        // ----- 判定ボックス（プレイ画面と同じ形）＋ 再生中に叩かれたときの塗りつぶし -----
        {
            const float jy = static_cast<float>(judgeY);
            const float noteY0 = jy - NOTE_HEAD_H * 0.5f;
            RoundedRectBatch boxBatch;
            for(int i = 0; i < 6; i++){
                const float bx = static_cast<float>(laneX[i]) + JUDGE_BOX_SIDE_MARGIN;
                const float bw = static_cast<float>(laneWidth) - JUDGE_BOX_SIDE_MARGIN * 2.0f;
                boxBatch.addOutline(bx, noteY0, bw, NOTE_HEAD_H, NOTE_RADIUS, JUDGE_BOX_BORDER, JUDGE_BOX_COLOR);
            }
            for(const auto& fx : flashEffects){
                double progress = (nowTicks - fx.spawnTime) / 200.0;
                SDL_Color c = JUDGE_FILL_COLOR;
                c.a = static_cast<Uint8>(std::clamp(1.0 - progress, 0.0, 1.0) * 200);
                const float bx = static_cast<float>(laneX[fx.lane]) + JUDGE_BOX_SIDE_MARGIN;
                const float bw = static_cast<float>(laneWidth * fx.width) - JUDGE_BOX_SIDE_MARGIN * 2.0f;
                boxBatch.add(bx, noteY0, bw, NOTE_HEAD_H, NOTE_RADIUS, c);
            }
            boxBatch.flush(renderer);
        }

        // ----- ふつうの編集中の false ノーツ：薄く（透明度 8 割）、ふつうのノーツより奥に見せるだけ（さわれない） -----
        //   false ノーツの編集中（Ctrl+N）は、下の「false ノーツ」の所で、つまみ付きの濃い見た目で描く
        if(!falseMode && !currentDiff().falseNotes.empty()){
            RoundedRectBatch fGhost;
            const float ga = FALSE_MODE_NOTE_ALPHA;   // false ノーツ編集中のふつうのノーツと同じ薄さ
            auto fade = [&](SDL_Color c, int a){ c.a = static_cast<Uint8>(a * ga); return c; };
            for(const auto& f : currentDiff().falseNotes){
                const FalseGeom g = falseGeom(f, effectivePixelsPerMs);
                if(g.headY < -60.0f && g.endY < -60.0f) continue;
                if(g.endY > SCREEN_H + 60.0f && g.tailY > SCREEN_H + 60.0f) continue;
                const SDL_Color col = editorui::noteColor(f.type);
                fGhost.add(g.stripX, g.endY, FALSE_STRIP_W, g.headY - g.endY, 2.0f, fade(SDL_Color{255, 120, 200, 255}, 150));
                if(f.isLong && f.longCount > 0) fGhost.add(g.fx, g.tailY, g.fw, g.headY - g.tailY, NOTE_RADIUS, fade(col, 170));
                fGhost.add(g.fx, g.headY - NOTE_HEAD_H * 0.5f, g.fw, NOTE_HEAD_H, NOTE_RADIUS, fade(col, 255));
            }
            fGhost.flush(renderer);
        }

        // ----- ノーツ（プレイ画面と同じ見た目） -----
        {
            RoundedRectBatch bodyBatch;     // ロングの帯
            RoundedRectBatch innerBatch;    // ロングの芯
            RoundedRectBatch handleBatch;   // ロングの終点のつまみ
            RoundedRectBatch noteBatch;     // ヘッド
            RoundedRectBatch selectBatch;   // 選択中の縁取り

            const auto& notes = currentDiff().notes;

            // false ノーツ編集中は、ふつうのノーツを薄くする（透明度 8 割）
            const float noteAlphaMul = falseMode ? FALSE_MODE_NOTE_ALPHA : 1.0f;
            auto dim = [&](SDL_Color c){ c.a = static_cast<Uint8>(c.a * noteAlphaMul); return c; };

            // ノーツのヘッドの y
            auto headYOf = [&](const EditorNote& n) -> int {
                return judgeY - static_cast<int>((n.time - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);
            };

            // 同時押しの線：同じ時刻・別レーンのノーツを線でつなぐ
            {
                std::vector<std::pair<int32_t, size_t>> order;   // (時刻, 番号)
                order.reserve(notes.size());
                for(size_t i = 0; i < notes.size(); i++){
                    order.push_back({notes[i].time, i});
                }
                std::sort(order.begin(), order.end());

                SDL_SetRenderDrawColor(renderer, 255, 255, 255, static_cast<Uint8>(140 * noteAlphaMul));
                for(size_t a = 0; a < order.size();){
                    size_t b = a;
                    int minCx = 1 << 30, maxCx = -(1 << 30);
                    while(b < order.size() && order[b].first == order[a].first){
                        const EditorNote& n = notes[order[b].second];
                        int cx = laneX[n.lane] + laneWidth * n.width / 2;
                        minCx = std::min(minCx, cx);
                        maxCx = std::max(maxCx, cx);
                        b++;
                    }
                    if(b - a >= 2 && maxCx > minCx){
                        int y = headYOf(notes[order[a].second]);
                        if(y > -50 && y < SCREEN_H + 50){
                            SDL_Rect line = {minCx, y - 3, maxCx - minCx, 6};
                            SDL_RenderFillRect(renderer, &line);
                        }
                    }
                    a = b;
                }
            }

            for(size_t idx = 0; idx < notes.size(); idx++){
                const auto& n = notes[idx];
                const int noteY = headYOf(n);

                const SDL_Color col = dim(editorui::noteColor(n.noteTypeInt));
                const float noteX = static_cast<float>(laneX[n.lane]) + NOTE_SIDE_MARGIN;
                const float noteW = static_cast<float>(laneWidth * n.width) - NOTE_SIDE_MARGIN * 2.0f;
                const float noteH = NOTE_HEAD_H;
                const float headTop = static_cast<float>(noteY) - noteH * 0.5f;
                const bool selected = (static_cast<int>(idx) == selectedNoteIndex) || n.selected;

                float bodyTop = headTop;   // 選択の縁取りの上端（ロングなら帯の上端）

                if(n.isLong()){
                    const int tailY = judgeY - static_cast<int>((n.time + n.duration - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);

                    // 終端だけを選んでいる：終端のまわりを縁取りする（ドラッグで長さを変えられる印）
                    if(n.tailSelected && tailY > -50 && tailY < SCREEN_H + 50){
                        const float pad = 4.0f;
                        selectBatch.addOutline(noteX - pad, static_cast<float>(tailY) - noteH * 0.5f - pad,
                                               noteW + pad * 2.0f, noteH + pad * 2.0f,
                                               NOTE_RADIUS + pad, 3.0f, SDL_Color{0, 255, 255, 255});
                    }
                    const float top = static_cast<float>(tailY) - noteH * 0.5f;
                    const float bottom = static_cast<float>(noteY);
                    bodyTop = top;

                    if(bottom > -50.0f && top < SCREEN_H + 50.0f){
                        SDL_Color bodyCol = col;
                        bodyCol.a = static_cast<Uint8>(170 * noteAlphaMul);
                        bodyBatch.add(noteX, top, noteW, bottom - top, NOTE_RADIUS, bodyCol);

                        // 芯：帯の横幅の30%、ノーツ色を暗くした色（プレイ画面の「叩く前」と同じ）
                        const float innerW = noteW * 0.3f;
                        const float innerX = noteX + (noteW - innerW) * 0.5f;
                        SDL_Color innerCol = {static_cast<Uint8>(col.r * 0.6), static_cast<Uint8>(col.g * 0.6),
                                              static_cast<Uint8>(col.b * 0.6), static_cast<Uint8>(200 * noteAlphaMul)};
                        innerBatch.add(innerX, top + 6.0f, innerW, bottom - (top + 6.0f),
                                       std::min(NOTE_RADIUS, innerW * 0.5f), innerCol);

                        // 終点のつまみ：ここをドラッグすると長さを変えられる
                        handleBatch.add(noteX + noteW * 0.25f, static_cast<float>(tailY) - 4.0f, noteW * 0.5f, 8.0f,
                                        4.0f, dim(SDL_Color{255, 255, 255, 220}));
                    }
                }

                if(noteY < -50 || noteY > SCREEN_H + 50) continue;

                noteBatch.add(noteX, headTop, noteW, noteH, NOTE_RADIUS, col);

                if(selected){
                    const float pad = 4.0f;
                    selectBatch.addOutline(noteX - pad, bodyTop - pad, noteW + pad * 2.0f,
                                           (headTop + noteH) - bodyTop + pad * 2.0f,
                                           NOTE_RADIUS + pad, 3.0f, SDL_Color{0, 255, 255, 255});
                }

                // 種類マーク：ヘッドの中央に小さく書く（ImGui の背景に描くのでパネルの奥に入る）
                const std::string marker = editorui::noteMarker(n);
                if(!marker.empty()){
                    const float fontSize = 15.0f;
                    ImFont* f = ImGui::GetFont();
                    ImVec2 ts = f->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, marker.c_str());
                    const int ta = static_cast<int>(255 * noteAlphaMul);
                    ImU32 textCol = (n.noteTypeInt == 4) ? IM_COL32(255, 255, 255, ta) : IM_COL32(20, 20, 30, ta);
                    bgDraw->AddText(f, fontSize,
                                    ImVec2(noteX + noteW * 0.5f - ts.x * 0.5f, static_cast<float>(noteY) - ts.y * 0.5f),
                                    textCol, marker.c_str());
                }
            }

            bodyBatch.flush(renderer);
            innerBatch.flush(renderer);
            handleBatch.flush(renderer);
            noteBatch.flush(renderer);
            selectBatch.flush(renderer);
        }

        // ----- false ノーツ（false ノーツ編集中だけ見せる） -----
        //   ・ヘッド：出現の時刻の所に、出現したときの見た目のノーツ（クリックでプレビュー）
        //   ・ロングの形：ヘッドから上へ、ロングの長さ（何分の何マス）の時刻までの帯と芯、終端に白いつまみ（ドラッグでロングの長さ）
        //   ・小さな帯：ノーツの左の外に、出現〜消滅の時刻（PREVIEW の帯のような細い帯）。
        //     上の端の白いつまみをドラッグで消滅の時刻。見た目を途中で変える所に、その色の小さな印
        //   ・ヘッドから、進む方向へ短い線（長さは速さに合わせる）
        if(falseMode){
            RoundedRectBatch fBand, fHead, fSel;
            const auto& fns = currentDiff().falseNotes;
            for(size_t i = 0; i < fns.size(); i++){
                const EditorFalseNote& f = fns[i];
                const FalseGeom g = falseGeom(f, effectivePixelsPerMs);
                if(g.headY < -60.0f && g.endY < -60.0f) continue;
                if(g.endY > SCREEN_H + 60.0f && g.tailY > SCREEN_H + 60.0f) continue;
                const SDL_Color col = editorui::noteColor(f.type);
                const bool sel = static_cast<int>(i) == selectedFalseIndex || f.selected;

                // 小さな帯（出現〜消滅）
                SDL_Color strip = {255, 120, 200, static_cast<Uint8>((sel || f.endSelected) ? 230 : 150)};
                fBand.add(g.stripX, g.endY, FALSE_STRIP_W, g.headY - g.endY, 2.0f, strip);
                if(f.endSelected){
                    // 帯の上の端だけを範囲選択している：つまみを水色にして大きくし、まわりに枠（ドラッグで、選んだもの全部の消滅の時刻が動く）
                    fHead.add(g.stripX - 5.0f, g.endY - 5.0f, FALSE_STRIP_W + 10.0f, 10.0f, 4.0f, SDL_Color{0, 255, 255, 255});
                    fSel.addOutline(g.stripX - 9.0f, g.endY - 9.0f, FALSE_STRIP_W + 18.0f, 18.0f, 6.0f, 2.0f, SDL_Color{0, 255, 255, 220});
                }
                else{
                    fHead.add(g.stripX - 3.0f, g.endY - 3.0f, FALSE_STRIP_W + 6.0f, 6.0f, 3.0f, SDL_Color{255, 255, 255, 230});   // 消滅のつまみ
                }
                for(const auto& c : f.changes){
                    const float cy = static_cast<float>(judgeY - (c.time - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);
                    if(cy < g.endY || cy > g.headY) continue;
                    fHead.add(g.stripX - 2.0f, cy - 2.0f, FALSE_STRIP_W + 4.0f, 4.0f, 2.0f, editorui::noteColor(c.type));
                }

                // ロングの形の帯・芯・終端のつまみ
                if(f.isLong && f.longCount > 0){
                    SDL_Color bc = col;
                    bc.a = 170;
                    fBand.add(g.fx, g.tailY, g.fw, g.headY - g.tailY, NOTE_RADIUS, bc);
                    const float iw = g.fw * 0.3f;
                    if(g.headY - g.tailY > 14.0f){
                        fBand.add(g.fx + (g.fw - iw) * 0.5f, g.tailY + 6.0f, iw, g.headY - g.tailY - 12.0f, 2.0f,
                                  SDL_Color{static_cast<Uint8>(col.r * 0.6), static_cast<Uint8>(col.g * 0.6), static_cast<Uint8>(col.b * 0.6), 200});
                    }
                    fHead.add(g.fx + g.fw * 0.25f, g.tailY - 4.0f, g.fw * 0.5f, 8.0f, 4.0f, SDL_Color{255, 255, 255, 220});
                }

                // ヘッド
                fHead.add(g.fx, g.headY - NOTE_HEAD_H * 0.5f, g.fw, NOTE_HEAD_H, NOTE_RADIUS, col);
                fHead.addOutline(g.fx, g.headY - NOTE_HEAD_H * 0.5f, g.fw, NOTE_HEAD_H, NOTE_RADIUS, 2.0f, SDL_Color{255, 120, 200, 255});

                if(sel){
                    const float pad = 4.0f;
                    const float top = std::min(g.tailY, g.headY) - NOTE_HEAD_H * 0.5f;
                    fSel.addOutline(g.fx - pad, top - pad, g.fw + pad * 2.0f, (g.headY + NOTE_HEAD_H * 0.5f) - top + pad * 2.0f,
                                    NOTE_RADIUS + pad, 3.0f, SDL_Color{0, 255, 255, 255});
                }

                // 進む方向の線（速さ 0 なら出さない）
                if(f.speed > 0.0){
                    const double a = f.dirDeg * 3.14159265358979 / 180.0;
                    const float len = static_cast<float>(16.0 + std::min(60.0, f.speed * 20.0));
                    const ImVec2 c0(g.fx + g.fw * 0.5f, g.headY);
                    const ImVec2 c1(c0.x + static_cast<float>(std::sin(a)) * len, c0.y - static_cast<float>(std::cos(a)) * len);
                    bgDraw->AddLine(c0, c1, IM_COL32(0, 255, 255, 230), 2.5f);
                    bgDraw->AddCircleFilled(c1, 3.5f, IM_COL32(0, 255, 255, 230));
                }
                // 「FALSE」の文字（ヘッドの中）
                bgDraw->AddText(ImGui::GetFont(), 13.0f, ImVec2(g.fx + 4.0f, g.headY - 8.0f),
                                (f.type == 4) ? IM_COL32(255, 255, 255, 255) : IM_COL32(120, 20, 80, 255), "FALSE");
            }
            fBand.flush(renderer);
            fHead.flush(renderer);
            fSel.flush(renderer);
        }

        // ----- 幅の矢印：選んでいるノーツのヘッドのまわりに一回り大きな枠と、左右の矢印 -----
        //   （ImGui の背景に描く＝ノーツより手前、パネルより奥）。掴んでいる間は矢印をシアンで塗る
        {
            const auto targets = widthTargets(effectivePixelsPerMs);
            const bool dragging = dragMode == DragMode::ResizeWidth;
            for(const auto& t : targets){
                if(t.yc < -40.0f || t.yc > SCREEN_H + 40.0f) continue;
                const float hh = NOTE_HEAD_H * 0.5f + WIDTH_FRAME_PAD;
                const ImVec2 f0(t.x0 - WIDTH_FRAME_PAD, t.yc - hh), f1(t.x1 + WIDTH_FRAME_PAD, t.yc + hh);
                bgDraw->AddRect(f0, f1, IM_COL32(255, 255, 255, 200), 4.0f, 0, 1.5f);
                const float ah = WIDTH_ARROW_H * 0.5f;
                const float l1 = f0.x - WIDTH_ARROW_GAP, l0 = l1 - WIDTH_ARROW_W;
                const float r0 = f1.x + WIDTH_ARROW_GAP, r1 = r0 + WIDTH_ARROW_W;
                const ImU32 lc = (dragging && widthLeftSide)  ? IM_COL32(0, 230, 255, 255) : IM_COL32(255, 255, 255, 230);
                const ImU32 rc = (dragging && !widthLeftSide) ? IM_COL32(0, 230, 255, 255) : IM_COL32(255, 255, 255, 230);
                bgDraw->AddTriangleFilled(ImVec2(l0, t.yc), ImVec2(l1, t.yc - ah), ImVec2(l1, t.yc + ah), lc);   // ◀
                bgDraw->AddTriangleFilled(ImVec2(r1, t.yc), ImVec2(r0, t.yc + ah), ImVec2(r0, t.yc - ah), rc);   // ▶
            }
        }

        // ----- キーボード配置モード：レーンの下にキーの名前 -----
        //   判定ラインの少し下に、レーンごとの小さな枠を並べてキーの名前を書く
        //   押している間は枠をシアンで塗り、文字を暗くする（キー設定画面の「色反転」と同じ考え方）
        //   文字は ImGui の背景に描く（日本語フォントがそのまま使える。パネルより奥になる）
        if(keyboardMode){
            const int boxY = judgeY + 60;
            const int boxH = 48;
            ImFont* f = ImGui::GetFont();
            for(int l = 0; l < 6; l++){
                const SDL_Rect r = {laneX[l] + 6, boxY, laneWidth - 12, boxH};
                if(kbHeld[l]){
                    SDL_SetRenderDrawColor(renderer, 0, 200, 255, 200);
                    SDL_RenderFillRect(renderer, &r);
                    SDL_SetRenderDrawColor(renderer, 0, 255, 255, 255);
                }
                else{
                    SDL_SetRenderDrawColor(renderer, 30, 30, 50, 200);
                    SDL_RenderFillRect(renderer, &r);
                    SDL_SetRenderDrawColor(renderer, 110, 110, 150, 255);
                }
                SDL_RenderDrawRect(renderer, &r);

                // 長い名前（Left Shift など）は枠の幅に収まるまで文字を小さくする
                const char* name = kbKeyNames[l].c_str();
                float fs = 26.0f;
                ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, name);
                const float maxW = static_cast<float>(r.w - 8);
                if(ts.x > maxW && ts.x > 0.0f){
                    fs *= maxW / ts.x;
                    ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, name);
                }
                bgDraw->AddText(f, fs,
                                ImVec2(r.x + r.w * 0.5f - ts.x * 0.5f, r.y + r.h * 0.5f - ts.y * 0.5f),
                                kbHeld[l] ? IM_COL32(15, 15, 25, 255) : IM_COL32(235, 235, 245, 255), name);
            }

            // モード中であることの表示
            const char* modeText = "キーボード配置モード   Ctrl+K で終了";
            const ImVec2 mts = f->CalcTextSizeA(18.0f, FLT_MAX, 0.0f, modeText);
            bgDraw->AddText(f, 18.0f,
                            ImVec2((startX + lanesRight) * 0.5f - mts.x * 0.5f, static_cast<float>(boxY + boxH + 14)),
                            IM_COL32(0, 220, 255, 255), modeText);
        }

        // ----- 範囲選択の四角 -----
        if(boxSelecting){
            // 始点は時刻で覚えているので、今のスクロール位置で y に直す（int があふれないよう丸める）
            const double y0d = judgeY - (boxStartTime - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs;
            const int y0 = static_cast<int>(std::clamp(y0d, -10000.0, 10000.0));
            SDL_Rect r = {
                std::min(boxStartX, boxNowX), std::min(y0, boxNowY),
                std::abs(boxNowX - boxStartX), std::abs(boxNowY - y0)
            };
            SDL_SetRenderDrawColor(renderer, 0, 200, 255, 40);    // 中を薄いシアンで塗る
            SDL_RenderFillRect(renderer, &r);
            SDL_SetRenderDrawColor(renderer, 0, 255, 255, 220);   // 枠
            SDL_RenderDrawRect(renderer, &r);
        }

        // 配置のウィンドウを開いている時刻：レーンの上にピンクの線
        if(falseMode && falsePlaceOpen){
            const float y = static_cast<float>(judgeY - (falsePlaceTime - (scrollTimeMs + scrollSubMs)) * effectivePixelsPerMs);
            if(y > -10.0f && y < SCREEN_H + 10.0f){
                ImDrawList* bg = ImGui::GetBackgroundDrawList();
                bg->AddLine(ImVec2(static_cast<float>(startX) - 20.0f, y), ImVec2(static_cast<float>(lanesRight) + 20.0f, y), IM_COL32(255, 120, 200, 230), 3.0f);
            }
        }

        // false ノーツ編集中の印：レーンの上の真ん中に出す
        if(falseMode){
            const char* msg = "FALSE ノーツ編集中（Ctrl+N で戻る）";
            ImFont* f = ImGui::GetFont();
            const float fs = 20.0f;
            const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, msg);
            const float cx = (startX + lanesRight) * 0.5f;
            const ImVec2 p0(cx - ts.x * 0.5f - 18.0f, SCREEN_H - ts.y - 36.0f);
            const ImVec2 p1(cx + ts.x * 0.5f + 18.0f, SCREEN_H - 20.0f);
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            fg->AddRectFilled(p0, p1, IM_COL32(30, 10, 25, 230));
            fg->AddRect(p0, p1, IM_COL32(255, 120, 200, 255), 0.0f, 0, 2.5f);
            fg->AddText(f, fs, ImVec2(cx - ts.x * 0.5f, p0.y + 8.0f), IM_COL32(255, 200, 235, 255), msg);
        }

        //ImGui描画をSDL描画に合成
        // 保存の通知：レーンの上部中央に出して、最後の 400ms で消えていく
        if(saveToastTicks != 0 && nowTicks - saveToastTicks < SAVE_TOAST_MS){
            const uint32_t elapsed = nowTicks - saveToastTicks;
            const float alpha = (elapsed < SAVE_TOAST_MS - 400) ? 1.0f : (SAVE_TOAST_MS - elapsed) / 400.0f;

            const char* msg = saveToastOk ? "保存しました" : "保存に失敗しました";
            ImFont* f = ImGui::GetFont();
            const float fs = 24.0f;
            const ImVec2 ts = f->CalcTextSizeA(fs, FLT_MAX, 0.0f, msg);
            const float cx = (startX + lanesRight) * 0.5f;
            const ImVec2 p0(cx - ts.x * 0.5f - 24.0f, 20.0f);
            const ImVec2 p1(cx + ts.x * 0.5f + 24.0f, 20.0f + ts.y + 16.0f);

            const ImU32 accent = saveToastOk ? IM_COL32(0, 200, 255, static_cast<int>(255 * alpha))
                                             : IM_COL32(255, 80, 80, static_cast<int>(255 * alpha));
            ImDrawList* fg = ImGui::GetForegroundDrawList();   // パネルより手前に出す
            fg->AddRectFilled(p0, p1, IM_COL32(10, 10, 20, static_cast<int>(230 * alpha)));
            fg->AddRect(p0, p1, accent, 0.0f, 0, 3.0f);
            fg->AddText(f, fs, ImVec2(cx - ts.x * 0.5f, p0.y + 8.0f), IM_COL32(235, 235, 245, static_cast<int>(255 * alpha)), msg);
        }

        ImGui::Render();
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer);

        SDL_RenderPresent(renderer);

        // 読み込んだ直後のフレームの終わりで、今の中身を「保存してある状態」として覚える
        //   （入力欄の中身などは 1 フレーム目で譜面に書き戻されるので、それを待ってから取る）
        if(savedChartPending){
            savedChartText = buildChartText(meta, difficulties);
            savedChartPending = false;
        }

        // =================================================================
        //  テストプレイ
        //    ImGui のフレームを描き終えた「後」で始める。
        //    playGame は自分で描画ループを回すので、ImGui のフレームの途中で呼ぶと描画が混ざってしまう。
        // =================================================================
        if(testPlayRequest && running){
            testPlayRequest = false;

            // 1. エディタ側の再生を止める
            isPlaying = false;
            if(bgm) Mix_HaltMusic();
            musicNeedsStart = true;
            flashEffects.clear();

            // 2. 今の譜面を一時ファイルに保存する（本来の保存先は書き換えない）
            //    playGame はファイルから譜面を読むので、編集中の内容をいったんファイルにする
            const std::string testPath = "editor_testplay.json";   // scores/ に置くと選曲画面に出てしまうので外に置く
            if(saveChart(testPath, meta, difficulties)){
                PlayerSettings testSettings;
                loadPlayerSettings(testSettings);   // オフセット・音量・タップ音はプレイと同じ設定を使う

                PlayTestOptions opt;
                opt.startMs = testPlayStartMs;

                // 3. プレイ。ポーズメニューの「リトライ」は Play が返ってくるので、同じ条件でやり直す
                GameScene r;
                do{
                    ResultData testResult;
                    r = playGame(window, renderer, testPath, currentDiffIndex, testResult, testSettings,
                                 testPlayAutoplay, nullptr, nullptr, &opt);
                }while(r == GameScene::Play);

                if(r == GameScene::Shutdown){
                    running = false;
                    nextScene = GameScene::Shutdown;
                }
            }
            else{
                saveToastOk = false;            // 一時ファイルが作れなかった → 失敗の通知を出す
                saveToastTicks = SDL_GetTicks();
            }

            // 4. エディタに戻る準備
            //    プレイ中の時間が「1フレームの経過時間」として足されないように、時計を今に合わせる
            lastFrameticks = SDL_GetTicks();
            SDL_ShowCursor(SDL_ENABLE);

            // テストプレイ中に押していたキーを「エディタに戻った瞬間に押された」と数えないように、今の状態に合わせ直す
            if(keyboardMode) setKeyboardMode(true);
        }
    }

    if(bgm){
        Mix_HaltMusic();
        Mix_FreeMusic(bgm);
    }

    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    if(tap_sound) Mix_FreeChunk(tap_sound);
    Mix_HaltChannel(-1);   // 鳴っている途中のメトロノームの音を止めてから解放する
    metronome.destroy();

    return nextScene;
}