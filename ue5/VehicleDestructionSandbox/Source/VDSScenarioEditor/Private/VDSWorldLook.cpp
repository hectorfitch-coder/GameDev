// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSWorldLook.h"
#include "VDSColourStyle.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "ProceduralMeshComponent.h"
#include "SceneView.h"

static TAutoConsoleVariable<int32> CVarVDSLook(
	TEXT("vds.Look"), 1,
	TEXT("1: photographed sky, soft shadows, light shafts, colour grade, rain and spray. 0: as before they were added, to compare. Applies within a quarter of a second."));

static TAutoConsoleVariable<int32> CVarVDSHDRISky(
	TEXT("vds.HDRISky"), 1,
	TEXT("1: a photographed (HDRI) sky. 0: the computed sky and clouds. Applies within a quarter of a second."));

static TAutoConsoleVariable<float> CVarVDSSkyBrightness(
	TEXT("vds.SkyBrightness"), 1.0f,
	TEXT("Multiplies the brightness of the photographed sky and the light it gives. Applies within a quarter of a second."));

static TAutoConsoleVariable<float> CVarVDSGroundLight(
	TEXT("vds.GroundLight"), 0.0f,
	TEXT("Where Lumen is off: strength of the light that the sunlit ground sends up into the shade. 0: none. 1: about what asphalt and dry grass send back. Applies within a quarter of a second."));

static TAutoConsoleVariable<float> CVarVDSColourGrade(
	TEXT("vds.ColourGrade"), 1.0f,
	TEXT("Strength of the colour grade for each time of day and weather, 0 (none) to 1. Applies within a quarter of a second."));

static TAutoConsoleVariable<float> CVarVDSMotionBlur(
	TEXT("vds.MotionBlur"), 0.35f,
	TEXT("Strength of motion blur, 0 (off) to 1. Applies within a quarter of a second."));

static TAutoConsoleVariable<int32> CVarVDSPlanarReflections(
	TEXT("vds.PlanarReflections"), 0,
	TEXT("Puddles on a wet road mirror the scene, which is drawn a second time for it. 0: off, puddles use the engine's own reflections. 1 to 3: low to high."));

static TAutoConsoleVariable<float> CVarVDSPlanarScale(
	TEXT("vds.PlanarReflectionScale"), 0.0f,
	TEXT("Size of the puddles' mirror picture against the window, 0.1 to 1. 0: as vds.PlanarReflections chooses."));

static TAutoConsoleVariable<float> CVarVDSPlanarRange(
	TEXT("vds.PlanarReflectionRange"), 0.0f,
	TEXT("How far the puddles' mirror picture shows things, in cm. 0: as vds.PlanarReflections chooses."));

namespace
{
	constexpr float WetEnoughForMirror = 0.5f;
	constexpr double MirrorMaxHeightCm = 2500.0; // from higher up, puddles reflect too little to see
	const FVector RainBoxCm(2400.0, 2400.0, 1200.0);
	const FVector RainFallCmS(140.0, 60.0, -900.0);
	// Rain is built in parts of equal size, and a lower Effects setting shows fewer of them.
	constexpr int32 RainParts = 4;
	constexpr int32 RainDrops = 3600;
	constexpr int32 RainSplashes = 960;
	// At most about 25 puffs at a time, as they share 200 places with the smoke of crashes and fires.
	constexpr float SprayEverySeconds = 0.12f;
	constexpr int32 SprayVehicles = 4;
	constexpr double SprayRangeCm = 6000.0;
	constexpr float SprayMinKmh = 35.0f;

	/** One of the engine's quality settings, 0 (Low) to 4 (Cinematic). */
	int32 QualityOf(const TCHAR* Group)
	{
		const IConsoleVariable* Quality = IConsoleManager::Get().FindConsoleVariable(Group);
		return Quality ? FMath::Clamp(Quality->GetInt(), 0, 4) : 3;
	}

	struct FMirrorLevel
	{
		float Scale;      // size of the picture against the window
		float DistanceCm; // nothing farther off is drawn
		float LodFactor;  // above 1, simpler models nearer by: the cost is mostly in the number and detail of objects
	};
	const FMirrorLevel MirrorLevels[] = { { 0.25f, 6000.0f, 4.0f }, { 0.35f, 12000.0f, 3.0f }, { 0.5f, 30000.0f, 2.0f } };

