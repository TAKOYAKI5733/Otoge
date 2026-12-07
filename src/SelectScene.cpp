#include "GameCommon.h"
#include <nlohmann/json.hpp>
#include "Play/PlaySceneManager.h"
#include "JacketSpectrum.h"
#include "Settingspanel.h"
#include "TapSound.h"
#include "SongPreview.h"     // 試聴：開始位置から10秒、フェードで繰り返し
#include "SphereBackdrop.h"     // 背景：球の中にいるような Cube 色の線（ぼかしの手前・一番奥）
#include "SelectBackground.h"   // 背景：選んでいる曲のジャケットのぼかし（切り替えは中割り）＋ 低音で背景だけズーム
#include "Play/CubeWallet.h"    // 持っている Cube の総数（cubes.json）
#include "CubeShowcase.h"       // 画面の真ん中の回る立方体（メニュー画面と共通）
#include "CubeWindow.h"         // Cube の総数のウィンドウ（真ん中の立方体をクリック。メニュー画面と共通）
#include "QuarryReveal.h"        // ウィンドウを Cube から作り出す出方（光の線 → 枠 → 上から生成）
#include "SongGenre.h"
#include "HoloWindow.h"         // ウィンドウの見た目（Cube の色のホログラム・走査線・たまにグリッチ）
#include "ShopData.h"           // 楽曲の解放（SHOP で買ったフォルダ・最初から遊べるフォルダ）
#include "Constellation.h"      // 星座の選曲（Cube のまわりのジャンル・曲の星）
#include "Records.h"            // 自分の記録（ハイスコア・クリア状況）
#include <algorithm>
#include <unordered_map>
#include <cmath>
#include <cctype>

#define SCREEN_W 1920
#define SCREEN_H 1080

struct PanelWindow{
    std::string title;
    double x = 0, y = 0, w = 0, h = 0;
    double titleAlpha = 0.0;     // タイトルタブの透明度 (0.0〜1.0)
    bool initialized = false;
};
struct SongInfo{
    std::string title;
    std::string scorePath;
    std::string jacket = "";
    double bpm  = 120.0;    //初期化するための一時的な定義
    std::string composer = "Unknown";
    std::string level = "0";
    std::string audioExtName = "";
    std::string ChartCreator = "Unknown";
    double previewStartMs = 0.0;   // 試聴の開始位置（曲ファイル上の ms）
    std::filesystem::file_time_type fileTime = std::filesystem::file_time_type::max();
    std::vector<std::string> genres;   // 譜面ファイルの更新日時（ジャンル選択中の背景に使う。分からなければ一番新しい扱い）
    std::string folder;                // 入っている scores/ のフォルダの名前（UTF-8）。SHOP のジャンル
    std::string shopId;                // SHOP で買う単位の曲の名前（"フォルダ/ファイル名.json"）
    int baseOrder = 0;                 // 読み込んだ順番（フォルダの順）。並べ替えの「デフォルト」に使う

    double currentScale = 1.0;
    double currentY = -1.0;
    double currentX = -1.0;
    bool positionInittailized = false;

    std::vector<DifficultyInfo> difficulties;
};

struct GenreInfo{
    std::string genreName;
    std::vector<SongInfo> songList;
    
    double currentScale = 1.0;
    double currentY = -1.0;
    double currentX = -1.0;
    bool positionInittailized = false;
    bool isTutorial = false;
    bool isAll = false;
};

enum class SelectMode{
    SelectGenre,
    SelectSong
};

// ALL の並べ替えの基準
enum class SortKey{
    Title,     // 曲名
    Level,     // 表示中の難易度のレベル
    Default,   // フォルダの順（読み込んだ順）
    Score      // 表示中の難易度の自分のハイスコア（遊んでいない曲は最後）
};
struct JacketManager{
    std::unordered_map<std::string, SDL_Texture*> cache;  // 譜面パス → テクスチャ（読込失敗は nullptr）
    SDL_Texture* fallback = nullptr;   // 読めなかったとき用の専用ジャケット

    SDL_Texture* shown = nullptr;      // 今表示しているテクスチャ
    std::string shownKey = "";         // 今表示している曲の譜面パス（空 = まだ何も表示していない）
    double flip = 1.0;                 // （今は使っていない。前の「めくり」の進み具合）
    SDL_Texture* shownPrev = nullptr;  // 切り替え中：前の曲のジャケット（下に敷き、上に今の曲を濃くしていく）
    double appear = 0.0;               // 出現アニメの進み具合 (0.0〜1.0)
    SDL_Rect lastPanel = {0, 0, 0, 0};

    // 帯の左右を埋める「ぼかした絵」（SelectBackground が持っている絵を借りる。消さないこと）
    SDL_Texture* blurShown = nullptr;  // 今の曲のぼかし
    SDL_Texture* blurPrev  = nullptr;  // 切り替え中：前の曲のぼかし（下に不透明のまま敷き、上に今の曲を濃くしていく）
    std::string  blurKey   = "";       // blurShown がどの曲のものか
    double       blurT     = 1.0;      // ぼかしの切り替えの進み具合（0〜1、1 = 切り替え終わり）

    // 帯の左の辺をドラッグして右へ動かす「ロード」（draw_Jacket・マウスのイベントで使う）
    bool   dragging   = false;
    float  dragStartX = 0.0f;          // つかんだときのマウスの x
    double load       = 0.0;           // 今のロードの割合（0〜LOAD_MAX）
    double loadShown  = 0.0;           // 表示しているロードの割合（離したら 0 へなめらかに戻る）
    float  bandL = 0, bandT = 0, bandB = 0;   // 今の帯の位置（左の辺：下が (bandL, bandB)、上が (bandL + BAND_SKEW, bandT)）
    bool   bandReady = false;          // 帯が出きっていて、つかめるか
};

struct SelectMemory{
    bool hasLast = false;
    std::string genreName;
    std::string scorePath;
    int difficultyCursor = 0;
};
static SelectMemory g_selectMemory;

// ===== マウスで押せる所（毎フレーム、描くときに位置を覚えておく。w = 0 なら押せない） =====
//   クリックされたら、同じキーを押したことにして（SDL_PushEvent）キーボードと同じ処理を通す
static SDL_Rect g_hitGenre = {0, 0, 0, 0};   // 選んでいるジャンルのラベル（ジャンル選択中）→ ENTER
static SDL_Rect g_hitSong  = {0, 0, 0, 0};   // 選んでいる曲のラベル（曲選択中）→ ENTER
static SDL_Rect g_hitDiffL = {0, 0, 0, 0};   // 難易度の「<」→ ←
static SDL_Rect g_hitDiffR = {0, 0, 0, 0};   // 難易度の「>」→ →

// ジャンルのウィンドウの出方（メニュー画面とのつなぎ）：1 = いつも通り、0〜1 = 出てくる途中／消える途中、0 = 出さない
//   出てくるとき（g_genreAppearing = true）は Cube から作り出す（QuarryReveal.h）、消えるときはグリッチ
static double g_genreAppear = 1.0;
static bool   g_genreAppearing = true;
static SDL_Texture* g_genreLayer = nullptr;

// 難易度・情報のウィンドウを Cube から作り出すときに使う透明な絵（draw_DetailWindows）
static SDL_Texture* g_badgeLayer = nullptr;
static SDL_Texture* g_infoLayer  = nullptr;
static SDL_Rect     g_infoRect   = {0, 0, 0, 0};   // 情報のウィンドウの枠（draw_songDetail が描くたびに覚える）
static bool         g_detailLastSongMode = false;   // 前のフレームで曲選択だったか（曲選択になった瞬間を見つける）

enum class GenreSort{ Default, Genre, Kana };
static GenreSort g_genreSort = GenreSort::Default;
static bool      g_songSortChosen = false;
static SortKey   g_songSortKey = SortKey::Title;
static bool      g_songSortDesc = false;

static const SDL_Rect SORT_WIN = {830, 80, 290, 120};
static const int    SELECT_PANEL_SPLIT_X = 1135;   // 球の中のウィンドウ：これより左が左のパネル、右が右のパネル（曲の一覧）
static const double SELECT_PANEL_SPREAD  = 1.25;   // 横の位置を何倍に広げて、まわりに置くか

static int    g_listDiffCursor = 0;
static int    g_diffPrevCursor = 0;
static Uint32 g_diffChangeTick = 0;
static constexpr double DIFF_OUT_MS = 110.0;
static constexpr double DIFF_IN_MS  = 220.0;
static std::vector<SDL_Rect> g_hitDiffMarks;
static std::unordered_map<std::string, double> g_songLengthMs;
static Uint32 g_songLengthFrame = 0;
static SDL_Rect g_hitSort = {0, 0, 0, 0};
static SDL_Rect g_hitSortCard[3] = {};
static SDL_Rect g_hitSortOrder[2] = {};
static SDL_Texture* g_sortWinLayer = nullptr;
static SDL_Texture* g_sortLayer = nullptr;

struct SortOverlay{
    bool   open = false;
    bool   closing = false;
    Uint32 openTick = 0;
    Uint32 closeTick = 0;
    bool   songMode = false;
    int    cursor = 0;
    bool   desc = false;
};
static constexpr double SORT_CLOSE_MS = 260.0;

// =====================================================================
//  見回した向きを、元の整った向きに戻す（星座が平らに整って見える向き：yaw = 0・pitch = SPHERE_START_PITCH）
//    ・ディレクトリ（ジャンル・ALL のまとまり）を開いたとき
//    ・真ん中の Cube を押したとき（向きがずれているときだけ。ずれていなければ、今まで通りの Cube の動き）
//    CAM_RESET_MS かけて、今の向きから元の向きへなめらかに回す（始めと終わりをゆっくり）。
//    yaw は何周も回っていることがあるので、近い方の回り方で戻す。戻している途中に背景をつかんだら、そこでやめる
//    戻すときは、背景の球の「離した後も回り続ける動き」（慣性 vYaw・vPitch）と「吸い付き」（SphereBackdrop.h）を止める。
//    止めないと、戻し終わった後に残った慣性で少し回ったり、途中で別の吸い付く先へ引っぱられたりする
// =====================================================================
static constexpr double CAM_RESET_MS  = 450.0;
static constexpr double CAM_RESET_EPS = 0.01;   // これより小さいずれは「整っている」とみなす（ラジアン）
struct CamReset{ bool active = false; Uint32 tick = 0; double yaw0 = 0.0, pitch0 = 0.0; };
static CamReset g_camReset;
static double camYawDiff(){   // 今の yaw と 0 の差（−π〜π）
    return std::remainder(g_sphereCam.yaw, 2.0 * 3.14159265358979);
}
static bool camIsOff(){
    return std::fabs(camYawDiff()) > CAM_RESET_EPS || std::fabs(g_sphereCam.pitch - SPHERE_START_PITCH) > CAM_RESET_EPS;
}
// 背景の球の慣性と吸い付きを止める（つかんでいるときは触らない）
static void camStopMotion(){
    g_sphereCam.vYaw = g_sphereCam.vPitch = 0.0;
    g_sphereSnapping = g_sphereFocusing = false;
}
static void startCamReset(){
    if(g_sphereCam.dragging) return;
    camStopMotion();
    if(!camIsOff()){ g_camReset.active = false; return; }
    g_camReset.active = true;
    g_camReset.tick = SDL_GetTicks();
    g_camReset.yaw0 = camYawDiff();
    g_camReset.pitch0 = g_sphereCam.pitch;
}
// 毎フレーム呼ぶ（描く前）
static void updateCamReset(){
    if(!g_camReset.active) return;
    if(g_sphereCam.dragging){ g_camReset.active = false; return; }   // つかんだらやめる
    camStopMotion();   // 戻している間は、慣性・吸い付きで向きが動かないように
    double t = std::clamp((SDL_GetTicks() - g_camReset.tick) / CAM_RESET_MS, 0.0, 1.0);
    const double e = t < 0.5 ? 4.0 * t * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 3.0) / 2.0;
    g_sphereCam.yaw   = g_camReset.yaw0 * (1.0 - e);
    g_sphereCam.pitch = g_camReset.pitch0 + (SPHERE_START_PITCH - g_camReset.pitch0) * e;
    if(t >= 1.0){
        g_camReset.active = false;
        g_sphereCam.yaw = 0.0;
        g_sphereCam.pitch = SPHERE_START_PITCH;
        camStopMotion();
    }
}

// =====================================================================
//  まだ解放していない曲
//    ・曲のカードを少し暗く出す（draw_SongList）
//    ・遊ぼうとすると「楽曲を解放する必要があります。」のウィンドウを、ほかのウィンドウと同じく Cube から作り出す。
//      [SHOP へ行く] で SHOP 画面（その曲のフォルダの曲の一覧を開いて、その曲を選んだ状態）へ、[行かない] で閉じる（グリッチで消える）
//    ・曲は 1 曲ずつ、またはフォルダごとまとめて買う（ShopData.h）。この画面に入るたびに読み直す（SHOP で買って戻ってきたときのため）
// =====================================================================
static ShopCatalog g_shopCat;
static ShopSave    g_shopSv;
static bool songLocked(const SongInfo& s){
    return !isShopSongUnlocked(g_shopCat, g_shopSv, s.folder, s.shopId);
}

struct LockAsk{
    bool   open = false;
    bool   closing = false;
    Uint32 openTick = 0;
    Uint32 closeTick = 0;
    int    cursor = 0;            // 0 = SHOP へ行く、1 = 行かない
    std::string folder;           // 遊ぼうとした曲のフォルダ（ジャンル）
    std::string title;            // 遊ぼうとした曲
    std::string shopId;           //   その SHOP での名前
};
static constexpr SDL_Rect LOCK_WIN = {SCREEN_W / 2 - 470, 340, 940, 340};
static SDL_Rect g_hitLockBtn[2] = {};
static SDL_Texture* g_lockLayer = nullptr;

