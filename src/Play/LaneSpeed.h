#pragma once

// =====================================================================
//  LaneSpeed.h — レーンごとの A_SpeedEvent・B_SpeedEvent   src/Play/LaneSpeed.h
//
//  ■ 速度イベントは lane（左端のレーン）〜 lane + width − 1 のレーンだけに効く（いつもは 0 と 6 ＝ 全部のレーン）
//    レーン 0〜5 のほかに「全体」（番号 6）も持つ。全体には、全部のレーンに効くイベントだけが入る
//    （小節線など、どのレーンにも属さないものは全体の速さで流れる）
//    → 全部のイベントが全部のレーンに効く譜面（今までの譜面）では、どのレーンも全体と同じになり、前とまったく同じ動き
//
//  ■ A_SpeedEvent・B_SpeedEvent：buildLaneSpeedMaps が、レーンごとに A と B を合わせた速さの流れ maps[0〜6] を作る
//    （そのレーンに効くイベントだけで ScrollMap::buildUnified。A と B は同じ 1 つの速さを変える。Play/BSpeedEvent.h）
//    毎フレーム laneSpeedsAt で、レーンごとの今の座標の倍率（A の速さ）を取り出す
//    ※ 前の updateLaneNoteSpeeds（A を毎フレーム追いかける）・buildLaneScrollMaps（B だけ）は、これに置きかえたので無くした
//
//  ■ 幅のあるノーツは、左端のレーン（note.lane）の速さで流れる（Play/renderGame.h の noteSpeedOf・noteScrollAt）
// =====================================================================

#include "GameCommon.h"
#include "Play/type.h"
#include "Play/BSpeedEvent.h"
#include <array>
#include <vector>

inline constexpr int LANE_SPEED_SLOTS = 7;   // レーン 0〜5 ＋ 全体（6）

// イベントがそのレーン（6 = 全体）に効くか
inline bool laneSpeedCovers(int lane, int width, int slot){
    if(slot >= 6) return lane <= 0 && lane + width >= 6;
    return slot >= lane && slot < lane + width;
}

// A と B を合わせた、レーンごとの速さの流れ（maps[0〜5] = レーン、maps[6] = 全体。Play/BSpeedEvent.h の buildUnified）
//   aEvents・baseSpeed はノーツ速度の設定を掛けたあとの値。bRate = ノーツ速度の設定（B の target に掛ける）
inline void buildLaneSpeedMaps(const std::vector<A_SpeedEvent>& aEvents, const std::vector<B_SpeedEvent>& bEvents,
                               double baseSpeed, double bRate, std::array<ScrollMap, LANE_SPEED_SLOTS>& maps){
    for(int slot = 0; slot < LANE_SPEED_SLOTS; slot++){
        std::vector<A_SpeedEvent> myA;
        std::vector<B_SpeedEvent> myB;
        for(const auto& ev : aEvents) if(laneSpeedCovers(ev.lane, ev.width, slot)) myA.push_back(ev);
        for(const auto& ev : bEvents) if(laneSpeedCovers(ev.lane, ev.width, slot)) myB.push_back(ev);
        maps[slot].buildUnified(myA, myB, baseSpeed, bRate);
    }
}

// 時刻 t のレーンごとの速さ（座標の倍率 a）を speeds[0〜6] に入れる
inline void laneSpeedsAt(const std::array<ScrollMap, LANE_SPEED_SLOTS>& maps, double t, std::array<double, LANE_SPEED_SLOTS>& speeds){
    for(int slot = 0; slot < LANE_SPEED_SLOTS; slot++) speeds[slot] = maps[slot].speedAt(t);
}