	/** True where the quality settings let Lumen work out light that bounces. DirectX 11 never does. */
	bool DoesLumenLight()
	{
		const IConsoleVariable* Method = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicGlobalIlluminationMethod"));
		const IConsoleVariable* Allowed = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.DiffuseIndirect.Allow"));
		return Method && Method->GetInt() == 1 && (!Allowed || Allowed->GetInt() != 0);
	}

	/** Everything that Apply reads from the console, in one number. */
	uint32 ReadSettings()
	{
		uint32 Hash = GetTypeHash(CVarVDSLook.GetValueOnGameThread());
		Hash = HashCombine(Hash, GetTypeHash(CVarVDSHDRISky.GetValueOnGameThread()));
		Hash = HashCombine(Hash, GetTypeHash(CVarVDSSkyBrightness.GetValueOnGameThread()));
		Hash = HashCombine(Hash, GetTypeHash(CVarVDSColourGrade.GetValueOnGameThread()));
		Hash = HashCombine(Hash, VDSColourStyle::SettingsHash());
		Hash = HashCombine(Hash, GetTypeHash(CVarVDSGroundLight.GetValueOnGameThread()));
		Hash = HashCombine(Hash, GetTypeHash(DoesLumenLight()));
		Hash = HashCombine(Hash, GetTypeHash(QualityOf(TEXT("sg.ShadowQuality"))));
		Hash = HashCombine(Hash, GetTypeHash(QualityOf(TEXT("sg.EffectsQuality"))));
		return HashCombine(Hash, GetTypeHash(CVarVDSMotionBlur.GetValueOnGameThread()));
	}

	bool IsLookOn()
	{
		return CVarVDSLook.GetValueOnGameThread() != 0;
	}

	template <typename T>
	T* LoadLook(const TCHAR* Name, const TCHAR* Folder = TEXT("/Game/Materials/"))
	{
		const FString Package = FString(Folder) + Name;
		if (!FPackageName::DoesPackageExist(Package))
		{
			UE_LOG(LogTemp, Warning, TEXT("[VDSWorldLook] %s is missing. Run tools/assets/look/build_look_assets.py."), *Package);
			return nullptr;
		}
		return LoadObject<T>(nullptr, *FString::Printf(TEXT("%s.%s"), *Package, Name));
	}

	struct FSkyChoice
	{
		const TCHAR* Material;
		/** Brightness of the sky as a whole, in the units of the sun's light. Chosen to match the computed sky. */
		float Luminance;
		FLinearColor Tint;
	};

	FSkyChoice ChooseSky(EVDSTimeOfDay Time, EVDSWeatherCondition Weather)
	{
		if (const TOptional<FVDSColourStyle> Style = VDSColourStyle::Get(Time, Weather))
		{
			const TCHAR* Sky = Style->Skies[0];
			if (Style->Skies[1] && !FPackageName::DoesPackageExist(FString(TEXT("/Game/Skies/")) + Sky)) Sky = Style->Skies[1];
			return { Sky, Style->SkyLuminance, Style->SkyTint };
		}
		const bool bClear = Weather == EVDSWeatherCondition::Clear;
		switch (Time)
		{
		case EVDSTimeOfDay::Noon:
			return bClear ? FSkyChoice{ TEXT("MI_VDS_Sky_Noon"), 0.21f, FLinearColor::White }
				: FSkyChoice{ TEXT("MI_VDS_Sky_Overcast"), 0.26f, FLinearColor::White };
		case EVDSTimeOfDay::Dusk:
			return bClear ? FSkyChoice{ TEXT("MI_VDS_Sky_Dusk"), 0.006f, FLinearColor(1.9f, 0.90f, 0.46f) }
				: FSkyChoice{ TEXT("MI_VDS_Sky_Overcast"), 0.010f, FLinearColor(1.05f, 0.90f, 0.95f) };
		case EVDSTimeOfDay::Midnight:
			return bClear ? FSkyChoice{ TEXT("MI_VDS_Sky_Midnight"), 0.0010f, FLinearColor::White }
				: FSkyChoice{ TEXT("MI_VDS_Sky_Overcast"), 0.0016f, FLinearColor(0.75f, 0.85f, 1.15f) };
		default:
			return bClear ? FSkyChoice{ TEXT("MI_VDS_Sky_GoldenHour"), 0.11f, FLinearColor::White }
				: FSkyChoice{ TEXT("MI_VDS_Sky_Overcast"), 0.10f, FLinearColor(1.05f, 1.0f, 0.94f) };
		}
	}