static bool pointIn(const SDL_Rect& r, int x, int y){
    return r.w > 0 && r.h > 0 && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

// キーを押したことにする（このフレームのイベントの続きで、キーボードと同じ処理を通る）
static void pushKey(SDL_Keycode key){
    SDL_Event ev{};
    ev.type = SDL_KEYDOWN;
    ev.key.state = SDL_PRESSED;
    ev.key.repeat = 0;
    ev.key.keysym.sym = key;
    ev.key.keysym.scancode = SDL_GetScancodeFromKey(key);
    ev.key.keysym.mod = static_cast<Uint16>(SDL_GetModState());   // Ctrl を押しながらならオートプレイ（ENTER と同じ）
    SDL_PushEvent(&ev);
}

static int difficultyRank(const std::string& name);

static int diffKeyAt(const std::vector<DifficultyInfo>& diffs, size_t i){
    const int r = difficultyRank(diffs[i].name);
    int ord = 0;
    for(size_t j = 0; j < i; j++){
        if(difficultyRank(diffs[j].name) == r) ord++;
    }
    return r * 8 + ord;
}

static int diffIndexExact(const std::vector<DifficultyInfo>& diffs, int key){
    for(size_t i = 0; i < diffs.size(); i++){
        if(diffKeyAt(diffs, i) == key) return static_cast<int>(i);
    }
    return -1;
}

static int diffIndexNear(const std::vector<DifficultyInfo>& diffs, int key){
    int best = 0, bestD = 1 << 30;
    for(size_t i = 0; i < diffs.size(); i++){
        const int d = std::abs(diffKeyAt(diffs, i) - key);
        if(d < bestD){ bestD = d; best = static_cast<int>(i); }
    }
    return best;
}

//プロトタイプ宣言
std::vector<GenreInfo> scanScoreFolder(const std::string& baseDir);
void draw_GenreList(SDL_Renderer* renderer, TTF_Font* font, std::vector<GenreInfo>& categories,size_t genreCursor, bool isSongMode, SDL_Rect* outSelectedGenreRect);
void draw_SongList(SDL_Renderer* renderer, TTF_Font* font, std::vector<SongInfo>& songList, size_t songCursor, SelectMode currentMode, const SDL_Rect* priorityRect);
void draw_songDetail(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, const SongInfo& song, double animation, const DifficultyInfo* diff, double chartAnim);
SongInfo parseScoreFile(const std::filesystem::path& filePath);
void draw_ListsInPanels(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont,
                        std::vector<GenreInfo>& categories, size_t genreCursor, size_t songCursor,
                        SelectMode currentMode, PanelWindow& genrePanel, PanelWindow& songPanel);
SDL_Texture* createFallbackJacket(SDL_Renderer* renderer, TTF_Font* font);
class SelectBackground;
void draw_Jacket(SDL_Renderer* renderer, TTF_Font* labelFont, JacketManager& jm, const SongInfo& song, SelectMode currentMode,
                 SelectBackground& blurSource);
void destroySongLayer();
static void clearTextCache();
static bool hitBandLeftEdge(const JacketManager& jm, int mx, int my);
static double bandLoadTravel();
static double loadMax();

void destroyJackets(JacketManager& jm);
void draw_DifficultyBadge(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, const std::vector<DifficultyInfo>& diffs, int index, double animation, double slide);
void draw_DetailWindows(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, const SongInfo& song, int diffIndex,
                        const DifficultyInfo* diff, double animation, double slide, double chartAnim, bool songMode);
void draw_JacketVisualizer(SDL_Renderer* renderer, const JacketManager& jm, const JacketSpectrum& viz);
void sortAllSongs(GenreInfo& all, SortKey key, bool descending, int difficultyCursor, int& songCursor);
std::vector<GenreInfo> buildSortedCategories(const std::vector<GenreInfo>& base, GenreSort mode);
void draw_SortWindow(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, bool songMode, bool overlayOpen);
void draw_SortOverlay(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, const SortOverlay& ov);
void destroySortLayers();
void draw_LockAsk(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, const LockAsk& ask);
// 星座の選曲（ファイルの最後）
// 星の種類：ジャンル・曲・まとまり（ALL の 10 曲以上）・並べ替えの選択肢（上の段：方式、下の段：昇順／降順）
enum class StarKind{ Genre, Song, Group, SortMethod, SortOrder };
struct StarHit{ int index; SDL_FRect rect; StarKind kind; };
struct StarSnap{ float x, y, size; SDL_Texture* img; float alpha; bool orbit; };
struct StarState{
    std::vector<StarHit> hits;      // このフレームで描いた星の押せる所（手前の星が後ろ）
    float genreX = 0, genreY = 0;   // 選んでいるジャンルの星の画面の位置（押したとき、ここから真ん中へ寄る）
    std::vector<StarSnap> snap;     // 最後に描いた星（入れ替わるとき、ここから分解して Cube へ吸い込まれる）
    Uint32 transTick = 0;           // 入れ替わりの始まり（0 = 入れ替わりなし）：今の星が吸い込まれてから、新しい星が霧散する
    // ALL
    int  allPage = 0;               // 何ページ目か（1 ページにまとまり 3 つ）
    int  allPages = 1;
    int  allExpand = -1;            // 開いているまとまり（10 曲以上のまとまりを押したとき。−1 = 開いていない）
    std::string allExpandName;
    std::vector<int> visibleSongs;  // 今見えている曲（キーで選ぶ順）
    unsigned pickSeed = 1;          // ALL のピックアップ曲を選ぶ種（星が入れ替わるたびに変わる）
    // 並べ替え
    bool sortOpen = false;          // 並べ替えの選択肢を出しているか（曲の星は一時的に消える）
};
void draw_Constellation(SDL_Renderer* renderer, TTF_Font* labelFont, JacketManager& jm, std::vector<GenreInfo>& categories,
                        int genreCursor, int songCursor, bool songMode, double songEl, double genreEl,
                        float fromX, float fromY, int hover, double leaveQ, StarState& st,
                        SortKey sortKey, bool sortDesc, int diffCursor);
void draw_SortMark(SDL_Renderer* renderer, TTF_Font* labelFont, bool songMode, SortKey key, bool desc, bool open);
void draw_AllArrows(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, const StarState& st);
static SDL_Rect g_hitSortMark = {0, 0, 0, 0}, g_hitAllPrev = {0, 0, 0, 0}, g_hitAllNext = {0, 0, 0, 0};
static std::vector<int>* g_allVisibleSongs = nullptr;   // ALL：キーで選べる曲（今見えている曲。moveCursor が使う）
void draw_SongWindow(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, JacketManager& jm,
                     const SongInfo& song, int diffIndex, bool autoplay, double openMs);
void destroySongWindow();
static SDL_Rect g_hitPlay = {0, 0, 0, 0}, g_hitAuto = {0, 0, 0, 0}, g_hitPreviewBtn = {0, 0, 0, 0}, g_hitSetting = {0, 0, 0, 0};   // 曲のウィンドウのボタン

//メイン関数
// ジャンルの中で一番時期が早い曲（譜面ファイルの更新日時が一番古い曲）の番号。曲が無ければ -1
//   ジャンルを選んでいる間の背景に使う（並べ替えても同じ曲になる）
static int earliestSongIndex(const GenreInfo& genre){
    int best = -1;
    for(int i = 0; i < static_cast<int>(genre.songList.size()); i++){
        if(best < 0 || genre.songList[i].fileTime < genre.songList[best].fileTime) best = i;
    }
    return best;
}

GameScene selectSongScene(SDL_Window* window, SDL_Renderer* renderer, std::string& outSelectedScorePath, int& outSelectedDifficulty, PlayerSettings& playerSettings, bool& outAutoplay, SDL_Texture* targetTex){
    const std::vector<GenreInfo> baseCategories = [](){
        std::vector<GenreInfo> b = scanScoreFolder("scores");
        int order = 0;
        for(auto& g : b) for(auto& song : g.songList) song.baseOrder = order++;   // 並べ替えの「デフォルト」（フォルダの順）
        return b;
    }();
    g_shopCat = loadShopCatalog();
    g_shopSv  = loadShopSave();
    LockAsk lockAsk;
    if(baseCategories.empty()){
        std::cout << "[エラー]曲がねぇ\n";
        return GameScene::Shutdown;
    }
    std::vector<GenreInfo> categories = buildSortedCategories(baseCategories, g_genreSort);

    {
        GenreInfo all;
        all.genreName = "ALL";
        all.isAll = true;
        for(const auto& genre : baseCategories){
            all.songList.insert(all.songList.end(), genre.songList.begin(), genre.songList.end());
        }
        int unusedCursor = 0;
        sortAllSongs(all, SortKey::Default, false, 0, unusedCursor);   // ALL もフォルダの順から
        categories.insert(categories.begin(), all);
    }

    {
        GenreInfo tutorial;
        tutorial.genreName = "チュートリアル";
        tutorial.isTutorial = true;

        SongInfo hint;                                  // 曲リストの描画が曲を1つ必要とするため
        hint.title = "ENTER で開始";
        hint.scorePath = "tutorial/tutorial.json";      // 台本のパス
        tutorial.songList.push_back(hint);

        categories.push_back(tutorial);                 // 最後に追加。先頭にするなら begin() へ insert
    }

    SelectMode currentMode = SelectMode::SelectGenre;
    int genreCursor = 0;
    int songCursor = 0;
    int difficultyCursor = 0;   // プレイヤーが選んだ難易度の「順番」（曲を移っても維持する）

    if(g_selectMemory.hasLast){
        for(size_t gi = 0; gi < categories.size(); gi++){
            if(categories[gi].isTutorial) continue;
            if(categories[gi].genreName != g_selectMemory.genreName) continue;

            for(size_t si = 0; si < categories[gi].songList.size(); si++){
                if(categories[gi].songList[si].scorePath == g_selectMemory.scorePath){
                    genreCursor = static_cast<int>(gi);
                    songCursor = static_cast<int>(si);
                    difficultyCursor = g_selectMemory.difficultyCursor;
                    currentMode = SelectMode::SelectSong;
                    break;
                }
            }
        }
    }

    SortKey& sortKey = g_songSortKey;
    bool& sortDescending = g_songSortDesc;
    if(g_songSortChosen){
        for(auto& g : categories){
            if(g.isTutorial) continue;
            int unused = 0;
            sortAllSongs(g, sortKey, sortDescending, difficultyCursor, unused);
        }
        if(currentMode == SelectMode::SelectSong && !categories[genreCursor].isTutorial){
            for(size_t si = 0; si < categories[genreCursor].songList.size(); si++){
                if(categories[genreCursor].songList[si].scorePath == g_selectMemory.scorePath) songCursor = static_cast<int>(si);
            }
        }
    }
    SortOverlay sortOv;

    if(!g_selectMemory.hasLast){
        std::unordered_map<int, int> keyCount;
        for(const auto& so : categories.front().songList){
            for(size_t di = 0; di < so.difficulties.size(); di++) keyCount[diffKeyAt(so.difficulties, di)]++;
        }
        int bestCount = 0;
        for(const auto& kv : keyCount){
            if(kv.second > bestCount || (kv.second == bestCount && kv.first < difficultyCursor)){
                bestCount = kv.second;
                difficultyCursor = kv.first;
            }
        }
    }

    std::vector<GenreInfo> fullCategories = categories;

    auto currentSongPath = [&]() -> std::string{
        const auto& list = categories[genreCursor].songList;
        if(categories[genreCursor].isTutorial || list.empty()) return "";
        return list[std::clamp(songCursor, 0, static_cast<int>(list.size()) - 1)].scorePath;
    };

    auto applyDiffFilter = [&](const std::string& keepPath){
        for(size_t gi = 0; gi < categories.size() && gi < fullCategories.size(); gi++){
            if(fullCategories[gi].isTutorial) continue;
            std::vector<SongInfo> list;
            for(const auto& so : fullCategories[gi].songList){
                if(so.difficulties.empty() || diffIndexExact(so.difficulties, difficultyCursor) >= 0) list.push_back(so);
            }
            if(list.empty()) list = fullCategories[gi].songList;
            for(auto& so : list){
                for(const auto& old : categories[gi].songList){
                    if(old.scorePath != so.scorePath) continue;
                    so.currentScale = old.currentScale;
                    so.currentX = old.currentX;
                    so.currentY = old.currentY;
                    so.positionInittailized = old.positionInittailized;
                    break;
                }
            }
            categories[gi].songList = std::move(list);
        }
        songCursor = 0;
        const auto& cur = categories[genreCursor].songList;
        for(size_t si = 0; si < cur.size(); si++){
            if(cur[si].scorePath == keepPath){ songCursor = static_cast<int>(si); break; }
        }
    };
    applyDiffFilter((currentMode == SelectMode::SelectSong) ? g_selectMemory.scorePath : std::string());

    auto rebuildCategories = [&](){
        const std::string keepName = categories[genreCursor].genreName;
        GenreInfo allCopy, tutCopy;
        for(const auto& g : fullCategories){
            if(g.isAll) allCopy = g;
            if(g.isTutorial) tutCopy = g;
        }
        fullCategories = buildSortedCategories(baseCategories, g_genreSort);
        fullCategories.insert(fullCategories.begin(), allCopy);
        fullCategories.push_back(tutCopy);
        if(g_songSortChosen){
            for(auto& g : fullCategories){
                if(g.isTutorial) continue;
                int unused = 0;
                sortAllSongs(g, sortKey, sortDescending, difficultyCursor, unused);
            }
        }
        categories = fullCategories;
        genreCursor = 0;
        for(size_t gi = 0; gi < categories.size(); gi++){
            if(categories[gi].genreName == keepName){ genreCursor = static_cast<int>(gi); break; }
        }
        applyDiffFilter("");
    };
    auto applySongSort = [&](){
        g_songSortChosen = true;
        if(categories[genreCursor].isTutorial) return;
        const std::string keep = currentSongPath();
        for(auto& g : fullCategories){
            if(g.isTutorial) continue;
            int unused = 0;
            sortAllSongs(g, sortKey, sortDescending, difficultyCursor, unused);
        }
        applyDiffFilter(keep);
    };
    auto openSortOverlay = [&](){
        sortOv = SortOverlay{};
        sortOv.open = true;
        sortOv.openTick = SDL_GetTicks();
        sortOv.songMode = (currentMode == SelectMode::SelectSong);
        if(sortOv.songMode){
            sortOv.cursor = (sortKey == SortKey::Level) ? 0 : 1;
            sortOv.desc = sortDescending;
        }
        else{
            sortOv.cursor = static_cast<int>(g_genreSort);
        }
    };
    auto decideSortOverlay = [&](){
        if(sortOv.songMode){
            sortKey = (sortOv.cursor == 0) ? SortKey::Level : SortKey::Title;
            sortDescending = sortOv.desc;
            applySongSort();
        }
        else{
            g_genreSort = static_cast<GenreSort>(std::clamp(sortOv.cursor, 0, 2));
            rebuildCategories();
        }
        sortOv.closing = true;
        sortOv.closeTick = SDL_GetTicks();
    };
    auto cancelSortOverlay = [&](){
        sortOv.closing = true;
        sortOv.closeTick = SDL_GetTicks();
    };

    TTF_Font* font = TTF_OpenFont("fonts/prac.ttf", 40);
    TTF_Font* sub_font = TTF_OpenFont("fonts/prac.ttf", 35);
    TTF_Font* label_font = TTF_OpenFont("fonts/prac.ttf", 24);
    if(!font || !sub_font || !label_font){
        std::cout << "選曲画面のフォント読込失敗\n";
        return GameScene::Shutdown;
    }

    PanelWindow genrePanel;
    genrePanel.title = "GENRE";
    PanelWindow songPanel;
    songPanel.title = "MUSIC";

    Mix_Music* bgm = nullptr;
    std::string currentPlayPath = "";
    double currentPreviewMs = -1.0;   // 今鳴らしている試聴の開始位置（-1 = 試聴ではない）
    SongPreview preview;
    std::string dafaultBgmPath = "sounds/十番街、雨【シティ探索BGM】.mp3";
        Mix_VolumeMusic(static_cast<int>(playerSettings.bgmVolume * MIX_MAX_VOLUME / 100.0));

    double detailAnimation = 0.0;
    double chartAnimation = 0.0;   // 譜面製作者の行の表示量 (0.0〜1.0)
    double diffSlide = 0.0;        // 難易度切替時のスライド量 (-1.0〜1.0、0で停止)

    auto setDifficulty = [&](int next){
        if(next == difficultyCursor) return;
        const auto& diffs = categories[genreCursor].songList[songCursor].difficulties;
        const int current = diffs.empty() ? difficultyCursor : diffKeyAt(diffs, diffIndexNear(diffs, difficultyCursor));
        diffSlide = (next > current) ? 1.0 : -1.0;
        g_diffPrevCursor = current;
        g_diffChangeTick = SDL_GetTicks();
        const std::string keep = currentSongPath();
        difficultyCursor = next;
        g_listDiffCursor = next;
        if(sortKey == SortKey::Level){
            for(auto& g : fullCategories){
                if(g.isTutorial || !(g.isAll || g_songSortChosen)) continue;
                int unused = 0;
                sortAllSongs(g, sortKey, sortDescending, difficultyCursor, unused);
            }
        }
        applyDiffFilter(keep);
    };

    auto moveCursor = [&](int dir){
        if(currentMode == SelectMode::SelectGenre){
            int n = static_cast<int>(categories.size());
            genreCursor = (genreCursor + dir + n) % n;
        }
        else if(currentMode == SelectMode::SelectSong){
            // ALL：今見えている曲（このページ・開いているまとまり）の中だけで選ぶ
            if(categories[genreCursor].isAll && g_allVisibleSongs && !g_allVisibleSongs->empty()){
                const auto& vis = *g_allVisibleSongs;
                int k = 0;
                for(size_t i = 0; i < vis.size(); i++) if(vis[i] == songCursor) k = static_cast<int>(i);
                const int n = static_cast<int>(vis.size());
                songCursor = vis[(k + dir + n) % n];
                return;
            }
            int n = static_cast<int>(categories[genreCursor].songList.size());
            songCursor = (songCursor + dir + n) % n;
        }
    };

    bool running = true;
    SDL_Event e;
    GameScene nextScene = GameScene::Shutdown;

    if(targetTex != nullptr){
        SDL_SetRenderTarget(renderer, targetTex);

        SDL_SetRenderDrawColor(renderer, 15, 15, 25, 255);
        SDL_RenderClear(renderer);

        g_hitGenre = g_hitSong = g_hitDiffL = g_hitDiffR = SDL_Rect{0, 0, 0, 0};   // このフレームで描いた物だけ押せる
        draw_ListsInPanels(renderer, font, label_font, categories, genreCursor, songCursor,
                           currentMode, genrePanel, songPanel);
        
        SDL_SetRenderTarget(renderer, NULL);

        TTF_CloseFont(font);
        TTF_CloseFont(sub_font);
        TTF_CloseFont(label_font);
        return GameScene::Select;
    }

    JacketManager jackets;
    jackets.fallback = createFallbackJacket(renderer, font);

    JacketSpectrum visualizer(12);   // バーの本数（少ないほど1本が太くなる）
    visualizer.start();

    SelectBackground selectBg;
    selectBg.init(renderer);
    SettingsPanel settings;
    settings.init(playerSettings);

    // ===== メニュー画面とのつなぎ =====
    //   ・メニューから来たとき（g_sceneHandoff）：ジャンルのウィンドウが Cube から作り出されて（QuarryReveal.h）、
    //     背景が土台の色（メニューの背景）から、選んでいる曲のぼかしへなめらかに変わる
    //   ・ジャンル選択中の ESC：ジャンルのウィンドウがグリッチで消え、背景も土台の色へ戻ってから、メニューへ
    //     （メニューでは、そのあとメニューのウィンドウが下から上がってくる）
    //   ・真ん中の台座と立方体は、どちらの画面でも同じ位置・同じ回り方なので、そのまま続いて見える
    constexpr double GENRE_IN_MS  = QuarryReveal::TOTAL_MS;   // メニューから来たとき：ジャンルのウィンドウを Cube から作り出す長さ
    constexpr double BG_IN_MS     = 600.0;   //                         背景が変わる長さ
    constexpr double TO_MENU_MS   = 260.0;   // メニューへ戻るとき：ジャンルのウィンドウが消える・背景が戻る長さ
    const bool fromMenu = (g_sceneHandoff == SceneHandoff::MenuToSelect);
    // 背景の球：メニュー以外（リザルトなど）から来たときは、Cube のレーザーで作り直す（メニューから来たときは、もうできている）
    if(!fromMenu) sphereStartReveal(150.0);
    g_sceneHandoff = SceneHandoff::None;
    const Uint32 sceneEnterTick = SDL_GetTicks();
    bool toMenu = false;                     // メニューへ戻る途中か
    Uint32 toMenuTick = 0;

    // 🌟 追加: ランキング表示

    // ===== 星座の選曲の状態 =====
    StarState stars;
    bool   songWinOpen = false;           // 曲のウィンドウを開いているか
    Uint32 songWinTick = 0;               // 開いた時刻（Cube から作り出す）
    bool   autoplayOn = false;            // 曲のウィンドウの AUTO
    SelectMode lastMode = currentMode;
    Uint32 songModeTick = SDL_GetTicks() - 100000;   // 曲の星座に入った時刻（ジャンルの星が寄って開く → 曲の枝が伸びる）
    Uint32 genreModeTick = SDL_GetTicks();           // ジャンルの星座になった時刻（Cube から枝が伸びる）
    float  expandFromX = 0.0f, expandFromY = 0.0f;   // 押したジャンルの星の位置
    auto openSongWin = [&](){
        songWinOpen = true;
        songWinTick = SDL_GetTicks();
    };
    // 星の入れ替え：今の星が Cube に吸い込まれてから、新しい星が霧散する
    auto restartStars = [&](){ stars.transTick = SDL_GetTicks(); stars.pickSeed = SDL_GetTicks() | 1u; };
    auto inAllSongs = [&](){
        return currentMode == SelectMode::SelectSong && categories[genreCursor].isAll && !categories[genreCursor].isTutorial;
    };
    // ALL のページをめくる（d = +1 / −1。最後の次は最初へ）
    auto changeAllPage = [&](int d){
        if(!inAllSongs() || stars.sortOpen || songWinOpen) return;
        if(stars.allExpand >= 0){ stars.allExpand = -1; restartStars(); return; }
        if(stars.allPages <= 1) return;
        stars.allPage = (stars.allPage + d + stars.allPages) % stars.allPages;
        restartStars();
    };
    // 並べ替えの選択肢を出す／しまう
    auto toggleSortMarks = [&](){
        if(categories[genreCursor].isTutorial && currentMode == SelectMode::SelectSong) return;
        stars.sortOpen = !stars.sortOpen;
        songWinOpen = false;
        restartStars();
    };
    // 方式を決める（曲の星座：デフォルト・レベル・曲名・スコア、ジャンルの星座：ジャンルの並べ方）
    static const SortKey SORT_KEY_ORDER[4] = {SortKey::Default, SortKey::Level, SortKey::Title, SortKey::Score};
    auto chooseSortMethod = [&](int i){
        if(currentMode == SelectMode::SelectSong){
            sortKey = SORT_KEY_ORDER[std::clamp(i, 0, 3)];
            applySongSort();
            stars.allPage = 0;
            stars.allExpand = -1;
        }
        else{
            g_genreSort = static_cast<GenreSort>(std::clamp(i, 0, 2));
            rebuildCategories();
        }
    };
    auto sortMethodIndex = [&]() -> int{
        if(currentMode != SelectMode::SelectSong) return static_cast<int>(g_genreSort);
        for(int i = 0; i < 4; i++) if(SORT_KEY_ORDER[i] == sortKey) return i;
        return 0;
    };
    auto chooseSortOrder = [&](bool desc){
        if(currentMode != SelectMode::SelectSong || sortDescending == desc) return;
        sortDescending = desc;
        applySongSort();
        stars.allPage = 0;
        stars.allExpand = -1;
    };
    spherePanelsBegin();   // ウィンドウ（パネル）は使わないが、最初の向きへ吸い付くように

    while(running){
        // メニューへ戻る動きが終わったら、メニューへ
        if(toMenu && SDL_GetTicks() - toMenuTick >= TO_MENU_MS){
            g_sceneHandoff = SceneHandoff::SelectToMenu;   // メニューで、ウィンドウを下から上げる
            nextScene = GameScene::Menu;
            running = false;
            break;
        }
        {
            // ジャンルのウィンドウの出方
            const double inT  = fromMenu ? std::min(1.0, (SDL_GetTicks() - sceneEnterTick) / GENRE_IN_MS) : 1.0;
            const double outT = toMenu ? std::min(1.0, (SDL_GetTicks() - toMenuTick) / TO_MENU_MS) : 0.0;
            g_genreAppear = toMenu ? (1.0 - outT) : inT;
            g_genreAppearing = !toMenu;   // 出てくる途中は Cube から作り出す、消える途中はグリッチ
        }

        std::string targetMusicPath = dafaultBgmPath;
        double targetPreviewMs = -1.0;   // -1 = 試聴しない（デフォルト BGM を普通にループ）

        if(currentMode == SelectMode::SelectSong){
            const SongInfo& currentSong = categories[genreCursor].songList[songCursor];

            if(!currentSong.audioExtName.empty() && std::filesystem::exists("sounds/" + currentSong.audioExtName)){
                targetMusicPath = "sounds/" + currentSong.audioExtName;
            }
            else{
                std::string songTitle = categories[genreCursor].songList[songCursor].title;
                std::string musicPath = "sounds/" + songTitle;
                if(std::filesystem::exists((musicPath + ".mp3"))){
                    targetMusicPath = musicPath + ".mp3";
                }
                else if(std::filesystem::exists((musicPath + ".wav"))){
                    targetMusicPath = musicPath + ".wav";
                }
            }

            if(targetMusicPath != dafaultBgmPath){
                targetPreviewMs = currentSong.previewStartMs;   // 曲が見つかったときだけ試聴
            }

            detailAnimation += (1.0 - detailAnimation) * 0.12;
        }
        else{
            detailAnimation += (0.0 - detailAnimation) * 0.12;
        }

        // 曲選択中は譜面製作者の行も出す
        double chartTarget = (currentMode == SelectMode::SelectSong) ? 1.0 : 0.0;
        chartAnimation += (chartTarget - chartAnimation) * 0.15;
        diffSlide += (0.0 - diffSlide) * 0.2;

        // 曲が変わった、または同じ音源でも試聴位置が違う譜面に移ったら鳴らし直す
        if(targetMusicPath != currentPlayPath || targetPreviewMs != currentPreviewMs){
            preview.stop();   // 解放する曲を試聴が触らないように、先に止める
            if(bgm){
                Mix_HaltMusic();
                Mix_FreeMusic(bgm);
                bgm = nullptr;
            }

            bgm = Mix_LoadMUS(targetMusicPath.c_str());
            if(bgm){
                if(targetPreviewMs >= 0.0){
                    preview.start(bgm, targetPreviewMs);   // 開始位置からフェードイン
                }
                else{
                    Mix_PlayMusic(bgm, -1);                // デフォルト BGM は今まで通り
                }
                currentPlayPath = targetMusicPath;
                currentPreviewMs = targetPreviewMs;
            }
            else{
                std::cout << "[警告]音楽の読込失敗: " << targetMusicPath << "\n";
            }
        }
        preview.update();   // 10秒たったらフェードアウト → 止まったら開始位置から再開

        while(SDL_PollEvent(&e) != 0){
            if(e.type == SDL_QUIT){
                running = false;
                nextScene = GameScene::Shutdown;
            }
            sphereHandleEvent(e);   // 背景の球をつかんでいる間の動き・離したとき（SphereBackdrop.h）
            if(toMenu) continue;   // メニューへ戻る途中は操作を受け付けない

            // 「楽曲を解放する必要があります」のウィンドウ：←→ で選ぶ・ENTER で決定・ESC で閉じる（マウスも）
            if(lockAsk.open){
                if(lockAsk.closing) continue;
                auto decideLock = [&](){
                    if(lockAsk.cursor == 0){
                        // SHOP へ：戻ってきたとき同じ曲を選んでいるように覚えておく
                        g_selectMemory.hasLast = true;
                        g_selectMemory.genreName = categories[genreCursor].genreName;
                        g_selectMemory.scorePath = categories[genreCursor].songList[songCursor].scorePath;
                        g_selectMemory.difficultyCursor = difficultyCursor;
                        g_shopReturnScene = GameScene::Select;
                        g_shopFocusFolder = lockAsk.folder;
                        g_shopFocusSong = lockAsk.shopId;
                        nextScene = GameScene::Shop;
                        running = false;
                    }
                    else{
                        lockAsk.closing = true;
                        lockAsk.closeTick = SDL_GetTicks();
                    }
                };
                if(e.type == SDL_KEYDOWN && !e.key.repeat){
                    switch(e.key.keysym.sym){
                        case SDLK_LEFT:  lockAsk.cursor = 0; break;
                        case SDLK_RIGHT: lockAsk.cursor = 1; break;
                        case SDLK_RETURN:
                        case SDLK_KP_ENTER: decideLock(); break;
                        case SDLK_ESCAPE: lockAsk.cursor = 1; decideLock(); break;
                        default: break;
                    }
                }
                else if(e.type == SDL_MOUSEMOTION){
                    for(int b = 0; b < 2; b++) if(pointIn(g_hitLockBtn[b], e.motion.x, e.motion.y)) lockAsk.cursor = b;
                }
                else if(e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT){
                    for(int b = 0; b < 2; b++){
                        if(pointIn(g_hitLockBtn[b], e.button.x, e.button.y)){ lockAsk.cursor = b; decideLock(); break; }
                    }
                }
                continue;
            }

            if(sortOv.open){
                if(sortOv.closing) continue;
                const int cardCount = sortOv.songMode ? 2 : 3;
                if(e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT){
                    const int mx = e.button.x, my = e.button.y;
                    bool hit = false;
                    for(int c = 0; c < cardCount; c++){
                        if(pointIn(g_hitSortCard[c], mx, my)){ sortOv.cursor = c; decideSortOverlay(); hit = true; break; }
                    }
                    if(!hit && sortOv.songMode){
                        if(pointIn(g_hitSortOrder[0], mx, my)){ sortOv.desc = false; hit = true; }
                        else if(pointIn(g_hitSortOrder[1], mx, my)){ sortOv.desc = true; hit = true; }
                    }
                }
                if(e.type == SDL_KEYDOWN){
                    switch(e.key.keysym.sym){
                        case SDLK_LEFT:   sortOv.cursor = (sortOv.cursor + cardCount - 1) % cardCount; break;
                        case SDLK_RIGHT:  sortOv.cursor = (sortOv.cursor + 1) % cardCount; break;
                        case SDLK_UP:
                        case SDLK_DOWN:   if(sortOv.songMode) sortOv.desc = !sortOv.desc; break;
                        case SDLK_RETURN: decideSortOverlay(); break;
                        case SDLK_ESCAPE: cancelSortOverlay(); break;
                        default: break;
                    }
                }
                continue;
            }

            // 並べ替えの選択肢を出している間のキー：←→ 方式、↑↓ 昇順／降順、ENTER・ESC でしまう
            if(stars.sortOpen && e.type == SDL_KEYDOWN && !settings.isOpen() && !e.key.repeat){
                const bool songMode = (currentMode == SelectMode::SelectSong);
                const int nm = songMode ? 4 : 3;
                switch(e.key.keysym.sym){
                    case SDLK_LEFT:  chooseSortMethod((sortMethodIndex() + nm - 1) % nm); break;
                    case SDLK_RIGHT: chooseSortMethod((sortMethodIndex() + 1) % nm); break;
                    case SDLK_UP:    chooseSortOrder(false); break;
                    case SDLK_DOWN:  chooseSortOrder(true); break;
                    case SDLK_RETURN:
                    case SDLK_KP_ENTER:
                    case SDLK_ESCAPE: toggleSortMarks(); break;
                    default: break;
                }
                continue;
            }

            // 真ん中の立方体をクリック：台座と立方体が勢いよく回り、Cube の数のウィンドウを開く／閉じる
            if(e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && !settings.isOpen()){
                const int mx = e.button.x, my = e.button.y;
                const bool songMode = (currentMode == SelectMode::SelectSong);
                // 真ん中の立方体の当たり判定：このクリックの位置（e.button）で調べる
                //   ※ 前は g_sphereRawX/Y を使っていたが、この画面では sphereMapEvent を呼んでいないので、その値が更新されず
                //     （メニュー画面で最後にクリックした位置のまま）、Cube を押しても当たらなかった。
                //     選曲画面は球の上にパネルを貼っていない（spherePanelAdd を呼ばない）ので、e.button の位置がそのまま本当の画面の位置
                const bool cubeHit = hitShowcaseCube(mx, my);
                if(!cubeHit && !songWinOpen && pointIn(g_hitSortMark, mx, my)){
                    toggleSortMarks();   // 並べ替えのマーク：星を一時的に吸い込んで、方式・昇順／降順の星を出す（もう一度押すと戻る）
                }
                else if(!cubeHit && !songWinOpen && pointIn(g_hitAllPrev, mx, my)){
                    changeAllPage(-1);   // ALL：前のページ
                }
                else if(!cubeHit && !songWinOpen && pointIn(g_hitAllNext, mx, my)){
                    changeAllPage(+1);   // ALL：次のページ
                }
                else if(cubeHit && !songWinOpen && camIsOff()){
                    // Cube を押す（見回して向きがずれているとき）：元の整った向きへ戻す
                    startCamReset();
                    g_showcase.boost = std::min(SPIN_BOOST_MAX, g_showcase.boost + SPIN_BOOST_ADD);
                }
                else if(cubeHit && (songMode || stars.sortOpen) && !songWinOpen){
                    // Cube を押す：並べ替えの選択肢をしまう → 開いたまとまりを閉じる → 曲の星を Cube に吸い込んで、ジャンルの星座へ戻る
                    pushKey(SDLK_ESCAPE);
                }
                else if(cubeHit){
                    countShowcaseClick();   // 0.3 秒以内の連打を数える（20 回で十二面体）
                    g_showcase.boost = std::min(SPIN_BOOST_MAX, g_showcase.boost + SPIN_BOOST_ADD);
                    g_showcase.windowOpen = !g_showcase.windowOpen;
                }
                else if(songWinOpen){
                    // 曲のウィンドウ：ボタン・難易度のマーク。ウィンドウの外を押すと閉じる
                    if(pointIn(g_hitPlay, mx, my))            pushKey(SDLK_RETURN);
                    else if(pointIn(g_hitAuto, mx, my))       autoplayOn = !autoplayOn;
                    else if(pointIn(g_hitPreviewBtn, mx, my)) currentPlayPath.clear();   // 試聴を最初から鳴らし直す
                    else if(pointIn(g_hitSetting, mx, my))    settings.open(playerSettings);
                    else{
                        bool onMark = false;
                        const auto& diffs = categories[genreCursor].songList[songCursor].difficulties;
                        for(size_t mi = 0; mi < g_hitDiffMarks.size(); mi++){
                            if(pointIn(g_hitDiffMarks[mi], mx, my)){
                                onMark = true;
                                if(mi < diffs.size()) setDifficulty(diffKeyAt(diffs, mi));
                                break;
                            }
                        }
                        if(!onMark && !pointIn(SDL_Rect{360, 90, 1200, 830}, mx, my)) songWinOpen = false;
                    }
                }
                else{
                    // 星を押す（手前の星から調べる）：ジャンル → 曲の星座へ、曲 → 曲のウィンドウ
                    int hitStar = -1;
                    StarKind hitKind = StarKind::Genre;
                    for(auto it = stars.hits.rbegin(); it != stars.hits.rend(); ++it){
                        const SDL_FRect& r = it->rect;
                        if(mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h){ hitStar = it->index; hitKind = it->kind; break; }
                    }
                    if(hitStar >= 0 && hitKind == StarKind::SortMethod){
                        chooseSortMethod(hitStar);
                    }
                    else if(hitStar >= 0 && hitKind == StarKind::SortOrder){
                        chooseSortOrder(hitStar == 1);
                    }
                    else if(hitStar >= 0 && hitKind == StarKind::Group){
                        stars.allExpand = hitStar;   // 10 曲以上のまとまり：その曲だけの星座を開く
                        restartStars();
                        startCamReset();             // 開くときは、元の整った向きに戻す
                    }
                    else if(hitStar >= 0 && hitKind == StarKind::Genre && !songMode){
                        genreCursor = hitStar;
                        pushKey(SDLK_RETURN);
                    }
                    else if(hitStar >= 0 && hitKind == StarKind::Song && songMode){
                        songCursor = hitStar;
                        openSongWin();
                    }
                    else{
                        g_camReset.active = false;  // 向きを戻している途中でも、つかんだらそこでやめる
                        sphereDragBegin(mx, my);   // 何も無い所：背景の球をつかんで見回す
                    }
                }
            }
            if(e.type == SDL_MOUSEMOTION && !jackets.dragging && currentMode == SelectMode::SelectSong && !settings.isOpen()){
                for(size_t mi = 0; mi < g_hitDiffMarks.size(); mi++){
                    if(pointIn(g_hitDiffMarks[mi], e.motion.x, e.motion.y)){
                        const auto& diffs = categories[genreCursor].songList[songCursor].difficulties;
                        if(mi < diffs.size() && diffIndexNear(diffs, difficultyCursor) != static_cast<int>(mi)) setDifficulty(diffKeyAt(diffs, mi));
                        break;
                    }
                }
            }
            // ロード：つかんでいる間は、右へ動かした分だけ進む（最大 LOAD_MAX = 99.9%）
            if(e.type == SDL_MOUSEMOTION && jackets.dragging){
                const double travel = bandLoadTravel();   // 左の辺が右の辺に着くまでの距離
                jackets.load = std::clamp((e.motion.x - jackets.dragStartX) / travel, 0.0, loadMax());
            }
            // 離したとき：99.9% まで来ていれば ENTER と同じ（ロード画面へ）。足りなければ 0 に戻る
            if(e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT && jackets.dragging){
                jackets.dragging = false;
                if(jackets.load >= loadMax() - 1e-9 && currentMode == SelectMode::SelectSong) pushKey(SDLK_RETURN);
                jackets.load = 0.0;
            }

            if(e.type == SDL_MOUSEWHEEL){
                int wheelY = e.wheel.y;
                if(e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) wheelY = -wheelY;   // ナチュラルスクロール対策

                if(wheelY > 0)      moveCursor(-1);   // 奥に回す = 上へ
                else if(wheelY < 0) moveCursor(+1);   // 手前に回す = 下へ
            }

            if(e.type == SDL_KEYDOWN){
                if(settings.isOpen()){
                    settings.handleKey(e.key, window, renderer, playerSettings);
                    if(settings.consumeCalibrationRequest()){   // 「判定調整」で ENTER
                        nextScene = GameScene::Calibration;
                        running = false;
                    }
                    if(settings.consumeKeyConfigRequest()){      // 「キー設定」で ENTER
                        nextScene = GameScene::KeyConfig;
                        running = false;
                    }
                    if(settings.consumeNoteSettingRequest()){    // 「ノーツの詳細設定」で ENTER
                        nextScene = GameScene::NoteSetting;
                        running = false;
                    }
                    continue;
                }

                bool cursorMoved = false;

                switch(e.key.keysym.sym){
                    case SDLK_ESCAPE:{
                        if(songWinOpen){
                            songWinOpen = false;   // 曲のウィンドウを閉じて、曲の星座へ
                        }
                        else if(inAllSongs() && stars.allExpand >= 0){
                            stars.allExpand = -1;   // 開いたまとまりを閉じて、まとまりの一覧へ
                            restartStars();
                        }
                        else if(currentMode == SelectMode::SelectSong){
                            currentMode = SelectMode::SelectGenre;
                            songCursor = 0;
                        }
                        else if(!toMenu){
                            // ジャンル選択中の ESC：ジャンルのウィンドウがグリッチで消えてから、メニュー画面へ戻る
                            toMenu = true;
                            toMenuTick = SDL_GetTicks();
                        }
                        break;
                    }
                    
                    case SDLK_DOWN:{
                        moveCursor(+1);
                        break;
                    }

                    case SDLK_UP:{
                        moveCursor(-1);
                        break;
                    }

                    case SDLK_LEFT:
                    case SDLK_RIGHT:{
                        // 星座の中では ←→ も星を選ぶ。曲のウィンドウを開いているときだけ難易度を変える
                        if(currentMode == SelectMode::SelectGenre || !songWinOpen){
                            moveCursor(e.key.keysym.sym == SDLK_RIGHT ? +1 : -1);
                            break;
                        }

                        const auto& diffs = categories[genreCursor].songList[songCursor].difficulties;
                        if(diffs.empty()) break;

                        bool toRight = (e.key.keysym.sym == SDLK_RIGHT);
                        int current = diffIndexNear(diffs, difficultyCursor);
                        int next = current + (toRight ? 1 : -1);
                        if(next < 0 || next >= static_cast<int>(diffs.size())) break;
                        setDifficulty(diffKeyAt(diffs, static_cast<size_t>(next)));
                        break;
                    }

                    case SDLK_RETURN:{
                        if(currentMode == SelectMode::SelectGenre){
                            if(categories[genreCursor].isTutorial){
                                outSelectedScorePath = categories[genreCursor].songList[0].scorePath;
                                nextScene = GameScene::Tutorial;
                                running = false;
                                break;
                            }

                            currentMode = SelectMode::SelectSong;
                            songCursor = 0;
                            cursorMoved = true;
                        }
                        else if(currentMode == SelectMode::SelectSong){
                            // 曲の星座：まず曲のウィンドウを開く。ウィンドウでもう一度 ENTER（PLAY）でプレイ
                            if(!songWinOpen){
                                // ALL：今見えている曲が無い（まとめた星だけのページ）ときは、何もしない
                                if(inAllSongs() && std::find(stars.visibleSongs.begin(), stars.visibleSongs.end(), songCursor) == stars.visibleSongs.end()) break;
                                openSongWin();
                                break;
                            }
                            const SongInfo& song = categories[genreCursor].songList[songCursor];
                            if(songLocked(song)){
                                // まだ解放していない：遊ばずに「解放する必要があります」のウィンドウを出す
                                lockAsk = LockAsk{};
                                lockAsk.open = true;
                                lockAsk.openTick = SDL_GetTicks();
                                lockAsk.folder = song.folder;
                                lockAsk.title = song.title;
                                lockAsk.shopId = song.shopId;
                                break;
                            }
                            outSelectedScorePath = song.scorePath;

                            if(song.difficulties.empty()){
                                outSelectedDifficulty = 0;
                            }
                            else{
                                // ←→ で表示している難易度の、JSON 上の元の番号を渡す
                                int idx = diffIndexNear(song.difficulties, difficultyCursor);
                                outSelectedDifficulty = song.difficulties[idx].fileIndex;
                            }

                            SDL_Keymod mod = SDL_GetModState();
                            outAutoplay = (mod & KMOD_CTRL) != 0 || autoplayOn;   // Ctrl+ENTER・AUTO ボタンでオートプレイ
                            g_selectMemory.hasLast = true;
                            g_selectMemory.genreName = categories[genreCursor].genreName;
                            g_selectMemory.scorePath = song.scorePath;
                            g_selectMemory.difficultyCursor = difficultyCursor;
                            nextScene = GameScene::Load;
                            running = false;
                        }
                        break;
                    }

                    case SDLK_F1:{
                        if(currentMode == SelectMode::SelectSong){
                            outSelectedScorePath = categories[genreCursor].songList[songCursor].scorePath;
                        }
                        else{
                            outSelectedScorePath = "";
                        }
                        nextScene = GameScene::ChartCreate;
                        running = false;
                        break;
                    }

                    case SDLK_F2:{
                        if(!e.key.repeat) settings.open(playerSettings);   // 別画面に行かずに開く
                        break;
                    }

                    case SDLK_F3:
                    case SDLK_F4:{
                        if(currentMode != SelectMode::SelectSong || categories[genreCursor].isTutorial || songWinOpen) break;

                        // F3：デフォルト → レベル → 曲名 → スコア → … 　F4：昇順 ⇔ 降順
                        if(e.key.keysym.sym == SDLK_F3) chooseSortMethod((sortMethodIndex() + 1) % 4);
                        else                            chooseSortOrder(!sortDescending);
                        if(inAllSongs()) restartStars();
                        break;
                    }

                    case SDLK_PAGEUP:   changeAllPage(-1); break;
                    case SDLK_PAGEDOWN: changeAllPage(+1); break;
                }
                
                (void)cursorMoved;
            }
        }

        SDL_SetRenderDrawColor(renderer, 15, 15, 25, 255);
        SDL_RenderClear(renderer);

        // 音の解析を先にする（背景のズームとジャケットのビジュアライザーの両方で使う）
        visualizer.update();

        // 背景：曲を選んでいるときは、その曲のジャケットのぼかし。ジャンルを選んでいるときは土台の色だけ
        //   ジャケットの探し方は loadJacketFor と同じ順番
        {
            //   ジャンルを選んでいるときは、そのジャンルの中で一番時期が早い曲（譜面ファイルが一番古い曲）の背景にする
            std::string bgKey;
            std::vector<std::string> bgCandidates;
            const SongInfo* bgSong = nullptr;
            if(currentMode == SelectMode::SelectSong){
                bgSong = &categories[genreCursor].songList[songCursor];
            }
            else if(!categories[genreCursor].isTutorial){
                const int idx = earliestSongIndex(categories[genreCursor]);
                if(idx >= 0) bgSong = &categories[genreCursor].songList[idx];
            }
            if(bgSong){
                bgKey = bgSong->scorePath;
                if(!bgSong->jacket.empty()) bgCandidates.push_back("jackets/" + bgSong->jacket);
                bgCandidates.push_back("jackets/" + bgSong->title + ".png");
                bgCandidates.push_back("jackets/" + bgSong->title + ".jpg");
            }
            selectBg.setSong(renderer, bgKey, bgCandidates);

            // 低音（一番下の LOW_BARS 本の平均）で背景だけズーム。設定の「低音ズーム」が OFF なら大きくしない
            const std::vector<float>& bars = visualizer.bars();
            float low = 0.0f;
            const int n = std::min<int>(SelectBackground::LOW_BARS, static_cast<int>(bars.size()));
            for(int b = 0; b < n; b++) low += bars[b];
            if(n > 0) low /= n;
            selectBg.updateZoom(low, playerSettings.bassZoom);
            selectBg.draw(renderer);

            // メニュー画面とのつなぎ：土台の色（メニューの背景）を上に重ねて、なめらかに切り替える
            //   来たとき：濃さ 1 → 0（だんだん曲のぼかしが見えてくる）、戻るとき：0 → 1
            double cover = 0.0;
            if(toMenu)        cover = std::min(1.0, (SDL_GetTicks() - toMenuTick) / TO_MENU_MS);
            else if(fromMenu) cover = 1.0 - std::min(1.0, (SDL_GetTicks() - sceneEnterTick) / BG_IN_MS);
            if(cover > 0.0){
                cover = cover * cover * (3.0 - 2.0 * cover);   // smoothstep：始めと終わりをゆっくり
                SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(renderer, SelectBackground::BASE_COLOR.r, SelectBackground::BASE_COLOR.g,
                                       SelectBackground::BASE_COLOR.b, static_cast<Uint8>(255.0 * cover));
                SDL_Rect full = {0, 0, SCREEN_W, SCREEN_H};
                SDL_RenderFillRect(renderer, &full);
            }
        }

        // 球の中にいるような線（SphereBackdrop.h）：ぼかしより手前で、ほかの物より奥。メニューの背景と同じなので、つなぎの色の上に描く
        {
            float ox, oy;
            showcaseCubeCenter(ox, oy);   // レーザーは Cube の中心から
            updateCamReset();             // 元の整った向きへ戻している途中なら、背景・Cube・星座が同じ向きになるよう、描く前に進める
            drawSphereBackdrop(renderer, 1.0f, ox, oy);
        }

        // 画面の真ん中の奥：回る台座と立方体（一覧などより先に描くので、一番奥になる）
        draw_CubeShowcase(renderer);

        if(currentMode == SelectMode::SelectSong && (categories[genreCursor].isAll || g_songSortChosen) && !categories[genreCursor].isTutorial){
            songPanel.title = std::string("MUSIC / ")
                            + (sortKey == SortKey::Title ? "TITLE" : sortKey == SortKey::Level ? "LEVEL" : sortKey == SortKey::Score ? "SCORE" : "DEFAULT")
                            + (sortDescending ? " DESC" : " ASC")
                            + "  [F3/F4]";
        }
        else{
            songPanel.title = "MUSIC";
        }

        // ===== 星座（ジャンル・曲の星）=====
        spherePanelsBegin();   // 最初の向きへ吸い付く（範囲の外ならその場に留まる）
        if(currentMode != lastMode){
            stars.sortOpen = false;
            stars.allExpand = -1;
            if(currentMode == SelectMode::SelectSong){
                startCamReset();              // ディレクトリを開くときは、元の整った向きに戻す
                songModeTick = SDL_GetTicks();
                expandFromX = stars.genreX;   // 押したジャンルの星の今の位置から、真ん中へ寄る
                expandFromY = stars.genreY;
                stars.transTick = 0;          // ジャンルの星が寄ってはじける、いつもの入り方
                stars.pickSeed = SDL_GetTicks() | 1u;   // ALL のピックアップ曲を選び直す
                stars.allPage = 0;
            }
            else{
                genreModeTick = SDL_GetTicks();
                songWinOpen = false;
                restartStars();   // 曲の星が分解して Cube に吸い込まれてから、ジャンルの星座が出てくる
            }
            lastMode = currentMode;
        }
        {
            int hover = -1;
            int hmx = 0, hmy = 0;
            SDL_GetMouseState(&hmx, &hmy);
            if(!songWinOpen){
                for(auto it = stars.hits.rbegin(); it != stars.hits.rend(); ++it){
                    const SDL_FRect& r = it->rect;
                    if(hmx >= r.x && hmx < r.x + r.w && hmy >= r.y && hmy < r.y + r.h){
                        // 曲・ジャンルは番号のまま、ほかは負の番号（曲の番号と重ならないように）
                        switch(it->kind){
                            case StarKind::SortMethod: hover = -100 - it->index; break;
                            case StarKind::SortOrder:  hover = -200 - it->index; break;
                            case StarKind::Group:      hover = -1000 - it->index; break;
                            default:                   hover = it->index; break;
                        }
                        break;
                    }
                }
            }
            // メニューへ戻る途中：ジャンルの星が分解して Cube へ吸い込まれる
            const double leaveQ = toMenu ? std::clamp(1.0 - g_genreAppear, 0.0, 1.0) : 0.0;
            draw_Constellation(renderer, label_font, jackets, categories, genreCursor, songCursor,
                               currentMode == SelectMode::SelectSong,
                               static_cast<double>(SDL_GetTicks() - songModeTick), static_cast<double>(SDL_GetTicks() - genreModeTick),
                               expandFromX, expandFromY, hover, leaveQ, stars, sortKey, sortDescending, difficultyCursor);
            g_allVisibleSongs = &stars.visibleSongs;
            // ALL：選んでいる曲が今のページに無ければ、ページの最初の曲を選ぶ
            if(inAllSongs() && !stars.visibleSongs.empty() && !songWinOpen &&
               std::find(stars.visibleSongs.begin(), stars.visibleSongs.end(), songCursor) == stars.visibleSongs.end()){
                songCursor = stars.visibleSongs.front();
            }
        }
        g_hitSort = SDL_Rect{0, 0, 0, 0};
        g_listDiffCursor = difficultyCursor;
        // 並べ替えのマーク（右上）と、ALL のページの矢印（Cube の左右）
        g_hitSortMark = g_hitAllPrev = g_hitAllNext = SDL_Rect{0, 0, 0, 0};
        if(!songWinOpen && !toMenu && !(currentMode == SelectMode::SelectSong && categories[genreCursor].isTutorial)){
            draw_SortMark(renderer, label_font, currentMode == SelectMode::SelectSong, sortKey, sortDescending, stars.sortOpen);
        }
        if(inAllSongs() && !songWinOpen && !stars.sortOpen) draw_AllArrows(renderer, font, label_font, stars);

        // ===== 曲のウィンドウ =====
        g_hitDiffMarks.clear();
        if(songWinOpen && currentMode == SelectMode::SelectSong){
            const SongInfo& song = categories[genreCursor].songList[songCursor];
            draw_SongWindow(renderer, font, label_font, jackets, song, diffIndexNear(song.difficulties, difficultyCursor),
                            autoplayOn, static_cast<double>(SDL_GetTicks() - songWinTick));
        }
        else{
            g_hitPlay = g_hitAuto = g_hitPreviewBtn = g_hitSetting = SDL_Rect{0, 0, 0, 0};
        }

        // 右下の操作説明（今のモードで使えるキーだけを出す）
        //   右端をそろえて2行で出す。設定ウィンドウを開いているときは、その下に隠れる
        {
            const bool songMode = (currentMode == SelectMode::SelectSong);
            const bool sortable = songMode && !categories[genreCursor].isTutorial;
            const std::string line1 = songMode
                ? "[↑↓←→]:曲を選ぶ   [ENTER]:曲のウィンドウ   [ドラッグ]:見回す"
                : "[↑↓←→]:ジャンルを選ぶ   [ENTER]:決定   [ドラッグ]:見回す";
            //   [F1]:譜面作成 は曲を選んでいるときだけ出す（選んでいる曲の譜面を開くため）
            const std::string line2 = std::string(sortable && categories[genreCursor].isAll ? "[PgUp/PgDn]:ページ   " : "")
                + (sortable ? "[F3/F4]:並べ替え   " : "")
                + (songMode ? "[F1]:譜面作成   " : "") + "[F2]:設定   " + (songMode ? "[ESC]:戻る" : "[ESC]:メニュー");

            auto drawRight = [&](const std::string& text, int rightX, int centerY){
                SDL_Surface* surf = TTF_RenderUTF8_Blended(label_font, text.c_str(), SDL_Color{150, 150, 170, 255});
                if(!surf) return;
                SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
                if(tex){
                    SDL_Rect dst = {rightX - surf->w, centerY - surf->h / 2, surf->w, surf->h};
                    SDL_RenderCopy(renderer, tex, nullptr, &dst);
                    SDL_DestroyTexture(tex);
                }
                SDL_FreeSurface(surf);
            };
            drawRight(line1, SCREEN_W - 30, SCREEN_H - 72);
            drawRight(line2, SCREEN_W - 30, SCREEN_H - 36);
        }

        settings.update();
        settings.draw(renderer, font, label_font, playerSettings);

        // Cube の数のウィンドウ（立方体の右斜め上）：最前面。一覧・ジャケット・操作説明・設定ウィンドウよりも後に描く
        {
            float cubeX, cubeY;
            showcaseCubeCenter(cubeX, cubeY);
            draw_CubeWindow(renderer, font, label_font, cubeX, cubeY);
        }

        if(sortOv.open){
            if(sortOv.closing && SDL_GetTicks() - sortOv.closeTick >= SORT_CLOSE_MS){
                sortOv.open = false;
            }
            else{
                draw_SortOverlay(renderer, font, label_font, sortOv);
            }
        }

        if(lockAsk.open){
            if(lockAsk.closing && SDL_GetTicks() - lockAsk.closeTick >= SORT_CLOSE_MS){
                lockAsk.open = false;
            }
            else{
                draw_LockAsk(renderer, font, label_font, lockAsk);
            }
        }


        SDL_RenderPresent(renderer);

        SDL_Delay(8);
    }

    if(settings.isOpen()) settings.close(window, playerSettings);
    settings.destroy();

    selectBg.destroy();
    visualizer.stop();   // BGM を止める前に音声の受け取りを止める
    preview.stop();      // 曲を解放する前に試聴を止める
    if(bgm){
        Mix_HaltMusic();
        Mix_FreeMusic(bgm);
    }

    destroyJackets(jackets);
    destroySongLayer();
    destroySongWindow();
    destroyCubeWindow();
    destroySortLayers();
    clearTextCache();
    g_showcase.windowOpen = false;   // 次に選曲画面に来たときは閉じた状態から
    g_showcase.easter = 0;           // 十二面体のまま画面を離れても、次は立方体から
    spherePanelsEnd();               // 球の中のウィンドウを片付ける（次の画面が自分のウィンドウを置く）
    g_showcase.combo = 0;
    TTF_CloseFont(font);
    TTF_CloseFont(sub_font);
    TTF_CloseFont(label_font);
    return nextScene;
}


//関数群
std::vector<GenreInfo> scanScoreFolder(const std::string& baseDir){
    std::vector<GenreInfo> categories;
    namespace fs = std::filesystem;

    if(!fs::exists(baseDir) || !fs::is_directory(baseDir)){
        std::cout << "[エラー]フォルダが見つからない:" << baseDir << "\n";
        return categories;
    }

    for(const auto& entry : fs::directory_iterator(baseDir)){
        if(entry.is_directory()){
            GenreInfo genre;
            genre.genreName = entry.path().filename().string();

            for(const auto& subEntry : fs::directory_iterator(entry.path())){
                if(subEntry.is_regular_file() && subEntry.path().extension() == ".json"){
                    SongInfo song = parseScoreFile(subEntry.path());
                    song.folder = shopU8Name(entry.path());
                    song.shopId = shopSongId(song.folder, shopU8Name(subEntry.path()));
                    std::error_code ec;
                    const auto t = fs::last_write_time(subEntry.path(), ec);
                    if(!ec) song.fileTime = t;
                    genre.songList.push_back(song);
                }
            }

            if(!genre.songList.empty()){
                categories.push_back(genre);
            }
        }
    }

    return categories;
}

static const SDL_Color FRAME_FILL_NORMAL     = { 30,  30,  50, 170};  // 通常項目の塗り
static const SDL_Color FRAME_FILL_ACTIVE     = { 45,  45,  80, 210};  // 選択中の塗り
static const SDL_Color FRAME_FILL_INACTIVE   = { 25,  25,  35, 110};  // プレビュー（灰色表示）時の塗り
static const SDL_Color FRAME_BORDER_NORMAL   = {110, 110, 150, 255};  // 通常項目の枠線
static const SDL_Color FRAME_BORDER_INACTIVE = { 70,  70,  85, 255};  // プレビュー時の枠線

static const int FRAME_PAD_X = 20;          // 文字と枠の左右の余白
static const int FRAME_PAD_Y = 6;           // 文字と枠の上下の余白
static const int GENRE_FRAME_MIN_W = 540;   // ジャンル枠の最小幅
static const int SONG_FRAME_MIN_W  = 640;   // 楽曲枠の最小幅（一覧のウィンドウの幅に合わせる）

// 文字の描画矩形から、余白を足した枠の矩形を作る
static SDL_Rect makeFrameRect(const SDL_Rect& textRect, int minWidth){
    int w = std::max(minWidth, textRect.w + FRAME_PAD_X * 2);
    return SDL_Rect{textRect.x - FRAME_PAD_X, textRect.y - FRAME_PAD_Y, w, textRect.h + FRAME_PAD_Y * 2};
}

// 半透明の塗り＋枠線を描く。thickness で枠線の太さ(px)を指定
static void drawItemFrame(SDL_Renderer* renderer, const SDL_Rect& rect, SDL_Color fill, SDL_Color border, int thickness){
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);   // アルファを有効にする

    SDL_SetRenderDrawColor(renderer, fill.r, fill.g, fill.b, fill.a);
    SDL_RenderFillRect(renderer, &rect);

    SDL_SetRenderDrawColor(renderer, border.r, border.g, border.b, border.a);
    for(int t = 0; t < thickness; t++){
        SDL_Rect r = {rect.x + t, rect.y + t, rect.w - t * 2, rect.h - t * 2};  // 内側に1pxずつずらして重ね描き
        SDL_RenderDrawRect(renderer, &r);
    }
}

