#pragma once

// =====================================================================
//  ShopData.h — SHOP の品物・値段（shop.json）と、買った物・装備（shop_save.json）  src/ShopData.h
//
//  ■ 品物の種類（SHOP 画面の下のボタン）
//    楽曲      ：1 曲ずつ買える。scores/ の中のフォルダ（＝選曲画面のデフォルトのジャンル）ごとに、まとめても買える
//                （まとめて買う値段 = そのフォルダのまだ買っていない曲の値段の合計）
//    ノーツスキン・レーン：買って、1 つを装備する（shop_save.json の "equipped"）。
//                ノーツスキンは hologram（Play/NoteSkin.h）。値段はどれも skinPrice Cube。装備した物は shopEquippedSkin() で分かる。
//                装備しているスキンをもう一度選ぶと外れて、いつもの見た目に戻る
//    ノーツ音  ：sounds/tap/ の中の音のファイルが、そのまま品物になる（1 つ tapSoundPrice Cube）。
//                買うと、設定のノーツ音で選べるようになる（TapSound.h）。装備 = 設定のノーツ音（PlayerSettings::tapSound）を変える
//
//  ■ 曲の名前（id）＝「フォルダの名前/譜面のファイルの名前」  例："Pops/song1.json"
//  ■ ノーツ音の名前（id）＝「tap/ファイル名」  例："tap/bell.wav"
//
//  ■ 曲の値段（上から順に、決まっている物を使う）
//    1. 譜面の "price"（ChartCreate の「情報」で決める）
//    2. shop.json の "songPrices"
//    3. shop.json の "songPrice"
//
//  ■ shop.json（値段と品物。無ければ、仮の値で作る。あとで自由に書き換えてよい）
//      {
//        "songPrice": 100,                        // 1 曲の値段（譜面にも songPrices にも無い曲）
//        "songPrices": {"Pops/song1.json": 150},  // 曲ごとの値段
//        "freeGenres": ["Pops"],                  // 最初から遊べるフォルダ（買わなくてよい）
//        "tapSoundPrice": 10000,                  // ノーツ音 1 つの値段
//        "skinPrice": 30000,                      // ノーツスキン 1 つの値段（どのスキンも同じ。品物の "price" は使わない）
//        "skin":  [{"id": "hologram", "name": "hologram", "desc": "..."}],
//        "lane":  [...]
//      }
//    ・前の版で作った仮のノーツスキン（skin_standard など 4 つ）とノーツ音の一覧（"sound"）は、読んだときに消して保存し直す
//    ・"skinCatalog" が 2 より小さい（前の版の）shop.json は、ノーツスキンの一覧を hologram だけにして保存し直す（1 回だけ）
//    ・値段 0 の品物は、最初から持っている（買わなくてよい）
//    ・初めて作るときは、scores/ のフォルダの名前の順で一番前のフォルダを freeGenres に入れる
//
//  ■ shop_save.json（買った物と装備。cubes.json と同じフォルダ）
//      {"ownedSongs": ["Vocaloid/v1.json"], "owned": ["skin_neon"], "equipped": {"skin": "skin_neon", "lane": "...", "sound": "..."}}
//    ・"unlockedGenres"（前の版で、フォルダごと解放したもの）も読む。そのフォルダの曲は、全部遊べる
//
//  ■ フォルダの名前は UTF-8 で扱う（選曲画面の SongInfo::folder と同じ。日本語のフォルダ名でもずれない）
// =====================================================================

#include "GameCommon.h"
#include "Play/CubeWallet.h"
#include "TapSound.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

inline constexpr const char* SHOP_CATALOG_PATH = "shop.json";
inline constexpr const char* SHOP_SAVE_PATH    = "shop_save.json";

// 品物の種類（SHOP 画面の下のボタンの順）
enum class ShopKind{ Music = 0, Skin, Lane, Sound };
inline constexpr int SHOP_KIND_COUNT = 4;
inline constexpr const char* SHOP_KIND_NAMES[SHOP_KIND_COUNT] = {"楽曲", "ノーツスキン", "レーン", "ノーツ音"};
inline constexpr const char* SHOP_KIND_KEYS[SHOP_KIND_COUNT]  = {"music", "skin", "lane", "sound"};   // json の名前

struct ShopItem{
    std::string id;          // 楽曲ならフォルダの名前、ほかは "skin_neon" のような名前
    std::string name;        // 画面に出す名前
    std::string desc;        // 説明（楽曲なら「12 曲」）
    long long   price = 0;
    ShopKind    kind = ShopKind::Skin;
    int         order = 0;   // shop.json に書いた順（「おすすめ順」の並び）
};

