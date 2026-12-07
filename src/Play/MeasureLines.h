#pragma once

// =====================================================================
//  MeasureLines.h — プレイ画面の小節線の時刻  src/Play/MeasureLines.h
//
//  ■ 小節線の決め方（ChartCreate.cpp の小節線と同じ。buildSigSegs）
//    ・拍子の区切り：曲の始まり（拍 0）と、各 BPM イベントの位置。区切りごとに新しい小節が始まる
//    ・1 小節 = 分子 × (4 ÷ 分母) 拍（4 分音符いくつ分か）。区切りの先頭から、この間隔で小節線を置く
//    ・拍子は、難易度の "sigNum" / "sigDen"（曲の始まり）と、"bpmEvents" の各イベントの "sigNum" / "sigDen"
//      （拍子が書いていない古い譜面は 4/4）
//    ・拍 ⇔ 時刻の変換は、ロングの中継点と同じ TempoMap（Editortempo.h）
//  ■ 時刻は譜面の時刻（ノーツの targetTime と同じ）。描くのは renderGame.h の drawMeasureLines
// =====================================================================

#include "GameCommon.h"
#include "Play/loadScore.h"   // json・toUtf8Path・TempoMap（Editortempo.h）
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <vector>

// 小節線の時刻を、小さい順に（untilMs を越えるまで）
inline std::vector<int32_t> loadMeasureLines(const std::string& filename, int difficultyIndex, int32_t untilMs){
    std::vector<int32_t> out;
    std::ifstream file(toUtf8Path(filename));
    if(!file.is_open()) return out;
    json j;
    try{
        file >> j;
    }
    catch(const json::exception&){
        return out;
    }

    const json* root = &j;
    if(j.contains("difficulties") && j.at("difficulties").is_array()){
        const auto& diffs = j.at("difficulties");
        if(difficultyIndex < 0 || static_cast<size_t>(difficultyIndex) >= diffs.size()) return out;
        root = &diffs[difficultyIndex];
    }

    // BPM（loadScore と同じ読み方）と拍子
    double chartBpm = j.value("bpm", 120.0);
    chartBpm = root->value("bpm", chartBpm);
    struct SigEvent{ double time; int num, den; };
    std::vector<TempoPoint> bpmPoints;
    std::vector<SigEvent> sigEvents;
    if(root->contains("bpmEvents") && root->at("bpmEvents").is_array()){
        for(const auto& b : root->at("bpmEvents")){
            const double t = b.value("time", 0.0);
            bpmPoints.push_back({t, b.value("bpm", chartBpm)});
            sigEvents.push_back({t, std::max(1, b.value("sigNum", 4)), std::max(1, b.value("sigDen", 4))});
        }
    }
    const TempoMap tm = makeTempoMap(chartBpm, bpmPoints);

    // 拍子の区切り（拍の位置・拍子）
    struct Seg{ double beat; int num, den; };
    std::vector<Seg> segs;
    segs.push_back({0.0, std::max(1, root->value("sigNum", 4)), std::max(1, root->value("sigDen", 4))});
    std::stable_sort(sigEvents.begin(), sigEvents.end(), [](const SigEvent& a, const SigEvent& b){ return a.time < b.time; });
    for(const auto& e : sigEvents){
        const double bb = std::max(0.0, tempoBeatAt(tm, e.time));
        if(bb <= segs.back().beat + 1.0e-9) segs.back() = {bb, e.num, e.den};   // 同じ位置なら後のものを使う
        else segs.push_back({bb, e.num, e.den});
    }

    // 区切りごとに、先頭から 1 小節ずつ
    for(size_t i = 0; i < segs.size(); i++){
        const double len = segs[i].num * 4.0 / segs[i].den;
        const double end = (i + 1 < segs.size()) ? segs[i + 1].beat : std::numeric_limits<double>::infinity();
        for(long k = 0; k < 100000; k++){
            const double beat = segs[i].beat + k * len;
            if(beat >= end - 1.0e-6) break;   // 次の区切りの先頭は、次の区切りで置く
            const double t = tempoTimeAt(tm, beat);
            if(t > untilMs) return out;
            out.push_back(static_cast<int32_t>(std::lround(t)));
        }
    }
    return out;
}