	float Parameter(const UMaterialInterface& Material, const TCHAR* Name)
	{
		float Value = 0.0f;
		Material.GetScalarParameterValue(FHashedMaterialParameterInfo(FName(Name)), Value);
		return Value;
	}
}

UVDSWorldLook::UVDSWorldLook()
{
	PrimaryComponentTick.bCanEverTick = true;
	// After the camera has moved, so that the mirror and the rain fit the picture being drawn.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
}

bool UVDSWorldLook::SettingsChanged() const
{
	return SettingsApplied != ReadSettings();
}

void UVDSWorldLook::Apply(const FVDSLookInput& Input)
{
	SettingsApplied = ReadSettings();
	Time = Input.Time;
	Weather = Input.Weather;
	Wetness = Input.Wetness;
	Roads.Reset();
	for (UMaterialInstanceDynamic* Road : Input.Roads)
	{
		if (!Road) continue;
		Roads.Add(Road);
		// A road rebuilt while the mirror is on has a new material that hasn't been told.
		Road->SetScalarParameterValue(TEXT("MirrorStrength"), bMirrorActive ? 1.0f : 0.0f);
	}
	ApplySky(Input);
	ApplyLights(Input);
	ApplyGroundLight(Input);
	ApplyRain();
	for (TActorIterator<APostProcessVolume> It(GetWorld()); It; ++It)
	{
		if (It->bUnbound)
		{
			ApplyPicture(It->Settings);
			break;
		}
	}
}