// 楽曲のフォルダの中の 1 曲
struct ShopSong{
    std::string id;          // "フォルダ/ファイル名.json"
    std::string title;       // 画面に出す名前（譜面のファイルの名前から。選曲画面と同じ）
    std::string composer;
    long long   price = 0;
    std::string scorePath;        // 譜面のファイル（UTF-8。"scores/フォルダ/ファイル名.json"）。難易度を読むのに使う
    std::string jacket;           // 譜面の "jacket"（jackets/ の中のファイル名。無ければ曲名.png / .jpg を探す。選曲画面と同じ）
    std::string bgm;              // 譜面の "bgm"（sounds/ の中のファイル名。無ければ曲名.mp3 / .wav を探す。選曲画面と同じ）
    double      previewStartMs = 0.0;   // 譜面の "previewStart"（ChartCreate で決めた試聴の開始位置。曲ファイル上の ms）
    long long   chartPrice = -1;        // 譜面の "price"（ChartCreate で決めた値段。-1 = 決めていない）
};

struct ShopCatalog{
    long long songPrice = 100;
    std::map<std::string, long long> songPrices;
    long long tapSoundPrice = 10000;
    long long skinPrice = 30000;
    std::vector<std::string> freeGenres;
    std::vector<ShopItem> goods[SHOP_KIND_COUNT];   // [Music] は scores/ のフォルダから作る（shop.json には書かない）
    std::map<std::string, std::vector<ShopSong>> songs;   // フォルダの名前 → その中の曲（名前の順）
};

struct ShopSave{
    std::set<std::string> unlockedGenres;           // 前の版の「フォルダごと解放」
    std::set<std::string> ownedSongs;               // 買った曲（"フォルダ/ファイル名.json"）
    std::set<std::string> owned;
    std::map<std::string, std::string> equipped;    // "skin" → "skin_neon" など
};

// 選曲画面から SHOP へ行くとき：戻る画面と、最初に選んでおく楽曲のフォルダ
inline GameScene   g_shopReturnScene = GameScene::Menu;
inline std::string g_shopFocusFolder;
inline std::string g_shopFocusSong;    // その曲の一覧のウィンドウを開いて、この曲を選んでおく（"フォルダ/ファイル名.json"）

// 曲の名前（id）
inline std::string shopSongId(const std::string& folder, const std::string& fileName){
    return folder + "/" + fileName;
}

// パスの最後の名前を UTF-8 の文字で
inline std::string shopU8Name(const std::filesystem::path& p){
    const std::u8string u8 = p.filename().u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

// scores/ の中の、譜面（.json）が 1 つ以上あるフォルダ（名前の順）と、その中の曲（名前の順。値段はまだ入れない）
inline std::vector<std::pair<std::string, std::vector<ShopSong>>> listScoreFolders(){
    std::vector<std::pair<std::string, std::vector<ShopSong>>> out;
    namespace fs = std::filesystem;
    std::error_code ec;
    if(!fs::is_directory("scores", ec)) return out;
    for(const auto& ent : fs::directory_iterator("scores", ec)){
        if(!ent.is_directory(ec)) continue;
        const std::string folder = shopU8Name(ent.path());
        std::vector<ShopSong> songs;
        for(const auto& f : fs::directory_iterator(ent.path(), ec)){
            if(!f.is_regular_file(ec) || f.path().extension() != ".json") continue;
            ShopSong s;
            s.id = shopSongId(folder, shopU8Name(f.path()));
            const std::u8string stem = f.path().stem().u8string();
            s.title.assign(reinterpret_cast<const char*>(stem.data()), stem.size());
            s.scorePath = "scores/" + s.id;
            try{
                std::ifstream in(f.path());
                nlohmann::json j;
                in >> j;
                s.composer = j.value("composer", std::string());
                s.jacket = j.value("jacket", std::string());
                s.bgm = j.value("bgm", std::string());
                s.previewStartMs = j.value("previewStart", 0.0);
                if(j.contains("price") && j["price"].is_number()) s.chartPrice = std::max<long long>(0, j["price"].get<long long>());
            }
            catch(const std::exception&){}
            songs.push_back(s);
        }
        if(songs.empty()) continue;
        std::sort(songs.begin(), songs.end(), [](const ShopSong& a, const ShopSong& b){ return a.title < b.title; });
        out.push_back({folder, songs});
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b){ return a.first < b.first; });
    return out;
}