// ===== 一覧ウィンドウまわり =====
static const int PANEL_BORDER_W = 3;

// 各モードでのウィンドウの目標矩形 {x, y, w, h}
static const SDL_Rect GENRE_PANEL_LIST   = {150, 140,  620, 790};  // ジャンル選択中：一覧全体（下を 10px 詰めた 800 → 790）
static const SDL_Rect GENRE_PANEL_HEADER = { 70,  88,  720, 108};  // 曲選択中：選んだジャンルだけ（左の列の一番上）
//   曲選択中：曲の一覧。画面の真ん中の台座と立方体（draw_CubeShowcase：回っても x = 797〜1123）の右から、画面の右端まで。
//   下は右下の操作説明（SCREEN_H − 72 あたりから下）に重ならない所まで
//   ※ ジャンルの一覧（x = 150〜770）・左の列（x = 70〜790）も、台座と立方体には重ならない
static const SDL_Rect SONG_PANEL_LIST    = {1150, 70,  740, 900};

// 選んでいる項目の出っ張り（ジャンルは右へ、曲は左へ）。カーソルが動くと、項目の位置がなめらかに動く（スライド）
static const double GENRE_ITEM_X     = 190.0;   // ジャンルの項目の文字の左端
static const double GENRE_SELECT_JUT = 30.0;    // 選んでいるジャンルを右へ出す量(px)
static const double SONG_ITEM_X      = 1210.0;  // 曲の項目の文字の左端
static const double SONG_SELECT_JUT  = 30.0;    // 選んでいる曲を左へ出す量(px)（ウィンドウの左の枠に届かない量）

// 曲の一覧のウィンドウが出る・消えるとき（出るときは Cube から作り出す：QuarryReveal.h、消えるときはグリッチ）
static const double SONG_GLITCH_IN_MS  = QuarryReveal::TOTAL_MS;   // 出てくる長さ(ms)
static const double SONG_GLITCH_OUT_MS = 180.0;   // 消える長さ(ms)
static const int    SONG_GLITCH_BANDS  = 18;      // 横の帯の数
static const float  SONG_GLITCH_SHIFT  = 36.0f;   // 帯を左右にずらす最大(px)
static const float  SONG_GLITCH_RGB    = 6.0f;    // 色ずれの幅(px)

static SDL_Rect panelRect(const PanelWindow& p){
    return SDL_Rect{static_cast<int>(p.x), static_cast<int>(p.y), static_cast<int>(p.w), static_cast<int>(p.h)};
}

// 目標に向かって位置・サイズ・タイトル透明度を近づける（項目と同じ方式のイージング）
static void updatePanel(PanelWindow& p, const SDL_Rect& target, double targetTitleAlpha){
    if(!p.initialized){     // 初回は目標位置にいきなり置く
        p.x = target.x;  p.y = target.y;  p.w = target.w;  p.h = target.h;
        p.titleAlpha = targetTitleAlpha;
        p.initialized = true;
        return;
    }
    const double k = 0.15;
    p.x += (target.x - p.x) * k;
    p.y += (target.y - p.y) * k;
    p.w += (target.w - p.w) * k;
    p.h += (target.h - p.h) * k;
    p.titleAlpha += (targetTitleAlpha - p.titleAlpha) * k;
}

// ウィンドウ本体とタイトルタブを描く（HoloWindow.h のホログラムのウィンドウ）
//   グリッチの起き方は、ウィンドウの名前から作った数（seed）でウィンドウごとに変える
static void drawPanelBack(SDL_Renderer* renderer, TTF_Font* labelFont, const PanelWindow& p, bool focused, double alphaMul = 1.0){
    const SDL_Rect r = panelRect(p);
    uint32_t seed = 2166136261u;
    for(unsigned char c : p.title) seed = (seed ^ c) * 16777619u;
    if(p.titleAlpha > 0.01) drawHoloWindowTab(renderer, labelFont, p.title.c_str(), r, static_cast<Uint8>(p.titleAlpha * alphaMul * 255));
    drawHoloWindow(renderer, r, alphaMul, focused, PANEL_BORDER_W, seed);
}

// ウィンドウの内側（枠線の内側）だけを描画可能にする
static void setPanelClip(SDL_Renderer* renderer, const PanelWindow& p){
    SDL_Rect r = panelRect(p);
    SDL_Rect inner = {r.x + PANEL_BORDER_W, r.y + PANEL_BORDER_W,
                      r.w - PANEL_BORDER_W * 2, r.h - PANEL_BORDER_W * 2};
    SDL_RenderSetClipRect(renderer, &inner);
}

// =====================================================================
//  曲の一覧のウィンドウの出し方
//
//  ・曲選択になったら、一覧のウィンドウ（枠・タイトル・曲の項目）を、まず画面と同じ大きさの透明な絵 g_songLayer に描く
//  ・出てくるときは、その絵を QuarryReveal（QuarryReveal.h）で Cube から作り出す：
//      Cube から光の線 → 枠が縦 → 横に広がる（中に薄い斜線）→ 上から下へ中身ができる（先頭はグリッチ）
//  ・消えるときは、絵を横の帯（SONG_GLITCH_BANDS 本）に切って画面に貼る（drawGlitchLayer）。進み具合 p（1 → 0）に合わせて
//      見えている帯の割合 = p（ばらばらの帯から現れて、最後に全部そろう）
//      ずれ・色ずれの強さ = (1 − p)²（はじめ強く、すぐ落ち着く）
//    帯の形は 30ms ごとに変わる（holoHash01：同じ数を入れると同じ答えになる乱数）
//  ・p = 1 になったら、絵を通さず画面に直接描く（いつもの重さ）
//  ・ジャンル選択に戻るときは、このグリッチを逆向きに速く（SONG_GLITCH_OUT_MS）して消す
//  ・透明な絵に半透明の物を描くと、色が「透明度を掛けた値」で入る（premultiplied）ので、貼るときもその前提の混ぜ方にする
// =====================================================================
static SDL_Texture* g_songLayer = nullptr;
static double g_songAppear = 0.0;      // 0 = 出ていない、1 = 出きった
static Uint32 g_songLastTick = 0;

void destroySongLayer(){
    if(g_songLayer){ SDL_DestroyTexture(g_songLayer); g_songLayer = nullptr; }
    if(g_genreLayer){ SDL_DestroyTexture(g_genreLayer); g_genreLayer = nullptr; }
    if(g_badgeLayer){ SDL_DestroyTexture(g_badgeLayer); g_badgeLayer = nullptr; }
    if(g_infoLayer) { SDL_DestroyTexture(g_infoLayer);  g_infoLayer  = nullptr; }
    g_songAppear = 0.0;
    g_songLastTick = 0;
    g_genreAppear = 1.0;
    g_genreAppearing = true;
    g_detailLastSongMode = false;
}

static SDL_Texture* songLayer(SDL_Renderer* renderer){
    if(!g_songLayer){
        g_songLayer = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, SCREEN_W, SCREEN_H);
    }
    return g_songLayer;
}

static const SDL_BlendMode BLEND_PREMULTIPLIED = SDL_ComposeCustomBlendMode(
    SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
    SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);

// tex（premultiplied の絵）の area の部分を、グリッチさせて貼る。p = 進み具合（0〜1）
static void drawGlitchLayer(SDL_Renderer* renderer, SDL_Texture* tex, const SDL_Rect& area, double p){
    const float strength = static_cast<float>((1.0 - p) * (1.0 - p));
    const uint32_t seed = SDL_GetTicks() / 30u;
    const float bandH = static_cast<float>(area.h) / SONG_GLITCH_BANDS;
    const Uint8 mainA = static_cast<Uint8>(255.0 * std::clamp(0.5 + 0.5 * p, 0.0, 1.0));

    for(int b = 0; b < SONG_GLITCH_BANDS; b++){
        const uint32_t k = seed * 977u + static_cast<uint32_t>(b) * 17u;
        if(holoHash01(k) >= p * 1.15) continue;   // まだ現れていない帯（最後の 1 割ほどで全部そろう）
        float shift = 0.0f;
        if(holoHash01(k * 3u + 5u) < 0.55){
            shift = static_cast<float>(holoHash01(k * 7u + 11u) * 2.0 - 1.0) * SONG_GLITCH_SHIFT * strength;
        }
        const int y0 = area.y + static_cast<int>(bandH * b);
        const int y1 = area.y + static_cast<int>(bandH * (b + 1));
        const SDL_Rect src = {area.x, y0, area.w, y1 - y0};

        // 本体（premultiplied なので、薄くするときは色も同じだけ下げる）
        SDL_SetTextureBlendMode(tex, BLEND_PREMULTIPLIED);
        SDL_SetTextureColorMod(tex, mainA, mainA, mainA);
        SDL_SetTextureAlphaMod(tex, mainA);
        const SDL_FRect dst = {area.x + shift, static_cast<float>(y0), static_cast<float>(area.w), static_cast<float>(y1 - y0)};
        SDL_RenderCopyF(renderer, tex, &src, &dst);

        // 色ずれ（赤を左、青を右に、足し算で薄く）
        if(strength > 0.03f){
            const Uint8 ga = static_cast<Uint8>(150 * strength);
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_ADD);
            SDL_SetTextureAlphaMod(tex, ga);
            SDL_SetTextureColorMod(tex, 255, 40, 60);
            SDL_FRect d1 = dst; d1.x -= SONG_GLITCH_RGB;
            SDL_RenderCopyF(renderer, tex, &src, &d1);
            SDL_SetTextureColorMod(tex, 40, 200, 255);
            SDL_FRect d2 = dst; d2.x += SONG_GLITCH_RGB;
            SDL_RenderCopyF(renderer, tex, &src, &d2);
        }
    }
    SDL_SetTextureColorMod(tex, 255, 255, 255);
    SDL_SetTextureAlphaMod(tex, 255);

    // 走査線：ウィンドウの中に、白っぽい水色の細い横線を 2 本
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    for(int k = 0; k < 2; k++){
        const int y = area.y + static_cast<int>(holoHash01(seed * 31u + k * 101u) * area.h);
        SDL_SetRenderDrawColor(renderer, HOLO_FRONT_COLOR.r, HOLO_FRONT_COLOR.g, HOLO_FRONT_COLOR.b,
                               static_cast<Uint8>(160 * strength));
        SDL_Rect line = {area.x, y, area.w, 2};
        SDL_RenderFillRect(renderer, &line);
    }
}