void UVDSWorldLook::ApplySky(const FVDSLookInput& Input)
{
	const bool bWanted = IsLookOn() && CVarVDSHDRISky.GetValueOnGameThread() != 0;
	const FSkyChoice Choice = ChooseSky(Time, Weather);
	UMaterialInterface* Picture = bWanted ? LoadLook<UMaterialInterface>(Choice.Material, TEXT("/Game/Skies/")) : nullptr;
	if (Picture && !SkyDome)
	{
		if (UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/EngineSky/SM_SkySphere.SM_SkySphere")))
		{
			SkyDome = NewObject<UStaticMeshComponent>(GetOwner(), TEXT("SkyDome"));
			SkyDome->SetMobility(EComponentMobility::Movable);
			SkyDome->SetStaticMesh(Sphere);
			SkyDome->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			SkyDome->SetCastShadow(false);
			// Rays have to pass it to reach the sky light, and it must light nothing by itself.
			SkyDome->bVisibleInRayTracing = false;
			SkyDome->bAffectDistanceFieldLighting = false;
			SkyDome->bAffectDynamicIndirectLighting = false;
			SkyDome->SetUsingAbsoluteLocation(true);
			SkyDome->SetUsingAbsoluteScale(true);
			SkyDome->SetupAttachment(GetOwner()->GetRootComponent());
			SkyDome->RegisterComponent();
			SkyDome->SetWorldScale3D(FVector(1000.0)); // about 41 km
		}
	}
	const bool bShown = Picture && SkyDome;
	if (SkyDome) SkyDome->SetVisibility(bShown);
	if (Input.Clouds && Input.Clouds->FindComponentByClass<UVolumetricCloudComponent>())
	{
		// The photograph has its own clouds.
		Input.Clouds->FindComponentByClass<UVolumetricCloudComponent>()->SetVisibility(!bShown);
	}
	if (!bShown) return;

	const float Mean = Parameter(*Picture, TEXT("Mean"));
	const float SunElevation = Parameter(*Picture, TEXT("SunElevation"));
	SkyMaterial = UMaterialInstanceDynamic::Create(Picture, this);
	SkyMaterial->SetScalarParameterValue(TEXT("Scale"), Choice.Luminance * FMath::Max(0.0f, CVarVDSSkyBrightness.GetValueOnGameThread()) / FMath::Max(Mean, 1.0e-6f));
	SkyMaterial->SetVectorParameterValue(TEXT("Tint"), Choice.Tint);
	if (Input.Sun)
	{
		// The sun in the picture goes where the game's sun is. Where their heights are near, the game's follows the picture,
		// but not for a degree or two: nobody sees that in the sky, and a low sun's shadows would shift by many metres.
		FRotator Turn = Input.Sun->GetComponentRotation();
		const bool bHasSun = Parameter(*Picture, TEXT("SunContrast")) > 10000.0f && Weather == EVDSWeatherCondition::Clear;
		if (bHasSun && Turn.Pitch < 0.0 && FMath::Abs(SunElevation + Turn.Pitch) > 3.0 && FMath::Abs(SunElevation + Turn.Pitch) <= 15.0 && SunElevation > 2.0f)
		{
			Turn.Pitch = -SunElevation;
			Input.Sun->GetOwner()->SetActorRotation(Turn);
		}
		SkyMaterial->SetScalarParameterValue(TEXT("Turn"), FMath::Frac(static_cast<float>((Turn.Yaw + 180.0) / 360.0) - Parameter(*Picture, TEXT("SunU"))));
	}
	SkyDome->SetMaterial(0, SkyMaterial);
}

void UVDSWorldLook::ApplyLights(const FVDSLookInput& Input)
{
	const bool bOn = IsLookOn();
	const bool bLowSun = Time == EVDSTimeOfDay::GoldenHour || Time == EVDSTimeOfDay::Dusk;
	if (Input.Sun)
	{
		// The width of the light in the sky, in degrees: the sun's own disc is 0.54. Cloud and fog spread it.
		float Width = 0.5357f;
		if (bOn)
		{
			Width = Weather == EVDSWeatherCondition::Clear ? 0.8f : Weather == EVDSWeatherCondition::Overcast ? 4.0f : 5.0f;
		}
		Input.Sun->SetLightSourceAngle(Width);
		Input.Sun->SetVolumetricScatteringIntensity(bOn && bLowSun ? 1.8f : 1.0f);
		Input.Sun->SetEnableLightShaftBloom(bOn && bLowSun && Weather == EVDSWeatherCondition::Clear);
		Input.Sun->SetBloomScale(0.06f);
		Input.Sun->SetBloomThreshold(0.0f);
	}
	// Virtual shadow maps soften by the width above on their own. The older kind, which DX11 uses, needs a filter that does.
	const bool bSoft = bOn && QualityOf(TEXT("sg.ShadowQuality")) >= 2;
	if (IConsoleVariable* Filter = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.FilterMethod")))
	{
		Filter->Set(bSoft ? 1 : 0, ECVF_SetByGameSetting);
	}
	for (USpotLightComponent* Lamp : Input.RoadLamps)
	{
		if (!Lamp) continue;
		// The older shadows' filter takes the lamp's own housing for a wide blocker and puts out the light below it.
		Lamp->SetSourceRadius(bOn && GetWorld()->GetFeatureLevel() >= ERHIFeatureLevel::SM6 ? 22.0f : 0.0f);
		Lamp->SetVolumetricScatteringIntensity(bOn ? 2.2f : 1.0f);
	}
}

void UVDSWorldLook::ApplyGroundLight(const FVDSLookInput& Input) const
{
	if (!Input.SkyLight) return;
	// Without Lumen nothing carries light from the ground to what stands on it, and the lower half of the sky light is black.
	// It gets the light that the sun and the sky would send back from the ground.
	const float Strength = FMath::Clamp(CVarVDSGroundLight.GetValueOnGameThread(), 0.0f, 4.0f);
	const bool bLumen = GetWorld()->GetFeatureLevel() >= ERHIFeatureLevel::SM6 && DoesLumenLight();
	FLinearColor Ground = FLinearColor::Black;
	if (IsLookOn() && Strength > 0.0f && !bLumen)
	{
		const FLinearColor Albedo(0.12f, 0.11f, 0.09f); // between asphalt and dry grass
		if (Input.Sun)
		{
			const float Height = FMath::Max(0.0f, -static_cast<float>(Input.Sun->GetForwardVector().Z));
			Ground = Input.Sun->GetLightColor() * (Input.Sun->Intensity * Height / UE_PI);
		}
		// The engine multiplies this by the sky light's own strength and colour, which are raised by day to fill shade.
		// Taken out again for the sun's part. The sky's part should have them.
		const FLinearColor Sky = Input.SkyLight->GetLightColor() * FMath::Max(Input.SkyLight->Intensity, 0.01f);
		Ground.R /= FMath::Max(Sky.R, 0.01f);
		Ground.G /= FMath::Max(Sky.G, 0.01f);
		Ground.B /= FMath::Max(Sky.B, 0.01f);
		const FSkyChoice Choice = ChooseSky(Time, Weather);
		Ground = (Ground + Choice.Tint * Choice.Luminance) * Albedo * Strength;
		Ground.A = 1.0f;
	}
	Input.SkyLight->SetLowerHemisphereColor(Ground);
}

void UVDSWorldLook::ApplyPicture(FPostProcessSettings& Settings) const
{
	const float Blur = IsLookOn() ? FMath::Clamp(CVarVDSMotionBlur.GetValueOnGameThread(), 0.0f, 1.0f) : 0.5f;
	Settings.bOverride_MotionBlurAmount = true;
	Settings.MotionBlurAmount = Blur;
	Settings.bOverride_MotionBlurMax = true;
	Settings.MotionBlurMax = 4.0f;
	// Blurs as a 30 frames a second film would at any frame rate, or a fast PC would show none.
	Settings.bOverride_MotionBlurTargetFPS = true;
	Settings.MotionBlurTargetFPS = 30;

	// The grade: warm and cool, then contrast and colour, then a tint in the dark and bright parts.
	float WhiteTemp = 6500.0f;
	FVector4 Saturation(1.04, 1.04, 1.05, 1.0);
	FVector4 Contrast(1.0, 1.0, 1.0, 1.0);
	FVector4 ShadowGain(1.0, 1.0, 1.0, 1.0);
	FVector4 HighlightGain(1.0, 1.0, 1.0, 1.0);
	const float Strength = IsLookOn() ? FMath::Clamp(CVarVDSColourGrade.GetValueOnGameThread(), 0.0f, 1.0f) : 0.0f;
	if (Strength > 0.0f)
	{
		switch (Time)
		{
		case EVDSTimeOfDay::Noon:
			Contrast.W = 1.05; Saturation.W = 1.03; ShadowGain = FVector4(0.97, 0.99, 1.04, 1.0);
			break;
		case EVDSTimeOfDay::GoldenHour:
			WhiteTemp = 6800.0f; Contrast.W = 1.06; Saturation.W = 1.05;
			ShadowGain = FVector4(0.94, 0.99, 1.08, 1.0); HighlightGain = FVector4(1.04, 1.0, 0.95, 1.0);
			break;
		case EVDSTimeOfDay::Dusk:
			Contrast.W = 1.05; Saturation.W = 1.06;
			ShadowGain = FVector4(0.93, 0.98, 1.10, 1.0); HighlightGain = FVector4(1.05, 1.0, 0.94, 1.0);
			break;
		case EVDSTimeOfDay::Midnight:
			WhiteTemp = 6200.0f; Contrast.W = 1.04; Saturation.W = 0.95; ShadowGain = FVector4(0.92, 0.98, 1.10, 1.0);
			break;
		}
		if (const TOptional<FVDSColourStyle> Style = VDSColourStyle::Get(Time, Weather))
		{
			WhiteTemp = Style->WhiteTemp; Saturation.W = Style->Saturation; Contrast.W = Style->Contrast;
			ShadowGain = FVector4(Style->ShadowGain.R, Style->ShadowGain.G, Style->ShadowGain.B, 1.0);
			HighlightGain = FVector4(Style->HighlightGain.R, Style->HighlightGain.G, Style->HighlightGain.B, 1.0);
		}
		if (Weather != EVDSWeatherCondition::Clear)
		{
			// Flat light: less colour, and no warm highlights.
			Saturation.W *= 0.90; WhiteTemp -= 200.0f; HighlightGain = FVector4(1.0, 1.0, 1.0, 1.0);
		}
		// From no grade towards the full one.
		auto Ease = [Strength](const FVector4& None, const FVector4& Full) { return None + (Full - None) * Strength; };
		const FVector4 One(1.0, 1.0, 1.0, 1.0);
		WhiteTemp = FMath::Lerp(6500.0f, WhiteTemp, Strength);
		Saturation = Ease(FVector4(1.04, 1.04, 1.05, 1.0), Saturation);
		Contrast = Ease(One, Contrast);
		ShadowGain = Ease(One, ShadowGain);
		HighlightGain = Ease(One, HighlightGain);
	}
	Settings.bOverride_WhiteTemp = true;
	Settings.WhiteTemp = WhiteTemp;
	Settings.bOverride_ColorSaturation = true;
	Settings.ColorSaturation = Saturation;
	Settings.bOverride_ColorContrast = true;
	Settings.ColorContrast = Contrast;
	Settings.bOverride_ColorGainShadows = true;
	Settings.ColorGainShadows = ShadowGain;
	Settings.bOverride_ColorGainHighlights = true;
	Settings.ColorGainHighlights = HighlightGain;
}

void UVDSWorldLook::BuildRain()
{
	UMaterialInterface* Drop = LoadLook<UMaterialInterface>(TEXT("M_VDS_Rain"));
	UMaterialInterface* Splash = LoadLook<UMaterialInterface>(TEXT("M_VDS_RainSplash"));
	if (!Drop || !Splash) return;

	Rain = NewObject<UProceduralMeshComponent>(GetOwner(), TEXT("Rain"));
	Rain->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Rain->SetCastShadow(false);
	Rain->bVisibleInRayTracing = false;
	Rain->SetUsingAbsoluteLocation(true);
	Rain->SetupAttachment(GetOwner()->GetRootComponent());
	Rain->RegisterComponent();

	FRandomStream Random(1871);
	const FVector2D Corners[4] = { { -1.0, 0.0 }, { 1.0, 0.0 }, { 1.0, 1.0 }, { -1.0, 1.0 } };
	// Even sections are drops, odd ones splashes.
	for (int32 Section = 0; Section < 2 * RainParts; ++Section)
	{
		const int32 Count = ((Section & 1) == 0 ? RainDrops : RainSplashes) / RainParts;
		TArray<FVector> Places;
		TArray<int32> Triangles;
		TArray<FVector> Normals;
		TArray<FVector2D> UV0, UV1, UV2, UV3;
		TArray<FLinearColor> Colours;
		TArray<FProcMeshTangent> Tangents;
		for (int32 i = 0; i < Count; ++i)
		{
			const int32 Base = Places.Num();
			const FVector2D Place(Random.FRand(), Random.FRand());
			const FVector2D Rest(Random.FRand(), Random.FRand());
			for (int32 c = 0; c < 4; ++c)
			{
				// The material puts every corner in its place. These only span the box, so that it isn't culled while in view.
				Places.Add(FVector((i & 1) ? 0.5 : -0.5, (i & 2) ? 0.5 : -0.5, (i & 4) ? 0.5 : -0.5) * RainBoxCm);
				Normals.Add(FVector::UpVector);
				UV0.Add(Corners[c]);
				UV1.Add(Place);
				UV2.Add(Rest);
			}
			Triangles.Append({ Base, Base + 2, Base + 1, Base, Base + 3, Base + 2 });
		}
		Rain->CreateMeshSection_LinearColor(Section, Places, Triangles, Normals, UV0, UV1, UV2, UV3, Colours, Tangents, false);
	}
	DropMaterial = UMaterialInstanceDynamic::Create(Drop, this);
	SplashMaterial = UMaterialInstanceDynamic::Create(Splash, this);
	for (int32 Section = 0; Section < 2 * RainParts; ++Section)
	{
		Rain->SetMaterial(Section, (Section & 1) == 0 ? DropMaterial : SplashMaterial);
	}
}

void UVDSWorldLook::ApplyRain()
{
	const bool bRaining = IsLookOn() && Weather == EVDSWeatherCondition::Rain;
	if (bRaining && !Rain) BuildRain();
	if (!Rain) return;
	Rain->SetVisibility(bRaining);
	const int32 Shown = FMath::Min(QualityOf(TEXT("sg.EffectsQuality")) + 1, RainParts);
	for (int32 Section = 0; Section < 2 * RainParts; ++Section)
	{
		Rain->SetMeshSectionVisible(Section, Section / 2 < Shown);
	}
	// Drops show the light of the sky behind and around them.
	const float Light = 1.6f * ChooseSky(Time, Weather).Luminance + (Time == EVDSTimeOfDay::Dusk || Time == EVDSTimeOfDay::Midnight ? 0.02f : 0.0f);
	const FLinearColor Colour(Light * 0.92f, Light * 0.97f, Light);
	const FLinearColor Box(RainBoxCm);
	for (UMaterialInstanceDynamic* Material : { DropMaterial.Get(), SplashMaterial.Get() })
	{
		Material->SetVectorParameterValue(TEXT("Colour"), Colour);
		Material->SetVectorParameterValue(TEXT("Box"), Box);
	}
	DropMaterial->SetVectorParameterValue(TEXT("Fall"), FLinearColor(RainFallCmS));
}

void UVDSWorldLook::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	// The arena looks for changes on a timer, which stands still behind the pause menu.
	if (GetWorld()->IsPaused() && SettingsChanged())
	{
		if (AVDSHighwayArena* Arena = Cast<AVDSHighwayArena>(GetOwner())) Arena->RefreshLook();
	}
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	if (!Viewer || !Viewer->PlayerCameraManager) return;
	const FVector Eye = Viewer->PlayerCameraManager->GetCameraLocation();

	if (Rain && Rain->IsVisible())
	{
		if (!GetWorld()->IsPaused()) RainClock += DeltaTime;
		UpdateRain(Eye);
	}
	if (!GetWorld()->IsPaused()) SpawnTyreSpray(DeltaTime, Eye);
	UpdateMirror(Eye, Viewer->PlayerCameraManager->GetCameraRotation());
}

void UVDSWorldLook::UpdateRain(const FVector& Eye)
{
	Rain->SetWorldLocation(Eye);
	// Worked out here in double precision: how far the drops have gone, less how far the camera has, in boxes.
	auto Boxes = [&Eye](const FVector& Moved)
	{
		const FVector Share = (Moved - Eye) / RainBoxCm;
		return FLinearColor(FMath::Frac(Share.X), FMath::Frac(Share.Y), FMath::Frac(Share.Z));
	};
	DropMaterial->SetVectorParameterValue(TEXT("Drift"), Boxes(RainFallCmS * RainClock));
	SplashMaterial->SetVectorParameterValue(TEXT("Drift"), Boxes(FVector::ZeroVector));
	SplashMaterial->SetScalarParameterValue(TEXT("Clock"), static_cast<float>(FMath::Fmod(RainClock, 1000.0)));
	SplashMaterial->SetScalarParameterValue(TEXT("Road"), static_cast<float>(0.8 - Eye.Z));
}

void UVDSWorldLook::SpawnTyreSpray(float DeltaTime, const FVector& Eye)
{
	if (!IsLookOn() || Weather != EVDSWeatherCondition::Rain) return;
	SprayWait -= DeltaTime;
	if (SprayWait > 0.0f) return;
	SprayWait = SprayEverySeconds;

	const AVDSHighwayArena* Arena = Cast<AVDSHighwayArena>(GetOwner());
	UVDSCrashFXSubsystem* Effects = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>();
	// None at Low. The effects thin out the puffs of Medium by themselves.
	if (!Arena || !Effects || QualityOf(TEXT("sg.EffectsQuality")) == 0) return;
	TArray<TPair<double, AVDSDestructibleVehicle*>, TInlineAllocator<64>> Near;
	for (AVDSDestructibleVehicle* Vehicle : Arena->GetVehicles())
	{
		if (!IsValid(Vehicle) || Vehicle->GetSpeedKmh() < SprayMinKmh || Vehicle->GetActorUpVector().Z < 0.8) continue;
		const double DistanceSq = FVector::DistSquared(Vehicle->GetActorLocation(), Eye);
		if (DistanceSq < FMath::Square(SprayRangeCm)) Near.Emplace(DistanceSq, Vehicle);
	}
	Near.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
	for (int32 i = 0; i < FMath::Min(Near.Num(), SprayVehicles); ++i)
	{
		const AVDSDestructibleVehicle& Vehicle = *Near[i].Value;
		FTransform Box;
		FVector Half;
		Vehicle.GetStrikeBox(Box, Half);
		const FVector Centre = Box.GetLocation();
		// In the air, the wheels throw up nothing.
		if (Centre.Z - Half.Z > 80.0) continue;
		const FVector Velocity = Vehicle.GetVelocity();
		const FVector Back = -Velocity.GetSafeNormal2D();
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Back) * Half.Y * FMath::FRandRange(-0.8, 0.8);
		const float Speed = FMath::Clamp((Vehicle.GetSpeedKmh() - SprayMinKmh) / 90.0f, 0.15f, 1.0f);
		Effects->SpawnSmokePuff(FVector(Centre.X, Centre.Y, 25.0) + Back * Half.X + Side, Velocity * 0.45 + FVector(0.0, 0.0, 60.0 + 70.0 * Speed),
			FLinearColor(0.74f, 0.78f, 0.82f, 0.26f * Speed), 45.0f, 190.0f, 0.75f);
	}
}

