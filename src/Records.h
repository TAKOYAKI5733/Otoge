#pragma once

// =====================================================================
//  Records.h — 曲ごと・難易度ごとの自分の記録（ハイスコア・クリア状況）  src/Records.h
//
//  ■ 保存先：records.json（ゲームのフォルダ）
//      { "譜面のパス#難易度の番号": {"score": 最高スコア, "fc": FULL COMBO したか, "ap": ALL PERFECT したか,
//                                     "sap": S-ALL PERFECT したか, "plays": 遊んだ回数} , ... }
//    難易度の番号は、譜面ファイルの中の元の番号（DifficultyInfo::fileIndex。playGame に渡す番号と同じ）
//  ■ 書く所：PlayScene.cpp（曲を最後まで遊んでリザルトへ進んだときだけ。オート・テストプレイ・チュートリアルは書かない）
//  ■ 読む所：SelectScene.cpp（曲のウィンドウのハイスコア・ランク・クリア状況）
//    スコア・FC・AP・S-AP は、それぞれ今までで一番良いものを残す（下がることはない）
// =====================================================================

#include "GameCommon.h"
#include <fstream>
#include <string>
#include <nlohmann/json.hpp>

inline constexpr const char* RECORDS_PATH = "records.json";

struct SongRecord{
    int  score = 0;
    bool fc = false, ap = false, sap = false;
    int  plays = 0;
};

inline std::string recordKey(const std::string& scorePath, int fileIndex){
    return scorePath + "#" + std::to_string(fileIndex);
}

inline nlohmann::json loadRecordsJson(){
    nlohmann::json j = nlohmann::json::object();
    std::ifstream in(RECORDS_PATH, std::ios::binary);
    if(!in.is_open()) return j;
    try{
        in >> j;
    }
    catch(const nlohmann::json::exception&){
        j = nlohmann::json::object();
    }
    if(!j.is_object()) j = nlohmann::json::object();
    return j;
}

// 読んである records.json から 1 曲ぶんを取り出す（何曲も調べるときは、ファイルを 1 回だけ読んでこれを使う）
inline SongRecord recordFromJson(const nlohmann::json& j, const std::string& scorePath, int fileIndex){
    SongRecord r;
    const std::string key = recordKey(scorePath, fileIndex);
    if(!j.contains(key) || !j.at(key).is_object()) return r;
    const auto& e = j.at(key);
    r.score = e.value("score", 0);
    r.fc    = e.value("fc", false);
    r.ap    = e.value("ap", false);
    r.sap   = e.value("sap", false);
    r.plays = e.value("plays", 0);
    return r;
}

// 記録を読む（無ければ 0 のまま）
inline SongRecord loadRecord(const std::string& scorePath, int fileIndex){
    return recordFromJson(loadRecordsJson(), scorePath, fileIndex);
}

// 遊んだ結果を足す（一番良いものを残す）
inline void saveRecord(const std::string& scorePath, int fileIndex, int score, bool fc, bool ap, bool sap){
    nlohmann::json j = loadRecordsJson();
    const std::string key = recordKey(scorePath, fileIndex);
    nlohmann::json e = (j.contains(key) && j.at(key).is_object()) ? j.at(key) : nlohmann::json::object();
    e["score"] = std::max(e.value("score", 0), score);
    e["fc"]    = e.value("fc", false) || fc;
    e["ap"]    = e.value("ap", false) || ap;
    e["sap"]   = e.value("sap", false) || sap;
    e["plays"] = e.value("plays", 0) + 1;
    j[key] = e;
    std::ofstream out(RECORDS_PATH, std::ios::binary);
    if(out.is_open()) out << j.dump(2);
}

// ランク（ResultScene.cpp の calcRank と同じ区切り）
inline const char* recordRank(int score){
    if(score >= 990000) return "SSS";
    if(score >= 950000) return "SS";
    if(score >= 900000) return "S";
    if(score >= 880000) return "AAA";
    if(score >= 850000) return "AA";
    if(score >= 800000) return "A";
    if(score >= 700000) return "B";
    if(score >= 600000) return "C";
    return "F";
}
inline SDL_Color recordRankColor(const std::string& rank){
    if(rank == "SSS") return {255, 215, 0, 255};
    if(rank == "SS")  return {255, 255, 100, 255};
    if(rank == "S")   return {0, 255, 255, 255};
    if(rank == "AAA" || rank == "AA" || rank == "A") return {0, 255, 120, 255};
    if(rank == "B")   return {255, 165, 0, 255};
    return {200, 200, 210, 255};
}