void draw_ListsInPanels(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont,
                        std::vector<GenreInfo>& categories, size_t genreCursor, size_t songCursor,
                        SelectMode currentMode, PanelWindow& genrePanel, PanelWindow& songPanel){
    const bool songMode = (currentMode == SelectMode::SelectSong);

    // 1. ジャンルのウィンドウ：ジャンル選択中は一覧、曲選択中は選んだジャンルだけ（左上）に縮む
    updatePanel(genrePanel, songMode ? GENRE_PANEL_HEADER : GENRE_PANEL_LIST, songMode ? 0.0 : 1.0);
    auto drawGenreWindow = [&](){
        drawPanelBack(renderer, labelFont, genrePanel, !songMode);
        setPanelClip(renderer, genrePanel);
        draw_GenreList(renderer, font, categories, genreCursor, songMode, nullptr);
        SDL_RenderSetClipRect(renderer, nullptr);
    };
    //   メニュー画面から来た直後・メニュー画面へ戻る途中は、曲の一覧と同じグリッチで出す／消す（g_genreAppear）
    if(g_genreAppear >= 1.0){
        drawGenreWindow();
    }
    else if(g_genreAppear > 0.0){
        if(!g_genreLayer){
            g_genreLayer = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, SCREEN_W, SCREEN_H);
        }
        if(!g_genreLayer){
            drawGenreWindow();
        }
        else{
            SDL_Texture* prevTarget = SDL_GetRenderTarget(renderer);
            SDL_SetRenderTarget(renderer, g_genreLayer);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
            SDL_RenderClear(renderer);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            drawGenreWindow();
            SDL_SetRenderTarget(renderer, prevTarget);

            const SDL_Rect r = panelRect(genrePanel);
            const SDL_Rect area = {r.x - 8, r.y - 50, r.w + 16, r.h + 58};   // 上のタイトルのタブも入れる
            if(g_genreAppearing){
                // 出てくる：Cube から光の線 → 枠（縦 → 横・薄い斜線）→ 上から生成
                float cubeX, cubeY;
                showcaseCubeCenter(cubeX, cubeY);
                QuarryReveal::draw(renderer, g_genreLayer, r, area, cubeX, cubeY, g_genreAppear * QuarryReveal::TOTAL_MS);
            }
            else{
                // 消える：今まで通りのグリッチ
                SDL_RenderSetClipRect(renderer, &area);
                drawGlitchLayer(renderer, g_genreLayer, area, g_genreAppear);
                SDL_RenderSetClipRect(renderer, nullptr);
            }
        }
    }

    // 2. 曲の一覧のウィンドウ：ジャンル選択中は出さない。曲選択中はグリッチで出てくる
    const Uint32 now = SDL_GetTicks();
    const double dt = (g_songLastTick == 0) ? 0.0 : std::min<double>(now - g_songLastTick, 100.0);
    g_songLastTick = now;
    const double before = g_songAppear;
    if(songMode) g_songAppear = std::min(1.0, g_songAppear + dt / SONG_GLITCH_IN_MS);
    else         g_songAppear = std::max(0.0, g_songAppear - dt / SONG_GLITCH_OUT_MS);
    if(g_songAppear <= 0.0) return;

    // 出始めた瞬間：曲の項目を、動きながら来るのではなく、いきなり今の位置に置く
    if(before <= 0.0){
        for(auto& song : categories[genreCursor].songList) song.positionInittailized = false;
    }

    // ウィンドウは動かさない（その場でグリッチして出る）
    songPanel.x = SONG_PANEL_LIST.x;  songPanel.y = SONG_PANEL_LIST.y;
    songPanel.w = SONG_PANEL_LIST.w;  songPanel.h = SONG_PANEL_LIST.h;
    songPanel.titleAlpha = 1.0;
    songPanel.initialized = true;

    auto drawSongWindow = [&](){
        drawPanelBack(renderer, labelFont, songPanel, songMode);
        setPanelClip(renderer, songPanel);
        draw_SongList(renderer, font, categories[genreCursor].songList, songCursor, SelectMode::SelectSong, nullptr);
        SDL_RenderSetClipRect(renderer, nullptr);
    };

    SDL_Texture* layer = (g_songAppear < 1.0) ? songLayer(renderer) : nullptr;
    if(!layer){
        drawSongWindow();   // 出きった（または絵が作れない環境）：そのまま描く
        return;
    }

    // 透明な絵に描いてから、グリッチさせて貼る（タイトルのタブはウィンドウの上にはみ出すので、その分も含める）
    SDL_Texture* prevTarget = SDL_GetRenderTarget(renderer);
    SDL_SetRenderTarget(renderer, layer);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    drawSongWindow();
    SDL_SetRenderTarget(renderer, prevTarget);

    const SDL_Rect area = {SONG_PANEL_LIST.x - 8, SONG_PANEL_LIST.y - 50, SONG_PANEL_LIST.w + 16, SONG_PANEL_LIST.h + 58};
    if(songMode){
        // 出てくる：Cube から光の線 → 枠（縦 → 横・薄い斜線）→ 上から生成（QuarryReveal.h）
        float cubeX, cubeY;
        showcaseCubeCenter(cubeX, cubeY);
        QuarryReveal::draw(renderer, layer, SONG_PANEL_LIST, area, cubeX, cubeY, g_songAppear * QuarryReveal::TOTAL_MS);
        return;
    }
    // 消える：グリッチ。ずらした帯・色ずれが、ジャケットの帯や真ん中の立方体にかからないよう、
    //   ウィンドウ（＋上のタイトルのタブ）の範囲の外には描かない
    SDL_RenderSetClipRect(renderer, &area);
    drawGlitchLayer(renderer, layer, area, g_songAppear);
    SDL_RenderSetClipRect(renderer, nullptr);
}

struct FitText{
    SDL_Texture* tex = nullptr;
    int w = 0, h = 0;
    bool owned = false;
};

struct CachedText{
    SDL_Texture* tex = nullptr;
    int w = 0, h = 0;
};
static std::unordered_map<std::string, CachedText> g_textCache;

static void clearTextCache(){
    for(auto& kv : g_textCache){
        if(kv.second.tex) SDL_DestroyTexture(kv.second.tex);
    }
    g_textCache.clear();
}

static const CachedText* cachedText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, SDL_Color color){
    std::string key;
    key.reserve(text.size() + 24);
    key.append(reinterpret_cast<const char*>(&font), sizeof(font));
    key.push_back(static_cast<char>(color.r));
    key.push_back(static_cast<char>(color.g));
    key.push_back(static_cast<char>(color.b));
    key += text;
    auto it = g_textCache.find(key);
    if(it != g_textCache.end()) return &it->second;
    if(g_textCache.size() > 600) clearTextCache();
    SDL_Surface* surf = TTF_RenderUTF8_Blended(font, text.c_str(), color);
    if(!surf) return nullptr;
    CachedText c;
    c.tex = SDL_CreateTextureFromSurface(renderer, surf);
    c.w = surf->w;
    c.h = surf->h;
    SDL_FreeSurface(surf);
    if(!c.tex) return nullptr;
    SDL_SetTextureBlendMode(c.tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(c.tex, SDL_ScaleModeLinear);
    return &g_textCache.emplace(std::move(key), c).first->second;
}

static void releaseFit(FitText& ft){
    if(ft.owned && ft.tex) SDL_DestroyTexture(ft.tex);
    ft.tex = nullptr;
}

static void popUtf8(std::string& s){
    if(s.empty()) return;
    size_t i = s.size() - 1;
    while(i > 0 && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) i--;
    s.erase(i);
}

static FitText makeFitText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, SDL_Color color,
                           double scale, int maxW, double minRatio = 0.55){
    FitText out;
    if(!font || text.empty()) return out;
    if(const CachedText* c = cachedText(renderer, font, text, color)){
        double sc = scale;
        if(maxW > 0 && c->w * sc > maxW) sc = std::max(static_cast<double>(maxW) / c->w, scale * minRatio);
        if(maxW <= 0 || c->w * sc <= maxW + 0.5){
            SDL_SetTextureAlphaMod(c->tex, 255);
            out.tex = c->tex;
            out.w = static_cast<int>(c->w * sc);
            out.h = static_cast<int>(c->h * sc);
            return out;
        }
    }
    out.owned = true;
    std::string t = text;
    bool cut = false;
    for(int guard = 0; guard < 400; guard++){
        SDL_Surface* surf = TTF_RenderUTF8_Blended(font, (cut ? t + "…" : t).c_str(), color);
        if(!surf) return out;
        double sc = scale;
        if(maxW > 0 && surf->w * sc > maxW) sc = std::max(static_cast<double>(maxW) / surf->w, scale * minRatio);
        if(maxW > 0 && surf->w * sc > maxW + 0.5 && !t.empty()){
            SDL_FreeSurface(surf);
            popUtf8(t);
            cut = true;
            continue;
        }
        out.tex = SDL_CreateTextureFromSurface(renderer, surf);
        if(out.tex){
            SDL_SetTextureBlendMode(out.tex, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(out.tex, SDL_ScaleModeLinear);
        }
        out.w = static_cast<int>(surf->w * sc);
        out.h = static_cast<int>(surf->h * sc);
        SDL_FreeSurface(surf);
        return out;
    }
    return out;
}

static void drawGlitchTex(SDL_Renderer* renderer, SDL_Texture* tex, const SDL_Rect& dst, double vis, Uint8 alpha, uint32_t salt){
    if(!tex || vis <= 0.0) return;
    if(vis >= 1.0){
        SDL_SetTextureAlphaMod(tex, alpha);
        SDL_RenderCopy(renderer, tex, nullptr, &dst);
        return;
    }
    int tw = 0, th = 0;
    SDL_QueryTexture(tex, nullptr, nullptr, &tw, &th);
    const int bands = 8;
    const float strength = static_cast<float>(1.0 - vis);
    const uint32_t seed = SDL_GetTicks() / 30u;
    for(int b = 0; b < bands; b++){
        const uint32_t k = seed * 977u + salt * 131u + static_cast<uint32_t>(b) * 17u;
        if(holoHash01(k) >= vis) continue;
        const int sy0 = th * b / bands, sy1 = th * (b + 1) / bands;
        const float dy0 = dst.y + static_cast<float>(dst.h) * b / bands;
        const float dh  = static_cast<float>(dst.h) / bands + 0.5f;
        const float sh  = (holoHash01(k * 3u + 1u) < 0.6) ? static_cast<float>(holoHash01(k * 7u + 5u) * 2.0 - 1.0) * 18.0f * strength : 0.0f;
        SDL_Rect src = {0, sy0, tw, sy1 - sy0};
        SDL_SetTextureColorMod(tex, 255, 40, 60);
        SDL_SetTextureAlphaMod(tex, static_cast<Uint8>(alpha * 0.6f * strength));
        SDL_FRect d1 = {dst.x + sh - 5.0f * strength, dy0, static_cast<float>(dst.w), dh};
        SDL_RenderCopyF(renderer, tex, &src, &d1);
        SDL_SetTextureColorMod(tex, 40, 200, 255);
        SDL_FRect d2 = {dst.x + sh + 5.0f * strength, dy0, static_cast<float>(dst.w), dh};
        SDL_RenderCopyF(renderer, tex, &src, &d2);
        SDL_SetTextureColorMod(tex, 255, 255, 255);
        SDL_SetTextureAlphaMod(tex, alpha);
        SDL_FRect d0 = {dst.x + sh, dy0, static_cast<float>(dst.w), dh};
        SDL_RenderCopyF(renderer, tex, &src, &d0);
    }
    SDL_SetTextureColorMod(tex, 255, 255, 255);
}

static void drawFitText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, SDL_Color color,
                        int x, int cy, double scale, int maxW, int align = 0, Uint8 alpha = 255, double vis = 1.0, uint32_t salt = 0){
    FitText ft = makeFitText(renderer, font, text, color, scale, maxW);
    if(!ft.tex) return;
    const int dx = (align == 0) ? x : (align == 1 ? x - ft.w / 2 : x - ft.w);
    SDL_Rect dst = {dx, cy - ft.h / 2, ft.w, ft.h};
    drawGlitchTex(renderer, ft.tex, dst, vis, alpha, salt);
    releaseFit(ft);
}

// =====================================================================
//  長い曲名の自動スクロール
//    文字を縮めても（元の 0.55 倍まで）枠に入らない曲名は、「…」で切らずに横へ流す。
//    ・はじめの MARQUEE_HOLD_MS は止まって頭を見せ、MARQUEE_SPEED px/秒 で左へ流れる
//    ・曲名のうしろに MARQUEE_GAP px あけて、もう一度頭が続く（つながって回る）。1 周したら、また頭で止まる
//    ・選んだ曲は、選んだ瞬間を始まりにし直す（いつも頭から読める）。ほかの曲は画面に入った時刻を始まりにする
//    ・はみ出た所は、文字の枠の幅で切って見せない（今の描画の範囲と重ねて切る）
// =====================================================================
static constexpr double MARQUEE_HOLD_MS = 1500.0;
static constexpr double MARQUEE_SPEED   = 80.0;
static constexpr int    MARQUEE_GAP     = 80;
static std::unordered_map<std::string, Uint32> g_marqueeStart;   // 曲（譜面のパス）→ 流し始めた時刻
static std::string g_marqueeCursorPath;                           // 今選んでいる曲（変わったら始まりをやり直す）

// 文字を幅 maxW の中に描く。入るときはふつうに、入らないときは流して描く。描いた幅・高さを返す
static SDL_Point drawMarqueeText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, SDL_Color color,
                                 int x, int y, double scale, int maxW, const std::string& key){
    const CachedText* c = cachedText(renderer, font, text, color);
    if(!c || c->w <= 0) return SDL_Point{0, 0};
    double sc = scale;
    if(c->w * sc > maxW) sc = std::max(static_cast<double>(maxW) / c->w, scale * 0.55);
    const int w = static_cast<int>(c->w * sc), h = static_cast<int>(c->h * sc);
    SDL_SetTextureAlphaMod(c->tex, 255);
    if(w <= maxW + 0.5){
        SDL_Rect dst = {x, y, w, h};
        SDL_RenderCopy(renderer, c->tex, nullptr, &dst);
        return SDL_Point{w, h};
    }

    const Uint32 now = SDL_GetTicks();
    auto it = g_marqueeStart.find(key);
    if(it == g_marqueeStart.end()) it = g_marqueeStart.emplace(key, now).first;
    const double cycle = MARQUEE_HOLD_MS + (w + MARQUEE_GAP) / MARQUEE_SPEED * 1000.0;
    const double el = std::fmod(static_cast<double>(now - it->second), cycle);
    const int off = (el < MARQUEE_HOLD_MS) ? 0 : static_cast<int>((el - MARQUEE_HOLD_MS) / 1000.0 * MARQUEE_SPEED);

    SDL_Rect box = {x, y, maxW, h};
    SDL_Rect prev{};
    const bool hadClip = SDL_RenderIsClipEnabled(renderer) == SDL_TRUE;
    if(hadClip){
        SDL_RenderGetClipRect(renderer, &prev);
        SDL_Rect both{};
        if(!SDL_IntersectRect(&box, &prev, &both)) return SDL_Point{maxW, h};
        box = both;
    }
    SDL_RenderSetClipRect(renderer, &box);
    SDL_Rect d1 = {x - off, y, w, h};
    SDL_RenderCopy(renderer, c->tex, nullptr, &d1);
    SDL_Rect d2 = {x - off + w + MARQUEE_GAP, y, w, h};
    SDL_RenderCopy(renderer, c->tex, nullptr, &d2);
    SDL_RenderSetClipRect(renderer, hadClip ? &prev : nullptr);
    return SDL_Point{maxW, h};
}

static int diffShownCursor(double& vis){
    const double t = static_cast<double>(SDL_GetTicks() - g_diffChangeTick);
    if(g_diffChangeTick != 0 && t < DIFF_OUT_MS){ vis = 1.0 - t / DIFF_OUT_MS; return g_diffPrevCursor; }
    if(g_diffChangeTick != 0 && t < DIFF_OUT_MS + DIFF_IN_MS){ vis = (t - DIFF_OUT_MS) / DIFF_IN_MS; return g_listDiffCursor; }
    vis = 1.0;
    return g_listDiffCursor;
}

