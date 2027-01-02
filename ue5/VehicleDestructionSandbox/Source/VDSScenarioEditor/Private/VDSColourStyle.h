// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#pragma once

#include "CoreMinimal.h"
#include "VDSTypes.h"

/**
 * The light, sky and colours of one time of day in clear weather. Every named value of the game's vibrant style is in
 * VDSColourStyle.cpp. It only changes numbers that the game sets anyway, so it adds no work per frame.
 */
struct FVDSColourStyle
{
	// The sun. Pitch is below zero while the sun is up. Within 3 to 15 degrees of the photographed sun, the photograph's
	// height is used instead (UVDSWorldLook::ApplySky).
	float SunPitch = 0.0f;
	float SunYaw = 0.0f;
	float SunIntensity = 0.0f;
	FLinearColor SunColour = FLinearColor::White;
	float FogDensity = 0.0f;

	// The light from the sky.
	float SkyLight = 0.0f;
	FLinearColor SkyLightColour = FLinearColor::White;

	// The photographed sky: brightness of the whole, and a tint. The first picture that the build has is shown.
	const TCHAR* Skies[2] = { nullptr, nullptr };
	float SkyLuminance = 0.0f;
	FLinearColor SkyTint = FLinearColor::White;

	// The colour grade.
	float WhiteTemp = 6500.0f;
	float Saturation = 1.0f;
	float Contrast = 1.0f;
	FLinearColor ShadowGain = FLinearColor::White;
	FLinearColor HighlightGain = FLinearColor::White;
};

namespace VDSColourStyle
{
	/** vds.Style: true for the vibrant colours, false for the natural ones from before them. */
	bool IsVibrant();

	/** The style for this time and weather, or nothing where the natural look applies: dusk, midnight and bad weather. */
	TOptional<FVDSColourStyle> Get(EVDSTimeOfDay Time, EVDSWeatherCondition Weather);

	/** What the menus call a time of day. */
	const TCHAR* TimeName(EVDSTimeOfDay Time, EVDSWeatherCondition Weather);

	/** Changes whenever a setting that Get reads does. */
	uint32 SettingsHash();
}