// ノーツスキンの一覧（今は hologram だけ。値段は skinPrice）
inline constexpr int SHOP_SKIN_CATALOG_VERSION = 2;
inline nlohmann::json defaultShopSkinsJson(){
    using nlohmann::json;
    return json::array({
        json{{"id", "hologram"}, {"name", "hologram"}, {"desc", "ブラウン管を通したような Cube 色のノーツ"}},
    });
}

// 初めてのときの仮の品物（値段 0 = 最初から持っている）
inline nlohmann::json defaultShopCatalogJson(){
    using nlohmann::json;
    json j;
    j["songPrice"] = 100;
    j["songPrices"] = json::object();
    const auto folders = listScoreFolders();
    j["freeGenres"] = folders.empty() ? json::array() : json::array({folders.front().first});
    auto item = [](const char* id, const char* name, const char* desc, int price){
        return json{{"id", id}, {"name", name}, {"desc", desc}, {"price", price}};
    };
    j["tapSoundPrice"] = 10000;
    j["skinPrice"] = 30000;
    j["skinCatalog"] = 2;
    j["skin"] = defaultShopSkinsJson();
    j["lane"] = json::array({
        item("lane_standard", "スタンダード", "いつものレーン", 0),
        item("lane_grid",     "グリッド",     "方眼の線が流れるレーン", 400),
        item("lane_galaxy",   "ギャラクシー", "星が流れるレーン", 700),
    });
    return j;
}

// shop.json を読む（無ければ仮の値で作って保存する）。楽曲の品物は scores/ のフォルダから作る
inline ShopCatalog loadShopCatalog(){
    using nlohmann::json;
    json j;
    bool ok = false;
    try{
        std::ifstream f(SHOP_CATALOG_PATH);
        if(f.is_open()){ f >> j; ok = true; }
    }
    catch(const std::exception& e){
        std::printf("shop.json が読めません（仮の値を使います）: %s\n", e.what());
        ok = false;
    }
    bool changed = !ok;
    if(!ok) j = defaultShopCatalogJson();
    // 前の版の仮のノーツスキン・ノーツ音の一覧を消す（ノーツ音は sounds/tap/ から作るようになったので）
    if(j.contains("skin") && j["skin"].is_array()){
        static const char* OLD_SKINS[] = {"skin_standard", "skin_neon", "skin_glass", "skin_pixel"};
        json kept = json::array();
        for(const auto& it : j["skin"]){
            const std::string id = it.is_object() ? it.value("id", std::string()) : std::string();
            if(std::find(std::begin(OLD_SKINS), std::end(OLD_SKINS), id) != std::end(OLD_SKINS)){ changed = true; continue; }
            kept.push_back(it);
        }
        j["skin"] = kept;
    }
    if(j.contains("sound")){ j.erase("sound"); changed = true; }
    if(!j.contains("tapSoundPrice")){ j["tapSoundPrice"] = 10000; changed = true; }
    if(!j.contains("skinPrice")){ j["skinPrice"] = 30000; changed = true; }
    if(j.value("skinCatalog", 0) < SHOP_SKIN_CATALOG_VERSION){
        // 前の版のノーツスキンを全部消して、hologram だけにする
        j["skin"] = defaultShopSkinsJson();
        j["skinCatalog"] = SHOP_SKIN_CATALOG_VERSION;
        changed = true;
    }
    if(changed){
        std::ofstream o(SHOP_CATALOG_PATH);
        if(o.is_open()) o << j.dump(2);
    }

    ShopCatalog c;
    c.songPrice = std::max<long long>(0, j.value("songPrice", 100LL));
    c.tapSoundPrice = std::max<long long>(0, j.value("tapSoundPrice", 10000LL));
    c.skinPrice = std::max<long long>(0, j.value("skinPrice", 30000LL));
    if(j.contains("songPrices") && j["songPrices"].is_object()){
        for(auto it = j["songPrices"].begin(); it != j["songPrices"].end(); ++it){
            if(it.value().is_number()) c.songPrices[it.key()] = std::max<long long>(0, it.value().get<long long>());
        }
    }
    if(j.contains("freeGenres") && j["freeGenres"].is_array()){
        for(const auto& g : j["freeGenres"]) if(g.is_string()) c.freeGenres.push_back(g.get<std::string>());
    }
    for(int k = 1; k < SHOP_KIND_COUNT; k++){
        if(k == static_cast<int>(ShopKind::Sound)) continue;   // ノーツ音は下で sounds/tap/ から作る
        const char* key = SHOP_KIND_KEYS[k];
        if(!j.contains(key) || !j[key].is_array()) continue;
        int order = 0;
        for(const auto& it : j[key]){
            if(!it.is_object() || !it.contains("id")) continue;
            ShopItem s;
            s.id    = it.value("id", std::string());
            s.name  = it.value("name", s.id);
            s.desc  = it.value("desc", std::string());
            s.price = std::max<long long>(0, it.value("price", 0LL));
            s.kind  = static_cast<ShopKind>(k);
            if(s.kind == ShopKind::Skin) s.price = c.skinPrice;   // ノーツスキンは、どれも同じ値段
            s.order = order++;
            if(!s.id.empty()) c.goods[k].push_back(s);
        }
    }
    // 楽曲：フォルダ 1 つが 1 枚のカード。カードの値段は、中の曲の値段の合計（並べ替えに使う）
    int order = 0;
    for(auto& [folder, songs] : listScoreFolders()){
        long long sum = 0;
        for(ShopSong& sg : songs){
            auto pit = c.songPrices.find(sg.id);
            if(sg.chartPrice >= 0)             sg.price = sg.chartPrice;   // 譜面の "price"（ChartCreate）
            else if(pit != c.songPrices.end()) sg.price = pit->second;
            else                               sg.price = c.songPrice;
            sum += sg.price;
        }
        ShopItem s;
        s.id    = folder;
        s.name  = folder;
        s.desc  = std::to_string(songs.size()) + " 曲";
        s.price = sum;
        s.kind  = ShopKind::Music;
        s.order = order++;
        c.goods[0].push_back(s);
        c.songs[folder] = std::move(songs);
    }
    // ノーツ音：sounds/tap/ の中の音のファイル 1 つが 1 つの品物
    order = 0;
    for(const std::string& f : listTapSoundFiles()){
        ShopItem s;
        s.id    = std::string(TAP_SOUND_SHOP_PREFIX) + f;
        s.name  = tapSoundDisplayName(f);
        s.desc  = "ノーツ音";
        s.price = c.tapSoundPrice;
        s.kind  = ShopKind::Sound;
        s.order = order++;
        c.goods[static_cast<int>(ShopKind::Sound)].push_back(s);
    }
    return c;
}