// 難易度の名前に「6LINE」が入っているか（大文字・小文字、間の空白・-・_ は気にしない。例：MASTER(6LINE)、6 line）
//   入っていれば、難易度のマークを六角形にする（ShopScene.cpp の shopIsSixLine も同じ決め方）
static bool isSixLineDifficulty(const std::string& name){
    std::string up;
    for(char ch : name){
        if(ch == ' ' || ch == '-' || ch == '_') continue;
        up += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return up.find("6LINE") != std::string::npos;
}

static void drawDiffMark(SDL_Renderer* renderer, float cx, float cy, float size, SDL_Color c, double alphaMul, uint32_t salt, bool hex = false){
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

static std::string songLengthLabel(const SongInfo& song){
    auto it = g_songLengthMs.find(song.scorePath);
    if(it == g_songLengthMs.end()){
        const Uint32 frame = SDL_GetTicks() / 16u;
        if(frame == g_songLengthFrame) return "--:--";
        g_songLengthFrame = frame;
        double ms = -1.0;
        std::string path;
        if(!song.audioExtName.empty() && std::filesystem::exists("sounds/" + song.audioExtName)) path = "sounds/" + song.audioExtName;
        else if(std::filesystem::exists("sounds/" + song.title + ".mp3")) path = "sounds/" + song.title + ".mp3";
        else if(std::filesystem::exists("sounds/" + song.title + ".wav")) path = "sounds/" + song.title + ".wav";
#if defined(SDL_MIXER_VERSION_ATLEAST)
#if SDL_MIXER_VERSION_ATLEAST(2, 6, 0)
        if(!path.empty()){
            Mix_Music* m = Mix_LoadMUS(path.c_str());
            if(m){
                ms = Mix_MusicDuration(m) * 1000.0;
                Mix_FreeMusic(m);
            }
        }
#endif
#endif
        it = g_songLengthMs.emplace(song.scorePath, ms).first;
    }
    if(it->second <= 0.0) return "--:--";
    const int sec = static_cast<int>(it->second / 1000.0 + 0.5);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d:%02d", sec / 60, sec % 60);
    return buf;
}

static SDL_Color difficultyColor(const std::string& name);

void draw_GenreList(SDL_Renderer* renderer, TTF_Font* font, std::vector<GenreInfo>& categories,size_t genreCursor, bool isSongMode, SDL_Rect* outSelectedGenreRect){
    int lineGap = 80;
    int centerY = SCREEN_H / 2;

    const double selectedGenreTargetX = 100.0;
    const double selectedGenreTargetY = 120.0;
    const double offscreenGenreTargetX = -800.0;

    for(size_t i = 0; i < categories.size(); i++){
        double targetScale = (i == genreCursor) ? 1.4 : 1.0;

        categories[i].currentScale += (targetScale - categories[i].currentScale) * 0.15;

        double targetX;
        double targetY;

        if(!isSongMode){
            // 選んでいるジャンルは少し右へ出っ張る（カーソルが動くと、なめらかに出入りする）
            targetX = GENRE_ITEM_X + ((i == genreCursor) ? GENRE_SELECT_JUT : 0.0);
            targetY = centerY + (static_cast<double>(i) - static_cast<double>(genreCursor)) * lineGap;
        }
        else{
            if(i == genreCursor){
                targetX = selectedGenreTargetX;
                targetY = selectedGenreTargetY;
            }
            else{
                targetX = offscreenGenreTargetX;
                targetY = centerY + (static_cast<double>(i) - static_cast<double>(genreCursor)) * lineGap;
            }
        }

        if(!categories[i].positionInittailized){
            categories[i].currentX = targetX;
            categories[i].currentY = targetY;
            categories[i].positionInittailized = true;
        }
        else{
            categories[i].currentX += (targetX - categories[i].currentX) * 0.15;
            categories[i].currentY += (targetY - categories[i].currentY) * 0.15;
        }

        SDL_Color textColor = (i == genreCursor) ? SDL_Color{255, 215, 0, 255} : SDL_Color{255, 255, 255, 255};

        std::string displayName = categories[i].genreName;
        if(i == genreCursor){
            displayName = ">> " + displayName;
        }

        const bool isCursor = (i == genreCursor);
        const double sc = categories[i].currentScale;
        const std::string countText = categories[i].isTutorial ? "" : std::to_string(categories[i].songList.size()) + "曲";
        const int countW = countText.empty() ? 0 : 110;
        FitText ft = makeFitText(renderer, font, displayName, textColor, sc, GENRE_FRAME_MIN_W - FRAME_PAD_X * 2 - countW);
        if(!ft.tex) continue;
        const int baseH = TTF_FontHeight(font);

        SDL_Rect destRect;
        destRect.w = ft.w;
        destRect.h = ft.h;
        destRect.x = static_cast<int>(categories[i].currentX);
        const int scaledH = static_cast<int>(baseH * sc);
        destRect.y = static_cast<int>(categories[i].currentY) - (scaledH - baseH) / 2 + (scaledH - ft.h) / 2;

        SDL_Rect frameRect = makeFrameRect(SDL_Rect{destRect.x, static_cast<int>(categories[i].currentY) - (scaledH - baseH) / 2, destRect.w, scaledH},
                                           GENRE_FRAME_MIN_W);
        drawItemFrame(renderer, frameRect,
                      isCursor ? FRAME_FILL_ACTIVE : FRAME_FILL_NORMAL,
                      isCursor ? textColor : FRAME_BORDER_NORMAL,
                      isCursor ? 3 : 1);

        SDL_RenderCopy(renderer, ft.tex, NULL, &destRect);
        releaseFit(ft);
        if(!countText.empty()){
            drawFitText(renderer, font, countText, isCursor ? textColor : SDL_Color{170, 170, 190, 255},
                        frameRect.x + frameRect.w - FRAME_PAD_X, frameRect.y + frameRect.h / 2, 0.6 * sc, countW, 2);
        }

        if(isSongMode && isCursor && outSelectedGenreRect != nullptr){
            *outSelectedGenreRect = frameRect;
        }
        if(!isSongMode && isCursor) g_hitGenre = frameRect;   // ジャンル選択中：選んでいるラベルをクリック → ENTER
    }
}

void draw_SongList(SDL_Renderer* renderer, TTF_Font* font, std::vector<SongInfo>& songList, size_t songCursor, SelectMode currentMode, const SDL_Rect* priorityRect){
    int lineGap = 80;
    int centerY = SONG_PANEL_LIST.y + SONG_PANEL_LIST.h / 2;   // 一覧のウィンドウの縦の真ん中

    for(size_t i = 0; i < songList.size(); i++){
        bool isCursor = (i == songCursor);

        double targetScale;
        double targetX;
        double targetY;
        bool colorActive;

        if(currentMode == SelectMode::SelectGenre){
            targetScale = 1.0;
            targetX = 900.0;
            targetY = centerY + (static_cast<double>(i) - static_cast<double>(songCursor)) * lineGap;
            colorActive = false;
        }
        else{
            targetScale = isCursor ? 1.3 : 1.0;
            // 選んでいる曲は少し左へ出っ張る（カーソルが動くと、なめらかに出入りする）
            targetX = SONG_ITEM_X - (isCursor ? SONG_SELECT_JUT : 0.0);
            targetY = centerY + (static_cast<double>(i) - static_cast<double>(songCursor)) * lineGap;
            colorActive = true;
        }

        songList[i].currentScale += (targetScale - songList[i].currentScale) * 0.15;

        if(!songList[i].positionInittailized){
            songList[i].currentX = targetX;
            songList[i].currentY = targetY;
            songList[i].positionInittailized = true;
        }
        else{
            songList[i].currentX += (targetX - songList[i].currentX) * 0.15;
            songList[i].currentY += (targetY - songList[i].currentY) * 0.15;
        }

        SDL_Color textColor = {150, 150, 150, 255};
        if(colorActive){
            textColor = isCursor ? SDL_Color{0, 255, 255, 255} : SDL_Color{255, 255, 255, 255};
        }
        const bool locked = songLocked(songList[i]);
        if(locked){
            // まだ解放していない曲：文字を少し暗く（選んでいるときも暗めの水色）
            textColor = SDL_Color{static_cast<Uint8>(textColor.r * 0.5), static_cast<Uint8>(textColor.g * 0.5), static_cast<Uint8>(textColor.b * 0.5), 255};
        }

        std::string displayName = songList[i].title;
        if(i == songCursor && colorActive){
            displayName = ">> " + displayName; 
        }

        const double sc = songList[i].currentScale;
        const bool hasMark = !songList[i].scorePath.empty() && songList[i].scorePath.find("tutorial/") != 0;
        const int baseH = TTF_FontHeight(font);
        const int scaledH = static_cast<int>(baseH * sc);
        const float markSize = (scaledH + FRAME_PAD_Y * 2) * 0.76f;
        const int markW = hasMark ? std::max(0, static_cast<int>(markSize * 1.42f) + 12 - FRAME_PAD_X) : 0;
        const int rightW = hasMark ? 90 : 0;
        const int titleMaxW = SONG_FRAME_MIN_W - FRAME_PAD_X * 2 - rightW - markW;
        // 大きさだけ先に求める（入らない曲名は、枠いっぱいの幅で流す）
        const CachedText* ct = cachedText(renderer, font, displayName, textColor);
        if(!ct) continue;
        double tsc = sc;
        if(ct->w * tsc > titleMaxW) tsc = std::max(static_cast<double>(titleMaxW) / ct->w, sc * 0.55);
        const int titleW = std::min(titleMaxW, static_cast<int>(ct->w * tsc));
        const int titleH = static_cast<int>(ct->h * tsc);

        // 選んだ曲が変わったら、その曲のスクロールを頭からやり直す
        if(isCursor && currentMode != SelectMode::SelectGenre && songList[i].scorePath != g_marqueeCursorPath){
            g_marqueeCursorPath = songList[i].scorePath;
            g_marqueeStart[songList[i].scorePath] = SDL_GetTicks();
        }

        SDL_Rect destRect;
        destRect.w = titleW;
        destRect.h = titleH;
        const int left = static_cast<int>(songList[i].currentX);
        destRect.x = left + markW;
        const int baseY = static_cast<int>(songList[i].currentY);
        const int rowTop = baseY - (scaledH - baseH) / 2 - scaledH / 2;
        destRect.y = rowTop + (scaledH - titleH) / 2;

        SDL_Rect frameRect = makeFrameRect(SDL_Rect{left, rowTop, destRect.w + markW, scaledH}, SONG_FRAME_MIN_W);

        if(priorityRect != nullptr && SDL_HasIntersection(&frameRect, priorityRect)){
            continue;
        }

        bool highlight = isCursor && colorActive;
        SDL_Color fill, border;
        if(!colorActive){
            fill = FRAME_FILL_INACTIVE;  border = FRAME_BORDER_INACTIVE;
        }
        else if(highlight){
            fill = FRAME_FILL_ACTIVE;    border = textColor;
        }
        else{
            fill = FRAME_FILL_NORMAL;    border = FRAME_BORDER_NORMAL;
        }
        if(locked){
            fill   = SDL_Color{static_cast<Uint8>(fill.r * 0.6), static_cast<Uint8>(fill.g * 0.6), static_cast<Uint8>(fill.b * 0.6), fill.a};
            border = SDL_Color{static_cast<Uint8>(border.r * 0.55), static_cast<Uint8>(border.g * 0.55), static_cast<Uint8>(border.b * 0.55), border.a};
        }
        drawItemFrame(renderer, frameRect, fill, border, highlight ? 3 : 1);
        drawMarqueeText(renderer, font, displayName, textColor, destRect.x, destRect.y, sc, titleMaxW, songList[i].scorePath);

        const bool visible = frameRect.y + frameRect.h > SONG_PANEL_LIST.y && frameRect.y < SONG_PANEL_LIST.y + SONG_PANEL_LIST.h;
        if(visible && hasMark){
            const int midY = frameRect.y + frameRect.h / 2;
            const int right = frameRect.x + frameRect.w;
            drawFitText(renderer, font, songLengthLabel(songList[i]), colorActive ? SDL_Color{190, 190, 210, 255} : textColor,
                        right - FRAME_PAD_X, midY, 0.6 * sc, rightW, 2);
            if(!songList[i].difficulties.empty()){
                double vis = 1.0;
                const int shown = diffShownCursor(vis);
                const DifficultyInfo& d = songList[i].difficulties[diffIndexNear(songList[i].difficulties, shown)];
                SDL_Color dc = difficultyColor(d.name);
                if(!colorActive) dc = SDL_Color{static_cast<Uint8>(dc.r / 2 + 40), static_cast<Uint8>(dc.g / 2 + 40), static_cast<Uint8>(dc.b / 2 + 40), 255};
                const float markX = frameRect.x + markSize * 0.71f + 5.0f;
                drawDiffMark(renderer, markX, static_cast<float>(midY), markSize, dc, (colorActive && !locked) ? 1.0 : 0.45, static_cast<uint32_t>(i),
                             isSixLineDifficulty(d.name));
                const SDL_Color lc = colorActive ? HOLO_FRONT_COLOR : SDL_Color{150, 175, 180, 255};
                drawFitText(renderer, font, d.level, lc, static_cast<int>(markX), midY,
                            0.6 * sc, static_cast<int>(markSize * 0.95f), 1, 255, vis, static_cast<uint32_t>(i) + 50u);
            }
        }
        if(highlight) g_hitSong = frameRect;   // 曲選択中：選んでいる曲のラベルをクリック → ENTER
        if(highlight) g_hitSong = frameRect;   // 曲選択中：選んでいる曲のラベルをクリック → ENTER
    }
}

static const int INFO_PANEL_MIN_W = 720;   // 情報ウィンドウの幅（左の列の幅にそろえる）
static const int INFO_X = 100;             // 情報の文字の左端（ウィンドウは INFO_PANEL_PAD_X だけ左から。左の列 x = 70 にそろう）
static const int INFO_Y = 800;             // 情報の文字の上（難易度のウィンドウのすぐ下）
static const int INFO_PANEL_PAD_X = 30;    // 文字とウィンドウの左右の余白
static const int INFO_PANEL_PAD_Y = 20;    // 文字とウィンドウの上下の余白

void draw_songDetail(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, const SongInfo& song, double animation,
                     const DifficultyInfo* diff, double chartAnim){
    int alpha = static_cast<int>(animation * 255);
    int offsetX = static_cast<int>((1.0 - animation) * 100);

    int baseX = INFO_X + offsetX;
    int baseY = INFO_Y;   // 左の列：ジャケットの帯 → 難易度 → ここ
    int lineGap = 50;

    // 各行の「文字・色・表示量」。表示量 0.0〜1.0 で行の高さと透明度が変わる
    struct InfoLine{
        std::string text;
        SDL_Color color;
        double anim;
    };
    std::vector<InfoLine> infoLines = {
        {"COMPOSER: " + song.composer, {255, 255, 255, 255}, 1.0}
    };

    // 譜面製作者の行を追加（難易度ごとの指定 → 無ければ曲全体の指定）
    if(diff != nullptr && chartAnim > 0.001){
        std::string creator = diff->chartCreator.empty() ? song.ChartCreator : diff->chartCreator;
        infoLines.push_back({"CHART: " + creator, {0, 255, 255, 255}, chartAnim});
    }

    // 1. 全行をサーフェスにして、幅と高さを測る
    std::vector<FitText> surfs;
    int maxW = 0;
    int firstH = 0;
    for(size_t i = 0; i < infoLines.size(); i++){
        FitText s = makeFitText(renderer, font, infoLines[i].text, infoLines[i].color, 1.0, INFO_PANEL_MIN_W - INFO_PANEL_PAD_X * 2);
        surfs.push_back(s);
        if(s.tex){
            maxW = std::max(maxW, s.w);
            if(i == 0) firstH = TTF_FontHeight(font);
        }
    }

    // ウィンドウの高さ：1行目 ＋ 2行目以降は「行間 × 表示量」だけ伸ばす
    double extraH = 0.0;
    for(size_t i = 1; i < infoLines.size(); i++){
        extraH += lineGap * infoLines[i].anim;
    }

    // 2. ウィンドウ
    PanelWindow info;
    info.title = "INFO";
    info.x = baseX - INFO_PANEL_PAD_X;
    info.y = baseY - INFO_PANEL_PAD_Y;
    info.w = INFO_PANEL_MIN_W;   // 左の列の幅に固定（長い文字はウィンドウの中で切れる）
    (void)maxW;
    info.h = firstH + static_cast<int>(extraH) + INFO_PANEL_PAD_Y * 2;
    info.titleAlpha = animation;
    drawPanelBack(renderer, labelFont, info, false, animation);
    g_infoRect = panelRect(info);   // Cube から作り出すときの枠（draw_DetailWindows）

    // 3. 文字：伸びている途中のウィンドウからはみ出さないようにクリップ
    setPanelClip(renderer, info);
    for(size_t i = 0; i < surfs.size(); i++){
        FitText& ft = surfs[i];
        if(!ft.tex) continue;
        SDL_SetTextureAlphaMod(ft.tex, static_cast<Uint8>(alpha * infoLines[i].anim));
        SDL_Rect destrect = {baseX, baseY + static_cast<int>(i * lineGap) + (TTF_FontHeight(font) - ft.h) / 2, ft.w, ft.h};
        SDL_RenderCopy(renderer, ft.tex, NULL, &destrect);
        releaseFit(ft);
    }
    SDL_RenderSetClipRect(renderer, nullptr);
}

// ===== 難易度の種類（色と並び順をまとめて管理） =====
struct DifficultyRule{
    const char* keyword;
    SDL_Color color;
    int rank;        // 小さいほど前に並ぶ
};

// 上から順に調べ、最初に含まれていたキーワードを採用する
// （"HARD MASTER" のように2つ含む場合は上の MASTER が優先）
static const DifficultyRule DIFFICULTY_RULES[] = {
    {"MASTER", {200, 110, 255, 255}, 3},
    {"HARD",   {255, 170,  60, 255}, 2},
    {"NORMAL", { 80, 170, 255, 255}, 1},
    {"EASY",   { 80, 220, 120, 255}, 0},
};
static const int       SPECIAL_RANK  = 4;                       // どれも含まない = 特殊
static const SDL_Color SPECIAL_COLOR = {255, 255, 255, 255};

// 名前に含まれるキーワードの規則を探す。見つからなければ nullptr（特殊）
static const DifficultyRule* findDifficultyRule(const std::string& name){
    std::string up = name;
    for(char& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    for(const auto& r : DIFFICULTY_RULES){
        if(up.find(r.keyword) != std::string::npos) return &r;
    }
    return nullptr;
}

static SDL_Color difficultyColor(const std::string& name){
    const DifficultyRule* r = findDifficultyRule(name);
    return r ? r->color : SPECIAL_COLOR;
}

static int difficultyRank(const std::string& name){
    const DifficultyRule* r = findDifficultyRule(name);
    return r ? r->rank : SPECIAL_RANK;
}

SongInfo parseScoreFile(const std::filesystem::path& filePath){
    SongInfo song;
    std::u8string u8 = filePath.u8string();
    song.scorePath.assign(reinterpret_cast<const char*>(u8.data()), u8.size());
    song.title = filePath.stem().string();

    std::ifstream file(filePath);
    if(!file.is_open()){
        return song;
    }

    nlohmann::json j;
    try{
        file >> j;
    }
    catch(const nlohmann::json::parse_error& e){
        printf("譜面データ読み込み失敗 : %s\n", e.what());
        return song;
    }

    song.audioExtName = j.value("bgm", std::string(""));
    song.bpm = j.value("bpm", 120.0);
    song.composer = j.value("composer", std::string("Unknown"));
    song.level = j.value("level", std::string("0"));
    song.ChartCreator = j.value("chartCreator", std::string("Unknown"));
    song.jacket = j.value("jacket", std::string(""));
    song.previewStartMs = j.value("previewStart", 0.0);   // 試聴の開始位置（無ければ曲の頭）
    if(j.contains("genres") && j.at("genres").is_array()){
        for(const auto& g : j.at("genres")){
            if(g.is_string()) song.genres.push_back(g.get<std::string>());
        }
    }

    song.difficulties = listDifficulties(song.scorePath);

    // EASY → NORMAL → HARD → MASTER → 特殊 の順に並べ替える（同じ種類どうしは JSON の順を保つ）
    std::stable_sort(song.difficulties.begin(), song.difficulties.end(),
        [](const DifficultyInfo& a, const DifficultyInfo& b){
            return difficultyRank(a.name) < difficultyRank(b.name);
        });

    return song;
}

// ===== ジャケット =====
//   曲選択中、左の列（ジャンルの下）に横長の平行四辺形の帯を出す。
//   ・帯の真ん中に 1:1 のジャケット、その左右は同じ曲のぼかした絵（背景と同じもの）で埋める
//   ・出てくるとき：帯が右から少しスライドしながら、左の斜めの辺が右から左へ広がっていく
//     （左の方はまだ斜めの辺の外なので隠れていて、右から現れてくる）
//   ・曲を変えたとき：真ん中のジャケットも左右のぼかしも、中割り（前の絵 × (1−t) ＋ 新しい絵 × t）でなめらかに切り替える。
//     前の絵は不透明のまま下に敷き、その上に新しい絵を t の濃さで重ねる（両方を半透明にすると真ん中で暗く点滅するため）
static const char*  JACKET_FALLBACK_PATH = "jackets/default.png";  // 専用のジャケット絵
static const int    BAND_X            = 70;      // 帯（平行四辺形）を囲む四角の左上
static const int    BAND_Y            = 236;
static const int    BAND_W            = 720;
static const int    BAND_H            = 380;
static const int    BAND_SKEW         = 70;      // 斜めの辺の傾き（上の辺が下の辺より右へずれる量 px）
static const int    BAND_PAD          = 18;      // ジャケットと帯の上下のすき間
static const int    JACKET_SIZE       = BAND_H - BAND_PAD * 2;   // 真ん中のジャケットの大きさ（正方形）
static const double BAND_SLIDE_PX     = 160.0;   // 出てくるときに右からスライドする量
static const float  BAND_BLUR_U0 = 0.30f, BAND_BLUR_U1 = 0.70f;   // ぼかした絵の、帯に使う所（真ん中だけ。ふちは透明なので使わない）
static const float  BAND_BLUR_V0 = 0.40f, BAND_BLUR_V1 = 0.60f;   //   帯の縦横比（2:1）に合わせて縦を狭く
static const SDL_Color BAND_BORDER = {0, 200, 255, 255};           // 帯の枠の色
// ロード（帯の左の辺を右へドラッグ）
static const double LOAD_MAX        = 0.999;     // ここで止まる（99.9%）。この状態で離すとロード画面へ
static const SDL_Color LOAD_COLOR   = {150, 215, 255, 120};   // 塗り：Cube の枠（HOLO_FRONT_COLOR {200,250,255}）より少し青みを強く、半透明
static const SDL_Color LOAD_EDGE    = {150, 215, 255, 230};   // 先頭の線
static const float  LOAD_GRAB_PX    = 40.0f;     // 左の辺から、左右にこの範囲をつかめる(px)
static const float  LOAD_STRIPE_W   = 26.0f;     // 流れる斜めのしまの幅(px)
static const double JACKET_FLIP_SPEED = 0.08;    // 切り替えの速さ（1フレームの進み量。0.08 なら約 13 フレームで終わる）

static double bandLoadTravel(){ return static_cast<double>(BAND_W - BAND_SKEW); }
static double loadMax(){ return LOAD_MAX; }

// (mx, my) が帯の左の斜めの辺のそば（左右 LOAD_GRAB_PX 以内）か
static bool hitBandLeftEdge(const JacketManager& jm, int mx, int my){
    if(!jm.bandReady || my < jm.bandT || my > jm.bandB) return false;
    const float edgeX = jm.bandL + BAND_SKEW * (jm.bandB - my) / (jm.bandB - jm.bandT);   // その高さでの左の辺の x
    return std::fabs(mx - edgeX) <= LOAD_GRAB_PX;
}

// 読めなかったとき用のジャケットを用意する
SDL_Texture* createFallbackJacket(SDL_Renderer* renderer, TTF_Font* font){
    // 1. 専用画像があればそれを使う
    SDL_Texture* tex = IMG_LoadTexture(renderer, JACKET_FALLBACK_PATH);
    if(tex) return tex;

    // 2. 無ければサーフェス上に「NO IMAGE」の絵を描いて作る
    const int S = 512;
    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(0, S, S, 32, SDL_PIXELFORMAT_RGBA32);
    if(!surf) return nullptr;

    // 縦グラデーションの背景
    for(int y = 0; y < S; y += 4){
        double t = static_cast<double>(y) / S;
        Uint32 c = SDL_MapRGBA(surf->format,
                               static_cast<Uint8>(20 + 20 * t),
                               static_cast<Uint8>(20 + 10 * t),
                               static_cast<Uint8>(45 + 50 * t), 255);
        SDL_Rect row = {0, y, S, 4};
        SDL_FillRect(surf, &row, c);
    }

    // 枠線（上下左右に太さ6pxの帯）
    Uint32 bc = SDL_MapRGBA(surf->format, 0, 200, 255, 255);
    const int B = 6;
    SDL_Rect edges[4] = {{0, 0, S, B}, {0, S - B, S, B}, {0, 0, B, S}, {S - B, 0, B, S}};
    for(auto& r : edges) SDL_FillRect(surf, &r, bc);

    // 中央に文字
    SDL_Surface* text = TTF_RenderUTF8_Blended(font, "NO IMAGE", SDL_Color{200, 200, 220, 255});
    if(text){
        SDL_Rect dst = {(S - text->w) / 2, (S - text->h) / 2, text->w, text->h};
        SDL_BlitSurface(text, NULL, surf, &dst);
        SDL_FreeSurface(text);
    }

    tex = SDL_CreateTextureFromSurface(renderer, surf);
    SDL_FreeSurface(surf);
    return tex;
}

// 曲のジャケットを候補パスから順に読み込む。見つからなければ nullptr
static SDL_Texture* loadJacketFor(SDL_Renderer* renderer, const SongInfo& song){
    std::vector<std::string> candidates;
    if(!song.jacket.empty()) candidates.push_back("jackets/" + song.jacket);
    candidates.push_back("jackets/" + song.title + ".png");
    candidates.push_back("jackets/" + song.title + ".jpg");

    for(const auto& path : candidates){
        SDL_Texture* t = IMG_LoadTexture(renderer, path.c_str());
        if(t) return t;
    }
    std::cout << "[情報]ジャケットが見つからない: " << song.title << "\n";
    return nullptr;
}

// キャッシュから取り出す。初めての曲だけ読み込む。読めなかった曲は専用ジャケットを返す
static SDL_Texture* getJacket(JacketManager& jm, SDL_Renderer* renderer, const SongInfo& song){
    auto it = jm.cache.find(song.scorePath);
    if(it == jm.cache.end()){
        it = jm.cache.emplace(song.scorePath, loadJacketFor(renderer, song)).first;
    }
    return it->second ? it->second : jm.fallback;
}

// ----- 平行四辺形の帯を描くための道具 -----
struct BandPt{ float x, y; };

// 凸の多角形 subj を、凸の多角形 clip（時計回り・画面の座標）の内側だけに切る（Sutherland–Hodgman）
static std::vector<BandPt> clipConvex(const std::vector<BandPt>& subj, const std::vector<BandPt>& clip){
    std::vector<BandPt> out = subj;
    const size_t n = clip.size();
    for(size_t e = 0; e < n && !out.empty(); e++){
        const BandPt a = clip[e], b = clip[(e + 1) % n];
        auto inside = [&](const BandPt& p){ return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) >= 0.0f; };
        auto cross = [&](const BandPt& p, const BandPt& q){
            const float d1 = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
            const float d2 = (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x);
            const float t = d1 / (d1 - d2);
            return BandPt{p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t};
        };
        std::vector<BandPt> in = out;
        out.clear();
        for(size_t i = 0; i < in.size(); i++){
            const BandPt cur = in[i], prev = in[(i + in.size() - 1) % in.size()];
            const bool ci = inside(cur), pi = inside(prev);
            if(ci){
                if(!pi) out.push_back(cross(prev, cur));
                out.push_back(cur);
            }
            else if(pi){
                out.push_back(cross(prev, cur));
            }
        }
    }
    return out;
}

// 多角形を、画像（または色だけ）で塗る。画像は四角 rect に、uv（u0,v0〜u1,v1）の部分を引き伸ばして貼った位置で切り出す
static void fillPolygon(SDL_Renderer* r, const std::vector<BandPt>& poly, SDL_Texture* tex, const SDL_FRect& rect,
                        float u0, float v0, float u1, float v1, SDL_Color c){
    if(poly.size() < 3) return;
    std::vector<SDL_Vertex> v(poly.size());
    for(size_t i = 0; i < poly.size(); i++){
        const float u = u0 + (poly[i].x - rect.x) / rect.w * (u1 - u0);
        const float w = v0 + (poly[i].y - rect.y) / rect.h * (v1 - v0);
        v[i] = {SDL_FPoint{poly[i].x, poly[i].y}, c, SDL_FPoint{u, w}};
    }
    std::vector<int> idx;
    for(size_t i = 1; i + 1 < poly.size(); i++){ idx.push_back(0); idx.push_back(static_cast<int>(i)); idx.push_back(static_cast<int>(i + 1)); }
    SDL_RenderGeometry(r, tex, v.data(), static_cast<int>(v.size()), idx.data(), static_cast<int>(idx.size()));
}

void draw_Jacket(SDL_Renderer* renderer, TTF_Font* labelFont, JacketManager& jm, const SongInfo& song, SelectMode currentMode,
                 SelectBackground& blurSource){
    // 1. 出現アニメ：曲選択中だけ表示
    bool visible = (currentMode != SelectMode::SelectGenre);
    jm.appear += ((visible ? 1.0 : 0.0) - jm.appear) * 0.15;

    if(jm.appear < 0.001){
        // 完全に隠れたら状態をリセット（次に出るときはめくらずにそのまま表示）
        jm.shownKey.clear();
        jm.shown = nullptr;
        jm.blurShown = jm.blurPrev = nullptr;
        jm.shownPrev = nullptr;
        jm.blurKey.clear();
        jm.dragging = false;          // 隠れたらロードもやめる
        jm.load = jm.loadShown = 0.0;
        jm.bandReady = false;
        jm.blurT = 1.0;
        jm.flip = 1.0;
        return;
    }

    // 2. 切り替え（中割り）：曲が変わったら、ジャケットとぼかしを一緒に切り替え始める
    if(visible){
        SDL_Texture* target = getJacket(jm, renderer, song);
        std::vector<std::string> candidates;
        if(!song.jacket.empty()) candidates.push_back("jackets/" + song.jacket);
        candidates.push_back("jackets/" + song.title + ".png");
        candidates.push_back("jackets/" + song.title + ".jpg");
        SDL_Texture* targetBlur = blurSource.blurredFor(renderer, song.scorePath, candidates);

        if(jm.shownKey.empty()){
            // 最初の1枚はそのまま表示
            jm.shown = target;
            jm.blurShown = targetBlur;
            jm.shownKey = song.scorePath;
            jm.shownPrev = nullptr;
            jm.blurPrev = nullptr;
            jm.blurT = 1.0;
        }
        else if(song.scorePath != jm.shownKey){
            // 切り替えの途中でさらに曲を変えたときは、今どちらが多く見えているかで「前の絵」を決める（見た目が大きく飛ばないように）
            const bool newerWins = (jm.blurT >= 0.5) || !jm.shownPrev;
            jm.shownPrev = newerWins ? jm.shown : jm.shownPrev;
            jm.blurPrev  = (jm.blurT >= 0.5 || !jm.blurPrev) ? jm.blurShown : jm.blurPrev;
            jm.shown = target;
            jm.blurShown = targetBlur;
            jm.shownKey = song.scorePath;
            jm.blurT = 0.0;
        }
        if(jm.blurT < 1.0){
            jm.blurT = std::min(1.0, jm.blurT + JACKET_FLIP_SPEED);
            if(jm.blurT >= 1.0){
                jm.blurPrev = nullptr;
                jm.shownPrev = nullptr;
            }
        }
    }

    // 3. 帯の形：右からスライド ＋ 左の斜めの辺が右から左へ広がる
    const double a  = jm.appear;
    const float  dx = static_cast<float>((1.0 - a) * BAND_SLIDE_PX);
    const float  reveal = static_cast<float>((1.0 - a) * (BAND_W - BAND_SKEW - 2));   // 左の辺をどれだけ右に寄せるか
    const float  L = BAND_X + dx, T = static_cast<float>(BAND_Y), R = BAND_X + BAND_W + dx, B = static_cast<float>(BAND_Y + BAND_H);
    // 時計回り：左上 → 右上 → 右下 → 左下（上の辺が BAND_SKEW だけ右にずれた平行四辺形）
    const std::vector<BandPt> band = {
        {L + BAND_SKEW + reveal, T}, {R, T}, {R - BAND_SKEW, B}, {L + reveal, B}};
    const SDL_FRect bandRect = {L, T, static_cast<float>(BAND_W), static_cast<float>(BAND_H)};
    const Uint8 alpha = static_cast<Uint8>(a * 255);
    jm.lastPanel = {static_cast<int>(L) + BAND_SKEW, BAND_Y, BAND_W - BAND_SKEW * 2, BAND_H};   // ビジュアライザーの場所

    // 4. 帯の中：土台の暗い色 → 左右のぼかし（前の曲 → 今の曲）
    fillPolygon(renderer, band, nullptr, bandRect, 0, 0, 1, 1, SDL_Color{10, 10, 20, static_cast<Uint8>(220 * a)});
    //   前の曲のぼかしは「不透明のまま」下に敷き、その上に今の曲を t の濃さで重ねる
    //   （両方を半透明にして重ねると、真ん中で下の暗い色が透けて、一瞬暗く点滅して見えてしまうため）
    double blurT = jm.blurT;   // ジャケットとぼかしで同じ進み具合を使う
    blurT = blurT * blurT * (3.0 - 2.0 * blurT);   // smoothstep：始めと終わりをゆっくり
    auto drawBlur = [&](SDL_Texture* t, double k){
        if(!t || k <= 0.0) return;
        Uint8 oldA = 255;
        SDL_GetTextureAlphaMod(t, &oldA);
        SDL_SetTextureAlphaMod(t, 255);   // 背景用の薄さ（JACKET_ALPHA）は使わず、帯ではしっかり出す
        fillPolygon(renderer, band, t, bandRect, BAND_BLUR_U0, BAND_BLUR_V0, BAND_BLUR_U1, BAND_BLUR_V1,
                    SDL_Color{255, 255, 255, static_cast<Uint8>(255 * a * k)});
        SDL_SetTextureAlphaMod(t, oldA);  // 背景のために元に戻す
    };
    //   新しい曲にぼかしが無い（ジャケットが見つからない）ときは、前の曲のぼかしを薄くしていって消す
    if(jm.blurPrev && blurT < 1.0) drawBlur(jm.blurPrev, jm.blurShown ? 1.0 : 1.0 - blurT);
    drawBlur(jm.blurShown, blurT);

    // 5. 真ん中の 1:1 のジャケット：縦横比を保って正方形に収める。帯の外は切る
    //   切り替え中は、前の曲のジャケットを下に（形が同じなら不透明のまま、違えば薄くしていきながら）、
    //   その上に今の曲のジャケットを t の濃さで重ねる
    const float jcx = L + BAND_W * 0.5f, jcy = T + BAND_H * 0.5f;
    auto jacketRect = [&](SDL_Texture* t, SDL_FRect& out){
        int texW = 0, texH = 0;
        if(!t || SDL_QueryTexture(t, NULL, NULL, &texW, &texH) != 0 || texW <= 0 || texH <= 0) return false;
        const double fit = std::min(static_cast<double>(JACKET_SIZE) / texW, static_cast<double>(JACKET_SIZE) / texH);
        const float w = static_cast<float>(texW * fit), h = static_cast<float>(texH * fit);
        out = {jcx - w * 0.5f, jcy - h * 0.5f, w, h};
        return true;
    };
    auto drawJacketTex = [&](SDL_Texture* t, const SDL_FRect& jr, double k){
        if(k <= 0.0) return;
        const Uint8 a8 = static_cast<Uint8>(alpha * k);
        const std::vector<BandPt> sq = {{jr.x, jr.y}, {jr.x + jr.w, jr.y}, {jr.x + jr.w, jr.y + jr.h}, {jr.x, jr.y + jr.h}};
        const std::vector<BandPt> clipped = clipConvex(sq, band);
        // 帯の斜めの辺にかかっていない（四角がそのまま残った）ときは、ふつうの貼り方で描く
        //   （三角形で貼る SDL_RenderGeometry は、描画のしかたによっては 1 フレームだけ描かれないことがあったため）
        bool whole = (clipped.size() == 4);
        for(size_t i = 0; whole && i < 4; i++){
            whole = std::fabs(clipped[i].x - sq[i].x) < 0.01f && std::fabs(clipped[i].y - sq[i].y) < 0.01f;
        }
        if(whole){
            SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
            SDL_SetTextureAlphaMod(t, a8);
            SDL_RenderCopyF(renderer, t, nullptr, &jr);
            SDL_SetTextureAlphaMod(t, 255);
            return;
        }
        fillPolygon(renderer, clipped, t, jr, 0, 0, 1, 1, SDL_Color{255, 255, 255, a8});
    };
    SDL_FRect curRect{}, prevRect{};
    const bool hasCur  = jacketRect(jm.shown, curRect);
    const bool hasPrev = (jm.shownPrev && blurT < 1.0) && jacketRect(jm.shownPrev, prevRect);
    if(hasPrev){
        const bool sameShape = hasCur && std::fabs(prevRect.w - curRect.w) < 0.5f && std::fabs(prevRect.h - curRect.h) < 0.5f;
        drawJacketTex(jm.shownPrev, prevRect, sameShape ? 1.0 : 1.0 - blurT);
    }
    if(hasCur) drawJacketTex(jm.shown, curRect, hasPrev ? blurT : 1.0);

    // 6. ロード：帯の左の辺から、右へドラッグした所までを塗る（左の辺と平行な斜めの線で区切る）
    //   ・塗りは Cube の枠より少し青みの強い半透明。中を斜めのしまが右へ流れ、先頭に明るい線、右下に「LOADING xx.x%」
    //   ・離したら 0 へなめらかに戻る（99.9% で離したときは、その前にロード画面へ移る）
    jm.bandL = L + reveal;  jm.bandT = T;  jm.bandB = B;
    jm.bandReady = (a > 0.95);
    if(jm.dragging) jm.loadShown = jm.load;
    else            jm.loadShown += (0.0 - jm.loadShown) * 0.2;
    if(jm.loadShown > 0.001){
        const float w = static_cast<float>(jm.loadShown * (BAND_W - BAND_SKEW));
        const std::vector<BandPt> fillArea = {
            {L + reveal + BAND_SKEW, T}, {L + reveal + BAND_SKEW + w, T}, {L + reveal + w, B}, {L + reveal, B}};
        const std::vector<BandPt> filled = clipConvex(band, fillArea);
        fillPolygon(renderer, filled, nullptr, bandRect, 0, 0, 1, 1,
                    SDL_Color{LOAD_COLOR.r, LOAD_COLOR.g, LOAD_COLOR.b, static_cast<Uint8>(LOAD_COLOR.a * a)});

        // 流れる斜めのしま（ロード中らしさ）：同じ傾きの細い平行四辺形を、時間とともに右へずらして並べる
        const float scroll = std::fmod(SDL_GetTicks() * 0.06f, LOAD_STRIPE_W * 2.0f);
        for(float sx = -LOAD_STRIPE_W * 2.0f + scroll; sx < w; sx += LOAD_STRIPE_W * 2.0f){
            const float x0 = std::max(0.0f, sx), x1 = std::min(w, sx + LOAD_STRIPE_W);
            if(x1 <= x0) continue;
            const std::vector<BandPt> stripe = {
                {L + reveal + BAND_SKEW + x0, T}, {L + reveal + BAND_SKEW + x1, T}, {L + reveal + x1, B}, {L + reveal + x0, B}};
            fillPolygon(renderer, clipConvex(band, stripe), nullptr, bandRect, 0, 0, 1, 1,
                        SDL_Color{LOAD_COLOR.r, LOAD_COLOR.g, LOAD_COLOR.b, static_cast<Uint8>(45 * a)});
        }
        // 先頭の線
        drawThickLine(renderer, L + reveal + BAND_SKEW + w, T, L + reveal + w, B, 3.0f,
                      SDL_Color{LOAD_EDGE.r, LOAD_EDGE.g, LOAD_EDGE.b, static_cast<Uint8>(LOAD_EDGE.a * a)});

        // 文字：LOADING xx.x%（99.9% のときは「離してスタート」も）
        if(labelFont){
            char buf[64];
            const bool full = jm.dragging && jm.load >= LOAD_MAX - 1e-9;
            std::snprintf(buf, sizeof(buf), full ? "LOADING %.1f%%  RELEASE TO START" : "LOADING %.1f%%", jm.loadShown * 100.0);
            if(SDL_Surface* ts = TTF_RenderUTF8_Blended(labelFont, buf, SDL_Color{230, 245, 255, 255})){
                if(SDL_Texture* tt = SDL_CreateTextureFromSurface(renderer, ts)){
                    SDL_SetTextureAlphaMod(tt, alpha);
                    SDL_Rect dst = {static_cast<int>(R - BAND_SKEW) - ts->w - 16, static_cast<int>(B) - ts->h - 10, ts->w, ts->h};
                    SDL_RenderCopy(renderer, tt, nullptr, &dst);
                    SDL_DestroyTexture(tt);
                }
                SDL_FreeSurface(ts);
            }
        }
    }

    // 7. 枠：平行四辺形の 4 辺
    const SDL_Color bc = {BAND_BORDER.r, BAND_BORDER.g, BAND_BORDER.b, alpha};
    for(size_t i = 0; i < band.size(); i++){
        const BandPt p = band[i], q = band[(i + 1) % band.size()];
        drawThickLine(renderer, p.x, p.y, q.x, q.y, 3.0f, bc);
    }
}

// キャッシュしたテクスチャをすべて解放する
void destroyJackets(JacketManager& jm){
    for(auto& kv : jm.cache){
        if(kv.second) SDL_DestroyTexture(kv.second);
    }
    jm.cache.clear();
    if(jm.fallback){
        SDL_DestroyTexture(jm.fallback);
        jm.fallback = nullptr;
    }
    jm.shown = nullptr;
}

// ===== 難易度（1つだけ表示） =====
static const int BADGE_X = 70;     // 左の列（ジャンル・ジャケットの帯・情報と左端をそろえる）
static const int BADGE_Y = 650;    // ジャケットの帯のすぐ下
static const int BADGE_W = 720;
static const int BADGE_H = 90;

// 文字を描く。centerX が true なら x を中心として描く。縦は y を中心にする
static void drawTextCentered(SDL_Renderer* renderer, TTF_Font* font, const std::string& text,
                             SDL_Color color, int x, int y, Uint8 alpha, bool centerX){
    SDL_Surface* surf = TTF_RenderUTF8_Blended(font, text.c_str(), color);
    if(!surf) return;
    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureAlphaMod(tex, alpha);

    SDL_Rect dst = {centerX ? x - surf->w / 2 : x, y - surf->h / 2, surf->w, surf->h};
    SDL_RenderCopy(renderer, tex, NULL, &dst);

    SDL_DestroyTexture(tex);
    SDL_FreeSurface(surf);
}

void draw_DifficultyBadge(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont,
                          const std::vector<DifficultyInfo>& diffs, int index, double animation, double slide){
    (void)slide;
    g_hitDiffMarks.clear();
    if(diffs.empty()) return;
    const Uint8 alpha = static_cast<Uint8>(animation * 255);
    const int offsetX = static_cast<int>((1.0 - animation) * 100);
    const int left = BADGE_X + offsetX;
    const int cy = BADGE_Y + BADGE_H / 2;

    const int n = static_cast<int>(diffs.size());
    const float step = std::min(108.0f, 400.0f / std::max(1, n));
    const float baseSize = std::min(64.0f, step * 0.7f);
    int mx = 0, my = 0;
    sphereMouseState(&mx, &my);   // 球の上に貼った位置から、ふだんの配置の位置に直す
    for(int i = 0; i < n; i++){
        const float x = left + 40.0f + step * (i + 0.5f);
        const bool sel = (i == index);
        const SDL_Rect hit = {static_cast<int>(x - step * 0.5f), BADGE_Y, static_cast<int>(step), BADGE_H};
        const bool hov = pointIn(hit, mx, my);
        const float size = baseSize * (sel ? 1.25f : (hov ? 1.08f : 1.0f));
        drawDiffMark(renderer, x, static_cast<float>(cy), size, difficultyColor(diffs[i].name), animation * (sel ? 1.0 : 0.55), static_cast<uint32_t>(i) + 300u,
                     isSixLineDifficulty(diffs[i].name));
        drawFitText(renderer, font, diffs[i].level, HOLO_FRONT_COLOR, static_cast<int>(x), cy, sel ? 0.66 : 0.52,
                    static_cast<int>(size * 1.2f), 1, static_cast<Uint8>(alpha * (sel ? 1.0 : 0.7)));
        if(animation > 0.9) g_hitDiffMarks.push_back(hit);
    }

    double vis = 1.0;
    const int shown = diffIndexNear(diffs, diffShownCursor(vis));
    const DifficultyInfo& d = diffs[shown];
    const int textL = static_cast<int>(left + 40.0f + step * n + 30.0f);
    const int textMaxW = left + BADGE_W - 20 - textL;
    drawFitText(renderer, font, d.name, difficultyColor(d.name), textL, cy - 16, 0.9, textMaxW, 0, alpha, vis, 900u);
    drawFitText(renderer, labelFont, "Lv." + d.level, SDL_Color{235, 235, 245, 255}, textL, cy + 24, 1.1, textMaxW, 0, alpha, vis, 901u);
}

// =====================================================================
//  難易度・情報のウィンドウ（曲選択中だけ出る）
//
//  ・曲選択になった瞬間：2 つのウィンドウを Cube から作り出す（QuarryReveal.h）
//      それぞれ透明な絵（g_badgeLayer / g_infoLayer）に出きった形（animation = 1）で描いてから、
//      Cube から光の線 → 枠（縦 → 横・薄い斜線）→ 上から生成。情報のウィンドウは DETAIL_INFO_DELAY_MS 遅れて始める
//  ・作り出し終わった後・曲を変えたとき・ジャンル選択へ戻るときは、今まで通り（右からのスライド ＋ 濃さ）
// =====================================================================
static const double DETAIL_INFO_DELAY_MS = 90.0;   // 難易度のウィンドウから、情報のウィンドウが遅れて始まる時間

void draw_DetailWindows(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, const SongInfo& song, int diffIndex,
                        const DifficultyInfo* diff, double animation, double slide, double chartAnim, bool songMode){
    static Uint32 quarryStart  = 0;
    static bool   quarryActive = false;
    const Uint32 now = SDL_GetTicks();
    if(songMode && !g_detailLastSongMode){   // 曲選択になった瞬間
        quarryStart  = now;
        quarryActive = true;
    }
    g_detailLastSongMode = songMode;
    if(!songMode) quarryActive = false;      // ジャンル選択へ戻る：いつも通り消える
    const double ms = static_cast<double>(now - quarryStart);
    if(quarryActive && QuarryReveal::done(ms - DETAIL_INFO_DELAY_MS)) quarryActive = false;

    if(quarryActive){
        if(!g_badgeLayer) g_badgeLayer = quarryMakeLayer(renderer);
        if(!g_infoLayer)  g_infoLayer  = quarryMakeLayer(renderer);
        if(!g_badgeLayer || !g_infoLayer) quarryActive = false;   // 透明な絵が作れない環境：いつも通り描く
    }
    if(!quarryActive){
        draw_DifficultyBadge(renderer, font, labelFont, song.difficulties, diffIndex, animation, slide);
        draw_songDetail(renderer, font, labelFont, song, animation, diff, chartAnim);
        return;
    }

    // 出きった形で、それぞれの透明な絵に描く
    SDL_Texture* prev = quarryBeginLayer(renderer, g_badgeLayer);
    draw_DifficultyBadge(renderer, font, labelFont, song.difficulties, diffIndex, 1.0, slide);
    SDL_SetRenderTarget(renderer, prev);
    prev = quarryBeginLayer(renderer, g_infoLayer);
    draw_songDetail(renderer, font, labelFont, song, 1.0, diff, chartAnim);
    SDL_SetRenderTarget(renderer, prev);

    float cubeX, cubeY;
    showcaseCubeCenter(cubeX, cubeY);
    if(!song.difficulties.empty()){
        const SDL_Rect badge = {BADGE_X, BADGE_Y, BADGE_W, BADGE_H};
        const SDL_Rect badgeArea = {badge.x - 8, badge.y - 50, badge.w + 16, badge.h + 58};   // 上のタブも入れる
        QuarryReveal::draw(renderer, g_badgeLayer, badge, badgeArea, cubeX, cubeY, ms);
    }
    const SDL_Rect infoArea = {g_infoRect.x - 8, g_infoRect.y - 50, g_infoRect.w + 16, g_infoRect.h + 58};
    QuarryReveal::draw(renderer, g_infoLayer, g_infoRect, infoArea, cubeX, cubeY, ms - DETAIL_INFO_DELAY_MS);
}

// ===== ジャケットのビジュアライザー =====
static const int       VIS_MARGIN   = 24;                   // ウィンドウの左右・下の余白
static const int       VIS_BAR_GAP  = 6;                    // バー同士の隙間
static const int       VIS_HALF_GAP = 10;                   // ウィンドウ縦半分の位置からの最低距離
static const SDL_Color VIS_COLOR    = {0, 200, 255, 50};    // バーの色（ある程度の半透明）
static const SDL_Color VIS_CAP      = {180, 240, 255, 100}; // バー先端の線の色

void draw_JacketVisualizer(SDL_Renderer* renderer, const JacketManager& jm, const JacketSpectrum& viz){
    if(jm.appear < 0.001) return;
    const auto& bars = viz.bars();
    if(bars.empty()) return;

    SDL_Rect p = jm.lastPanel;
    int areaX  = p.x + VIS_MARGIN;
    int areaW  = p.w - VIS_MARGIN * 2;
    int bottom = p.y + p.h - VIS_MARGIN;

    // 最大の高さ：下端から「ウィンドウの縦半分 + 10px」の位置まで
    int halfY = p.y + p.h / 2;
    int maxH  = bottom - (halfY + VIS_HALF_GAP);
    if(maxH <= 0) return;

    int n = static_cast<int>(bars.size());
    int barW = (areaW - VIS_BAR_GAP * (n - 1)) / n;

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    Uint8 bodyA = static_cast<Uint8>(VIS_COLOR.a * jm.appear);
    Uint8 capA  = static_cast<Uint8>(VIS_CAP.a * jm.appear);

    for(int i = 0; i < n; i++){
        int h = std::max(2, static_cast<int>(bars[i] * maxH));   // 無音でも2pxは見せる
        SDL_Rect body = {areaX + i * (barW + VIS_BAR_GAP), bottom - h, barW, h};

        SDL_SetRenderDrawColor(renderer, VIS_COLOR.r, VIS_COLOR.g, VIS_COLOR.b, bodyA);
        SDL_RenderFillRect(renderer, &body);

        SDL_Rect cap = {body.x, body.y, barW, 3};
        SDL_SetRenderDrawColor(renderer, VIS_CAP.r, VIS_CAP.g, VIS_CAP.b, capA);
        SDL_RenderFillRect(renderer, &cap);
    }
}

// ===== ALL の並べ替え =====

// UTF-8 の文字列を1文字ずつ Unicode の番号（コードポイント）に分解する
static std::vector<char32_t> decodeUtf8(const std::string& s){
    std::vector<char32_t> out;
    size_t i = 0;
    while(i < s.size()){
        unsigned char c = static_cast<unsigned char>(s[i]);
        char32_t cp;
        int len;
        if(c < 0x80)             { cp = c;        len = 1; }   // 1バイト（ASCII）
        else if((c >> 5) == 0x6) { cp = c & 0x1F; len = 2; }   // 2バイト
        else if((c >> 4) == 0xE) { cp = c & 0x0F; len = 3; }   // 3バイト（かな・漢字）
        else if((c >> 3) == 0x1E){ cp = c & 0x07; len = 4; }   // 4バイト（絵文字など）
        else { i++; continue; }                                 // 壊れたバイトは飛ばす

        if(i + len > s.size()) break;
        for(int k = 1; k < len; k++){
            cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        }
        out.push_back(cp);
        i += len;
    }
    return out;
}

struct CollateChar{
    int group;
    char32_t key;
    char32_t raw;
};

static char32_t kanaBase(char32_t c){
    switch(c){
        case 0x3041: case 0x3043: case 0x3045: case 0x3047: case 0x3049:
        case 0x3083: case 0x3085: case 0x3087: return c + 1;
        case 0x3063: return 0x3064;
        case 0x308E: return 0x308F;
        case 0x3095: return 0x304B;
        case 0x3096: return 0x3051;
        case 0x3094: return 0x3046;
        default: break;
    }
    if(c >= 0x304B && c <= 0x3062) return ((c - 0x304B) % 2 == 1) ? c - 1 : c;
    if(c >= 0x3064 && c <= 0x3069) return ((c - 0x3064) % 2 == 1) ? c - 1 : c;
    if(c >= 0x306F && c <= 0x307D) return c - (c - 0x306F) % 3;
    return c;
}

static CollateChar collateKey(char32_t c){
    if(c >= 0xFF01 && c <= 0xFF5E) c -= 0xFEE0;
    if(c >= 'a' && c <= 'z') c -= 32;
    if(c >= 'A' && c <= 'Z') return {0, c, c};
    if(c >= 0x30A1 && c <= 0x30F6) c -= 0x60;
    if(c >= 0x3041 && c <= 0x3096) return {1, kanaBase(c), c};
    if(c == 0x30FC) return {1, 0x30FC, c};
    return {2, c, c};
}

static bool titleLess(const std::string& a, const std::string& b){
    std::vector<char32_t> ca = decodeUtf8(a);
    std::vector<char32_t> cb = decodeUtf8(b);
    size_t n = std::min(ca.size(), cb.size());

    for(size_t i = 0; i < n; i++){
        CollateChar ka = collateKey(ca[i]);
        CollateChar kb = collateKey(cb[i]);
        if(ka.group != kb.group) return ka.group < kb.group;
        if(ka.key != kb.key)     return ka.key < kb.key;
    }
    if(ca.size() != cb.size()) return ca.size() < cb.size();
    for(size_t i = 0; i < n; i++){
        CollateChar ka = collateKey(ca[i]);
        CollateChar kb = collateKey(cb[i]);
        if(ka.raw != kb.raw) return ka.raw < kb.raw;
    }
    return false;
}

static std::string encodeUtf8(char32_t c){
    std::string out;
    if(c < 0x80){ out += static_cast<char>(c); }
    else if(c < 0x800){ out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    else if(c < 0x10000){ out += static_cast<char>(0xE0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    else{ out += static_cast<char>(0xF0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    return out;
}

// レベルの文字列を数値にする（"12" → 12、"12+" → 12.5、数字で始まらない → -1）
static double parseLevel(const std::string& s){
    size_t i = 0;
    int value = 0;
    bool hasDigit = false;
    while(i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))){
        value = value * 10 + (s[i] - '0');
        hasDigit = true;
        i++;
    }
    if(!hasDigit) return -1.0;
    return (s.find('+') != std::string::npos) ? value + 0.5 : static_cast<double>(value);
}

void sortAllSongs(GenreInfo& all, SortKey key, bool descending, int difficultyCursor, int& songCursor){
    if(all.songList.empty()) return;

    // 並べ替え後もカーソルを同じ曲に付けるため、今の曲の譜面パスを覚えておく
    int cur = std::clamp(songCursor, 0, static_cast<int>(all.songList.size()) - 1);
    std::string currentPath = all.songList[cur].scorePath;

    // 表示中の難易度のレベル（←→ で選んでいる順番を、その曲の範囲に収めて使う）
    auto levelOf = [difficultyCursor](const SongInfo& s){
        if(s.difficulties.empty()) return parseLevel(s.level);
        int idx = diffIndexNear(s.difficulties, difficultyCursor);
        return parseLevel(s.difficulties[idx].level);
    };

    // ハイスコア（スコア順のときだけ。records.json を 1 回だけ読む）。遊んでいない曲は −1
    std::unordered_map<std::string, int> scoreOf;
    if(key == SortKey::Score){
        const nlohmann::json rj = loadRecordsJson();
        for(const auto& s : all.songList){
            const int fi = s.difficulties.empty() ? 0 : s.difficulties[diffIndexNear(s.difficulties, difficultyCursor)].fileIndex;
            const SongRecord rec = recordFromJson(rj, s.scorePath, fi);
            scoreOf[s.scorePath] = rec.plays > 0 ? rec.score : -1;
        }
    }

    std::stable_sort(all.songList.begin(), all.songList.end(),
        [&](const SongInfo& a, const SongInfo& b){
            if(key == SortKey::Default){
                return descending ? (a.baseOrder > b.baseOrder) : (a.baseOrder < b.baseOrder);
            }
            if(key == SortKey::Score){
                const int sa = scoreOf[a.scorePath], sb = scoreOf[b.scorePath];
                if((sa < 0) != (sb < 0)) return sb < 0;                 // 遊んでいない曲は常に最後
                if(sa != sb) return descending ? (sa > sb) : (sa < sb);
                return titleLess(a.title, b.title);
            }
            if(key == SortKey::Level){
                double la = levelOf(a);
                double lb = levelOf(b);
                bool unknownA = (la < 0);
                bool unknownB = (lb < 0);
                if(unknownA != unknownB) return unknownB;               // レベル不明は常に最後
                if(la != lb) return descending ? (la > lb) : (la < lb);
                return titleLess(a.title, b.title);                     // 同じレベルは曲名の昇順
            }
            return descending ? titleLess(b.title, a.title) : titleLess(a.title, b.title);
        });

    // 覚えておいた曲を探して、カーソルをそこへ移す
    for(size_t i = 0; i < all.songList.size(); i++){
        if(all.songList[i].scorePath == currentPath){
            songCursor = static_cast<int>(i);
            break;
        }
    }
}

static const char* KANA_SYMBOL_GROUP = "記号";

std::vector<GenreInfo> buildSortedCategories(const std::vector<GenreInfo>& base, GenreSort mode){
    if(mode == GenreSort::Default) return base;

    std::vector<const SongInfo*> songs;
    for(const auto& g : base) for(const auto& s : g.songList) songs.push_back(&s);

    std::vector<GenreInfo> out;
    if(mode == GenreSort::Genre){
        for(int gi = 0; gi < SONG_GENRE_COUNT; gi++){
            GenreInfo g;
            g.genreName = SONG_GENRES[gi].name;
            for(const SongInfo* s : songs){
                if(std::find(s->genres.begin(), s->genres.end(), SONG_GENRES[gi].name) != s->genres.end()) g.songList.push_back(*s);
            }
            if(!g.songList.empty()) out.push_back(g);
        }
        GenreInfo other;
        other.genreName = "未分類";
        for(const SongInfo* s : songs){
            bool known = false;
            for(const auto& name : s->genres) known = known || songGenreIndex(name) >= 0;
            if(!known) other.songList.push_back(*s);
        }
        if(!other.songList.empty()) out.push_back(other);
        return out;
    }

    struct Group{ int order; char32_t key; std::string name; std::vector<SongInfo> list; };
    std::vector<Group> groups;
    for(const SongInfo* s : songs){
        const std::vector<char32_t> cs = decodeUtf8(s->title);
        int order = 2;
        char32_t key = 0;
        std::string name = KANA_SYMBOL_GROUP;
        if(!cs.empty()){
            const CollateChar k = collateKey(cs[0]);
            if(k.group == 0 || (k.group == 1 && k.key != 0x30FC)){
                order = k.group;
                key = k.key;
                name = encodeUtf8(k.key);
            }
        }
        auto it = std::find_if(groups.begin(), groups.end(), [&](const Group& g){ return g.order == order && g.key == key; });
        if(it == groups.end()){
            groups.push_back({order, key, name, {}});
            it = groups.end() - 1;
        }
        it->list.push_back(*s);
    }
    std::sort(groups.begin(), groups.end(), [](const Group& a, const Group& b){
        if(a.order != b.order) return a.order < b.order;
        return a.key < b.key;
    });
    for(auto& g : groups){
        GenreInfo gi;
        gi.genreName = g.name;
        gi.songList = std::move(g.list);
        std::stable_sort(gi.songList.begin(), gi.songList.end(), [](const SongInfo& a, const SongInfo& b){ return titleLess(a.title, b.title); });
        out.push_back(std::move(gi));
    }
    return out;
}

static const char* genreSortName(GenreSort m){
    switch(m){
        case GenreSort::Genre: return "ジャンル順";
        case GenreSort::Kana:  return "五十音順";
        default:               return "デフォルト";
    }
}

static void drawTextAt(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, SDL_Color color, int align = 0){
    if(!font || text.empty()) return;
    SDL_Surface* surf = TTF_RenderUTF8_Blended(font, text.c_str(), color);
    if(!surf) return;
    SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
    if(tex){
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        const int dx = (align == 0) ? x : (align == 1 ? x - surf->w / 2 : x - surf->w);
        SDL_Rect dst = {dx, y - surf->h / 2, surf->w, surf->h};
        SDL_RenderCopy(renderer, tex, nullptr, &dst);
        SDL_DestroyTexture(tex);
    }
    SDL_FreeSurface(surf);
}

static SDL_Texture* ensureFullLayer(SDL_Renderer* renderer, SDL_Texture*& layer){
    if(!layer) layer = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, SCREEN_W, SCREEN_H);
    return layer;
}

void destroySortLayers(){
    if(g_sortWinLayer){ SDL_DestroyTexture(g_sortWinLayer); g_sortWinLayer = nullptr; }
    if(g_sortLayer){ SDL_DestroyTexture(g_sortLayer); g_sortLayer = nullptr; }
    if(g_lockLayer){ SDL_DestroyTexture(g_lockLayer); g_lockLayer = nullptr; }
}

// 「楽曲を解放する必要があります。」のウィンドウ
//   出るとき：ほかのウィンドウと同じく Cube から作り出す（QuarryReveal.h）／消えるとき：グリッチで消える
void draw_LockAsk(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, const LockAsk& ask){
    const SDL_Rect full = {0, 0, SCREEN_W, SCREEN_H};
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    const Uint32 now = SDL_GetTicks();
    const double fadeA = ask.closing ? 1.0 - std::min(1.0, (now - ask.closeTick) / SORT_CLOSE_MS) : 1.0;
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, static_cast<Uint8>(130 * fadeA));
    SDL_RenderFillRect(renderer, &full);

    const int bw = 300, bh = 74, gap = 50;
    const int bx0 = LOCK_WIN.x + (LOCK_WIN.w - (bw * 2 + gap)) / 2, by = LOCK_WIN.y + LOCK_WIN.h - 112;
    auto drawContent = [&](){
        PanelWindow p;
        p.title = "LOCKED";
        p.x = LOCK_WIN.x; p.y = LOCK_WIN.y; p.w = LOCK_WIN.w; p.h = LOCK_WIN.h;
        p.titleAlpha = 1.0;
        p.initialized = true;
        drawPanelBack(renderer, labelFont, p, true);
        const int cx = LOCK_WIN.x + LOCK_WIN.w / 2;
        drawTextAt(renderer, font, "楽曲を解放する必要があります。", cx, LOCK_WIN.y + 70, SDL_Color{240, 240, 250, 255}, 1);
        drawFitText(renderer, labelFont, "SHOP で「" + ask.title + "」を購入すると遊べます（「" + ask.folder + "」のジャンルをまとめて購入することもできます）",
                    SDL_Color{150, 155, 180, 255}, cx, LOCK_WIN.y + 130, 1.0, LOCK_WIN.w - 80, 1);
        const char* names[2] = {"SHOP へ行く", "行かない"};
        for(int b = 0; b < 2; b++){
            const SDL_Rect r = {bx0 + b * (bw + gap), by, bw, bh};
            g_hitLockBtn[b] = r;
            const bool sel = (b == ask.cursor);
            drawHoloWindow(renderer, r, 1.0, sel, sel ? 4 : 2, 0x10C0u + static_cast<uint32_t>(b));
            drawTextAt(renderer, font, names[b], r.x + bw / 2, r.y + bh / 2, sel ? SDL_Color{0, 255, 255, 255} : SDL_Color{235, 235, 245, 255}, 1);
        }
        drawTextAt(renderer, labelFont, "[←→]:選ぶ   [ENTER]:決定   [ESC]:閉じる", cx, LOCK_WIN.y + LOCK_WIN.h - 18, SDL_Color{150, 150, 170, 255}, 1);
    };

    const double openMs = static_cast<double>(now - ask.openTick);
    if(!ask.closing && QuarryReveal::done(openMs)){
        drawContent();
        return;
    }
    if(!ensureFullLayer(renderer, g_lockLayer)){
        if(!ask.closing) drawContent();
        return;
    }
    SDL_Texture* prev = quarryBeginLayer(renderer, g_lockLayer);
    drawContent();
    SDL_SetRenderTarget(renderer, prev);
    const SDL_Rect area = {LOCK_WIN.x - 8, LOCK_WIN.y - 50, LOCK_WIN.w + 16, LOCK_WIN.h + 58};
    if(ask.closing){
        SDL_RenderSetClipRect(renderer, &area);
        drawGlitchLayer(renderer, g_lockLayer, area, fadeA);
        SDL_RenderSetClipRect(renderer, nullptr);
    }
    else{
        float cubeX, cubeY;
        showcaseCubeCenter(cubeX, cubeY);
        QuarryReveal::draw(renderer, g_lockLayer, LOCK_WIN, area, cubeX, cubeY, openMs);
    }
}

void draw_SortWindow(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, bool songMode, bool overlayOpen){
    if(g_genreAppear <= 0.0) return;

    PanelWindow p;
    p.title = "SORT";
    p.x = SORT_WIN.x; p.y = SORT_WIN.y; p.w = SORT_WIN.w; p.h = SORT_WIN.h;
    p.titleAlpha = 1.0;
    p.initialized = true;

    int mx = 0, my = 0;
    sphereMouseState(&mx, &my);   // 球の上に貼った位置から、ふだんの配置の位置に直す
    const bool hov = !overlayOpen && pointIn(SORT_WIN, mx, my);

    std::string line1, line2;
    if(songMode){
        line1 = "曲";
        if(g_songSortChosen) line2 = std::string(g_songSortKey == SortKey::Level ? "レベル順" : "五十音順") + (g_songSortDesc ? "  降順" : "  昇順");
        else                 line2 = "デフォルト";
    }
    else{
        line1 = "ジャンル";
        line2 = genreSortName(g_genreSort);
    }

    auto drawWin = [&](){
        drawPanelBack(renderer, labelFont, p, hov);
        drawTextAt(renderer, labelFont, line1, SORT_WIN.x + 22, SORT_WIN.y + 34, SDL_Color{150, 150, 175, 255});
        drawFitText(renderer, font, line2, SDL_Color{235, 235, 245, 255}, SORT_WIN.x + 22, SORT_WIN.y + 78, 1.0, SORT_WIN.w - 44);
    };

    if(g_genreAppear >= 1.0){
        drawWin();
        g_hitSort = SORT_WIN;
        return;
    }
    if(!ensureFullLayer(renderer, g_sortWinLayer)){
        drawWin();
        return;
    }
    SDL_Texture* prev = quarryBeginLayer(renderer, g_sortWinLayer);
    drawWin();
    SDL_SetRenderTarget(renderer, prev);
    const SDL_Rect area = {SORT_WIN.x - 8, SORT_WIN.y - 50, SORT_WIN.w + 16, SORT_WIN.h + 58};
    if(g_genreAppearing){
        float cubeX, cubeY;
        showcaseCubeCenter(cubeX, cubeY);
        QuarryReveal::draw(renderer, g_sortWinLayer, SORT_WIN, area, cubeX, cubeY, g_genreAppear * QuarryReveal::TOTAL_MS);
    }
    else{
        SDL_RenderSetClipRect(renderer, &area);
        drawGlitchLayer(renderer, g_sortWinLayer, area, g_genreAppear);
        SDL_RenderSetClipRect(renderer, nullptr);
    }
}

void draw_SortOverlay(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, const SortOverlay& ov){
    const SDL_Rect full = {0, 0, SCREEN_W, SCREEN_H};
    const int cardCount = ov.songMode ? 2 : 3;
    const int cardW = 380, cardH = 220, gap = 50;
    const int totalW = cardW * cardCount + gap * (cardCount - 1);
    const int cx0 = (SCREEN_W - totalW) / 2, cy0 = SCREEN_H / 2 - cardH / 2 - 40;

    static const char* genreTitles[3] = {"デフォルト", "ジャンル順", "五十音順"};
    static const char* genreSubs[3]   = {"フォルダの並び", "Pops / Vocaloid / Inst. ...", "A〜Z  あ〜ん  記号"};
    static const char* songTitles[2]  = {"レベル順", "五十音順"};
    static const char* songSubs[2]    = {"表示中の難易度のレベル", "A〜Z  あ〜ん  記号"};

    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);

    auto drawContent = [&](){
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 6, 6, 14, 150);
        SDL_RenderFillRect(renderer, &full);
        drawHoloWindow(renderer, full, 1.0, true, 3, 0x5047u);
        drawTextAt(renderer, font, ov.songMode ? "MUSIC SORT" : "GENRE SORT", SCREEN_W / 2, 200, SDL_Color{0, 220, 255, 255}, 1);
        drawTextAt(renderer, labelFont, "[←→]:選ぶ   " + std::string(ov.songMode ? "[↑↓]:昇順/降順   " : "") + "[ENTER]:決定   [ESC]:戻る",
                   SCREEN_W / 2, 250, SDL_Color{150, 150, 175, 255}, 1);
        for(int c = 0; c < cardCount; c++){
            const SDL_Rect r = {cx0 + c * (cardW + gap), cy0, cardW, cardH};
            g_hitSortCard[c] = r;
            const bool sel = (c == ov.cursor);
            const bool hov = pointIn(r, mx, my);
            drawHoloWindow(renderer, r, 1.0, sel || hov, sel ? 4 : 2, 0x50A0u + static_cast<uint32_t>(c));
            drawTextAt(renderer, font, ov.songMode ? songTitles[c] : genreTitles[c], r.x + cardW / 2, r.y + 90, SDL_Color{240, 240, 250, 255}, 1);
            drawTextAt(renderer, labelFont, ov.songMode ? songSubs[c] : genreSubs[c], r.x + cardW / 2, r.y + 150, SDL_Color{150, 150, 175, 255}, 1);
        }
        for(int c = cardCount; c < 3; c++) g_hitSortCard[c] = SDL_Rect{0, 0, 0, 0};
        if(ov.songMode){
            const char* names[2] = {"昇順", "降順"};
            const int ow = 200, oh = 70, og = 30;
            const int ox0 = (SCREEN_W - (ow * 2 + og)) / 2, oy = cy0 + cardH + 60;
            for(int o = 0; o < 2; o++){
                const SDL_Rect r = {ox0 + o * (ow + og), oy, ow, oh};
                g_hitSortOrder[o] = r;
                const bool sel = (o == 1) == ov.desc;
                drawHoloWindow(renderer, r, 1.0, sel, sel ? 4 : 2, 0x50B0u + static_cast<uint32_t>(o));
                drawTextAt(renderer, font, names[o], r.x + ow / 2, r.y + oh / 2, SDL_Color{240, 240, 250, 255}, 1);
            }
        }
        else{
            g_hitSortOrder[0] = g_hitSortOrder[1] = SDL_Rect{0, 0, 0, 0};
        }
    };

    const Uint32 now = SDL_GetTicks();
    const double openMs = static_cast<double>(now - ov.openTick);
    if(!ov.closing && QuarryReveal::done(openMs)){
        drawContent();
        return;
    }
    if(!ensureFullLayer(renderer, g_sortLayer)){
        if(!ov.closing) drawContent();
        return;
    }
    SDL_Texture* prev = quarryBeginLayer(renderer, g_sortLayer);
    drawContent();
    SDL_SetRenderTarget(renderer, prev);
    if(ov.closing){
        const double p = 1.0 - std::min(1.0, (now - ov.closeTick) / SORT_CLOSE_MS);
        drawGlitchLayer(renderer, g_sortLayer, full, p);
    }
    else{
        float cubeX, cubeY;
        showcaseCubeCenter(cubeX, cubeY);
        QuarryReveal::draw(renderer, g_sortLayer, full, full, cubeX, cubeY, openMs);
    }
}
// =====================================================================
//  星座の選曲（Constellation.h）
//
//  ■ 出てくるとき（どの星座も同じ）：Cube が小さくはじけ（drawBigBang の mini）、星が Cube から自分の場所へ
//      霧が散るように飛んでいく（始め速く、着く前にゆっくり。飛んでいる間は色ずれのグリッチ）。着いた星から線がつながる
//  ■ 消えるとき（どの星座も同じ）：星がかけらに分解して、Cube の中へ吸い込まれる（drawStarBreak）。Cube は吸い込んで光る
//
//  ■ ジャンルの星を押す → 曲の星座へ（ビッグバン）
//      ① 押した星が真ん中へ寄り、ほかのジャンルは分解して Cube へ吸い込まれる（STAR_MOVE_MS）
//      ② 寄った星がぎゅっと縮んで、光を強めながら震え、グリッチが強くなる（STAR_BANG_MS まで）
//      ③ はじける：白い光・衝撃の輪・光の粒・データモッシュ・走査線の乱れ（drawBigBang）
//      ④ 曲の星が Cube から霧散する（上の「出てくるとき」。曲は STAR_SONG_LAYOUT で広く散らばる）
//      ALL は、フォルダごとにまとまった星座にする（starLayoutGrouped。まとまりの上にフォルダの名前）
//  ■ 曲の星座で真ん中の Cube を押す（か ESC）→ 曲の星が一斉に分解して Cube に吸い込まれてから、ジャンルの星座が出てくる
//  ■ メニューへ戻るとき：ジャンルの星が分解して Cube に吸い込まれる
//  ■ 曲の星を押す → 曲のウィンドウ（draw_SongWindow）
//  ■ 星座は、背景の球・Cube と同じ向きで回る（ドラッグで見回せる）
// =====================================================================
static constexpr double STAR_MOVE_MS      = 350.0;   // ① 押したジャンルの星が真ん中へ寄る
static constexpr double STAR_BANG_MS      = 560.0;   // ③ はじける時刻（曲の星座に入ってから）。① の後、ここまで ② 縮む
static constexpr double STAR_SCATTER_MS   = 750.0;   // 星が Cube から自分の場所へ着くまで
static constexpr double STAR_SCATTER_RING = 70.0;    // 外の輪ほど、これだけ遅れて飛び出す
static constexpr double STAR_SCATTER_RAND = 160.0;   // 星ごとのばらつき（0〜この時間だけ遅れる）
static constexpr double STAR_LINK_MS      = 220.0;   // 着いてから、星座の線がつながるまで
static constexpr double STAR_BREAK_MS     = 650.0;   // 分解して Cube に吸い込まれるまで
static constexpr double STAR_BREAK_RAND   = 90.0;    // 星ごとのばらつき
static constexpr double STAR_GENRE_DELAY  = 150.0;   // ジャンルの星座になってから、出始めるまで（曲の星を吸い込むときは、その後）
static constexpr double STAR_FADE_BREAK   = 0.4;     // 分解するとき、元の星が消えきるまでの割合

// 出てくるときの進み具合（0〜1）。delay：その星が飛び出す時刻
static double starScatterT(double el, double start, int ring, unsigned seed){
    const double delay = start + 30.0 + ring * STAR_SCATTER_RING + starHash01(seed * 13u + 5u) * STAR_SCATTER_RAND;
    return std::clamp((el - delay) / STAR_SCATTER_MS, 0.0, 1.0);
}
static double starLinkT(double el, double start, int ring, unsigned seed){
    const double delay = start + 30.0 + ring * STAR_SCATTER_RING + starHash01(seed * 13u + 5u) * STAR_SCATTER_RAND;
    return std::clamp((el - delay - STAR_SCATTER_MS) / STAR_LINK_MS, 0.0, 1.0);
}

// ジャンルの絵：scores/<フォルダ>/jacket.png（.jpg）→ 無ければ、そのジャンルで一番早い曲のジャケット
static SDL_Texture* getGenreJacket(JacketManager& jm, SDL_Renderer* renderer, const GenreInfo& g){
    const std::string key = "genre:" + g.genreName;
    auto it = jm.cache.find(key);
    if(it == jm.cache.end()){
        SDL_Texture* t = nullptr;
        if(!g.songList.empty() && !g.songList[0].folder.empty()){
            for(const char* ext : {".png", ".jpg"}){
                const std::string path = "scores/" + g.songList[0].folder + "/jacket" + ext;
                t = IMG_LoadTexture(renderer, path.c_str());
                if(t) break;
            }
        }
        it = jm.cache.emplace(key, t).first;
    }
    if(it->second) return it->second;
    if(g.isTutorial || g.songList.empty()) return jm.fallback;
    const int idx = earliestSongIndex(g);
    return getJacket(jm, renderer, g.songList[idx >= 0 ? idx : 0]);
}

// ===== 記録（ハイスコア）を、画面にいる間だけ覚えておく（毎フレーム records.json を読まないように）=====
static std::unordered_map<std::string, SongRecord> g_recordCache;
static SongRecord cachedRecord(const std::string& scorePath, int fileIndex){
    const std::string key = recordKey(scorePath, fileIndex);
    auto it = g_recordCache.find(key);
    if(it != g_recordCache.end()) return it->second;
    static nlohmann::json j;
    static bool loaded = false;
    if(g_recordCache.empty() || !loaded){ j = loadRecordsJson(); loaded = true; }
    const SongRecord r = recordFromJson(j, scorePath, fileIndex);
    g_recordCache.emplace(key, r);
    return r;
}

// ===== ALL のまとまり =====
//   並べ替えの方式ごとに、曲をまとまりに分ける（曲はもう並べ替えてあるので、同じまとまりの曲は続けて並んでいる）
//     デフォルト：フォルダ　レベル：表示中の難易度のレベル（整数）　曲名：頭の文字（A〜Z・かなの行・記号）
//     スコア：ランク（SSS・SS・S…）。遊んでいない曲は「---」
//   1 ページにまとまり ALL_GROUPS_PER_PAGE 個。ALL_GROUP_COLLAPSE 曲以上のまとまりは、真ん中にまとまりの Cube を置いて、
//   そこからランダムなピックアップ曲 ALL_PICKUPS 曲が枝分かれする（Cube を押すと、まとまりの全部の曲が開く）
static constexpr int ALL_GROUPS_PER_PAGE = 3;
static constexpr int ALL_GROUP_COLLAPSE  = 3;    // この曲数以上のまとまりは、まとまりの Cube ＋ ピックアップ 3 曲
static constexpr int ALL_PICKUPS = 3;
struct AllGroup{ std::string name; std::vector<int> songs; };

static std::string titleGroupName(const std::string& title){
    const std::vector<char32_t> cs = decodeUtf8(title);
    if(!cs.empty()){
        const CollateChar k = collateKey(cs[0]);
        if(k.group == 0 || (k.group == 1 && k.key != 0x30FC)) return encodeUtf8(k.key);
    }
    return KANA_SYMBOL_GROUP;
}

// ALL の 1 ページの並び：まとまり（最大 3 つ）を 左・上・右 に大きく離して置く
//   hub[g] = true（3 曲以上）：真ん中にまとまりの Cube、そこからピックアップ曲 3 つが枝分かれ
//     （Cube から離れる向きに 1 つ（少し短く）、そこから ±100° に 1 つずつ。画面の端からはみ出しにくい）
//   hub[g] = false（1〜2 曲）：真ん中に 1 曲、もう 1 曲は横に
//   最後に、まとまりごとの奥行き＋星ごとの奥行きをつける（starPushDepth：最初の向きでは平らに見える）
static std::vector<StarSlot> allPageLayout(const std::vector<int>& group, int groupCount, const std::vector<bool>& hub,
                                           unsigned seed, std::vector<StarGroup>* outGroups){
    const float PI = 3.14159265f;
    static const float POS1[1][2] = {{700.0f, 30.0f}};
    static const float POS2[2][2] = {{-700.0f, 40.0f}, {700.0f, 40.0f}};
    static const float POS3[3][2] = {{-700.0f, 110.0f}, {0.0f, -330.0f}, {700.0f, 110.0f}};
    const float (*pos)[2] = groupCount <= 1 ? POS1 : groupCount == 2 ? POS2 : POS3;
    const int gc = std::clamp(groupCount, 0, 3);
    std::vector<StarSlot> out(group.size());
    std::vector<std::vector<int>> members(gc);
    for(size_t i = 0; i < group.size(); i++) members[std::clamp(group[i], 0, std::max(0, gc - 1))].push_back(static_cast<int>(i));
    if(outGroups) outGroups->assign(gc, StarGroup{0, 0, 0, 0});
    for(int g = 0; g < gc; g++){
        const float gx = pos[g][0], gy = pos[g][1];
        const auto& mem = members[g];
        const bool isHub = g < static_cast<int>(hub.size()) && hub[g];
        const int ringN = static_cast<int>(mem.size()) - 1;
        const float rr = isHub ? 250.0f : 190.0f;
        const float outward = std::atan2(gy, gx);   // Cube から離れる向き
        float topY = 0.0f;   // まとまりの一番上の星（中心から。名前はその上に出す）
        const float groupDz = (starHash01(seed * 31u + static_cast<unsigned>(g) * 7u + 3u) - 0.5f) * 2.0f * STAR_DEPTH * 0.7f;
        for(size_t k = 0; k < mem.size(); k++){
            StarSlot& sl = out[mem[k]];
            if(k == 0){ sl.lx = gx; sl.ly = gy; sl.ring = 0; sl.parent = -1; }
            else{
                float ang, len = 1.0f;
                if(isHub){ ang = outward + (static_cast<int>(k) - 2) * (100.0f * PI / 180.0f); if(k == 2) len = 0.75f; }
                else      ang = -PI * 0.5f + (ringN > 0 ? PI / static_cast<float>(ringN) : 0.0f)
                                + 2.0f * PI * static_cast<float>(k - 1) / static_cast<float>(std::max(1, ringN));
                sl.lx = gx + std::cos(ang) * rr * len * 1.25f;
                sl.ly = gy + std::sin(ang) * rr * len;
                topY = std::min(topY, std::sin(ang) * rr * len);
                sl.ring = 1;
                sl.parent = mem[0];
            }
            const float own = k == 0 ? 0.0f : (starHash01(seed * 13u + static_cast<unsigned>(mem[k]) * 29u + 11u) - 0.5f) * 2.0f * STAR_DEPTH * 0.45f;
            starPushDepth(sl, groupDz + own);
        }
        if(outGroups){
            StarSlot head;   // 名前の位置も、まとまりと同じ奥行きへ
            head.lx = gx;
            head.ly = gy + topY - 95.0f;
            starPushDepth(head, groupDz);
            (*outGroups)[g] = StarGroup{head.lx, head.ly, head.lz, 0.0f};
        }
    }
    return out;
}

// 星座全体に奥行きをつける（星ごとにばらばら。salt：並びごとに違う値に）
static void addStarDepth(std::vector<StarSlot>& slots, unsigned salt, float amount = 1.0f){
    for(size_t i = 0; i < slots.size(); i++){
        const float dz = (starHash01(salt * 97u + static_cast<unsigned>(i) * 31u + 5u) - 0.5f) * 2.0f * STAR_DEPTH * amount;
        starPushDepth(slots[i], dz);
    }
}
// ジャンルの星座の並び（奥行きつき。入るときの動きと同じ位置になるように、ここ 1 か所で作る）
static std::vector<StarSlot> genreStarLayout(int count){
    auto v = starLayout(count);
    addStarDepth(v, 17u, 0.6f);
    return v;
}
static constexpr StarLayoutParams STAR_ALL_EXPAND_LAYOUT = {400.0f, 270.0f, 1.8f, 235.0f};   // ALL で開いたまとまり：さらに広く

static std::vector<AllGroup> buildAllGroups(const GenreInfo& g, SortKey key, int diffCursor){
    std::vector<AllGroup> out;
    for(int i = 0; i < static_cast<int>(g.songList.size()); i++){
        const SongInfo& s = g.songList[i];
        std::string name;
        const int di = s.difficulties.empty() ? -1 : diffIndexNear(s.difficulties, diffCursor);
        switch(key){
            case SortKey::Default: name = s.folder.empty() ? std::string("(フォルダなし)") : s.folder; break;
            case SortKey::Title:   name = titleGroupName(s.title); break;
            case SortKey::Level:{
                const double lv = parseLevel(di >= 0 ? s.difficulties[di].level : s.level);
                name = lv < 0 ? std::string("Lv.?") : "Lv." + std::to_string(static_cast<int>(lv));
                break;
            }
            case SortKey::Score:{
                const SongRecord rec = cachedRecord(s.scorePath, di >= 0 ? s.difficulties[di].fileIndex : 0);
                name = rec.plays > 0 ? std::string(recordRank(rec.score)) : std::string("---");
                break;
            }
        }
        if(out.empty() || out.back().name != name) out.push_back({name, {}});
        out.back().songs.push_back(i);
    }
    return out;
}

// =====================================================================
//  星座の選曲：星を描く
//    ・ジャンルの星座 / 曲の星座（ALL はまとまり 3 つずつのページ）/ 並べ替えの選択肢
//    ・入れ替わるとき（st.transTick）：前の星（st.snap）が分解して Cube へ吸い込まれてから、Cube が小さくはじけて新しい星が霧散する
// =====================================================================
void draw_Constellation(SDL_Renderer* renderer, TTF_Font* labelFont, JacketManager& jm, std::vector<GenreInfo>& categories,
                        int genreCursor, int songCursor, bool songMode, double songEl, double genreEl,
                        float fromX, float fromY, int hover, double leaveQ, StarState& st,
                        SortKey sortKey, bool sortDesc, int diffCursor){
    st.hits.clear();
    st.visibleSongs.clear();
    double M[9];
    starMatrix(M);
    float cubeX, cubeY;
    showcaseCubeCenter(cubeX, cubeY);
    const float tSec = static_cast<float>(SDL_GetTicks()) / 1000.0f;
    const double BREAK_TOTAL = STAR_BREAK_MS + STAR_BREAK_RAND;

    struct Item{
        StarKind kind; int index; StarScreen p; float size, alpha, hl, glitch; double link; float px, py;
        bool clickable; double breakQ; std::string label, sub; SDL_Texture* img;
        float z0 = 0.0f;   // 最初の向きでの奥行き（そこより奥へ回ったぶんだけ暗くする）
    };
    std::vector<Item> items;

    // ----- 入れ替わり：前の星が分解して吸い込まれる -----
    const double transEl = st.transTick ? static_cast<double>(SDL_GetTicks() - st.transTick) : -1.0;
    const bool breaking = transEl >= 0.0 && transEl < BREAK_TOTAL;
    if(breaking){
        for(size_t i = 0; i < st.snap.size(); i++){
            const auto& sn = st.snap[i];
            const double q = std::clamp((transEl - starHash01(static_cast<unsigned>(i) * 7u + 1u) * STAR_BREAK_RAND) / STAR_BREAK_MS, 0.0, 1.0);
            if(q >= 1.0) continue;
            if(q < STAR_FADE_BREAK){
                drawStarCube(renderer, sn.x, sn.y, sn.size, tSec + i * 0.7f, sn.img, sn.alpha * static_cast<float>(1.0 - q / STAR_FADE_BREAK),
                             sn.orbit, 0.0f, static_cast<float>(q * 2.5));
            }
            drawStarBreak(renderer, sn.x, sn.y, sn.size, q, sn.alpha, static_cast<unsigned>(i) + 11u, cubeX, cubeY);
        }
        drawCubeAbsorb(renderer, cubeX, cubeY, transEl / BREAK_TOTAL);
    }
    // 新しい星の出てくる時刻
    double el = 0.0, start = 0.0;
    bool miniBang = true;
    if(transEl >= 0.0){ el = transEl; start = BREAK_TOTAL + 120.0; }
    else if(songMode){ el = songEl; start = STAR_BANG_MS; miniBang = false; }
    else{ el = genreEl; start = STAR_GENRE_DELAY; }

    // 星を 1 つ足す（Cube から自分の場所へ霧散する）
    auto addStar = [&](StarKind kind, int index, const StarSlot& sl, unsigned seed, const StarScreen* parentP, float sizeMul, float hl,
                       std::string label, std::string sub, SDL_Texture* img){
        const StarScreen target = starProject(M, sl.lx, sl.ly, sl.lz);
        const double t = starScatterT(el, start, sl.ring, seed);
        if(t <= 0.0) return;
        const double e = 1.0 - std::pow(1.0 - t, 3.0);
        StarScreen p = target;
        p.x = static_cast<float>(cubeX + (target.x - cubeX) * e);
        p.y = static_cast<float>(cubeY + (target.y - cubeY) * e);
        if(t < 1.0){
            const double e0 = 1.0 - std::pow(1.0 - std::max(0.0, t - 0.12), 3.0);
            drawStarLine(renderer, static_cast<float>(cubeX + (target.x - cubeX) * e0), static_cast<float>(cubeY + (target.y - cubeY) * e0),
                         p.x, p.y, static_cast<float>(1.0 - t), 1.0f);
        }
        const float px = parentP ? parentP->x : cubeX, py = parentP ? parentP->y : cubeY;
        const float size = STAR_SIZE * sizeMul * p.s * sl.sizeComp * static_cast<float>(0.3 + 0.7 * e);
        items.push_back({kind, index, p, size, static_cast<float>(std::min(1.0, t * 4.0)), hl, static_cast<float>(1.0 - t),
                         starLinkT(el, start, sl.ring, seed), px, py, t >= 1.0 && leaveQ <= 0.0, leaveQ, std::move(label), std::move(sub), img, sl.lz});
    };
    auto hlOf = [&](int i, int cursor){ return (i == cursor) ? 1.0f : (i == hover ? 0.5f : 0.0f); };
    if(!breaking && transEl >= 0.0) drawBigBang(renderer, cubeX, cubeY, el - start, true);
    if(transEl < 0.0 && !songMode) drawBigBang(renderer, cubeX, cubeY, el - start, true);
    if(leaveQ > 0.0) drawCubeAbsorb(renderer, cubeX, cubeY, leaveQ);

    std::vector<std::pair<StarScreen, std::string>> headers;   // まとまりの名前（まとまりの上に出す）

    if(st.sortOpen){
        // ===== 並べ替えの選択肢：上の段 = 方式、下の段 = 昇順／降順（ジャンルの星座では方式だけ）=====
        static const char* SONG_METHODS[4] = {"デフォルト", "レベル", "曲名", "スコア"};
        static const SortKey SONG_KEYS[4] = {SortKey::Default, SortKey::Level, SortKey::Title, SortKey::Score};
        const int nm = songMode ? 4 : 3;
        for(int i = 0; i < nm; i++){
            StarSlot sl;
            sl.lx = (i - (nm - 1) * 0.5f) * 270.0f;
            sl.ly = -230.0f;
            const bool sel = songMode ? (sortKey == SONG_KEYS[i]) : (static_cast<int>(g_genreSort) == i);
            addStar(StarKind::SortMethod, i, sl, 900u + i, nullptr, 1.1f, sel ? 1.0f : (hover == -100 - i ? 0.5f : 0.0f),
                    songMode ? SONG_METHODS[i] : genreSortName(static_cast<GenreSort>(i)), "", nullptr);
        }
        if(songMode){
            for(int i = 0; i < 2; i++){
                StarSlot sl;
                sl.lx = (i == 0 ? -1.0f : 1.0f) * 170.0f;
                sl.ly = 230.0f;
                const bool sel = (sortDesc == (i == 1));
                addStar(StarKind::SortOrder, i, sl, 950u + i, nullptr, 1.0f, sel ? 1.0f : (hover == -200 - i ? 0.5f : 0.0f),
                        i == 0 ? "昇順" : "降順", "", nullptr);
            }
        }
    }
    else if(!songMode){
        // ===== ジャンルの星 =====
        const auto genreSlots = genreStarLayout(static_cast<int>(categories.size()));
        for(size_t i = 0; i < genreSlots.size(); i++){
            const StarSlot& sl = genreSlots[i];
            StarScreen pp;
            if(sl.parent >= 0) pp = starProject(M, genreSlots[sl.parent].lx, genreSlots[sl.parent].ly, genreSlots[sl.parent].lz);
            const GenreInfo& g = categories[i];
            addStar(StarKind::Genre, static_cast<int>(i), sl, static_cast<unsigned>(i), sl.parent >= 0 ? &pp : nullptr, 1.0f,
                    hlOf(static_cast<int>(i), genreCursor), g.genreName, std::to_string(g.songList.size()) + " 曲", getGenreJacket(jm, renderer, g));
            if(!items.empty() && items.back().index == static_cast<int>(i) && items.back().kind == StarKind::Genre && static_cast<int>(i) == genreCursor){
                st.genreX = items.back().p.x; st.genreY = items.back().p.y;
            }
        }
    }
    else{
        // ===== 曲の星座へ入る途中（ビッグバンの前）=====
        if(transEl < 0.0 && songEl < STAR_BANG_MS){
            const auto genreSlots = genreStarLayout(static_cast<int>(categories.size()));
            const double m = std::clamp(songEl / STAR_MOVE_MS, 0.0, 1.0);
            const double e = 1.0 - std::pow(1.0 - m, 3.0);
            const double c = std::clamp((songEl - STAR_MOVE_MS) / (STAR_BANG_MS - STAR_MOVE_MS), 0.0, 1.0);
            for(size_t i = 0; i < genreSlots.size(); i++){
                const StarSlot& sl = genreSlots[i];
                StarScreen p = starProject(M, sl.lx, sl.ly, sl.lz);
                const GenreInfo& g = categories[i];
                if(static_cast<int>(i) == genreCursor){
                    const float shake = static_cast<float>(c * c * 6.0);
                    p.x = static_cast<float>(fromX + (cubeX - fromX) * e) + shake * (starHash01(SDL_GetTicks() / 16) - 0.5f) * 2.0f;
                    p.y = static_cast<float>(fromY + (cubeY - fromY) * e) + shake * (starHash01(SDL_GetTicks() / 16 + 77) - 0.5f) * 2.0f;
                    p.z = -9999.0f;
                    const float size = STAR_SIZE * static_cast<float>((1.0 + 0.6 * e) * (1.0 - 0.5 * c * c));
                    if(c > 0.0){
                        star_detail::glowDisc(renderer, p.x, p.y, size * (1.5f + 2.0f * static_cast<float>(c)), SDL_Color{255, 255, 255, 255},
                                              static_cast<float>(220.0 * c * c));
                        drawMoshBlocks(renderer, p.x, p.y, 80.0f + 180.0f * static_cast<float>(c), static_cast<int>(6 + 24 * c),
                                       static_cast<float>(0.4 + 0.6 * c), 0.6f, SDL_GetTicks() / 45u);
                    }
                    items.push_back({StarKind::Genre, static_cast<int>(i), p, size, 1.0f, 1.0f, static_cast<float>(0.3 + c), 0.0, cubeX, cubeY,
                                     false, 0.0, "", "", getGenreJacket(jm, renderer, g)});
                }
                else{
                    const double q = std::clamp((songEl - starHash01(static_cast<unsigned>(i) * 7u + 1u) * STAR_BREAK_RAND) / STAR_BREAK_MS, 0.0, 1.0);
                    if(q < 1.0) items.push_back({StarKind::Genre, static_cast<int>(i), p, STAR_SIZE * p.s * sl.sizeComp, 1.0f, 0.0f, 0.0f, 0.0, cubeX, cubeY,
                                                 false, std::max(q, 1e-4), "", "", getGenreJacket(jm, renderer, g), sl.lz});
                }
            }
            drawCubeAbsorb(renderer, cubeX, cubeY, songEl / BREAK_TOTAL);
        }
        if(transEl < 0.0) drawBigBang(renderer, cubeX, cubeY, songEl - STAR_BANG_MS);   // はじける

        // ===== 曲の星 =====
        if(genreCursor >= 0 && genreCursor < static_cast<int>(categories.size())){
            const GenreInfo& g = categories[genreCursor];
            const auto& songs = g.songList;
            auto addSong = [&](int si, const StarSlot& sl, const StarScreen* pp){
                const SongInfo& song = songs[si];
                addStar(StarKind::Song, si, sl, static_cast<unsigned>(si), pp, 1.0f, hlOf(si, songCursor), song.title,
                        songLocked(song) ? "LOCKED" : "", getJacket(jm, renderer, song));
                st.visibleSongs.push_back(si);
            };
            if(!g.isAll){
                auto slots = starLayout(static_cast<int>(songs.size()), STAR_SONG_LAYOUT);
                addStarDepth(slots, 101u + static_cast<unsigned>(genreCursor));
                for(size_t i = 0; i < slots.size() && i < songs.size(); i++){
                    StarScreen pp;
                    if(slots[i].parent >= 0) pp = starProject(M, slots[slots[i].parent].lx, slots[slots[i].parent].ly, slots[slots[i].parent].lz);
                    addSong(static_cast<int>(i), slots[i], slots[i].parent >= 0 ? &pp : nullptr);
                }
            }
            else{
                // ALL：まとまり 3 つずつのページ。10 曲以上のまとまりは 1 つの星にまとめる
                const auto groups = buildAllGroups(g, sortKey, diffCursor);
                st.allPages = std::max(1, (static_cast<int>(groups.size()) + ALL_GROUPS_PER_PAGE - 1) / ALL_GROUPS_PER_PAGE);
                st.allPage = std::clamp(st.allPage, 0, st.allPages - 1);
                if(st.allExpand >= 0 && st.allExpand < static_cast<int>(groups.size())){
                    // 開いたまとまり：その曲だけを広く散らす
                    const auto& mem = groups[st.allExpand].songs;
                    st.allExpandName = groups[st.allExpand].name;
                    auto slots = starLayout(static_cast<int>(mem.size()), STAR_ALL_EXPAND_LAYOUT);
                    addStarDepth(slots, 301u + static_cast<unsigned>(st.allExpand));
                    for(size_t k = 0; k < slots.size(); k++){
                        StarScreen pp;
                        if(slots[k].parent >= 0) pp = starProject(M, slots[slots[k].parent].lx, slots[slots[k].parent].ly, slots[slots[k].parent].lz);
                        addSong(mem[k], slots[k], slots[k].parent >= 0 ? &pp : nullptr);
                    }
                    headers.push_back({starProject(M, 0.0f, -STAR_ALL_EXPAND_LAYOUT.ring0 - 130.0f, 0.0f), groups[st.allExpand].name});
                }
                else{
                    st.allExpand = -1;
                    // このページのまとまりの星（まとまりごとに、曲の星 or まとめた 1 つの星）
                    struct Entry{ bool group; int id; };
                    std::vector<Entry> entries;
                    std::vector<int> gid;
                    std::vector<int> pageGroups;
                    std::vector<bool> hub;
                    for(int k = 0; k < ALL_GROUPS_PER_PAGE; k++){
                        const int gi = st.allPage * ALL_GROUPS_PER_PAGE + k;
                        if(gi >= static_cast<int>(groups.size())) break;
                        pageGroups.push_back(gi);
                        const auto& mem = groups[gi].songs;
                        const bool isHub = static_cast<int>(mem.size()) >= ALL_GROUP_COLLAPSE;
                        hub.push_back(isHub);
                        if(isHub){
                            // まとまりの Cube ＋ ランダムなピックアップ曲（種が同じ間は同じ曲。星が入れ替わるたびに選び直す）
                            entries.push_back({true, gi});
                            gid.push_back(k);
                            std::vector<int> pool = mem;
                            for(int q = 0; q < ALL_PICKUPS && q < static_cast<int>(pool.size()); q++){
                                const int left = static_cast<int>(pool.size()) - q;
                                const int r = q + std::min(left - 1, static_cast<int>(starHash01(st.pickSeed * 7919u + static_cast<unsigned>(gi) * 131u + q) * left));
                                std::swap(pool[q], pool[r]);
                                entries.push_back({false, pool[q]});
                                gid.push_back(k);
                            }
                        }
                        else{
                            for(int si : mem){ entries.push_back({false, si}); gid.push_back(k); }
                        }
                    }
                    std::vector<StarGroup> geo;
                    const auto slots = allPageLayout(gid, static_cast<int>(pageGroups.size()), hub, st.pickSeed + 7u * static_cast<unsigned>(st.allPage), &geo);
                    for(size_t k = 0; k < entries.size(); k++){
                        StarScreen pp;
                        if(slots[k].parent >= 0) pp = starProject(M, slots[slots[k].parent].lx, slots[slots[k].parent].ly, slots[slots[k].parent].lz);
                        const StarScreen* ppp = slots[k].parent >= 0 ? &pp : nullptr;
                        if(entries[k].group){
                            const AllGroup& ag = groups[entries[k].id];
                            const SongInfo& lead = songs[ag.songs.front()];
                            addStar(StarKind::Group, entries[k].id, slots[k], 700u + entries[k].id, ppp, 1.3f,
                                    hover == -1000 - entries[k].id ? 0.5f : 0.0f, ag.name, std::to_string(ag.songs.size()) + " 曲",
                                    getJacket(jm, renderer, lead));
                        }
                        else{
                            addSong(entries[k].id, slots[k], ppp);
                        }
                    }
                    // まとまりの名前（曲だけのまとまりは一番上の星のさらに上。まとまりの Cube は Cube の下に名前が出る）
                    for(size_t k = 0; k < pageGroups.size() && k < geo.size(); k++){
                        if(hub[k]) continue;
                        headers.push_back({starProject(M, geo[k].lx, geo[k].ly, geo[k].lz), groups[pageGroups[k]].name});
                    }
                }
            }
        }
    }

    // ===== 線（奥行きに関係なく先に描く）=====
    for(const auto& it : items){
        if(it.link <= 0.0 || it.breakQ > 0.0) continue;
        if(it.kind == StarKind::SortMethod || it.kind == StarKind::SortOrder) continue;
        const float depthA = std::clamp(1.0f - (it.p.z - it.z0) / 1400.0f, 0.4f, 1.0f);
        drawStarLine(renderer, it.px, it.py, it.p.x, it.p.y, it.alpha * depthA, static_cast<float>(it.link));
    }

    // ===== まとまりの名前 =====
    {
        const double nameA = std::clamp((el - start - 300.0) / 400.0, 0.0, 1.0);
        for(const auto& h : headers){
            drawFitText(renderer, labelFont, h.second, SDL_Color{0, 230, 255, 255}, static_cast<int>(h.first.x), static_cast<int>(h.first.y),
                        1.05, 320, 1, static_cast<Uint8>(255.0 * nameA * (leaveQ > 0.0 ? 1.0 - leaveQ : 1.0)));
        }
    }

    // ===== 星：奥から順に =====
    std::vector<size_t> order(items.size());
    for(size_t i = 0; i < order.size(); i++) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b){ return items[a].p.z > items[b].p.z; });
    if(!breaking) st.snap.clear();
    for(size_t oi : order){
        const Item& it = items[oi];
        if(it.size < 2.0f || it.alpha <= 0.01f) continue;
        const float depthA = std::clamp(1.0f - (it.p.z - it.z0) / 1400.0f, 0.4f, 1.0f);
        const float a = it.alpha * depthA;
        const float size = it.size * (1.0f + 0.14f * it.hl);
        const float t = tSec + it.index * 0.7f;
        const bool orbit = (it.kind == StarKind::Song);
        const bool locked = (it.kind == StarKind::Song) && it.sub == "LOCKED";
        if(it.breakQ > 0.0){
            if(it.breakQ < STAR_FADE_BREAK){
                drawStarCube(renderer, it.p.x, it.p.y, size, t, it.img, a * static_cast<float>(1.0 - it.breakQ / STAR_FADE_BREAK),
                             orbit, 0.0f, static_cast<float>(it.breakQ * 2.5));
            }
            drawStarBreak(renderer, it.p.x, it.p.y, size, it.breakQ, a, static_cast<unsigned>(it.index) + 501u, cubeX, cubeY);
            continue;
        }
        drawStarCube(renderer, it.p.x, it.p.y, size, t, it.img, a * (locked ? 0.55f : 1.0f), orbit, it.hl, it.glitch);
        if(it.kind == StarKind::SortMethod || it.kind == StarKind::SortOrder){
            // 選択肢の名前は、星の中に
            drawFitText(renderer, labelFont, it.label, it.hl >= 1.0f ? SDL_Color{255, 255, 255, 255} : SDL_Color{200, 230, 245, 255},
                        static_cast<int>(it.p.x), static_cast<int>(it.p.y), 0.85, static_cast<int>(size * 1.6f), 1, static_cast<Uint8>(255.0f * a));
        }
        else if(it.p.z > -9000.0f && !it.label.empty()){
            const int ly = static_cast<int>(it.p.y + size * (orbit ? 0.95f : 0.85f) + 14.0f);
            drawFitText(renderer, labelFont, it.label, SDL_Color{235, 240, 250, 255}, static_cast<int>(it.p.x), ly, 0.8, 200, 1, static_cast<Uint8>(255.0f * a));
            if(!it.sub.empty()){
                drawFitText(renderer, labelFont, it.sub, orbit ? SDL_Color{150, 150, 170, 255} : SDL_Color{150, 200, 230, 255},
                            static_cast<int>(it.p.x), ly + 26, 0.6, 190, 1, static_cast<Uint8>(255.0f * a));
            }
        }
        if(it.clickable) st.hits.push_back({it.index, SDL_FRect{it.p.x - size * 0.75f, it.p.y - size * 0.75f, size * 1.5f, size * 1.5f}, it.kind});
        if(!breaking && it.p.z > -9000.0f) st.snap.push_back({it.p.x, it.p.y, size, it.img, a, orbit});   // 次に入れ替わるとき、ここから分解する
    }
}

