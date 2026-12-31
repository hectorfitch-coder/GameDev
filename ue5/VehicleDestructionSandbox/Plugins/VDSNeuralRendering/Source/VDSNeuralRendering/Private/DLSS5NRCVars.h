// Ported from DLSS5ForUE5 v0.6.1 (commit ca42a4eb6d296e435c57728dc693e9acc3267d49),
// Copyright (c) 2026 Praveen Kumar, MIT licence (see the plugin's LICENSE).
// MODIFIED for Pileup Lab: see the plugin's NOTICE.md.
#pragma once

#include "CoreMinimal.h"

namespace DLSS5NR
{
    int32 GetHighlightPreserve();
    float GetHighlightStart();
    float GetHighlightEnd();
    extern int32 GetEnable();
    extern int32 GetPreset();
    extern int32 GetPassCount();
    extern float GetIntensity();
    extern float GetLocalTone();
    extern float GetLocalStructure();
    extern float GetSkinStructure();
    extern int32 GetAutoMask();
    extern int32 GetStyle();
    extern int32 GetUICorrection();
    extern int32 GetEnableSceneGuides();
    extern int32 GetFeedSceneGuides();
    extern int32 GetUseDepth();
    extern int32 GetUseMotionVectors();
    extern int32 GetAutoResetHistory();
    extern int32 GetDepthInverted();
    extern float GetMVecScaleX();
    extern float GetMVecScaleY();
    extern float GetExposureResetRatio();
    extern int32 GetDebug();
}