inline ShopSave loadShopSave(){
    ShopSave s;
    try{
        std::ifstream f(SHOP_SAVE_PATH);
        if(!f.is_open()) return s;
        nlohmann::json j;
        f >> j;
        if(j.contains("unlockedGenres") && j["unlockedGenres"].is_array()){
            for(const auto& g : j["unlockedGenres"]) if(g.is_string()) s.unlockedGenres.insert(g.get<std::string>());
        }
        if(j.contains("ownedSongs") && j["ownedSongs"].is_array()){
            for(const auto& g : j["ownedSongs"]) if(g.is_string()) s.ownedSongs.insert(g.get<std::string>());
        }
        if(j.contains("owned") && j["owned"].is_array()){
            for(const auto& g : j["owned"]) if(g.is_string()) s.owned.insert(g.get<std::string>());
        }
        if(j.contains("equipped") && j["equipped"].is_object()){
            for(auto it = j["equipped"].begin(); it != j["equipped"].end(); ++it){
                if(it.value().is_string()) s.equipped[it.key()] = it.value().get<std::string>();
            }
        }
    }
    catch(const std::exception& e){
        std::printf("shop_save.json が読めません: %s\n", e.what());
    }
    return s;
}

inline void saveShopSave(const ShopSave& s){
    nlohmann::json j;
    j["unlockedGenres"] = std::vector<std::string>(s.unlockedGenres.begin(), s.unlockedGenres.end());
    j["ownedSongs"]     = std::vector<std::string>(s.ownedSongs.begin(), s.ownedSongs.end());
    j["owned"]          = std::vector<std::string>(s.owned.begin(), s.owned.end());
    j["equipped"]       = s.equipped;
    std::ofstream f(SHOP_SAVE_PATH);
    if(!f.is_open()){
        std::printf("shop_save.json に保存できません\n");
        return;
    }
    f << j.dump(2);
}

// そのフォルダが丸ごと遊べるか（無料のフォルダ・前の版でフォルダごと解放した物。
//   フォルダが空 = チュートリアルなど、どのフォルダにも入っていない曲は、いつも遊べる）
inline bool isShopGenreFree(const ShopCatalog& c, const ShopSave& s, const std::string& folder){
    if(folder.empty()) return true;
    if(std::find(c.freeGenres.begin(), c.freeGenres.end(), folder) != c.freeGenres.end()) return true;
    return s.unlockedGenres.count(folder) > 0;
}

