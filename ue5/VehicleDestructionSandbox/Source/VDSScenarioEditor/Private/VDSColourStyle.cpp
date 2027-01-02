// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSColourStyle.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Parse.h"

static TAutoConsoleVariable<int32> CVarVDSStyle(
	TEXT("vds.Style"), 1,
	TEXT("1: vibrant colours, Heatwave at noon and Afterglow at golden hour in clear weather. 0: the natural colours. Light and sky change within a quarter of a second, traffic paint when cars are next made."));

static TAutoConsoleVariable<FString> CVarVDSStyleTry(
	TEXT("vds.StyleTry"), TEXT(""),
	TEXT("Tries other values for the vibrant style without a new build, as Name=Value pairs in quotes: SunPitch, SunYaw, SunIntensity, Fog, SkyLight, SkyLuminance, WhiteTemp, Saturation, Contrast, ")
	TEXT("and Sun, SkyLightTint, SkyTint, Shadows and Highlights followed by R, G or B."));

namespace
{
	/** Noon: a deep blue sky, white clouds, crisp shadows and clean colours. */
	FVDSColourStyle Heatwave()
	{
		FVDSColourStyle Style;
		Style.SunPitch = -56.0f;
		Style.SunYaw = -28.0f;
		Style.SunIntensity = 6.0f;
		Style.SunColour = FLinearColor(1.0f, 0.97f, 0.90f);
		Style.FogDensity = 0.0020f;
		Style.SkyLight = 2.3f;
		Style.SkyLightColour = FLinearColor(1.0f, 0.90f, 0.78f);
		Style.Skies[0] = TEXT("MI_VDS_Sky_Noon");
		Style.SkyLuminance = 0.21f;
		Style.SkyTint = FLinearColor(0.84f, 0.97f, 1.16f);
		Style.Saturation = 1.20f;
		Style.Contrast = 1.10f;
		Style.ShadowGain = FLinearColor(0.96f, 0.99f, 1.06f);
		Style.HighlightGain = FLinearColor(1.02f, 1.0f, 0.98f);
		return Style;
	}

	/** Golden hour: a low orange sun under a pink sky. */
	FVDSColourStyle Afterglow()
	{
		FVDSColourStyle Style;
		Style.SunPitch = -10.0f;
		Style.SunYaw = -38.0f;
		Style.SunIntensity = 3.6f;
		Style.SunColour = FLinearColor(1.0f, 0.60f, 0.34f);
		Style.FogDensity = 0.0045f;
		Style.SkyLight = 2.75f;
		// Greenish, as it is multiplied with the pink sky, which alone turns shaded roads purple. None may be above 1: the engine cuts it off there.
		Style.SkyLightColour = FLinearColor(0.78f, 1.0f, 0.74f);
		// The first is a pink sunset that Get-LookSources.ps1 fetches. An older build falls back on today's sky.
		Style.Skies[0] = TEXT("MI_VDS_Sky_Afterglow");
		Style.Skies[1] = TEXT("MI_VDS_Sky_GoldenHour");
		Style.SkyLuminance = 0.10f;
		Style.SkyTint = FLinearColor(1.18f, 0.88f, 0.98f);
		Style.WhiteTemp = 6700.0f;
		Style.Saturation = 1.15f;
		Style.Contrast = 1.08f;
		Style.ShadowGain = FLinearColor(0.98f, 1.0f, 1.03f);
		Style.HighlightGain = FLinearColor(1.06f, 0.99f, 0.94f);
		return Style;
	}

	void TryValues(FVDSColourStyle& Style)
	{
		const FString Values = CVarVDSStyleTry.GetValueOnGameThread();
		if (Values.IsEmpty()) return;
		auto Number = [&Values](const TCHAR* Name, float& Out) { FParse::Value(*Values, *(FString(Name) + TEXT("=")), Out); };
		auto Colour = [&Number](const FString& Name, FLinearColor& Out)
		{
			Number(*(Name + TEXT("R")), Out.R);
			Number(*(Name + TEXT("G")), Out.G);
			Number(*(Name + TEXT("B")), Out.B);
		};
		Number(TEXT("SunPitch"), Style.SunPitch);
		Number(TEXT("SunYaw"), Style.SunYaw);
		Number(TEXT("SunIntensity"), Style.SunIntensity);
		Number(TEXT("Fog"), Style.FogDensity);
		Number(TEXT("SkyLight"), Style.SkyLight);
		Number(TEXT("SkyLuminance"), Style.SkyLuminance);
		Number(TEXT("WhiteTemp"), Style.WhiteTemp);
		Number(TEXT("Saturation"), Style.Saturation);
		Number(TEXT("Contrast"), Style.Contrast);
		Colour(TEXT("Sun"), Style.SunColour);
		Colour(TEXT("SkyLightTint"), Style.SkyLightColour);
		Colour(TEXT("SkyTint"), Style.SkyTint);
		Colour(TEXT("Shadows"), Style.ShadowGain);
		Colour(TEXT("Highlights"), Style.HighlightGain);
	}
}

bool VDSColourStyle::IsVibrant()
{
	return CVarVDSStyle.GetValueOnGameThread() != 0;
}

TOptional<FVDSColourStyle> VDSColourStyle::Get(EVDSTimeOfDay Time, EVDSWeatherCondition Weather)
{
	const bool bStyled = Time == EVDSTimeOfDay::Noon || Time == EVDSTimeOfDay::GoldenHour;
	// vds.Look 0 shows the game from before the new look, so it leaves this out too.
	static const IConsoleVariable* const Look = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.Look"));
	if ((Look && Look->GetInt() == 0) || !IsVibrant() || !bStyled || Weather != EVDSWeatherCondition::Clear) return {};
	FVDSColourStyle Style = Time == EVDSTimeOfDay::Noon ? Heatwave() : Afterglow();
	TryValues(Style);
	return Style;
}

const TCHAR* VDSColourStyle::TimeName(EVDSTimeOfDay Time, EVDSWeatherCondition Weather)
{
	const bool bStyled = IsVibrant() && Weather == EVDSWeatherCondition::Clear;
	switch (Time)
	{
	case EVDSTimeOfDay::Noon: return bStyled ? TEXT("Noon (Heatwave)") : TEXT("Noon");
	case EVDSTimeOfDay::Dusk: return TEXT("Dusk");
	case EVDSTimeOfDay::Midnight: return TEXT("Midnight");
	default: return bStyled ? TEXT("Golden hour (Afterglow)") : TEXT("Golden hour");
	}
}

uint32 VDSColourStyle::SettingsHash()
{
	return HashCombine(GetTypeHash(CVarVDSStyle.GetValueOnGameThread()), GetTypeHash(CVarVDSStyleTry.GetValueOnGameThread()));
}