// =====================================================================
//  並べ替えのマーク（右上）：星と同じガラスの立方体の中に、並べ替えの印（長さの違う 3 本の棒）
//    下に今の方式（曲の星座：デフォルト・レベル・曲名・スコア ＋ 昇順／降順、ジャンルの星座：ジャンルの並べ方）
//    押すと、星が一時的に Cube へ吸い込まれて、方式を決める星（上の段）と昇順／降順の星（下の段）が出てくる
// =====================================================================
static constexpr float SORT_MARK_X = SCREEN_W - 170.0f, SORT_MARK_Y = 150.0f;
void draw_SortMark(SDL_Renderer* renderer, TTF_Font* labelFont, bool songMode, SortKey key, bool desc, bool open){
    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    const float size = 86.0f;
    g_hitSortMark = SDL_Rect{static_cast<int>(SORT_MARK_X - size), static_cast<int>(SORT_MARK_Y - size), static_cast<int>(size * 2), static_cast<int>(size * 2)};
    const bool hov = pointIn(g_hitSortMark, mx, my);
    const float t = static_cast<float>(SDL_GetTicks()) / 1000.0f;
    drawStarCube(renderer, SORT_MARK_X, SORT_MARK_Y, size, t * 0.8f, nullptr, 1.0f, true, open ? 1.0f : (hov ? 0.5f : 0.0f));
    // 並べ替えの印：長さの違う 3 本の棒
    const SDL_Color c = {220, 250, 255, 255};
    for(int k = 0; k < 3; k++){
        const float w = size * (0.42f - k * 0.1f);
        drawThickLine(renderer, SORT_MARK_X - size * 0.22f, SORT_MARK_Y - size * 0.16f + k * size * 0.16f,
                      SORT_MARK_X - size * 0.22f + w, SORT_MARK_Y - size * 0.16f + k * size * 0.16f, 3.0f, c);
    }
    std::string name;
    if(songMode){
        const char* kn = key == SortKey::Default ? "デフォルト" : key == SortKey::Level ? "レベル" : key == SortKey::Title ? "曲名" : "スコア";
        name = std::string(kn) + (desc ? "  降順" : "  昇順");
    }
    else{
        name = genreSortName(g_genreSort);
    }
    drawFitText(renderer, labelFont, "SORT", SDL_Color{0, 230, 255, 255}, static_cast<int>(SORT_MARK_X), static_cast<int>(SORT_MARK_Y + size * 0.95f + 10.0f), 0.8, 200, 1);
    drawFitText(renderer, labelFont, name, SDL_Color{235, 240, 250, 255}, static_cast<int>(SORT_MARK_X), static_cast<int>(SORT_MARK_Y + size * 0.95f + 38.0f), 0.75, 230, 1);
}