// その曲を遊べるか（フォルダが丸ごと遊べる・その曲を買った・値段 0 の曲）
inline bool isShopSongUnlocked(const ShopCatalog& c, const ShopSave& s, const std::string& folder, const std::string& songId){
    if(isShopGenreFree(c, s, folder)) return true;
    if(s.ownedSongs.count(songId) > 0) return true;
    auto it = c.songs.find(folder);
    if(it != c.songs.end()){
        for(const ShopSong& sg : it->second) if(sg.id == songId) return sg.price == 0;
    }
    return false;
}

// フォルダの中の、まだ買っていない曲（id）と、その値段の合計
struct ShopGenreRest{
    std::vector<std::string> ids;
    long long price = 0;
    int total = 0;           // フォルダの曲の数
};
inline ShopGenreRest shopGenreRest(const ShopCatalog& c, const ShopSave& s, const std::string& folder){
    ShopGenreRest r;
    auto it = c.songs.find(folder);
    if(it == c.songs.end()) return r;
    r.total = static_cast<int>(it->second.size());
    for(const ShopSong& sg : it->second){
        if(isShopSongUnlocked(c, s, folder, sg.id)) continue;
        r.ids.push_back(sg.id);
        r.price += sg.price;
    }
    return r;
}

// その品物を持っているか（楽曲はフォルダの曲を全部遊べるか。値段 0 の品物は最初から持っている）
inline bool isShopOwned(const ShopCatalog& c, const ShopSave& s, const ShopItem& it){
    if(it.kind == ShopKind::Music) return shopGenreRest(c, s, it.id).ids.empty();
    return it.price == 0 || s.owned.count(it.id) > 0;
}

// 装備している品物の id（まだ選んでいなければ、その種類の一番前の値段 0 の品物）
//   ノーツ音は設定（PlayerSettings::tapSound）で決まるので、ここでは扱わない（ShopScene.cpp が設定から作る）
//   ノーツスキンは、装備していなければ空（いつもの見た目）
inline std::string shopEquippedId(const ShopCatalog& c, const ShopSave& s, ShopKind kind){
    const int k = static_cast<int>(kind);
    auto it = s.equipped.find(SHOP_KIND_KEYS[k]);
    if(it != s.equipped.end()) return it->second;
    if(kind == ShopKind::Skin) return std::string();
    for(const auto& g : c.goods[k]) if(g.price == 0) return g.id;
    return c.goods[k].empty() ? std::string() : c.goods[k].front().id;
}

// 装備しているノーツスキンの id（プレイ画面などで使う。空 = いつもの見た目）
inline std::string shopEquippedSkin(){
    const ShopSave s = loadShopSave();
    auto it = s.equipped.find(SHOP_KIND_KEYS[static_cast<int>(ShopKind::Skin)]);
    return it != s.equipped.end() ? it->second : std::string();
}

// 買う（ノーツスキン・レーン・ノーツ音）：Cube が足りれば減らして保存し、持ち物に入れて保存する。買えたら true
inline bool shopBuy(const ShopCatalog& c, ShopSave& s, const ShopItem& it){
    if(it.kind == ShopKind::Music) return false;   // 楽曲は shopBuySongs で
    if(isShopOwned(c, s, it)) return false;
    long long cubes = loadCubeWallet();
    if(cubes < it.price) return false;
    cubes -= it.price;
    saveCubeWallet(cubes);
    s.owned.insert(it.id);
    saveShopSave(s);
    return true;
}

// 曲を買う（1 曲でも、フォルダのまだ買っていない曲をまとめてでも）。
//   値段は、その中でまだ買っていない曲の値段を、ここで足し直す（二重に払わないように）。買えたら true
inline bool shopBuySongs(const ShopCatalog& c, ShopSave& s, const std::string& folder, const std::vector<std::string>& ids){
    auto it = c.songs.find(folder);
    if(it == c.songs.end()) return false;
    long long price = 0;
    std::vector<std::string> buy;
    for(const std::string& id : ids){
        if(isShopSongUnlocked(c, s, folder, id)) continue;
        for(const ShopSong& sg : it->second){
            if(sg.id == id){ price += sg.price; buy.push_back(id); break; }
        }
    }
    if(buy.empty()) return false;
    long long cubes = loadCubeWallet();
    if(cubes < price) return false;
    cubes -= price;
    saveCubeWallet(cubes);
    for(const std::string& id : buy) s.ownedSongs.insert(id);
    saveShopSave(s);
    return true;
}