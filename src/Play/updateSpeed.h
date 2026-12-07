#pragma once

#include "GameCommon.h"
#include "Play/type.h"
#include "Play/GameContext.h"
#include "Play/SpeedEasing.h"   // イージングの値（プリセット 1〜31・自分で作った曲線 100）

// ※ 今のゲームは Play/LaneSpeed.h（ScrollMap::buildUnified）を使う。これは前の方式（念のため残してある）
inline void updateNoteSpeed(
    int32_t musicTime,
    double noteSpeed,
    double& currentNoteSpeed,
    std::vector<SpeedEvent>& speedEvents
){
    double targetSpeedActive = noteSpeed;
    bool speedControlled = false;

    for(auto& ev : speedEvents){
        if(musicTime >= ev.triggerTime){
            if(!ev.isTriggered){
                ev.startSpeed = currentNoteSpeed;
                ev.isTriggered = true;
            }

            int32_t elapsedTime = musicTime - ev.triggerTime;

            if(elapsedTime >= ev.duration || !speedease::usable(ev.easing, ev.curve.get())){
                targetSpeedActive = ev.targetspeed;
            }
            else{
                const double t = static_cast<double>(elapsedTime) / ev.duration;
                targetSpeedActive = ev.startSpeed + (ev.targetspeed - ev.startSpeed) * speedease::value(ev.easing, ev.curve.get(), t);
            }
            speedControlled = true;
        }
    }

    if(speedControlled){
        currentNoteSpeed = targetSpeedActive;
    }
    else{
        currentNoteSpeed = noteSpeed;
    }
}