// =====================================================================
//  ALL のページの矢印（Cube の左右）とページ番号（Cube の下）
//    矢印を押す（PageUp / PageDown）と、今の星が Cube に吸い込まれて、次（前）のページのまとまりが霧散する
//    まとまりを開いている間は、まとまりの名前と「Cube を押すと戻る」を出す
// =====================================================================
void draw_AllArrows(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, const StarState& st){
    float cx, cy;
    showcaseCubeCenter(cx, cy);
    g_hitAllPrev = g_hitAllNext = SDL_Rect{0, 0, 0, 0};
    if(st.allExpand >= 0){
        drawFitText(renderer, labelFont, "Cube を押す / ESC で、まとまりの一覧へ戻る", SDL_Color{150, 170, 190, 255},
                    static_cast<int>(cx), static_cast<int>(cy + 125.0f), 0.8, 600, 1);
        return;
    }
    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    const float t = static_cast<float>(SDL_GetTicks()) / 1000.0f;
    for(int side = -1; side <= 1; side += 2){
        const float ax = cx + side * 175.0f, ay = cy;
        const SDL_Rect hit = {static_cast<int>(ax - 45), static_cast<int>(ay - 55), 90, 110};
        const bool hov = pointIn(hit, mx, my);
        const float bob = std::sin(t * 3.0f) * 4.0f * side;   // 外へ少しゆれる
        const float s = hov ? 34.0f : 28.0f;
        const float tipX = ax + side * s + bob, backX = ax - side * s * 0.6f + bob;
        const SDL_Color c = {200, 250, 255, static_cast<Uint8>(hov ? 255 : 190)};
        star_detail::glowDisc(renderer, ax + bob, ay, s * 2.2f, SDL_Color{200, 250, 255, 255}, hov ? 70.0f : 35.0f);
        for(int k = 0; k < 2; k++){   // 二重の矢印（》）
            const float off = -side * k * s * 0.55f;
            drawThickLine(renderer, backX + off, ay - s, tipX + off, ay, 3.0f, c);
            drawThickLine(renderer, tipX + off, ay, backX + off, ay + s, 3.0f, c);
        }
        if(side < 0) g_hitAllPrev = hit; else g_hitAllNext = hit;
    }
    drawFitText(renderer, font, std::to_string(st.allPage + 1) + " / " + std::to_string(st.allPages), SDL_Color{235, 245, 255, 255},
                static_cast<int>(cx), static_cast<int>(cy + 120.0f), 0.8, 240, 1);
    drawFitText(renderer, labelFont, "[PageUp / PageDown]", SDL_Color{140, 150, 170, 255}, static_cast<int>(cx), static_cast<int>(cy + 158.0f), 0.65, 260, 1);
}