void UVDSWorldLook::SetMirrorActive(bool bActive)
{
	if (bActive == bMirrorActive) return;
	bMirrorActive = bActive;
	if (Mirror)
	{
		Mirror->bCaptureEveryFrame = bActive;
		Mirror->SetVisibility(bActive);
	}
	for (UMaterialInstanceDynamic* Road : Roads)
	{
		if (Road) Road->SetScalarParameterValue(TEXT("MirrorStrength"), bActive ? 1.0f : 0.0f);
	}
}

void UVDSWorldLook::UpdateMirror(const FVector& Eye, const FRotator& Turn)
{
	const ULocalPlayer* Player = GetWorld()->GetFirstLocalPlayerFromController();
	const int32 Level = FMath::Clamp(CVarVDSPlanarReflections.GetValueOnGameThread(), 0, 3);
	// The road's surface is at height 0. It has no puddles at Low effects: see build_asphalt_with_wetness.
	const bool bWanted = IsLookOn() && Level > 0 && Wetness > WetEnoughForMirror
		&& QualityOf(TEXT("sg.EffectsQuality")) > 0 && Eye.Z > 5.0 && Eye.Z < MirrorMaxHeightCm && Player && Player->ViewportClient;
	FSceneViewProjectionData View;
	if (!bWanted || !Player->GetProjectionData(Player->ViewportClient->Viewport, View))
	{
		SetMirrorActive(false);
		return;
	}
	const FIntRect Window = View.GetConstrainedViewRect();
	const FMirrorLevel& Detail = MirrorLevels[Level - 1];
	const float AskedScale = CVarVDSPlanarScale.GetValueOnGameThread();
	const float Scale = AskedScale > 0.0f ? FMath::Clamp(AskedScale, 0.1f, 1.0f) : Detail.Scale;
	const FIntPoint Size(FMath::Max(64, FMath::RoundToInt32(Window.Width() * Scale)), FMath::Max(64, FMath::RoundToInt32(Window.Height() * Scale)));

	if (!Mirror)
	{
		MirrorPicture = NewObject<UTextureRenderTarget2D>(this, TEXT("MirrorPicture"));
		MirrorPicture->RenderTargetFormat = RTF_RGBA16f;
		MirrorPicture->ClearColor = FLinearColor::Black;
		MirrorPicture->InitAutoFormat(Size.X, Size.Y);

		Mirror = NewObject<USceneCaptureComponent2D>(GetOwner(), TEXT("PuddleMirror"));
		Mirror->bCaptureEveryFrame = false;
		Mirror->bCaptureOnMovement = false;
		Mirror->bAlwaysPersistRenderingState = false;
		Mirror->TextureTarget = MirrorPicture;
		Mirror->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDRNoAlpha;
		Mirror->bUseCustomProjectionMatrix = true;
		Mirror->SetUsingAbsoluteLocation(true);
		Mirror->SetUsingAbsoluteRotation(true);
		Mirror->SetupAttachment(GetOwner()->GetRootComponent());
		Mirror->RegisterComponent();
		// What the puddle shows is faint and rippled, so only the plain scene is drawn. Registering a
		// capture sets its flags afresh, so these come after.
		FEngineShowFlags& Flags = Mirror->ShowFlags;
		Flags.SetLumenGlobalIllumination(false);
		Flags.SetLumenReflections(false);
		Flags.SetDynamicShadows(false);
		Flags.SetVolumetricFog(false);
		Flags.SetCloud(false);
		Flags.SetAmbientOcclusion(false);
		Flags.SetScreenSpaceReflections(false);
		Flags.SetMotionBlur(false);
		Flags.SetAntiAliasing(false);
		Flags.SetBloom(false);
		Flags.SetDecals(false);
	}
	if (MirrorPicture->SizeX != Size.X || MirrorPicture->SizeY != Size.Y)
	{
		MirrorPicture->ResizeTarget(Size.X, Size.Y);
	}
	const float AskedRange = CVarVDSPlanarRange.GetValueOnGameThread();
	Mirror->MaxViewDistanceOverride = AskedRange > 0.0f ? AskedRange : Detail.DistanceCm;
	Mirror->LODDistanceFactor = Detail.LodFactor;
	if (Rain) Mirror->HiddenComponents.AddUnique(Rain.Get());

	// The camera's reflection in the road. Its up is turned over, as a picture can't be left-handed: the road's material
	// turns the picture over again.
	const FRotationMatrix Axes(Turn);
	const FVector Ahead = Axes.GetUnitAxis(EAxis::X);
	const FVector Up = Axes.GetUnitAxis(EAxis::Z);
	Mirror->SetWorldLocationAndRotation(FVector(Eye.X, Eye.Y, -Eye.Z),
		FRotationMatrix::MakeFromXZ(FVector(Ahead.X, Ahead.Y, -Ahead.Z), FVector(-Up.X, -Up.Y, Up.Z)).ToQuat());
	Mirror->CustomProjectionMatrix = View.ProjectionMatrix;
	for (UMaterialInstanceDynamic* Road : Roads)
	{
		if (Road) Road->SetTextureParameterValue(TEXT("MirrorTexture"), MirrorPicture);
	}
	SetMirrorActive(true);
}