// =====================================================================
//  曲のウィンドウ（曲の星を押すと出る）
//    左：ジャケット絵　右：曲名・作曲者・難易度のマーク（押すと変わる）・自分の記録（ハイスコア・ランク・クリア状況）・
//    BPM・ノーツ数・譜面製作者　下：PLAY・AUTO・試聴・設定のボタン
//    出てくるときは、ほかのウィンドウと同じく Cube から作り出す（QuarryReveal.h）
// =====================================================================
static const SDL_Rect SONG_WIN = {360, 140, 1200, 780};
static SDL_Texture* g_songWinLayer = nullptr;

// 譜面のノーツ数（読んだものは覚えておく）
static int countChartNotes(const std::string& scorePath, int fileIndex){
    static std::unordered_map<std::string, int> cache;
    const std::string key = scorePath + "#" + std::to_string(fileIndex);
    auto it = cache.find(key);
    if(it != cache.end()) return it->second;
    int n = 0;
    std::ifstream in(toUtf8Path(scorePath));
    if(in.is_open()){
        try{
            json j;
            in >> j;
            const json* root = &j;
            if(j.contains("difficulties") && j.at("difficulties").is_array()){
                const auto& d = j.at("difficulties");
                if(fileIndex >= 0 && static_cast<size_t>(fileIndex) < d.size()) root = &d[fileIndex];
            }
            if(root->contains("notes") && root->at("notes").is_array()) n = static_cast<int>(root->at("notes").size());
        }
        catch(const json::exception&){}
    }
    cache.emplace(key, n);
    return n;
}

static void drawSongWinButton(SDL_Renderer* renderer, TTF_Font* font, const SDL_Rect& r, const std::string& label,
                              bool primary, bool on){
    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    const bool hov = pointIn(r, mx, my);
    const SDL_Color fill = primary ? SDL_Color{0, 170, 220, static_cast<Uint8>(hov ? 230 : 190)}
                                   : (on ? SDL_Color{0, 120, 160, 210} : SDL_Color{20, 30, 50, static_cast<Uint8>(hov ? 230 : 190)});
    drawItemFrame(renderer, r, fill, SDL_Color{0, 220, 255, 255}, hov ? 3 : 2);
    drawFitText(renderer, font, label, primary ? SDL_Color{255, 255, 255, 255} : SDL_Color{220, 240, 255, 255},
                r.x + r.w / 2, r.y + r.h / 2, primary ? 0.95 : 0.7, r.w - 20, 1);
}

static void drawSongWinBody(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, JacketManager& jm,
                            const SongInfo& song, int diffIndex, bool autoplay){
    const SDL_Rect w = SONG_WIN;
    PanelWindow pw;
    pw.title = "MUSIC";
    pw.x = w.x; pw.y = w.y; pw.w = w.w; pw.h = w.h;
    pw.titleAlpha = 1.0;
    pw.initialized = true;
    drawPanelBack(renderer, labelFont, pw, true);   // ほかのウィンドウと同じ見た目（タブ付き）

    // 左：ジャケット
    const SDL_Rect jr = {w.x + 50, w.y + 60, 440, 440};
    if(SDL_Texture* jt = getJacket(jm, renderer, song)) SDL_RenderCopy(renderer, jt, nullptr, &jr);
    drawItemFrame(renderer, jr, SDL_Color{0, 0, 0, 0}, SDL_Color{0, 220, 255, 255}, 2);
    if(songLocked(song)){
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 150);
        SDL_RenderFillRect(renderer, &jr);
        drawFitText(renderer, font, "LOCKED", SDL_Color{200, 200, 215, 255}, jr.x + jr.w / 2, jr.y + jr.h / 2, 1.0, jr.w - 40, 1);
    }

    // 右の列
    const int X = w.x + 540, RW = w.w - 540 - 50;
    drawFitText(renderer, font, song.title, SDL_Color{255, 255, 255, 255}, X, w.y + 85, 1.05, RW, 0);
    drawFitText(renderer, labelFont, "COMPOSER   " + song.composer, SDL_Color{200, 220, 235, 255}, X, w.y + 140, 1.0, RW, 0);

    // 難易度のマーク（選曲画面と同じマーク。押すと変わる）
    g_hitDiffMarks.clear();
    const DifficultyInfo* diff = nullptr;
    if(!song.difficulties.empty()){
        const int n = static_cast<int>(song.difficulties.size());
        const float step = std::min(116.0f, static_cast<float>(RW) / std::max(1, n));
        int mx = 0, my = 0;
        SDL_GetMouseState(&mx, &my);
        const int cy = w.y + 235;
        for(int i = 0; i < n; i++){
            const float x = X + step * (i + 0.5f);
            const bool sel = (i == diffIndex);
            const SDL_Rect hit = {static_cast<int>(x - step * 0.5f), cy - 50, static_cast<int>(step), 100};
            const bool hov = pointIn(hit, mx, my);
            const float size = 64.0f * (sel ? 1.25f : (hov ? 1.08f : 1.0f));
            drawDiffMark(renderer, x, static_cast<float>(cy), size, difficultyColor(song.difficulties[i].name), sel ? 1.0 : 0.55,
                         static_cast<uint32_t>(i) + 700u, isSixLineDifficulty(song.difficulties[i].name));
            drawFitText(renderer, font, song.difficulties[i].level, HOLO_FRONT_COLOR, static_cast<int>(x), cy, sel ? 0.66 : 0.52,
                        static_cast<int>(size * 1.2f), 1, static_cast<Uint8>(sel ? 255 : 180));
            g_hitDiffMarks.push_back(hit);
        }
        diff = &song.difficulties[std::clamp(diffIndex, 0, n - 1)];
        drawFitText(renderer, font, diff->name, difficultyColor(diff->name), X, w.y + 320, 0.85, RW / 2, 0);
        drawFitText(renderer, labelFont, "Lv." + diff->level, SDL_Color{235, 235, 245, 255}, X + RW / 2, w.y + 320, 1.1, RW / 2, 0);
    }

    // 自分の記録
    const int fileIndex = diff ? diff->fileIndex : 0;
    const SongRecord rec = loadRecord(song.scorePath, fileIndex);
    {
        const SDL_Rect box = {X, w.y + 360, RW, 150};
        drawItemFrame(renderer, box, SDL_Color{10, 20, 35, 170}, SDL_Color{0, 150, 200, 255}, 2);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%07d", rec.score);
        drawFitText(renderer, labelFont, "HIGH SCORE", SDL_Color{150, 170, 190, 255}, box.x + 24, box.y + 32, 1.0, 300, 0);
        drawFitText(renderer, font, rec.plays > 0 ? buf : "-------", SDL_Color{255, 255, 255, 255}, box.x + 24, box.y + 85, 1.1, 320, 0);
        const std::string rank = rec.plays > 0 ? recordRank(rec.score) : "-";
        drawFitText(renderer, labelFont, "RANK", SDL_Color{150, 170, 190, 255}, box.x + 380, box.y + 32, 1.0, 120, 0);
        drawFitText(renderer, font, rank, rec.plays > 0 ? recordRankColor(rank) : SDL_Color{120, 120, 140, 255},
                    box.x + 380, box.y + 85, 1.25, 150, 0);
        const char* clear = rec.sap ? "S-ALL PERFECT" : rec.ap ? "ALL PERFECT" : rec.fc ? "FULL COMBO" : rec.plays > 0 ? "CLEAR" : "NO PLAY";
        const SDL_Color cc = rec.sap ? SDL_Color{255, 235, 150, 255} : rec.ap ? SDL_Color{255, 215, 0, 255}
                           : rec.fc ? SDL_Color{0, 255, 255, 255} : rec.plays > 0 ? SDL_Color{0, 255, 120, 255} : SDL_Color{120, 120, 140, 255};
        drawFitText(renderer, labelFont, "STATUS", SDL_Color{150, 170, 190, 255}, box.x + 24, box.y + 128, 1.0, 120, 0);
        drawFitText(renderer, labelFont, clear, cc, box.x + 130, box.y + 128, 1.1, RW - 160, 0);
    }

    // BPM・ノーツ数・譜面製作者
    {
        char bpm[32];
        std::snprintf(bpm, sizeof(bpm), "BPM %.0f", song.bpm);
        const int notes = countChartNotes(song.scorePath, fileIndex);
        const std::string creator = (diff && !diff->chartCreator.empty()) ? diff->chartCreator : song.ChartCreator;
        drawFitText(renderer, labelFont, std::string(bpm) + "    NOTES " + std::to_string(notes), SDL_Color{220, 235, 250, 255},
                    X, w.y + 545, 1.05, RW, 0);
        drawFitText(renderer, labelFont, "CHART   " + creator, SDL_Color{0, 255, 255, 255}, X, w.y + 585, 1.0, RW, 0);
        drawFitText(renderer, labelFont, "LENGTH   " + songLengthLabel(song), SDL_Color{200, 220, 235, 255}, w.x + 50, w.y + 530, 1.0, 440, 0);
    }

    // ボタン
    const int by = w.y + w.h - 150;
    g_hitPlay       = {w.x + 50, by, 360, 80};
    g_hitAuto       = {w.x + 440, by, 210, 80};
    g_hitPreviewBtn = {w.x + 680, by, 210, 80};
    g_hitSetting    = {w.x + 920, by, 230, 80};
    drawSongWinButton(renderer, font, g_hitPlay, "PLAY", true, false);
    drawSongWinButton(renderer, font, g_hitAuto, autoplay ? "AUTO: ON" : "AUTO: OFF", false, autoplay);
    drawSongWinButton(renderer, font, g_hitPreviewBtn, "試聴", false, false);
    drawSongWinButton(renderer, font, g_hitSetting, "設定", false, false);
    drawFitText(renderer, labelFont, "[ENTER]:プレイ   [←→]:難易度   [Ctrl+ENTER]:オート   [F2]:設定   [ESC]:閉じる",
                SDL_Color{150, 150, 170, 255}, w.x + w.w / 2, w.y + w.h - 40, 0.9, w.w - 80, 1);
}

void draw_SongWindow(SDL_Renderer* renderer, TTF_Font* font, TTF_Font* labelFont, JacketManager& jm,
                     const SongInfo& song, int diffIndex, bool autoplay, double openMs){
    // 後ろを少し暗くする
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, static_cast<Uint8>(110.0 * std::min(1.0, openMs / 200.0)));
    const SDL_Rect full = {0, 0, SCREEN_W, SCREEN_H};
    SDL_RenderFillRect(renderer, &full);

    if(!QuarryReveal::done(openMs)){
        if(!g_songWinLayer) g_songWinLayer = quarryMakeLayer(renderer);
        if(g_songWinLayer){
            SDL_Texture* prev = quarryBeginLayer(renderer, g_songWinLayer);
            drawSongWinBody(renderer, font, labelFont, jm, song, diffIndex, autoplay);
            SDL_SetRenderTarget(renderer, prev);
            float cubeX, cubeY;
            showcaseCubeCenter(cubeX, cubeY);
            const SDL_Rect area = {SONG_WIN.x - 8, SONG_WIN.y - 50, SONG_WIN.w + 16, SONG_WIN.h + 58};
            QuarryReveal::draw(renderer, g_songWinLayer, SONG_WIN, area, cubeX, cubeY, openMs);
            g_hitPlay = g_hitAuto = g_hitPreviewBtn = g_hitSetting = SDL_Rect{0, 0, 0, 0};   // できあがるまでは押せない
            g_hitDiffMarks.clear();
            return;
        }
    }
    drawSongWinBody(renderer, font, labelFont, jm, song, diffIndex, autoplay);
}

void destroySongWindow(){
    if(g_songWinLayer) SDL_DestroyTexture(g_songWinLayer);
    g_songWinLayer = nullptr;
}