#include "VDSHighwayArena.h"
#include "VDSSettledMeshComponent.h"
#include "VDSColourStyle.h"
#include "VDSChallengeSubsystem.h"
#include "Core/CityDetail.h"
#include "Core/Scenery.h"
#include "Core/TrafficFeed.h"
#include "Core/TrafficFlow.h"
#include "Core/UKMotorway.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSCrashProp.h"
#include "VDSDebrisPiece.h"
#include "VDSDestructibleVehicle.h"
#include "VDSDriverHelper.h"
#include "VDSFarTraffic.h"
#include "VDSInjurySubsystem.h"
#include "VDSMotorwayDressing.h"
#include "VDSPlayerSettings.h"
#include "VDSRagdollComponent.h"
#include "VDSRoadMeshBuilder.h"
#include "VDSScenarioSubsystem.h"
#include "VDSScoringSubsystem.h"
#include "VDSSoftBody.h"
#include "VDSUrbanPedestrian.h"
#include "VDSWorldLook.h"
#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/Engine.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "TimerManager.h"
#if WITH_EDITOR
#include "StaticMeshCompiler.h"
#endif

namespace
{
	// All in world cm. The road's own dimensions are shared with the traffic rules in Core/TrafficLayout.h.
	using VDS::Road::MergeX;
	using VDS::Road::SideRoadCentreX;
	using VDS::Road::SideRoadEndY;
	using VDS::Road::SideRoadHalfW;
	using VDS::Road::SlipHalfW;
	using VDS::Road::SlipYawDeg;
	using VDS::Road::TBoneHeroX;
	constexpr float HighwayHalfW = VDS::Road::HalfW;
	using VDS::EmbankmentToeY;
	constexpr float SideRoadGapHalfW = VDS::Road::SideRoadGapHalfW;
	constexpr float MergeTaperCm = 2600.0f;

	// The City Sample windows glare as they come, so their material is dimmed by the time of day. Its files are left alone.
	const TCHAR* const WindowMaterialPackage = TEXT("/Game/CitySampleBuildings/Material/Window/M_Window");
	// What is done with its scalar parameters, at noon, golden hour, dusk and midnight. The log lists what it really has.
	struct FWindowSetting
	{
		const TCHAR* Name;
		bool bAtLeast;  // true: raised to this if it came lower. False: in stops, made this times as bright, times vds.WindowGlow.
		float ByTime[4];
	};
	const FWindowSetting WindowSettings[] = {
		{ TEXT("AmountOff"), true, { 0.97f, 0.90f, 0.60f, 0.0f } }, // the share of rooms with their lights off
		{ TEXT("Exposure"), false, { 0.02f, 0.02f, 0.02f, 0.03f } },
	};
	// The far-off boxes' Glow at the same times, before vds.WindowGlow.
	constexpr float BoxGlowByTime[4] = { 0.02f, 0.04f, 0.035f, 0.06f };

	int32 WindowSettingIndex(FName Name)
	{
		for (int32 i = 0; i < UE_ARRAY_COUNT(WindowSettings); ++i)
		{
			if (Name == WindowSettings[i].Name) return i;
		}
		return INDEX_NONE;
	}

	constexpr float MaxAimCm = 22000.0f;
	constexpr float RelayoutQuietSec = 0.3f;
	constexpr int32 DestroyedPerCollect = 100;

	// The road itself.
	constexpr float RoadMidX = (VDS::Road::MinX + VDS::Road::MaxX) * 0.5f;
	constexpr float RoadHalfLen = (VDS::Road::MaxX - VDS::Road::MinX) * 0.5f;
	constexpr float FarHalfW = VDS::Road::FarMaxY; // from Y = 0 to the outer edge of the far carriageway
	constexpr float BridgeCentreY = (FarHalfW - HighwayHalfW) * 0.5f;
	constexpr float BridgeHalfY = (FarHalfW + HighwayHalfW) * 0.5f + 520.0f;
	constexpr int32 DetailsPerStretch = 3;
	constexpr float DetailCullCm = 30000.0f;
	constexpr float SignTextCullCm = 25000.0f;
	constexpr int32 LightColumns = 5;
	// Past these the eye gains little for the cost.
	constexpr float LightMaxDrawCm = 25000.0f;
	constexpr float LightFadeCm = 5000.0f;
	constexpr int32 LampCullStartCm = 35000;
	constexpr int32 LampCullEndCm = 40000;
	constexpr int32 TreeCullStartCm = 85000;
	constexpr int32 TreeCullEndCm = 90000;
	constexpr float WaveSpeedMps = 36.0f; // ~130 km/h runaway convoy
	constexpr int32 WaveFrameGap = 3;

	/** The space each piece of a tower takes up: every instance, mesh by mesh. */
	std::vector<VDS::CityPiece> MeasureTower(const AActor& Tower, int32 SideSign)
	{
		std::vector<VDS::CityPiece> Pieces;
		const auto Add = [&Pieces, SideSign](const FBox& Box, bool bSquare)
		{
			VDS::CityPiece Piece; // without a size if there is no box
			if (Box.IsValid)
			{
				const double Near = SideSign > 0 ? Box.Min.Y : -Box.Max.Y;
				const double Far = SideSign > 0 ? Box.Max.Y : -Box.Min.Y;
				Piece = { static_cast<float>(Box.Min.X), static_cast<float>(Box.Max.X), static_cast<float>(Near), static_cast<float>(Far),
					static_cast<float>(Box.Min.Z), static_cast<float>(Box.Max.Z), bSquare };
			}
			Pieces.push_back(Piece);
		};
		TArray<UInstancedStaticMeshComponent*> Instanced;
		Tower.GetComponents<UInstancedStaticMeshComponent>(Instanced);
		for (const UInstancedStaticMeshComponent* Mesh : Instanced)
		{
			const FBox Shape = Mesh->GetStaticMesh() ? Mesh->GetStaticMesh()->GetBoundingBox() : FBox(ForceInit);
			for (int32 i = 0; i < Mesh->GetInstanceCount(); ++i)
			{
				FTransform Instance;
				const bool bPlaced = Shape.IsValid && Mesh->GetInstanceTransform(i, Instance, true);
				// How far its own X axis is from lying along or across the road.
				const FVector Along = Instance.GetUnitAxis(EAxis::X);
				const double Turn = FMath::Min(FMath::Abs(Along.X), FMath::Abs(Along.Y));
				Add(bPlaced ? Shape.TransformBy(Instance) : FBox(ForceInit), Turn < 0.05);
			}
		}
		return Pieces;
	}

	/** For meshes too small or flat to be missed from shadows, ray tracing and indirect light. */
	void MakeCheapToDraw(UPrimitiveComponent& Mesh)
	{
		Mesh.SetCastShadow(false);
		Mesh.bVisibleInRayTracing = false;
		Mesh.bAffectDistanceFieldLighting = false;
		Mesh.bAffectDynamicIndirectLighting = false;
	}

	/** Where a tower stands. Its meshes may still be loading when it is first built, and have no size until they are in. */
	FBox TowerBounds(const AActor& Tower)
	{
		TArray<UStaticMeshComponent*> Meshes;
		Tower.GetComponents<UStaticMeshComponent>(Meshes);
#if WITH_EDITOR
		TArray<UStaticMesh*> Waiting;
		for (const UStaticMeshComponent* Mesh : Meshes)
		{
			if (UStaticMesh* Asset = Mesh->GetStaticMesh()) Waiting.AddUnique(Asset);
		}
		FStaticMeshCompilingManager::Get().FinishCompilation(Waiting);
#endif
		FBox Bounds(ForceInit);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (!Mesh->GetStaticMesh()) continue;
			Mesh->UpdateBounds();
			// A part without a size sits at the world's origin and would stretch the tower to there.
			if (Mesh->Bounds.SphereRadius > 1.0) Bounds += Mesh->Bounds.GetBox();
		}
		return Bounds;
	}

	float StretchStartX(int32 Stretch)
	{
		return VDS::Road::MinX + Stretch * VDS::Road::StretchLength;
	}

	/** Every X at the spacing through Anchor, between Min and Max. */
	TArray<float> RoadPositions(float Anchor, float Spacing, float Min, float Max)
	{
		TArray<float> Result;
		for (float X = Anchor - FMath::FloorToFloat((Anchor - Min) / Spacing) * Spacing; X <= Max; X += Spacing)
		{
			Result.Add(X);
		}
		return Result;
	}

	TArray<float> BridgeXs()
	{
		return RoadPositions(VDS::Road::BridgeX, VDS::Road::BridgeSpacing, VDS::Road::MinX + 5000.0f, VDS::Road::MaxX - 5000.0f);
	}

	/** The towers' draw distances are divided by this, so that they are the same at every view distance setting. */
	float ViewDistanceScale()
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ViewDistanceScale"));
		return Variable ? Variable->GetFloat() : 1.0f;
	}

	TArray<float> GantryXs()
	{
		return RoadPositions(VDS::Road::GantryX, VDS::Road::GantrySpacing, VDS::Road::MinX + 3000.0f, VDS::Road::MaxX - 3000.0f);
	}

	VDS::LayoutBox WorksBarrierBox()
	{
		return { VDS::Road::WorksBarrierX, VDS::Road::FarCentreY, 0.0f, { VDS::Road::WorksBarrierHalfLength, HighwayHalfW } };
	}

	bool HasSideRoad(EVDSCrashPreset Preset)
	{
		return Preset == EVDSCrashPreset::JunctionTBone || Preset == EVDSCrashPreset::SlipRoadMerge;
	}

	/** Which world X range of the near-side strip between |Y| = InnerY and OuterY the joining road passes through. */
	bool GetNearSideGap(EVDSCrashPreset Preset, float InnerY, float OuterY, float& OutMinX, float& OutMaxX)
	{
		if (Preset == EVDSCrashPreset::JunctionTBone)
		{
			OutMinX = SideRoadCentreX - SideRoadGapHalfW;
			OutMaxX = SideRoadCentreX + SideRoadGapHalfW;
			return true;
		}
		if (Preset == EVDSCrashPreset::SlipRoadMerge)
		{
			const float Angle = FMath::DegreesToRadians(SlipYawDeg);
			const float HalfAlongX = SlipHalfW / FMath::Sin(Angle);
			OutMinX = MergeX - (OuterY - HighwayHalfW) / FMath::Tan(Angle) - HalfAlongX;
			OutMaxX = MergeX - (InnerY - HighwayHalfW) / FMath::Tan(Angle) + HalfAlongX;
			return true;
		}
		return false;
	}

	int32 LayoutOf(EVDSCrashPreset Preset)
	{
		return UVDSChallengeSubsystem::GetLayoutIndex(Preset);
	}

	FTransform GetHeroStart(EVDSCrashPreset Preset)
	{
		const VDS::LayoutVehicle Hero = VDS::GetHeroStart(LayoutOf(Preset));
		return FTransform(FRotator(0.0f, Hero.YawDeg, 0.0f), FVector(Hero.X, Hero.Y, 105.0f));
	}

	VDS::Size2 VehicleHalfSize(EVDSVehicleCategory Category, int32 Variant)
	{
		const FVector2D Half = AVDSDestructibleVehicle::GetBodyHalfSizeCm(Category, Variant);
		return { static_cast<float>(Half.X), static_cast<float>(Half.Y) };
	}

	/** The player's entry takes the size of the vehicle chosen now. */
	VDS::Size2 StagedHalfSize(const FVDSStagedVehicleDef& Def, EVDSVehicleCategory HeroCategory)
	{
		return Def.bIsPlayer
			? VehicleHalfSize(HeroCategory, AVDSDestructibleVehicle::GetPlayerMeshVariant(HeroCategory))
			: VehicleHalfSize(Def.Category, Def.MeshVariant);
	}

	VDS::LayoutBox StagedBox(const FVDSStagedVehicleDef& Def, EVDSVehicleCategory HeroCategory)
	{
		return { static_cast<float>(Def.Location.X), static_cast<float>(Def.Location.Y), Def.YawDeg, StagedHalfSize(Def, HeroCategory) };
	}

	VDS::LayoutBox StagedBox(const FVDSStagedPropDef& Def)
	{
		return { static_cast<float>(Def.Location.X), static_cast<float>(Def.Location.Y), Def.YawDeg,
			VDS::GetPropHalfSize(static_cast<VDS::LayoutPropType>(Def.PropType)) };
	}

	/** The look of the next vehicle the player places. */
	int32 PickPlacedVariant(EVDSVehicleCategory Category, int32 SpawnedCount)
	{
		return AVDSDestructibleVehicle::PickTrafficMeshVariant(Category, FRandomStream(31 * SpawnedCount + 3));
	}

	/** The model asked for, or if none is (below zero), the next in the usual order. */
	int32 PlacedVariant(EVDSVehicleCategory Category, int32 Wanted, int32 SpawnedCount)
	{
		return Wanted >= 0 ? AVDSDestructibleVehicle::ResolveMeshVariant(Category, Wanted) : PickPlacedVariant(Category, SpawnedCount);
	}
}

static TAutoConsoleVariable<int32> CVarVDSHighwayTraffic(
	TEXT("vds.HighwayTraffic"), 1,
	TEXT("Traffic that keeps coming, brakes and queues, in free play on the one-way motorway layouts. 0: off. 1: on, except in test runs. 2: always."));
static TAutoConsoleVariable<int32> CVarVDSHighwayTrafficLevel(
	TEXT("vds.HighwayTrafficLevel"), -1,
	TEXT("How much of that traffic there is, 0 to 2. -1: as the View distance setting, where Low has the least."));
static TAutoConsoleVariable<float> CVarVDSLateDrivers(
	TEXT("vds.LateDrivers"), 0.15f,
	TEXT("The share of that traffic that brakes too late for a crash, 0 to 1. Applies to vehicles sent from then on."));

static TAutoConsoleVariable<int32> CVarVDSRoadPeople(
	TEXT("vds.RoadPeople"), 1,
	TEXT("0: people only on pavements and bridges. 1: also on the hard shoulders. 2: also crossing the carriageway. Applies on the next rebuild."));

static TAutoConsoleVariable<int32> CVarVDSRealTimeSky(
	TEXT("vds.RealTimeSky"), 1,
	TEXT("1: the sky light is captured continuously, spread over frames. 0: only when weather or time of day changes, which hitches. Applies on the next change."));

static TAutoConsoleVariable<float> CVarVDSSkyFill(
	TEXT("vds.SkyFill"), 1.0f,
	TEXT("Multiplies the sky light at noon and golden hour, to lighten what is in shade. Applies within a quarter of a second."));

static TAutoConsoleVariable<float> CVarVDSWindowGlow(
	TEXT("vds.WindowGlow"), 1.0f,
	TEXT("Multiplies the glow of the towers' lit windows at every time of day. Applies within a quarter of a second."));

static TAutoConsoleVariable<int32> CVarVDSForceTime(
	TEXT("vds.ForceTime"), -1,
	TEXT("For tests. 0: noon. 1: golden hour. 2: dusk. 3: midnight. -1: as the player chose. Applies within a quarter of a second."));

static TAutoConsoleVariable<int32> CVarVDSForceWeather(
	TEXT("vds.ForceWeather"), -1,
	TEXT("For tests. 0: clear. 1: overcast. 2: rain. 3: fog. -1: as the player chose. Applies within a quarter of a second."));

static TAutoConsoleVariable<int32> CVarVDSCityDetail(
	TEXT("vds.CityDetail"), 1,
	TEXT("City towers. 2: in full. 1: small parts stop drawing at a distance, plain boxes stand in beyond, and the further groups are boxes only. ")
	TEXT("0: none. Applies on the next layout build or restart."));
static TAutoConsoleVariable<int32> CVarVDSCityTrim(
	TEXT("vds.CityTrim"), 3,
	TEXT("Savings in the cheap city, added together. 1: leave out the towers' back walls, which the road never sees. 2: the second row is boxes only. ")
	TEXT("Only on DirectX 11. Applies on the next layout build or restart."));
namespace
{
	/**
	 * Shader model 6 (DirectX 12) can have Nanite, which draws the towers' pieces cheaply, and Lumen, whose rays would
	 * find a missing back wall. So the towers stay whole there.
	 */
	int32 WantedCityTrim(const UWorld& World)
	{
		return World.GetFeatureLevel() < ERHIFeatureLevel::SM6 ? CVarVDSCityTrim.GetValueOnGameThread() : 0;
	}

	bool HasShadows()
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ShadowQuality"));
		return !Variable || Variable->GetInt() > 0;
	}
}
#if !UE_BUILD_SHIPPING
static TAutoConsoleVariable<int32> CVarVDSSceneryReport(
	TEXT("vds.SceneryReport"), 0,
	TEXT("1: list the instanced meshes and their triangles in the log at each layout build or restart."));
static TAutoConsoleVariable<FString> CVarVDSHideScenery(
	TEXT("vds.HideScenery"), TEXT(""),
	TEXT("Hides instanced meshes with any of these in their name, separated by commas, from the next layout build. For finding what costs most."));
#endif

AVDSHighwayArena::AVDSHighwayArena()
{
	PrimaryActorTick.bCanEverTick = false;
	FarTraffic = CreateDefaultSubobject<UVDSFarTraffic>(TEXT("FarTraffic"));
	WorldLook = CreateDefaultSubobject<UVDSWorldLook>(TEXT("WorldLook"));
	MotorwayDressing = CreateDefaultSubobject<UVDSMotorwayDressing>(TEXT("MotorwayDressing"));

	RoadCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("RoadCollision"));
	RoadCollision->InitBoxExtent(FVector(VDS::Road::StretchLength * 0.5f, 6000.0f, 50.0f));
	RoadCollision->SetRelativeLocation(FVector(CentreStretchX, 0.0f, -50.0f));
	RoadCollision->SetCollisionProfileName(TEXT("BlockAll"));
	SetRootComponent(RoadCollision);

	// The other stretches of road, placed from the root.
	const float RootZ = -50.0f;
	for (int32 i = 0; i < VDS::Road::StretchCount; ++i)
	{
		if (i == VDS::Road::CentreStretch) continue;
		UBoxComponent* Box = CreateDefaultSubobject<UBoxComponent>(FName(*FString::Printf(TEXT("RoadStretchCollision%d"), i)));
		Box->SetupAttachment(RoadCollision);
		Box->InitBoxExtent(FVector(VDS::Road::StretchLength * 0.5f, 6000.0f, 50.0f));
		Box->SetRelativeLocation(FVector((i - VDS::Road::CentreStretch) * VDS::Road::StretchLength, 0.0f, 0.0f));
		Box->SetCollisionProfileName(TEXT("BlockAll"));
	}

	// Solid boxes, placed in world X and Y and in Z above the road.
	auto MakeSolid = [this, RootZ](const TCHAR* Name, float X, float Y, float Z, const FVector& Half)
	{
		UBoxComponent* Box = CreateDefaultSubobject<UBoxComponent>(Name);
		Box->SetupAttachment(RoadCollision);
		Box->InitBoxExtent(Half);
		Box->SetRelativeLocation(FVector(X - CentreStretchX, Y, Z - RootZ));
		Box->SetCollisionProfileName(TEXT("BlockAll"));
		return Box;
	};
	const float BarrierY = HighwayHalfW + VDS::Road::BarrierHalfW;
	const FVector BarrierHalf(RoadHalfLen, VDS::Road::BarrierHalfW, 80.0f);
	LeftBarrierCollision = MakeSolid(TEXT("LeftBarrierCollision"), RoadMidX, -BarrierY, 60.0f, BarrierHalf);
	RightBarrierCollision = MakeSolid(TEXT("RightBarrierCollision"), RoadMidX, VDS::Road::CentralBarrierY, 60.0f, BarrierHalf);
	MakeSolid(TEXT("OuterBarrierCollision"), RoadMidX, VDS::Road::OuterBarrierY, 60.0f, BarrierHalf);

	LeftBarrierBeyondGapCollision = MakeSolid(TEXT("LeftBarrierBeyondGapCollision"), 0.0f, -BarrierY, 60.0f, FVector(100.0f, VDS::Road::BarrierHalfW, 80.0f));
	LeftBarrierBeyondGapCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// The foot of the drawn embankments, so nothing drives into them.
	const FVector BankHalf(RoadHalfLen, 100.0f, 80.0f);
	LeftEmbankmentCollision = MakeSolid(TEXT("LeftEmbankmentCollision"), RoadMidX, -(EmbankmentToeY + 100.0f), 60.0f, BankHalf);
	RightEmbankmentCollision = MakeSolid(TEXT("RightEmbankmentCollision"), RoadMidX, EmbankmentToeY + 100.0f, 60.0f, BankHalf);

	// Each carriageway is closed at both ends.
	const FVector EndHalf(VDS::Road::BarrierHalfW, HighwayHalfW, 80.0f);
	const float NearEndX = VDS::Road::MinX + VDS::Road::BarrierHalfW;
	const float FarEndX = VDS::Road::MaxX - VDS::Road::BarrierHalfW;
	MakeSolid(TEXT("EndCollisionRearNear"), NearEndX, 0.0f, 60.0f, EndHalf);
	MakeSolid(TEXT("EndCollisionRearFar"), NearEndX, VDS::Road::FarCentreY, 60.0f, EndHalf);
	MakeSolid(TEXT("EndCollisionAheadNear"), FarEndX, 0.0f, 60.0f, EndHalf);
	MakeSolid(TEXT("EndCollisionAheadFar"), FarEndX, VDS::Road::FarCentreY, 60.0f, EndHalf);

	WorksBarrierCollision = MakeSolid(TEXT("WorksBarrierCollision"), VDS::Road::WorksBarrierX, VDS::Road::FarCentreY, 55.0f,
		FVector(VDS::Road::WorksBarrierHalfLength, HighwayHalfW, 55.0f));
	WorksBarrierCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// Every road mesh sits at road height above the root, so that they share local coordinates.
	auto MakeMesh = [this](const FName& Name)
	{
		UVDSSettledMeshComponent* Mesh = CreateDefaultSubobject<UVDSSettledMeshComponent>(Name);
		Mesh->SetSettled(true);
		Mesh->SetupAttachment(RoadCollision);
		Mesh->SetRelativeLocation(FVector(0.0f, 0.0f, 50.0f));
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->bUseAsyncCooking = false;
		return Mesh;
	};
	RoadVisualMesh = MakeMesh(TEXT("RoadVisualMesh"));
	for (int32 i = 0; i < VDS::Road::StretchCount; ++i)
	{
		RoadStretches.Add(i == VDS::Road::CentreStretch ? RoadVisualMesh.Get() : MakeMesh(FName(*FString::Printf(TEXT("RoadStretch%d"), i))));
	}
	for (int32 i = 0; i < VDS::Road::StretchCount * DetailsPerStretch; ++i)
	{
		RoadDetails.Add(MakeMesh(FName(*FString::Printf(TEXT("RoadDetail%d"), i))));
		MakeCheapToDraw(*RoadDetails.Last());
	}
	for (int32 i = 0; i < VDS::Road::StretchCount; ++i)
	{
		RoadPaint.Add(MakeMesh(FName(*FString::Printf(TEXT("RoadPaint%d"), i))));
		MakeCheapToDraw(*RoadPaint.Last());
	}
	ContraflowMesh = MakeMesh(TEXT("ContraflowMesh"));
	for (int32 i = 0; i < VDS::Road::StretchCount; ++i)
	{
		Hills.Add(MakeMesh(FName(*FString::Printf(TEXT("Hills%d"), i))));
		MakeCheapToDraw(*Hills.Last());
	}

	// The same places and sizes as the visuals in BuildRoadStretch.
	{
		auto AddPersonOnly = [this](const FVector& WorldCentre, const FVector& Half) -> UBoxComponent*
		{
			UBoxComponent* Box = CreateDefaultSubobject<UBoxComponent>(FName(*FString::Printf(TEXT("PersonOnlyCollider%d"), PersonOnlyColliders.Num())));
			Box->SetupAttachment(RoadVisualMesh);
			Box->InitBoxExtent(Half);
			Box->SetRelativeLocation(WorldCentre - FVector(CentreStretchX, 0.0f, 0.0f));
			Box->SetCollisionObjectType(ECC_WorldStatic);
			Box->SetCollisionResponseToAllChannels(ECR_Ignore);
			Box->SetCollisionResponseToChannel(ECC_VDSPerson, ECR_Block);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Box->SetGenerateOverlapEvents(false);
			PersonOnlyColliders.Add(Box);
			return Box;
		};
		AddPersonOnly(FVector(RoadMidX, -HighwayHalfW - 480.0f, 8.0f), FVector(RoadHalfLen, 395.0f, 8.0f))->ComponentTags.Add(VDSFootwayTag);
		AddPersonOnly(FVector(RoadMidX, FarHalfW + 480.0f, 8.0f), FVector(RoadHalfLen, 395.0f, 8.0f))->ComponentTags.Add(VDSFootwayTag);
		for (const float X : BridgeXs())
		{
			AddPersonOnly(FVector(X, BridgeCentreY, 702.0f), FVector(210.0f, BridgeHalfY, 18.0f));
			AddPersonOnly(FVector(X - 196.0f, BridgeCentreY, 756.0f), FVector(14.0f, BridgeHalfY, 36.0f));
			AddPersonOnly(FVector(X + 196.0f, BridgeCentreY, 756.0f), FVector(14.0f, BridgeHalfY, 36.0f));
		}
	}

	// A pool of MegaLights-ready highway spotlights, one over each side at the lamp columns nearest the camera.
	for (int32 g = 0; g < LightColumns; ++g)
	{
		for (int32 s = 0; s < 2; ++s)
		{
			const FName LightName(*FString::Printf(TEXT("GantryLight_%d_%d"), g, s));
			USpotLightComponent* Spot = CreateDefaultSubobject<USpotLightComponent>(LightName);
			Spot->SetupAttachment(RoadVisualMesh);
			Spot->SetMobility(EComponentMobility::Movable);
			Spot->SetRelativeLocation(FVector(VDS::Road::LampX + g * VDS::Road::LampSpacing - CentreStretchX,
				(s == 0) ? -500.0f : FarHalfW - 500.0f, 800.0f));
			Spot->SetRelativeRotation(FRotator(-82.0f, 0.0f, 0.0f));
			Spot->SetInnerConeAngle(28.0f);
			Spot->SetOuterConeAngle(58.0f);
			Spot->SetAttenuationRadius(3200.0f);
			Spot->SetLightColor(FLinearColor(1.0f, 0.88f, 0.68f));
			Spot->SetIntensity(0.0f);
			Spot->SetCastShadows(false); // UpdateRoadLights picks which cast
			Spot->MaxDrawDistance = LightMaxDrawCm;
			Spot->MaxDistanceFadeRange = LightFadeCm;
			Spot->SetVisibility(false);
			GantryLights.Add(Spot);
		}
	}
}

void AVDSHighwayArena::BeginPlay()
{
	Super::BeginPlay();
	// Automated test: drive the destructible SUV, if it is installed.
	if (FParse::Param(FCommandLine::Get(), TEXT("VDSSoftSUVTest")))
	{
		SetHeroChoice(5);
		UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] Soft SUV test: %s"), bHeroDestructible ? TEXT("on") : TEXT("not installed"));
	}
	RoadLayoutPreset = ActivePreset;
	bUKBuilt = VDSUKMotorway::IsOn();
	PlaceFootwayColliders();
	BuildHighwayGeometry();
	BuildUrbanSkyline();
	BuildSignText();
	BuildStreetFurniture();
	BuildTrees();
	SpawnUrbanPedestrians();
	EnsureLightingActors();
	ApplyEnvironmentLighting();
	GetWorldTimerManager().SetTimer(TrafficRecycleTimer, this, &AVDSHighwayArena::UpdateRoad, 0.25f, true);
}

void AVDSHighwayArena::PlaceFootwayColliders()
{
	// The order they were made in: two footways, then a deck and two parapets for each footbridge.
	for (int32 i = 0; i < PersonOnlyColliders.Num(); ++i)
	{
		UBoxComponent* Box = PersonOnlyColliders[i];
		const int32 Bridge = (i - 2) / 3;
		const int32 Part = (i - 2) % 3;
		const bool bUsed = !bUKBuilt || (i >= 2 && Bridge < static_cast<int32>(VDS::UK::BridgeXs().size()));
		Box->SetCollisionEnabled(bUsed ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		if (i < 2 || !bUsed) continue;

		// The same places and sizes as what is drawn.
		const float X = bUKBuilt ? VDS::UK::BridgeXs()[Bridge] : BridgeXs()[Bridge];
		const float HalfX = bUKBuilt ? VDS::UK::BridgeHalfWidth : 210.0f;
		const float CentreY = bUKBuilt ? 0.0f : BridgeCentreY;
		const float HalfY = bUKBuilt ? VDS::EmbankmentTopMaxY : BridgeHalfY;
		const float Edge = Part == 0 ? 0.0f : (Part == 1 ? -1.0f : 1.0f) * (HalfX - 14.0f);
		Box->SetBoxExtent(Part == 0 ? FVector(HalfX, HalfY, 18.0f) : FVector(14.0f, HalfY, 36.0f));
		Box->SetRelativeLocation(FVector(X + Edge - CentreStretchX, CentreY, Part == 0 ? 702.0f : 756.0f));
	}
}

void AVDSHighwayArena::SwitchRoadDressing()
{
	bUKBuilt = VDSUKMotorway::IsOn();
	bRoadBuilt = false;
	// Its parent may differ.
	AsphaltMID = nullptr;
	PlaceFootwayColliders();
	BuildHighwayGeometry();
	BuildUrbanSkyline();
	BuildSignText();
	BuildStreetFurniture();
	BuildTrees();
	SpawnUrbanPedestrians();
	ApplyEnvironmentLighting();
}

void AVDSHighwayArena::ApplyRoadLayout()
{
	// The older presets share one road, so switching between them changes nothing.
	const bool bSame = RoadLayoutPreset == ActivePreset || (!HasSideRoad(RoadLayoutPreset) && !HasSideRoad(ActivePreset));
	RoadLayoutPreset = ActivePreset;
	if (bSame)
	{
		BuildContraflow();
		return;
	}

	BuildHighwayGeometry();
	BuildStreetFurniture();
	SpawnUrbanPedestrians();
}

float AVDSHighwayArena::GetRoadblockLineX() const
{
	return (ActivePreset == EVDSCrashPreset::SlipRoadMerge ? MergeX : SideRoadCentreX) + VDS::RoadblockLinePastJunctionCm;
}

int32 AVDSHighwayArena::GetPlacedCost() const
{
	// Vehicle categories and prop types run in the same order as the staging brushes.
	int32 Cost = 0;
	for (const FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		if (Def.bPlaced) Cost += VDS::SetPieceCost(static_cast<int32>(Def.Category));
	}
	for (const FVDSStagedPropDef& Def : StagedProps)
	{
		if (Def.bPlaced) Cost += VDS::SetPieceCost(static_cast<int32>(EVDSStagingBrush::LaunchRamp) + static_cast<int32>(Def.PropType));
	}
	return Cost;
}

void AVDSHighwayArena::GetStagingView(FVector& OutLoc, FRotator& OutRot) const
{
	if (!HasSideRoad(ActivePreset))
	{
		OutLoc = FVector(-1250.0f, -580.0f, 760.0f);
		OutRot = FRotator(-15.0f, 10.0f, 0.0f);
		return;
	}
	const FTransform Start = GetHeroStart(ActivePreset);
	OutLoc = Start.GetLocation() - Start.GetRotation().GetForwardVector() * 1150.0f + FVector(0.0f, 0.0f, 800.0f);
	OutRot = FRotator(-21.0f, Start.Rotator().Yaw, 0.0f);
}

void AVDSHighwayArena::UpdateRoad()
{
	UpdateRoadLights();
	UpdateSkylineDrawDistances();
	if (WindowGlowApplied != CVarVDSWindowGlow.GetValueOnGameThread())
	{
		ApplyWindowGlow();
	}
	// Looked at here, four times a second, so that a new value shows without changing the time of day.
	ApplyForcedConditions();
	if (SkyFillApplied != CVarVDSSkyFill.GetValueOnGameThread() || WorldLook->SettingsChanged())
	{
		ApplyEnvironmentLighting();
	}
	if (bIsStagingFrozen) return;

	if (IsTrafficFlowing())
	{
		FeedTraffic();
		FlowTraffic();
	}
	else if (IsFeedingTraffic())
	{
		FeedTraffic();
	}
	else if (HasSideRoad(ActivePreset))
	{
		RecycleTraffic();
	}
	WrapTrafficAtRoadEnds();
}

FString AVDSHighwayArena::FindTowerOnRoad() const
{
	const FBox Road(FVector(VDS::Road::MinX, VDS::Road::SideRoadEndY, -100.0), FVector(VDS::Road::MaxX, 4500.0, 10000.0));
	for (const AActor* Tower : SkylineBuildings)
	{
		const FBox Bounds = Tower ? TowerBounds(*Tower) : FBox(ForceInit);
		if (Bounds.IsValid && Bounds.Intersect(Road)) return FString::Printf(TEXT("%s at %s"), *Tower->GetName(), *Bounds.ToString());
	}
	for (const UStaticMeshComponent* Box : SkylineBoxes)
	{
		if (Box && Box->Bounds.GetBox().Intersect(Road)) return FString::Printf(TEXT("stand-in box at %s"), *Box->Bounds.GetBox().ToString());
	}
	return FString();
}

void AVDSHighwayArena::UpdateSkylineDrawDistances()
{
	const float Scale = ViewDistanceScale();
	if (Scale == SkylineViewScale) return;
	SkylineViewScale = Scale;
	for (const FTowerPart& Part : SkylineParts)
	{
		ApplyTowerDrawDistance(Part);
	}
	for (int32 i = 0; i < SkylineBoxes.Num(); ++i)
	{
		ApplyBoxDrawDistance(i);
	}
}

void AVDSHighwayArena::ApplyBoxDrawDistance(int32 Index) const
{
	UStaticMeshComponent* Box = SkylineBoxes[Index];
	if (!Box) return;
	const float Radius = static_cast<float>(Box->GetComponentScale().Size() * 50.0); // of a 1 m cube
	const float MinCm = VDS::CityBoxMinDrawCm(SkylineBoxStarts[Index], Radius, SkylineViewScale);
	if (Box->MinDrawDistance == MinCm) return;
	Box->MinDrawDistance = MinCm;
	Box->MarkRenderStateDirty();
}

void AVDSHighwayArena::ApplyTowerDrawDistance(const FTowerPart& Part) const
{
	UStaticMeshComponent* Mesh = Part.Mesh.Get();
	if (!Mesh) return;
	if (UInstancedStaticMeshComponent* Instanced = Cast<UInstancedStaticMeshComponent>(Mesh))
	{
		const int32 Cull = FMath::RoundToInt32(VDS::CityUnscaledCm(Part.PartCm, SkylineViewScale));
		Instanced->SetCullDistances(Cull, Cull);
	}
	Mesh->SetCullDistance(VDS::CityUnscaledCm(Part.ComponentCm, SkylineViewScale));
}

void AVDSHighwayArena::RemoveBackWall(AActor& Tower, const std::vector<VDS::CityPiece>& Pieces)
{
	TArray<UInstancedStaticMeshComponent*> Meshes;
	Tower.GetComponents<UInstancedStaticMeshComponent>(Meshes);
	const std::vector<bool> Back = VDS::FindCityBackWall(Pieces);
	size_t Next = 0;
	int32 Removed = 0;
	for (UInstancedStaticMeshComponent* Mesh : Meshes)
	{
		TArray<int32> Gone;
		const int32 Count = Mesh->GetInstanceCount();
		for (int32 i = 0; i < Count; ++i)
		{
			if (Back[Next++]) Gone.Add(i);
		}
		if (Gone.Num() > 0)
		{
			Mesh->RemoveInstances(Gone);
			Mesh->UpdateBounds();
		}
		Removed += Gone.Num();
	}
	TrimmedPieces += Removed;
}

#if !UE_BUILD_SHIPPING
void AVDSHighwayArena::ReportScenery() const
{
	TArray<FString> Hide;
	CVarVDSHideScenery.GetValueOnGameThread().ParseIntoArray(Hide, TEXT(","));
	const bool bReport = CVarVDSSceneryReport.GetValueOnGameThread() != 0;
	// Once something has been hidden it may have to be shown again.
	static bool bHidBefore = false;
	if (!bReport && !bHidBefore && Hide.Num() == 0) return;
	bHidBefore = Hide.Num() > 0;

	struct FTotal
	{
		int64 Instances = 0;
		int64 Triangles = 0;
		int64 ShadowTriangles = 0;
		int32 Components = 0;
	};
	TMap<FString, FTotal> Totals;
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		TArray<UInstancedStaticMeshComponent*> Meshes;
		It->GetComponents<UInstancedStaticMeshComponent>(Meshes);
		for (UInstancedStaticMeshComponent* Mesh : Meshes)
		{
			const UStaticMesh* Shape = Mesh->GetStaticMesh();
			if (!Shape) continue;
			const FString Name = Shape->GetName();
			static const FName HiddenTag(TEXT("VDSHideScenery")); // so that only what this hid is shown again
			const bool bHide = Hide.ContainsByPredicate([&Name](const FString& Part) { return Name.Contains(Part); });
			if (bHide && Mesh->IsVisible())
			{
				Mesh->SetVisibility(false);
				Mesh->ComponentTags.Add(HiddenTag);
			}
			else if (!bHide && Mesh->ComponentTags.Remove(HiddenTag) > 0) Mesh->SetVisibility(true);
			FTotal& Total = Totals.FindOrAdd(Name);
			const int64 Triangles = static_cast<int64>(Shape->GetNumTriangles(0)) * Mesh->GetInstanceCount();
			Total.Instances += Mesh->GetInstanceCount();
			Total.Triangles += Triangles;
			Total.ShadowTriangles += Mesh->CastShadow ? Triangles : 0;
			++Total.Components;
		}
	}
	if (!bReport) return;
	Totals.ValueSort([](const FTotal& A, const FTotal& B) { return A.Triangles > B.Triangles; });
	FTotal Sum;
	int32 Line = 0;
	for (const TPair<FString, FTotal>& Entry : Totals)
	{
		Sum.Instances += Entry.Value.Instances;
		Sum.Triangles += Entry.Value.Triangles;
		Sum.ShadowTriangles += Entry.Value.ShadowTriangles;
		Sum.Components += Entry.Value.Components;
		if (Line++ >= 30) continue;
		UE_LOG(LogTemp, Display, TEXT("[VDSScenery] %s: %lld triangles in %lld instances, %d components; %lld cast shadows"),
			*Entry.Key, Entry.Value.Triangles, Entry.Value.Instances, Entry.Value.Components, Entry.Value.ShadowTriangles);
	}
	UE_LOG(LogTemp, Display, TEXT("[VDSScenery] All %d meshes: %lld triangles in %lld instances, %d components; %lld cast shadows"),
		Totals.Num(), Sum.Triangles, Sum.Instances, Sum.Components, Sum.ShadowTriangles);
}
#endif

void AVDSHighwayArena::DimWindows(UStaticMeshComponent& Mesh)
{
	for (int32 Slot = 0; Slot < Mesh.GetNumMaterials(); ++Slot)
	{
		UMaterialInterface* Source = Mesh.GetMaterial(Slot);
		// A dynamic instance cannot be the parent of another.
		if (!Source || Source->IsA<UMaterialInstanceDynamic>()) continue;
		const UMaterial* Base = Source->GetBaseMaterial();
		if (!Base || Base->GetPackage()->GetName() != WindowMaterialPackage) continue;

		// One instance for each source, shared by every tower, so that draws still batch.
		const TObjectPtr<UMaterialInstanceDynamic>* Known = WindowMaterials.Find(Source);
		UMaterialInstanceDynamic* Material = Known ? Known->Get() : MakeWindowMaterial(*Source);
		if (Material) Mesh.SetMaterial(Slot, Material);
	}
}

UMaterialInstanceDynamic* AVDSHighwayArena::MakeWindowMaterial(UMaterialInterface& Source)
{
	TArray<FWindowGlowValue> Found;
	FString Listing;
	TArray<FMaterialParameterInfo> Scalars;
	TArray<FGuid> ScalarIds;
	Source.GetAllScalarParameterInfo(Scalars, ScalarIds);
	for (const FMaterialParameterInfo& Info : Scalars)
	{
		float Value = 0.0f;
		if (!Source.GetScalarParameterValue(FHashedMaterialParameterInfo(Info), Value)) continue;
		Listing += FString::Printf(TEXT(" [scalar %s = %g]"), *Info.Name.ToString(), Value);
		const int32 Setting = WindowSettingIndex(Info.Name);
		if (Setting != INDEX_NONE) Found.Add({ nullptr, Info, Setting, Value });
	}
	TArray<FMaterialParameterInfo> Vectors;
	TArray<FGuid> VectorIds;
	Source.GetAllVectorParameterInfo(Vectors, VectorIds);
	for (const FMaterialParameterInfo& Info : Vectors)
	{
		FLinearColor Value = FLinearColor::Black;
		if (!Source.GetVectorParameterValue(FHashedMaterialParameterInfo(Info), Value)) continue;
		Listing += FString::Printf(TEXT(" [vector %s = %s]"), *Info.Name.ToString(), *Value.ToString());
	}
	UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] Window material %s:%s"), *Source.GetPathName(), *Listing);

	UMaterialInstanceDynamic* Material = nullptr;
	if (Found.Num() > 0)
	{
		Material = UMaterialInstanceDynamic::Create(&Source, this);
		for (FWindowGlowValue& Value : Found)
		{
			Value.Material = Material;
			WindowGlowValues.Add(Value);
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[VDSHighwayArena] Window material %s has no listed parameter, so it is left as it is."), *Source.GetPathName());
	}
	// Nothing is kept for one left alone, so that it is not looked at again.
	WindowMaterials.Add(&Source, Material);
	return Material;
}

void AVDSHighwayArena::ApplyWindowGlow()
{
	WindowGlowApplied = CVarVDSWindowGlow.GetValueOnGameThread();
	const float Multiplier = FMath::Max(0.0f, WindowGlowApplied);
	const int32 Time = FMath::Clamp(static_cast<int32>(ActiveTimeOfDay), 0, 3);
	// Always from the value the material came with.
	for (const FWindowGlowValue& Value : WindowGlowValues)
	{
		UMaterialInstanceDynamic* Material = Value.Material.Get();
		if (!Material) continue;
		const FWindowSetting& Setting = WindowSettings[Value.Setting];
		const float Now = Setting.bAtLeast
			? FMath::Max(Value.Original, Setting.ByTime[Time])
			: VDS::CityWindowExposure(Value.Original, Setting.ByTime[Time] * Multiplier);
		Material->SetScalarParameterValueByInfo(Value.Info, Now);
	}
	FacadeGlow = BoxGlowByTime[Time] * Multiplier;
	for (UMaterialInstanceDynamic* Material : FacadeMaterials)
	{
		if (Material) Material->SetScalarParameterValue(TEXT("Glow"), FacadeGlow);
	}
}

void AVDSHighwayArena::UpdateRoadLights()
{
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	if (!Viewer) return;

	FVector ViewLocation;
	FRotator ViewRotation;
	Viewer->GetPlayerViewPoint(ViewLocation, ViewRotation);
	// Mostly ahead of the camera: one column behind it and three in front.
	const int32 Nearest = FMath::RoundToInt32((ViewLocation.X - VDS::Road::LampX) / VDS::Road::LampSpacing);
	const int32 First = ViewRotation.Vector().X >= 0.0 ? Nearest - 1 : Nearest - 3;
	if (GantryLights.Num() != LightColumns * 2) return;

	// A column keeps its pair of lights while it is in view, so only lights with a new column move.
	for (int32 Column = First; Column < First + LightColumns; ++Column)
	{
		const int32 Slot = ((Column % LightColumns) + LightColumns) % LightColumns;
		const double X = VDS::Road::LampX + Column * VDS::Road::LampSpacing - CentreStretchX;
		// No light where there is no lamp to give it.
		const float LampAt = VDS::Road::LampX + Column * VDS::Road::LampSpacing;
		const bool bLamp = bUKBuilt ? VDS::UK::HasLamp(LampAt) : VDS::HasCityLamp(LampAt) || VDS::HasMotorwayColumn(LampAt);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			USpotLightComponent* Spot = GantryLights[Slot * 2 + Side];
			Spot->SetHiddenInGame(!bLamp);
			// The M1's lamps hang over the lanes beside the central reserve, just above where their light starts.
			const FVector Location = bUKBuilt
				? FVector(X, VDS::Road::CentralBarrierY + (Side == 0 ? -1.0f : 1.0f) * VDS::UK::LampReach, VDS::UK::LampZ - 20.0f)
				: FVector(X, Side == 0 ? -500.0f : FarHalfW - 500.0f, 800.0f);
			if (!Spot->GetRelativeLocation().Equals(Location, 1.0))
			{
				Spot->SetRelativeLocation(Location);
			}
		}
	}

	// Shadows are dear, so only the two lights nearest the camera cast them.
	int32 Closest = INDEX_NONE;
	int32 Second = INDEX_NONE;
	double ClosestSq = TNumericLimits<double>::Max();
	double SecondSq = TNumericLimits<double>::Max();
	for (int32 i = 0; i < GantryLights.Num(); ++i)
	{
		if (GantryLights[i]->bHiddenInGame) continue;
		const double DistanceSq = FVector::DistSquared(GantryLights[i]->GetComponentLocation(), ViewLocation);
		if (DistanceSq < ClosestSq)
		{
			Second = Closest;
			SecondSq = ClosestSq;
			Closest = i;
			ClosestSq = DistanceSq;
		}
		else if (DistanceSq < SecondSq)
		{
			Second = i;
			SecondSq = DistanceSq;
		}
	}
	for (int32 i = 0; i < GantryLights.Num(); ++i)
	{
		const bool bShadow = i == Closest || i == Second;
		if (static_cast<bool>(GantryLights[i]->CastShadows) != bShadow)
		{
			GantryLights[i]->SetCastShadows(bShadow);
		}
	}
}

void AVDSHighwayArena::WrapTrafficAtRoadEnds()
{
	struct FNearEnd
	{
		AVDSDestructibleVehicle* Vehicle;
		float CruiseMps;
		float Direction;
		double ToEnd;
	};
	TArray<FNearEnd> Traffic;
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (!V || !V->bAIControlled || V->bYieldedToPhysics || FindFlowState(V)) continue; // flowing traffic stops at the end by itself
		const float* Stopped = StoppedAtEnd.Find(V);
		const float CruiseMps = Stopped ? *Stopped : V->TargetCruiseSpeedMps;
		if (CruiseMps <= 0.1f) continue;
		const float Yaw = static_cast<float>(V->GetActorRotation().Yaw);
		float Direction = 0.0f;
		if (FMath::Abs(Yaw) <= 20.0f) Direction = 1.0f;
		else if (FMath::Abs(Yaw) >= 160.0f) Direction = -1.0f;
		else continue;

		const double X = V->GetActorLocation().X;
		Traffic.Add({ V, CruiseMps, Direction, Direction > 0.0f ? VDS::Road::MaxX - X : X - VDS::Road::MinX });
	}
	Traffic.Sort([](const FNearEnd& A, const FNearEnd& B) { return A.ToEnd < B.ToEnd; });

	// Move to the other end whatever can go there unseen.
	for (int32 i = 0; i < Traffic.Num(); ++i)
	{
		const FNearEnd Near = Traffic[i];
		if (Near.ToEnd > VDS::EndZoneCm) continue;
		AVDSDestructibleVehicle* V = Near.Vehicle;
		const FVector Loc = V->GetActorLocation();
		const FVector NewLoc((Near.Direction > 0.0f ? VDS::Road::MinX : VDS::Road::MaxX) + Near.Direction * 2000.0f, V->LaneCenterYCm, Loc.Z);
		const double HalfLength = AVDSDestructibleVehicle::GetBodyHalfSizeCm(V->VehicleCategory, V->MeshVariant).X;
		bool bCanMove = !PlayerVehicle.IsValid()
			|| (FVector::Dist2D(Loc, PlayerVehicle->GetActorLocation()) > 30000.0
				&& FVector::Dist2D(NewLoc, PlayerVehicle->GetActorLocation()) > 30000.0);
		for (const AVDSDestructibleVehicle* Other : SpawnedVehicles)
		{
			if (!bCanMove) break;
			// No body is anything like 25 m long beyond this one, so most are ruled out before their size is looked up.
			if (Other && Other != V && FMath::Abs(Other->GetActorLocation().Y - NewLoc.Y) < 250.0
				&& FMath::Abs(Other->GetActorLocation().X - NewLoc.X) < HalfLength + 2500.0
				&& FMath::Abs(Other->GetActorLocation().X - NewLoc.X)
					< HalfLength + AVDSDestructibleVehicle::GetBodyHalfSizeCm(Other->VehicleCategory, Other->MeshVariant).X + 200.0)
			{
				bCanMove = false;
			}
		}
		for (const AVDSCrashProp* Prop : SpawnedProps)
		{
			if (bCanMove && Prop && FMath::Abs(Prop->GetActorLocation().Y - NewLoc.Y) < 300.0
				&& FMath::Abs(Prop->GetActorLocation().X - NewLoc.X) < HalfLength + 500.0)
			{
				bCanMove = false;
			}
		}
		if (!bCanMove) continue;

		const float Heading = Near.Direction > 0.0f ? 0.0f : 180.0f;
		V->SetActorLocationAndRotation(NewLoc, FRotator(0.0f, Heading, 0.0f), false, nullptr, ETeleportType::TeleportPhysics);
		V->SetDesiredHeading(Heading, NewLoc);
		V->TargetCruiseSpeedMps = Near.CruiseMps;
		V->ChassisBox->SetPhysicsLinearVelocity(V->GetActorForwardVector() * (Near.CruiseMps * 100.0f));
		V->ChassisBox->WakeAllRigidBodies();
		StoppedAtEnd.Remove(V);
		Traffic.RemoveAt(i--);
	}

	// The rest queue up in their lanes.
	while (Traffic.Num() > 0)
	{
		const float Direction = Traffic[0].Direction;
		const float LaneY = Traffic[0].Vehicle->LaneCenterYCm;
		std::vector<VDS::EndQueueVehicle> Lane;
		TArray<FNearEnd> InLane;
		for (int32 i = 0; i < Traffic.Num(); ++i)
		{
			const FNearEnd Near = Traffic[i];
			const AVDSDestructibleVehicle* V = Near.Vehicle;
			if (Near.Direction != Direction || !FMath::IsNearlyEqual(V->LaneCenterYCm, LaneY, 50.0f)) continue;
			VDS::EndQueueVehicle Entry;
			Entry.ToEndCm = static_cast<float>(Near.ToEnd);
			Entry.HalfLengthCm = static_cast<float>(AVDSDestructibleVehicle::GetBodyHalfSizeCm(V->VehicleCategory, V->MeshVariant).X);
			Entry.SpeedMps = static_cast<float>(V->ChassisBox->GetPhysicsLinearVelocity().Size2D()) * 0.01f;
			Entry.CruiseMps = Near.CruiseMps;
			Entry.bHeld = StoppedAtEnd.Contains(Near.Vehicle);
			Lane.push_back(Entry);
			InLane.Add(Near);
			Traffic.RemoveAt(i--);
		}

		const std::vector<bool> Hold = VDS::PlanEndQueue(Lane);
		for (int32 i = 0; i < InLane.Num(); ++i)
		{
			AVDSDestructibleVehicle* V = InLane[i].Vehicle;
			if (Hold[i])
			{
				StoppedAtEnd.Add(V, InLane[i].CruiseMps);
				V->TargetCruiseSpeedMps = 0.0f;
			}
			else if (StoppedAtEnd.Remove(V) > 0)
			{
				V->TargetCruiseSpeedMps = InLane[i].CruiseMps;
				V->ChassisBox->WakeAllRigidBodies();
			}
		}
	}
}

void AVDSHighwayArena::RecycleTraffic()
{
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (!V || !V->bAIControlled || V->bYieldedToPhysics || V->TargetCruiseSpeedMps <= 0.1f) continue;
		const FVector Loc = V->GetActorLocation();
		if (Loc.X < LoopMinX + LoopLength || FMath::Abs(Loc.Y) > HighwayHalfW
			|| FMath::Abs(V->GetActorRotation().Yaw) > 20.0f) continue;
		// Never take a car away near the player, unless it is about to reach the end of the road: then the loop takes it
		// before it would have to stop.
		if (PlayerVehicle.IsValid() && Loc.X < VDS::Road::MaxX - VDS::EndZoneCm - 2000.0f
			&& FMath::Abs(Loc.X - PlayerVehicle->GetActorLocation().X) < 10000.0) continue;

		const FVector NewLoc(Loc.X - LoopLength, V->LaneCenterYCm, Loc.Z);
		bool bClear = true;
		for (const AVDSDestructibleVehicle* Other : SpawnedVehicles)
		{
			if (Other && Other != V && FMath::Abs(Other->GetActorLocation().X - NewLoc.X) < 1000.0f
				&& FMath::Abs(Other->GetActorLocation().Y - NewLoc.Y) < 250.0f)
			{
				bClear = false;
				break;
			}
		}
		if (!bClear) continue;

		V->SetActorLocationAndRotation(NewLoc, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
		V->SetDesiredHeading(0.0f, NewLoc);
	}
}

bool AVDSHighwayArena::IsFeedingTraffic()
{
	const UVDSChallengeSubsystem* Challenge = GetWorld()->GetSubsystem<UVDSChallengeSubsystem>();
	if (!Challenge || Challenge->GetMode() != VDS::ChallengeMode::RushHour || !PlayerVehicle.IsValid())
	{
		bFeeding = false;
		FreshTrafficLeft = 0;
		return false;
	}
	// Once begun it holds until the vehicles are set out again: the loop would put traffic down beside a player far from the junction.
	if (!bFeeding && Challenge->GetRun().IsRunning() && (Challenge->GetRun().IsInvolved() || FMath::Abs(PlayerVehicle->GetActorLocation().Y) < HighwayHalfW))
	{
		bFeeding = true;
		FedAt = GetWorld()->GetTimeSeconds();
		FedCount = 0;
	}
	return bFeeding;
}

/** A car used again: no blood on it, and nobody in it hurt. */
static void ClearVDSBlood(AVDSDestructibleVehicle& Vehicle)
{
	if (UVDSInjurySubsystem* Injury = Vehicle.GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
	{
		TInlineComponentArray<UVDSDriverMeshComponent*> Drivers(&Vehicle);
		for (UVDSDriverMeshComponent* Driver : Drivers) Injury->ForgetDriver(Driver);
	}
}

void AVDSHighwayArena::FeedTraffic()
{
	UVDSChallengeSubsystem* Challenge = GetWorld()->GetSubsystem<UVDSChallengeSubsystem>();
	const double Now = GetWorld()->GetTimeSeconds();
	// In Rush Hour, none after time is up.
	if (!Challenge || (!bFlowing && (!Challenge->GetRun().IsRunning() || Challenge->GetRun().IsFinalSettle()))) return;

	FVector ViewLocation = PlayerVehicle->GetActorLocation();
	FRotator ViewRotation = PlayerVehicle->GetActorRotation();
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
	}
	const FVector ViewDirection = ViewRotation.Vector();

	TArray<AVDSDestructibleVehicle*> Traffic;
	std::vector<VDS::FeedVehicle> Vehicles;
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (!V || V == PlayerVehicle.Get()) continue;
		const FVector Location = V->GetActorLocation();
		VDS::FeedVehicle Entry;
		Entry.X = static_cast<float>(Location.X);
		Entry.Y = static_cast<float>(Location.Y);
		Entry.SpeedMps = static_cast<float>(V->ChassisBox->GetPhysicsLinearVelocity().Size()) * 0.01f;
		FFlowState* Flow = FindFlowState(V);
		const float CruiseMps = Flow ? Flow->WantedMps : V->TargetCruiseSpeedMps;
		// Traffic that changes lane slowly turns further.
		const bool bDriving = V->bAIControlled && !V->bYieldedToPhysics && CruiseMps > 0.1f
			&& V->GetDamagePercent() <= 0.0f && FMath::Abs(V->GetActorRotation().Yaw) <= (Flow ? 45.0f : 20.0f);
		// In Rush Hour one that is held up counts as standing in the way, not as on its way.
		Entry.bCruising = bDriving && Entry.SpeedMps > FMath::Min(3.0f, 0.5f * CruiseMps);
		Entry.bQueued = bDriving && !Entry.bCruising && Flow;
		if (Entry.bCruising) Entry.SpeedMps = CruiseMps;
		Entry.bFixed = StagedVehicles.ContainsByPredicate([V](const FVDSStagedVehicleDef& Def) { return Def.bPlaced && Def.Actor.Get() == V; });
		if (const FFlowState* Any = bFlowing ? FlowStates.Find(V) : nullptr) Entry.bFixed |= !Any->bPlans && !V->bYieldedToPhysics; // a runaway
		FTransform Body;
		FVector Half;
		V->GetStrikeBox(Body, Half);
		// Near the camera, or with its middle or a corner within 60 degrees of where that looks.
		Entry.bInView = FVector::DistSquared(Location, ViewLocation) < FMath::Square(1200.0)
			|| FVector::DotProduct((Location - ViewLocation).GetSafeNormal(), ViewDirection) > 0.5;
		for (int32 Corner = 0; Corner < 8 && !Entry.bInView; ++Corner)
		{
			const FVector Point = Body.TransformPositionNoScale(FVector((Corner & 1) ? Half.X : -Half.X, (Corner & 2) ? Half.Y : -Half.Y, (Corner & 4) ? Half.Z : -Half.Z));
			Entry.bInView = FVector::DotProduct((Point - ViewLocation).GetSafeNormal(), ViewDirection) > 0.5;
		}
		if (Flow)
		{
			// A glance away is not enough to have them go.
			if (Entry.bInView) Flow->SeenAt = Now;
			Entry.bInView = Now - Flow->SeenAt < VDS::FeedLookAwaySec;
			Entry.StandingSec = Flow->StandingSec;
		}
		const double Yaw = FMath::DegreesToRadians(Body.Rotator().Yaw);
		Entry.HalfAcrossCm = static_cast<float>(FMath::Abs(FMath::Sin(Yaw)) * Half.X + FMath::Abs(FMath::Cos(Yaw)) * Half.Y);
		Traffic.Add(V);
		Vehicles.push_back(Entry);
	}
	// After the vehicles, so that the step's index fits Traffic.
	for (const AVDSCrashProp* Prop : SpawnedProps)
	{
		if (!IsValid(Prop)) continue; // drums that have gone off
		VDS::FeedVehicle Entry;
		Entry.X = static_cast<float>(Prop->GetActorLocation().X);
		Entry.Y = static_cast<float>(Prop->GetActorLocation().Y);
		Entry.HalfAcrossCm = 250.0f;
		Entry.bFixed = true;
		Vehicles.push_back(Entry);
	}

	TArray<const FVDSStagedVehicleDef*> Kinds;
	for (const FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		if (!Def.bIsPlayer && !Def.bPlaced && Def.SpeedFactor > 0.0f) Kinds.Add(&Def);
	}
	if (Kinds.Num() == 0) return;

	int MaxVehicles = Kinds.Num() + VDS::FeedExtraVehicles;
	VDS::FeedRules Rules;
	if (bFlowing)
	{
		int32 Level = CVarVDSHighwayTrafficLevel.GetValueOnGameThread();
		if (Level < 0)
		{
			static const IConsoleVariable* ViewDistance = IConsoleManager::Get().FindConsoleVariable(TEXT("sg.ViewDistanceQuality"));
			Level = ViewDistance ? ViewDistance->GetInt() : 2;
		}
		Rules = VDS::GetHighwayFeedRules(Kinds.Num(), MaxVehicles, Level);
	}
	else if (bFreshWaits)
	{
		bFreshWaits = FMath::Abs(PlayerVehicle->GetActorLocation().Y) > HighwayHalfW;
		if (bFreshWaits) Rules = VDS::GetFreshFeedRules();
	}
	VDS::FeedStep Step;
	if (FreshTrafficLeft > 0)
	{
		std::vector<VDS::FeedSpot> Spots;
		for (const FVDSStagedVehicleDef* Def : Kinds) Spots.push_back({ static_cast<float>(Def->Location.X), static_cast<float>(Def->Location.Y) });
		Step = VDS::PlanFreshTraffic(Vehicles, Spots, ActivePreset == EVDSCrashPreset::SlipRoadMerge ? MergeX : SideRoadCentreX, StagedTrafficSpeedMps, MaxVehicles);
		FreshTrafficLeft = Step.What == VDS::FeedStep::Kind::None ? 0 : FreshTrafficLeft - 1;
	}
	if (Step.What == VDS::FeedStep::Kind::None) Step = VDS::PlanTrafficFeed(Vehicles, static_cast<float>(PlayerVehicle->GetActorLocation().X),
		static_cast<float>(PlayerVehicle->ChassisBox->GetPhysicsLinearVelocity().X) * 0.01f, StagedTrafficSpeedMps,
		MaxVehicles, FedCount, static_cast<float>(ViewLocation.X), Now - FedAt >= (bFlowing ? VDS::HighwayFeedIntervalSec : VDS::FeedIntervalSec), Rules);
	if (Step.What == VDS::FeedStep::Kind::None) return;

	if (Step.What == VDS::FeedStep::Kind::Clear || Step.What == VDS::FeedStep::Kind::Replace)
	{
		AVDSDestructibleVehicle* Old = Traffic[Step.Index];
		SpawnedVehicles.Remove(Old);
		StoppedAtEnd.Remove(Old);
		FlowStates.Remove(Old);
		Old->Destroy();
		++DestroyedSinceCollect; // the next rebuild collects, not the run
		ActiveVehicleCount = SpawnedVehicles.Num();
		if (Step.What == VDS::FeedStep::Kind::Clear) return;
	}

	if (Step.What == VDS::FeedStep::Kind::Pace)
	{
		SetCruiseSpeed(Traffic[Step.Index], Step.SpeedMps);
	}
	else if (Step.What == VDS::FeedStep::Kind::Move)
	{
		AVDSDestructibleVehicle* V = Traffic[Step.Index];
		const FVector Location(Step.X, Step.LaneY, V->GetActorLocation().Z);
		V->LaneCenterYCm = Step.LaneY;
		V->TargetCruiseSpeedMps = Step.SpeedMps;
		V->SetActorLocationAndRotation(Location, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
		V->SetDesiredHeading(0.0f, Location);
		V->ChassisBox->SetPhysicsLinearVelocity(FVector(V->TargetCruiseSpeedMps * 100.0f, 0.0f, 0.0f));
		StoppedAtEnd.Remove(V);
		if (bFlowing) AddFlowState(V, Step.SpeedMps);
		ClearVDSBlood(*V);
		Challenge->ForgetVehicle(V->GetUniqueID()); // as new to the player as one just made
	}
	else
	{
		FVDSStagedVehicleDef Def = *Kinds[FedCount % Kinds.Num()];
		Def.YawDeg = 0.0f;
		AVDSDestructibleVehicle* V = SpawnStagedVehicle(Def, FVector(Step.X, Step.LaneY, 0.0), false, SpawnedVehicles.Num() + FedCount);
		if (!V) return;
		// The engine uses ids again, so this may have a wreck's.
		Challenge->ForgetVehicle(V->GetUniqueID());
		if (UVDSScoringSubsystem* Scoring = GetWorld()->GetSubsystem<UVDSScoringSubsystem>()) Scoring->ForgetVehicle(V->GetUniqueID());
		V->TargetCruiseSpeedMps = Step.SpeedMps;
		V->ChassisBox->SetPhysicsLinearVelocity(FVector(Step.SpeedMps * 100.0f, 0.0f, 0.0f));
		if (bFlowing) AddFlowState(V, Step.SpeedMps);
		ActiveVehicleCount = SpawnedVehicles.Num();
	}
	UpdateVehicleHeadlights();
	FedAt = Now;
	++FedCount;
	if (IsTestRun())
	{
		UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] %s traffic %d at %.1f s: kind %d, %.0f m from the player, %.1f m/s, %d vehicles"),
			bFlowing ? TEXT("Motorway") : TEXT("Rush Hour"), FedCount, bFlowing ? Now : Challenge->GetRun().GetElapsed(), static_cast<int32>(Step.What), (Step.X - PlayerVehicle->GetActorLocation().X) / 100.0, Step.SpeedMps, SpawnedVehicles.Num());
	}
}

void AVDSHighwayArena::SendFreshTraffic()
{
	const int32 Before = FreshTrafficLeft;
	if (Before > 0 && !bIsStagingFrozen && IsFeedingTraffic()) FeedTraffic();
	// Not asked again when it did nothing, as once time is up.
	if (FreshTrafficLeft < Before && FreshTrafficLeft > 0)
	{
		GetWorldTimerManager().SetTimerForNextTick(this, &AVDSHighwayArena::SendFreshTraffic);
	}
	else
	{
		FreshTrafficLeft = 0;
	}
}

bool AVDSHighwayArena::WantsFlowingTraffic(EVDSCrashPreset Preset) const
{
	const UVDSChallengeSubsystem* Challenge = GetWorld()->GetSubsystem<UVDSChallengeSubsystem>();
	return CVarVDSHighwayTraffic.GetValueOnGameThread() > (IsTestRun() ? 1 : 0)
		&& Challenge && Challenge->GetMode() == VDS::ChallengeMode::FreePlay && VDS::IsOpenHighway(LayoutOf(Preset));
}

bool AVDSHighwayArena::IsTrafficFlowing()
{
	const bool bFlow = !bTrafficHeld && PlayerVehicle.IsValid() && WantsFlowingTraffic(ActivePreset);
	if (bFlow == bFlowing) return bFlow;
	bFlowing = bFlow;
	if (bFlow)
	{
		FedAt = GetWorld()->GetTimeSeconds();
		FedCount = 0;
		for (const auto& Stopped : StoppedAtEnd)
		{
			if (!Stopped.Key.IsValid()) continue;
			Stopped.Key->TargetCruiseSpeedMps = Stopped.Value;
			Stopped.Key->ChassisBox->WakeAllRigidBodies();
		}
		StoppedAtEnd.Reset();
		return true;
	}
	// Back to driving without looking.
	for (const auto& Flow : FlowStates)
	{
		AVDSDestructibleVehicle* V = Flow.Key.Get();
		if (!V || V->bYieldedToPhysics || bTrafficHeld || !Flow.Value.bPlans) continue;
		V->TargetCruiseSpeedMps = Flow.Value.WantedMps;
		V->SetDesiredHeading(0.0f, FVector(V->GetActorLocation().X, V->LaneCenterYCm, 0.0));
		V->ChassisBox->WakeAllRigidBodies();
	}
	// Runaways are remembered, in case it is switched on again.
	for (auto Flow = FlowStates.CreateIterator(); Flow; ++Flow)
	{
		if (Flow.Value().bPlans) Flow.RemoveCurrent();
	}
	return false;
}

AVDSHighwayArena::FFlowState& AVDSHighwayArena::AddFlowState(AVDSDestructibleVehicle* Vehicle, float WantedMps)
{
	FFlowState State;
	State.WantedMps = WantedMps;
	State.bLate = FMath::Frac(0.618034 * ++FlowDrivers) < CVarVDSLateDrivers.GetValueOnGameThread();
	State.bPlans = FMath::Abs(Vehicle->GetActorRotation().Yaw) <= 35.0 && FMath::Abs(Vehicle->GetActorLocation().Y) <= HighwayHalfW;
	State.SeenAt = GetWorld()->GetTimeSeconds();
	return FlowStates.Add(Vehicle, State);
}

AVDSHighwayArena::FFlowState* AVDSHighwayArena::FindFlowState(AVDSDestructibleVehicle* Vehicle)
{
	FFlowState* Flow = bFlowing ? FlowStates.Find(Vehicle) : nullptr;
	return Flow && Flow->bPlans ? Flow : nullptr;
}

void AVDSHighwayArena::SetCruiseSpeed(AVDSDestructibleVehicle* Vehicle, float CruiseMps)
{
	if (FFlowState* Flow = FindFlowState(Vehicle)) Flow->WantedMps = CruiseMps;
	else if (float* Stopped = StoppedAtEnd.Find(Vehicle)) *Stopped = CruiseMps;
	else Vehicle->TargetCruiseSpeedMps = CruiseMps;
}

void AVDSHighwayArena::FlowTraffic()
{
	TArray<AVDSDestructibleVehicle*> Traffic;
	std::vector<VDS::FlowVehicle> Vehicles;
	int32 Driving = 0;
	int32 Standing = 0;
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (!V) continue;
		const FVector Location = V->GetActorLocation();
		if (Location.Z > 400.0) continue; // in the air, so it can be driven under
		VDS::FlowVehicle Entry;
		FTransform Body;
		FVector Half;
		V->GetStrikeBox(Body, Half);
		const double BodyYaw = FMath::DegreesToRadians(Body.Rotator().Yaw);
		const double Sin = FMath::Abs(FMath::Sin(BodyYaw));
		const double Cos = FMath::Abs(FMath::Cos(BodyYaw));
		Entry.HalfAlongCm = static_cast<float>(Cos * Half.X + Sin * Half.Y);
		Entry.HalfAcrossCm = static_cast<float>(Sin * Half.X + Cos * Half.Y);
		Entry.X = static_cast<float>(Location.X);
		Entry.Y = static_cast<float>(Location.Y);
		Entry.SpeedMps = static_cast<float>(V->ChassisBox->GetPhysicsLinearVelocity().X) * 0.01f;
		if (!V->bAIControlled)
		{
			Entry.bObstacle = V->GetDamagePercent() > 0.0f && FMath::Abs(Entry.SpeedMps) < VDS::FlowStandingMps;
			Entry.bPlayer = !Entry.bObstacle;
		}
		else
		{
			FFlowState* Flow = FlowStates.Find(V);
			if (!Flow && !V->bYieldedToPhysics) Flow = &AddFlowState(V, V->TargetCruiseSpeedMps);
			if (Flow && Flow->bPlans && !V->bYieldedToPhysics)
			{
				Entry.bDrives = Flow->WantedMps > 0.1f && FMath::Abs(V->GetActorRotation().Yaw) <= 60.0f;
				Entry.WantedMps = Flow->WantedMps;
				Entry.YawDeg = static_cast<float>(V->GetActorRotation().Yaw);
				Entry.LaneY = V->LaneCenterYCm;
				Entry.SinceChangeSec = Flow->SinceChangeSec;
				Entry.bLate = Flow->bLate;
				if (Entry.bDrives)
				{
					Entry.SpeedMps = FMath::Max(Entry.SpeedMps, 0.0f);
					Entry.HalfAlongCm = static_cast<float>(Half.X);
					Entry.HalfAcrossCm = static_cast<float>(Half.Y);
				}
				else V->TargetCruiseSpeedMps = 0.0f; // parked, or turned across the road
			}
			Entry.bObstacle = !Entry.bDrives && FMath::Abs(Entry.SpeedMps) < VDS::FlowStandingMps;
			Driving += Entry.bDrives ? 1 : 0;
			Standing += Entry.bDrives && Entry.SpeedMps < VDS::FlowStandingMps ? 1 : 0;
		}
		Traffic.Add(V);
		Vehicles.push_back(Entry);
	}
	for (const AVDSCrashProp* Prop : SpawnedProps)
	{
		if (!IsValid(Prop) || (Prop->bIsBreakablePole && !Prop->bPoleSnapped)) continue; // a standing pole is beside the road
		const VDS::Size2 Half = VDS::GetPropHalfSize(static_cast<VDS::LayoutPropType>(Prop->PropType));
		const double Yaw = FMath::DegreesToRadians(Prop->GetActorRotation().Yaw);
		const double Sin = FMath::Abs(FMath::Sin(Yaw));
		const double Cos = FMath::Abs(FMath::Cos(Yaw));
		VDS::FlowVehicle Entry;
		Entry.X = static_cast<float>(Prop->GetActorLocation().X);
		Entry.Y = static_cast<float>(Prop->GetActorLocation().Y);
		Entry.HalfAlongCm = static_cast<float>(Cos * Half.X + Sin * Half.Y);
		Entry.HalfAcrossCm = static_cast<float>(Sin * Half.X + Cos * Half.Y);
		Entry.bObstacle = true;
		Entry.bProp = !Prop->bIsBreakablePole;
		if (Prop->bIsBreakablePole)
		{
			const FBoxSphereBounds Fallen = Prop->CollisionBox->Bounds;
			Entry.X = static_cast<float>(Fallen.Origin.X);
			Entry.Y = static_cast<float>(Fallen.Origin.Y);
			Entry.HalfAlongCm = static_cast<float>(Fallen.BoxExtent.X);
			Entry.HalfAcrossCm = static_cast<float>(Fallen.BoxExtent.Y);
		}
		Vehicles.push_back(Entry);
	}

	const std::vector<VDS::FlowOrder> Orders = VDS::PlanTrafficFlow(Vehicles, ActiveRoadFriction);
	for (int32 i = 0; i < Traffic.Num(); ++i)
	{
		if (!Vehicles[i].bDrives) continue;
		AVDSDestructibleVehicle* V = Traffic[i];
		const VDS::FlowOrder& Order = Orders[i];
		FFlowState& Flow = FlowStates[V];
		Flow.SinceChangeSec = Order.bChangesLane ? 0.0f : Flow.SinceChangeSec + VDS::FlowStepSec;
		Flow.StandingSec = Vehicles[i].SpeedMps < VDS::FlowStandingMps ? Flow.StandingSec + VDS::FlowStepSec : 0.0f;
		V->LaneCenterYCm = Order.LaneY;
		V->SetDesiredHeading(Order.HeadingDeg, V->GetActorLocation());
		// One that waits is let go to sleep, so it has to be woken.
		if (V->TargetCruiseSpeedMps <= 0.1f && Order.TargetMps > 0.1f) V->ChassisBox->WakeAllRigidBodies();
		V->TargetCruiseSpeedMps = Order.TargetMps;
	}

	// About every five seconds.
	static constexpr int32 TicksPerReport = 20;
	if (IsTestRun() && ++FlowTicks % TicksPerReport == 0)
	{
		UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] Motorway traffic: %d driving, %d of them standing, %d vehicles"), Driving, Standing, SpawnedVehicles.Num());
		// What stands near the player, and why it might.
		const FVector From = PlayerVehicle.IsValid() ? PlayerVehicle->GetActorLocation() : FVector::ZeroVector;
		for (int32 i = 0; i < static_cast<int32>(Vehicles.size()); ++i)
		{
			const VDS::FlowVehicle& Each = Vehicles[i];
			if (Each.bPlayer || FMath::Abs(Each.X - From.X) > 4000.0 || Each.SpeedMps >= VDS::FlowStandingMps) continue;
			UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena]   near, standing: %s %d, %.0f m ahead, across %.0f, lane %.0f, half length %.0f, for %.0f s, wants %.1f m/s, damage %.0f%%"),
				Each.bProp ? TEXT("object") : Each.bDrives ? TEXT("traffic") : TEXT("wreck"), i < Traffic.Num() ? static_cast<int32>(Traffic[i]->VehicleCategory) : -1,
				(Each.X - From.X) / 100.0, Each.Y, Each.LaneY, Each.HalfAlongCm, Each.bDrives ? FlowStates[Traffic[i]].StandingSec : 0.0f, Each.WantedMps,
				i < Traffic.Num() ? Traffic[i]->GetDamagePercent() : 0.0f);
		}
	}
}

void AVDSHighwayArena::BuildHighwayGeometry()
{
	// Only the original stretch holds anything that differs between layouts.
	for (int32 i = 0; i < VDS::Road::StretchCount; ++i)
	{
		if (!bRoadBuilt || i == VDS::Road::CentreStretch)
		{
			BuildRoadStretch(i);
		}
		if (!bRoadBuilt) BuildHills(i);
	}
	bRoadBuilt = true;
	BuildContraflow();

	if (UVDSCrashFXSubsystem* FX = GetWorld() ? GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr)
	{
		// The footway drawn behind the near barrier has a gap of its own, as a slip road crosses it at an angle.
		float FootMin = 0.0f, FootMax = 0.0f;
		GetNearSideGap(RoadLayoutPreset, HighwayHalfW + 90.0f, HighwayHalfW + 420.0f, FootMin, FootMax);
		FX->SetFootwayGap(FootMin, FootMax);
	}

	// Barrier collision matches what is drawn, gap included.
	auto PlaceNearBarrier = [](UBoxComponent* Box, float X0, float X1)
	{
		Box->SetBoxExtent(FVector((X1 - X0) * 0.5f, VDS::Road::BarrierHalfW, 80.0f));
		FVector Location = Box->GetRelativeLocation();
		Location.X = (X0 + X1) * 0.5f - CentreStretchX;
		Box->SetRelativeLocation(Location);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	};
	float GapMin = 0.0f, GapMax = 0.0f;
	if (GetNearSideGap(RoadLayoutPreset, HighwayHalfW, HighwayHalfW + 90.0f, GapMin, GapMax))
	{
		PlaceNearBarrier(LeftBarrierCollision, VDS::Road::MinX, GapMin);
		PlaceNearBarrier(LeftBarrierBeyondGapCollision, GapMax, VDS::Road::MaxX);
	}
	else
	{
		PlaceNearBarrier(LeftBarrierCollision, VDS::Road::MinX, VDS::Road::MaxX);
		LeftBarrierBeyondGapCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void AVDSHighwayArena::BuildContraflow()
{
	FRoadMeshBuilder Mesh;
	float DividerY = 0.0f;
	const bool bContraflow = VDS::GetContraflowDivider(LayoutOf(RoadLayoutPreset), DividerY);
	if (bContraflow)
	{
		// Painted over the lane dashes between the two directions.
		Mesh.AddRun(2, VDS::Road::MinX, VDS::Road::MaxX, DividerY, 1.2f, 13.0f, 0.7f, FLinearColor(0.92f, 0.72f, 0.12f));
		// The works barrier: red and white blocks across the far carriageway.
		for (int32 i = 0; i < 10; ++i)
		{
			const FLinearColor Col = (i % 2 == 0) ? FLinearColor(0.75f, 0.06f, 0.04f) : FLinearColor(0.9f, 0.9f, 0.9f);
			Mesh.AddBox(2, FVector(VDS::Road::WorksBarrierX, VDS::Road::FarMinY + 100.0f + i * 200.0f, 55.0f),
				FVector(VDS::Road::WorksBarrierHalfLength, 100.0f, 55.0f), Col);
		}
	}
	Mesh.Apply(ContraflowMesh, this, AsphaltMID);
	WorksBarrierCollision->SetCollisionEnabled(bContraflow ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
}

void AVDSHighwayArena::BuildRoadStretch(int32 Stretch)
{
	FRoadMeshBuilder Mesh;

	const float X0 = StretchStartX(Stretch);
	const float X1 = X0 + VDS::Road::StretchLength;
	const float HalfW = HighwayHalfW;
	const bool bCentre = Stretch == VDS::Road::CentreStretch;
	const EVDSCrashPreset Layout = RoadLayoutPreset;

	// A painted line between two points on the road.
	auto AddLine = [&](const FVector2D& From, const FVector2D& To, float HalfWidth, const FLinearColor& Col)
	{
		const FVector2D Dir = (To - From).GetSafeNormal();
		const FVector2D Side = FVector2D(-Dir.Y, Dir.X) * HalfWidth;
		Mesh.AddSlab(2, FVector(From.X - Side.X, From.Y - Side.Y, 1.7f), FVector(To.X - Side.X, To.Y - Side.Y, 1.7f),
			FVector(To.X + Side.X, To.Y + Side.Y, 1.7f), FVector(From.X + Side.X, From.Y + Side.Y, 1.7f), 0.3f, Col);
	};

	// A run along this stretch at a world Y.
	auto AddRun = [&](int32 SecIdx, float Y, float Z, float HalfY, float HalfZ, const FLinearColor& Col, float UVScale = 0.004f)
	{
		Mesh.AddRun(SecIdx, X0, X1, Y, Z, HalfY, HalfZ, Col, UVScale);
	};
	// The same on the near side, broken where the side or slip road passes through.
	auto AddNearRun = [&](int32 SecIdx, float CentreY, float Z, float HalfY, float HalfZ, const FLinearColor& Col, float UVScale = 0.004f)
	{
		float GapMin = 0.0f, GapMax = 0.0f;
		if (bCentre && GetNearSideGap(Layout, CentreY - HalfY, CentreY + HalfY, GapMin, GapMax))
		{
			Mesh.AddRun(SecIdx, X0, GapMin, -CentreY, Z, HalfY, HalfZ, Col, UVScale);
			Mesh.AddRun(SecIdx, GapMax, X1, -CentreY, Z, HalfY, HalfZ, Col, UVScale);
		}
		else
		{
			AddRun(SecIdx, -CentreY, Z, HalfY, HalfZ, Col, UVScale);
		}
	};

	// Section 0: Open grass, past both ends, with embankments closing in both sides of the motorway.
	const FLinearColor GrassCol(0.22f, 0.25f, 0.22f);
	const float GrassX0 = X0 - (Stretch == 0 ? 24000.0f : 0.0f);
	const float GrassX1 = X1 + (Stretch == VDS::Road::StretchCount - 1 ? 24000.0f : 0.0f);
	Mesh.AddRun(0, GrassX0, GrassX1, 0.0f, -10.0f, 32000.0f, 6.0f, GrassCol, 0.0012f);
	for (float Side = -1.0f; Side <= 1.0f; Side += 2.0f)
	{
		const float TopIn = Side * VDS::EmbankmentTopMinY;
		const float TopOut = Side * VDS::EmbankmentTopMaxY;
		const float TopZ = VDS::EmbankmentTopZ;
		Mesh.AddSlab(0, FVector(X0, Side * EmbankmentToeY, 0.0f), FVector(X1, Side * EmbankmentToeY, 0.0f),
			FVector(X1, TopIn, TopZ), FVector(X0, TopIn, TopZ), -10.0f, GrassCol, 0.0012f);
		Mesh.AddSlab(0, FVector(X0, TopIn, TopZ), FVector(X1, TopIn, TopZ),
			FVector(X1, TopOut, TopZ), FVector(X0, TopOut, TopZ), -10.0f, GrassCol, 0.0012f);
	}

	// Section 1: Asphalt motorway surface (top at Z=0), both carriageways.
	const FLinearColor AsphaltCol(0.08f, 0.085f, 0.095f);
	AddRun(1, 0.0f, -2.0f, HalfW, 2.0f, AsphaltCol, 0.0025f);
	AddRun(1, VDS::Road::FarCentreY, -2.0f, HalfW, 2.0f, AsphaltCol, 0.0025f);

	// Section 2: Yellow hard-shoulder lines + white dashed lane dividers (vertex-coloured PBR).
	const bool bUK = bUKBuilt;
	const FLinearColor DashCol = bUK ? VDSUKMotorway::PaintWhite : FLinearColor(0.92f, 0.92f, 0.94f);
	const FLinearColor ShoulderCol = bUK ? DashCol : FLinearColor(0.92f, 0.72f, 0.12f);
	const float EdgeHalf = bUK ? VDS::UK::EdgeLineHalfWidth : 13.0f;
	auto AddEdgeLine = [&](float From, float To, float Y, const FLinearColor& Col)
	{
		if (bUK) Mesh.AddMark(From, To, Y, 1.7f, EdgeHalf, Col);
		else Mesh.AddRun(2, From, To, Y, 1.0f, EdgeHalf, 0.7f, Col);
	};
	for (const float Y : { 725.0f, VDS::Road::FarCentreY - 725.0f, VDS::Road::FarCentreY + 725.0f })
	{
		AddEdgeLine(X0, X1, Y, ShoulderCol);
	}
	{
		// The near-side line becomes a broken one across the mouth of a joining road.
		float GapMin = 0.0f, GapMax = 0.0f;
		if (bCentre && GetNearSideGap(Layout, HalfW, HalfW, GapMin, GapMax))
		{
			const float BrokenMax = (Layout == EVDSCrashPreset::SlipRoadMerge) ? GapMax + 2600.0f : GapMax;
			AddEdgeLine(X0, GapMin, -725.0f, ShoulderCol);
			AddEdgeLine(BrokenMax, X1, -725.0f, ShoulderCol);
			for (float X = GapMin; X < BrokenMax - 100.0f; X += 300.0f)
			{
				AddEdgeLine(X, X + 150.0f, -725.0f, DashCol);
			}
		}
		else
		{
			AddEdgeLine(X0, X1, -725.0f, ShoulderCol);
		}
	}
	for (float X = X0 + 400.0f; !bUK && X < X1 - 400.0f; X += 1200.0f)
	{
		for (const float CentreY : { 0.0f, VDS::Road::FarCentreY })
		{
			for (const float Y : { -360.0f, 0.0f, 360.0f })
			{
				Mesh.AddBox(2, FVector(X, CentreY + Y, 1.0f), FVector(280.0f, 10.0f, 0.7f), DashCol);
			}
		}
	}

	if (bCentre && Layout == EVDSCrashPreset::JunctionTBone)
	{
		const float SideX0 = SideRoadCentreX - SideRoadHalfW;
		const float SideX1 = SideRoadCentreX + SideRoadHalfW;
		Mesh.AddSlab(1, FVector(SideX0, SideRoadEndY, 0.0f), FVector(SideX1, SideRoadEndY, 0.0f),
			FVector(SideX1, -HalfW, 0.0f), FVector(SideX0, -HalfW, 0.0f), -4.0f, AsphaltCol, 0.0025f);
		for (float X : { SideX0 + 25.0f, SideX1 - 25.0f })
		{
			AddLine(FVector2D(X, SideRoadEndY), FVector2D(X, -HalfW), 8.0f, DashCol);
		}
		for (float Y = SideRoadEndY; Y < -HalfW - 500.0f; Y += 500.0f)
		{
			AddLine(FVector2D(SideRoadCentreX, Y), FVector2D(SideRoadCentreX, Y + 250.0f), 8.0f, DashCol);
		}
		// Double broken give-way line across the approach lane, and a triangle before it.
		for (float Y : { -HalfW - 25.0f, -HalfW - 75.0f })
		{
			for (float X = SideRoadCentreX; X < SideX1 - 60.0f; X += 110.0f)
			{
				AddLine(FVector2D(X, Y), FVector2D(X + 70.0f, Y), 12.0f, DashCol);
			}
		}
		const FVector2D Apex(TBoneHeroX, -HalfW - 650.0f);
		const FVector2D BaseL(TBoneHeroX - 90.0f, -HalfW - 250.0f);
		const FVector2D BaseR(TBoneHeroX + 90.0f, -HalfW - 250.0f);
		AddLine(Apex, BaseL, 10.0f, DashCol);
		AddLine(Apex, BaseR, 10.0f, DashCol);
		AddLine(BaseL, BaseR, 10.0f, DashCol);
	}
	else if (bCentre && Layout == EVDSCrashPreset::SlipRoadMerge)
	{
		const float Angle = FMath::DegreesToRadians(SlipYawDeg);
		const float HalfAlongX = SlipHalfW / FMath::Sin(Angle);
		const float EndX = MergeX - (-HalfW - SideRoadEndY) / FMath::Tan(Angle);
		Mesh.AddSlab(1, FVector(EndX - HalfAlongX, SideRoadEndY, 0.0f), FVector(EndX + HalfAlongX, SideRoadEndY, 0.0f),
			FVector(MergeX + HalfAlongX, -HalfW, 0.0f), FVector(MergeX - HalfAlongX, -HalfW, 0.0f), -4.0f, AsphaltCol, 0.0025f);
		const float Inset = HalfAlongX - 90.0f;
		AddLine(FVector2D(EndX - Inset, SideRoadEndY), FVector2D(MergeX - Inset, -HalfW), 10.0f, DashCol);
		AddLine(FVector2D(EndX + Inset, SideRoadEndY), FVector2D(MergeX + Inset, -HalfW), 10.0f, DashCol);
		// Merge taper: the outer edge runs across the hard shoulder into the nearside lane.
		AddLine(FVector2D(MergeX + Inset, -HalfW), FVector2D(MergeX + HalfAlongX + MergeTaperCm, -725.0f), 10.0f, DashCol);
	}

	TFunction<bool(float, float, float&, float&)> NearGap = [&](float InnerY, float OuterY, float& GapMin, float& GapMax)
	{
		return bCentre && GetNearSideGap(Layout, InnerY, OuterY, GapMin, GapMax);
	};
	if (bUK)
	{
		VDSUKMotorway::BuildStretch(Mesh, X0, X1, NearGap);
		// Both ends of the road are still closed.
		if (Stretch == 0 || Stretch == VDS::Road::StretchCount - 1)
		{
			const float EndX = Stretch == 0 ? X0 + VDS::Road::BarrierHalfW : X1 - VDS::Road::BarrierHalfW;
			for (const float Y : { 0.0f, VDS::Road::FarCentreY })
			{
				Mesh.AddBox(3, FVector(EndX, Y, 52.5f), FVector(VDS::Road::BarrierHalfW, HalfW, 52.5f), FLinearColor(0.46f, 0.48f, 0.51f));
			}
		}
		FRoadMeshBuilder UKPaint;
		Swap(UKPaint.Secs[2], Mesh.Secs[2]);
		Mesh.Apply(RoadStretches[Stretch], this, AsphaltMID);
		UKPaint.Apply(RoadPaint[Stretch], this, AsphaltMID);
		for (int32 Chunk = 0; Chunk < DetailsPerStretch; ++Chunk)
		{
			FRoadMeshBuilder Small;
			const float ChunkX0 = X0 + Chunk * VDS::Road::StretchLength / DetailsPerStretch;
			VDSUKMotorway::BuildDetails(Small, ChunkX0, ChunkX0 + VDS::Road::StretchLength / DetailsPerStretch, LayoutOf(Layout), NearGap);
			UProceduralMeshComponent* Detail = RoadDetails[Stretch * DetailsPerStretch + Chunk];
			Small.Apply(Detail, this, AsphaltMID);
			Detail->SetCullDistance(DetailCullCm);
		}
		MotorwayDressing->Build(Stretch, LayoutOf(Layout), X0, X1, NearGap);
		return;
	}
	MotorwayDressing->Clear(Stretch);

	// Section 3: Concrete barriers (1.05m tall): near side, central and outer, and across both ends.
	const FLinearColor ConcreteCol(0.46f, 0.48f, 0.51f);
	AddNearRun(3, HalfW + 45.0f, 52.5f, 45.0f, 52.5f, ConcreteCol);
	AddRun(3, VDS::Road::CentralBarrierY, 52.5f, 45.0f, 52.5f, ConcreteCol);
	AddRun(3, VDS::Road::OuterBarrierY, 52.5f, 45.0f, 52.5f, ConcreteCol);
	if (Stretch == 0 || Stretch == VDS::Road::StretchCount - 1)
	{
		const float EndX = Stretch == 0 ? X0 + VDS::Road::BarrierHalfW : X1 - VDS::Road::BarrierHalfW;
		for (const float Y : { 0.0f, VDS::Road::FarCentreY })
		{
			Mesh.AddBox(3, FVector(EndX, Y, 52.5f), FVector(VDS::Road::BarrierHalfW, HalfW, 52.5f), ConcreteCol);
		}
	}

	// Section 6: Narrow footways behind both outer barriers (top at Z = +16cm). Grass lies beyond them.
	const FLinearColor SidewalkCol(0.28f, 0.30f, 0.33f);
	AddNearRun(6, HalfW + 255.0f, 8.0f, 165.0f, 8.0f, SidewalkCol, 0.0035f);
	AddRun(6, FarHalfW + 255.0f, 8.0f, 165.0f, 8.0f, SidewalkCol, 0.0035f);

	// Pedestrian safety steel guardrails along the inner edge of both footways.
	const FLinearColor SteelCol(0.32f, 0.35f, 0.39f);
	AddNearRun(4, HalfW + 102.0f, 112.0f, 4.0f, 4.0f, SteelCol, 0.006f);
	AddRun(4, FarHalfW + 102.0f, 112.0f, 4.0f, 4.0f, SteelCol, 0.006f);

	// Footbridges spanning both carriageways (6.85m clear headroom).
	const FLinearColor WarmLampCol(1.0f, 0.86f, 0.62f);
	for (const float X : BridgeXs())
	{
		if (X < X0 || X >= X1) continue;
		// Twin concrete support piers outside both outer barriers
		Mesh.AddBox(3, FVector(X, -HalfW - 175.0f, 350.0f), FVector(85.0f, 60.0f, 350.0f), ConcreteCol, 0.003f);
		Mesh.AddBox(3, FVector(X, FarHalfW + 175.0f, 350.0f), FVector(85.0f, 60.0f, 350.0f), ConcreteCol, 0.003f);
		// Main overpass girder deck (top surface at Z = 720cm for overhead pedestrians)
		Mesh.AddBox(6, FVector(X, BridgeCentreY, 702.0f), FVector(210.0f, BridgeHalfY, 18.0f), SidewalkCol, 0.003f);
		// Concrete bridge parapets + upper steel pedestrian guardrails on both edges of the bridge
		for (const float Edge : { -196.0f, 196.0f })
		{
			Mesh.AddBox(3, FVector(X + Edge, BridgeCentreY, 756.0f), FVector(14.0f, BridgeHalfY, 36.0f), ConcreteCol, 0.004f);
			Mesh.AddBox(4, FVector(X + Edge, BridgeCentreY, 822.0f), FVector(5.0f, BridgeHalfY, 4.0f), SteelCol, 0.006f);
		}
		// Warm LED under-bridge illumination strips
		for (const float CentreY : { 0.0f, VDS::Road::FarCentreY })
		{
			Mesh.AddBox(7, FVector(X, CentreY, 681.0f), FVector(14.0f, HalfW - 120.0f, 3.0f), WarmLampCol, 0.01f);
		}
	}

	// Section 4: Steel overhead gantries. Section 5: Green motorway signs with white borders.
	const FLinearColor SignGreen(0.04f, 0.30f, 0.14f);
	const FLinearColor SignBorder(0.90f, 0.92f, 0.94f);
	for (const float X : GantryXs())
	{
		if (X < X0 || X >= X1) continue;
		Mesh.AddBox(4, FVector(X, -HalfW - 120.0f, 410.0f), FVector(45.0f, 45.0f, 410.0f), SteelCol, 0.004f);
		Mesh.AddBox(4, FVector(X, FarHalfW + 120.0f, 410.0f), FVector(45.0f, 45.0f, 410.0f), SteelCol, 0.004f);
		Mesh.AddBox(4, FVector(X, BridgeCentreY, 790.0f), FVector(40.0f, (FarHalfW + HalfW) * 0.5f + 165.0f, 35.0f), SteelCol, 0.004f);

		// Signs and luminaire strips over each carriageway, facing its traffic.
		for (const float CentreY : { 0.0f, VDS::Road::FarCentreY })
		{
			const float Face = CentreY == 0.0f ? -1.0f : 1.0f;
			for (const float Y : { -280.0f, 280.0f })
			{
				Mesh.AddBox(5, FVector(X + Face * 52.0f, CentreY + Y, 720.0f), FVector(10.0f, 232.0f, 105.0f), SignBorder);
				Mesh.AddBox(5, FVector(X + Face * 57.0f, CentreY + Y, 720.0f), FVector(10.0f, 218.0f, 92.0f), SignGreen);
			}
			for (const float Y : { -420.0f, 420.0f })
			{
				Mesh.AddBox(7, FVector(X, CentreY + Y, 752.0f), FVector(16.0f, 85.0f, 4.0f), WarmLampCol, 0.01f);
			}
		}
	}
	FRoadMeshBuilder Paint;
	Swap(Paint.Secs[2], Mesh.Secs[2]);
	Mesh.Apply(RoadStretches[Stretch], this, AsphaltMID);
	Paint.Apply(RoadPaint[Stretch], this, AsphaltMID);

	// Small parts: footway seams, railing posts and marker posts.
	const FLinearColor KerbStripCol(0.05f, 0.05f, 0.05f);
	auto InNearGap = [&](float X, float InnerY, float OuterY)
	{
		float GapMin = 0.0f, GapMax = 0.0f;
		return bCentre && GetNearSideGap(Layout, InnerY, OuterY, GapMin, GapMax) && X > GapMin - 20.0f && X < GapMax + 20.0f;
	};
	const float ChunkLength = VDS::Road::StretchLength / DetailsPerStretch;
	for (int32 Chunk = 0; Chunk < DetailsPerStretch; ++Chunk)
	{
		FRoadMeshBuilder Small;
		const float ChunkX0 = X0 + Chunk * ChunkLength;
		const float ChunkX1 = ChunkX0 + ChunkLength;

		// Concrete expansion seams along both footways for grounded scale.
		for (const float X : RoadPositions(VDS::Road::CentreMinX + 100.0f, 450.0f, ChunkX0, ChunkX1 - 1.0f))
		{
			if (!InNearGap(X, HalfW + 90.0f, HalfW + 420.0f))
			{
				Small.AddBox(2, FVector(X, -HalfW - 255.0f, 16.4f), FVector(6.0f, 165.0f, 0.5f), KerbStripCol, 0.004f);
			}
			Small.AddBox(2, FVector(X, FarHalfW + 255.0f, 16.4f), FVector(6.0f, 165.0f, 0.5f), KerbStripCol, 0.004f);
		}
		for (const float X : RoadPositions(VDS::Road::CentreMinX + 400.0f, 600.0f, ChunkX0, ChunkX1 - 1.0f))
		{
			if (!InNearGap(X, HalfW + 98.0f, HalfW + 106.0f))
			{
				Small.AddBox(4, FVector(X, -HalfW - 102.0f, 64.0f), FVector(4.0f, 4.0f, 48.0f), SteelCol, 0.006f);
			}
			Small.AddBox(4, FVector(X, FarHalfW + 102.0f, 64.0f), FVector(4.0f, 4.0f, 48.0f), SteelCol, 0.006f);
		}
		for (const float X : RoadPositions(VDS::Road::CentreMinX + 5000.0f, VDS::Road::MarkerSpacing, ChunkX0, ChunkX1 - 1.0f))
		{
			for (const float Y : { -HalfW - 135.0f, FarHalfW + 135.0f })
			{
				if (Y < 0.0f && InNearGap(X, HalfW + 130.0f, HalfW + 140.0f)) continue;
				Small.AddBox(2, FVector(X, Y, 66.0f), FVector(6.0f, 6.0f, 50.0f), DashCol);
				Small.AddBox(2, FVector(X, Y, 104.0f), FVector(7.0f, 7.0f, 8.0f), ShoulderCol);
			}
		}

		// Out of the city, plain columns behind both outer barriers, each a post, an arm and a lamp.
		for (const float X : RoadPositions(VDS::Road::LampX, VDS::Road::LampSpacing, FMath::Max(ChunkX0, VDS::Road::MinX + 500.0f),
			FMath::Min(ChunkX1 - 1.0f, VDS::Road::MaxX - 500.0f)))
		{
			if (!VDS::HasMotorwayColumn(X)) continue;
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				const float Y = Side * ((Side < 0 ? HalfW : FarHalfW) + 175.0f);
				Small.AddBox(4, FVector(X, Y, VDS::ColumnLampZ * 0.5f), FVector(11.0f, 11.0f, VDS::ColumnLampZ * 0.5f), SteelCol, 0.006f);
				Small.AddBox(4, FVector(X, Y - Side * 120.0f, VDS::ColumnLampZ), FVector(7.0f, 120.0f, 6.0f), SteelCol, 0.006f);
				Small.AddBox(4, FVector(X, Y - Side * 265.0f, VDS::ColumnLampZ - 5.0f), FVector(22.5f, 40.0f, 8.0f), SteelCol, 0.006f);
			}
		}

		UProceduralMeshComponent* Detail = RoadDetails[Stretch * DetailsPerStretch + Chunk];
		Small.Apply(Detail, this, AsphaltMID);
		Detail->SetCullDistance(DetailCullCm);
	}
}

void AVDSHighwayArena::BuildHills(int32 Stretch)
{
	// Both sides in one section, so each stretch is one draw.
	const float X0 = StretchStartX(Stretch) - (Stretch == 0 ? VDS::HillPastEndCm : 0.0f);
	const float X1 = StretchStartX(Stretch) + VDS::Road::StretchLength
		+ (Stretch == VDS::Road::StretchCount - 1 ? VDS::HillPastEndCm : 0.0f);
	const int32 Columns = FMath::RoundToInt32((X1 - X0) / VDS::HillCellCm);
	const int32 Rows = FMath::RoundToInt32((VDS::HillOuterY - VDS::HillInnerY) / VDS::HillCellCm);
	const FLinearColor GrassCol(0.22f, 0.25f, 0.22f);
	// Hills are seen from far off, where the verge's texture repeats as a grid: it is laid four times as large, and turned.
	constexpr float UVScale = 0.0003f;
	const FVector AlongU = FVector(1.0f, 0.0f, 0.0f).RotateAngleAxis(37.0f, FVector::UpVector);
	const FVector AlongV = FVector(0.0f, 1.0f, 0.0f).RotateAngleAxis(37.0f, FVector::UpVector);
	constexpr float Probe = 200.0f;

	FRoadMeshBuilder::FSection Section;
	for (const float FirstY : { -VDS::HillOuterY, VDS::HillInnerY })
	{
		const int32 Base = Section.Verts.Num();
		for (int32 Row = 0; Row <= Rows; ++Row)
		{
			for (int32 Column = 0; Column <= Columns; ++Column)
			{
				const float X = X0 + Column * VDS::HillCellCm;
				const float Y = FirstY + Row * VDS::HillCellCm;
				const FVector Local(X - CentreStretchX, Y, VDS::HillHeightCm(X, Y));
				Section.Verts.Add(Local);
				Section.Normals.Add(FVector(VDS::HillHeightCm(X - Probe, Y) - VDS::HillHeightCm(X + Probe, Y),
					VDS::HillHeightCm(X, Y - Probe) - VDS::HillHeightCm(X, Y + Probe), 2.0f * Probe).GetSafeNormal());
				const FVector Flat(Local.X, Local.Y, 0.0f);
				Section.UVs.Add(FVector2D(FVector::DotProduct(Flat, AlongU) * UVScale, FVector::DotProduct(Flat, AlongV) * UVScale));
				Section.Colors.Add(GrassCol);
				Section.Tangents.Add(FProcMeshTangent(AlongU, false));
			}
		}
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			for (int32 Column = 0; Column < Columns; ++Column)
			{
				const int32 A = Base + Row * (Columns + 1) + Column;
				const int32 B = A + 1;
				const int32 D = A + Columns + 1;
				const int32 C = D + 1;
				// The same winding and diagonal as VDS::HillSurfaceCm expects.
				Section.Tris.Append({ A, C, B, A, D, C });
			}
		}
	}

	UProceduralMeshComponent* Mesh = Hills[Stretch];
	Mesh->ClearAllMeshSections();
	Mesh->CreateMeshSection_LinearColor(0, Section.Verts, Section.Tris, Section.Normals, Section.UVs, Section.Colors, Section.Tangents, false);
	UMaterialInterface* Grass = VDSUKMotorway::FindMaterial(0);
	if (!Grass) Grass = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_Grass.M_VDS_Grass"));
	if (!Grass) Grass = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	Mesh->SetMaterial(0, Grass);
}

void AVDSHighwayArena::BuildTrees()
{
	for (UInstancedStaticMeshComponent* Old : TreeISMs)
	{
		if (Old) Old->DestroyComponent();
	}
	TreeISMs.Reset();

	// The pictures are imported by tools/unreal/import_scenery.py. Whichever meshes are there are used.
	TArray<UStaticMesh*> Meshes;
	for (const TCHAR* Name : { TEXT("SM_VDS_Tree_A"), TEXT("SM_VDS_Tree_B"), TEXT("SM_VDS_Tree_C") })
	{
		const FString Package = FString::Printf(TEXT("/Game/Scenery/%s"), Name);
		if (!FPackageName::DoesPackageExist(Package)) continue;
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("%s.%s"), *Package, Name)))
		{
			Meshes.Add(Mesh);
		}
	}
	if (Meshes.Num() == 0)
	{
		UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] No tree meshes under /Game/Scenery, so no trees."));
		return;
	}

	// One set of instances for each mesh in each stretch, so that those out of view are not drawn.
	TArray<UInstancedStaticMeshComponent*> Sets;
	Sets.Init(nullptr, VDS::Road::StretchCount * Meshes.Num());
	for (const VDS::SceneryTree& Tree : VDS::PlanTrees())
	{
		if (bUKBuilt && VDS::UK::IsUnderBridge(Tree.X, Tree.Y, VDS::TreeMaxReachCm)) continue;
		const int32 Stretch = FMath::Clamp(FMath::FloorToInt32((Tree.X - VDS::Road::MinX) / VDS::Road::StretchLength), 0, VDS::Road::StretchCount - 1);
		const int32 Kind = Tree.Kind % Meshes.Num();
		UInstancedStaticMeshComponent*& Set = Sets[Stretch * Meshes.Num() + Kind];
		if (!Set)
		{
			Set = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
			Set->SetupAttachment(GetRootComponent());
			Set->SetStaticMesh(Meshes[Kind]);
			Set->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			MakeCheapToDraw(*Set);
			Set->SetCullDistances(TreeCullStartCm, TreeCullEndCm);
			Set->RegisterComponent();
			TreeISMs.Add(Set);
		}
		Set->AddInstance(FTransform(FRotator(0.0f, Tree.YawDeg, 0.0f), FVector(Tree.X, Tree.Y, Tree.Z), FVector(Tree.Scale)), true);
	}
}

void AVDSHighwayArena::BuildUrbanSkyline()
{
	UWorld* World = GetWorld();
	if (!World) return;

	// Clean any prior skyline buildings.
	for (AActor* B : SkylineBuildings)
	{
		if (B) B->Destroy();
	}
	SkylineBuildings.Reset();
	for (UStaticMeshComponent* Box : SkylineBoxes)
	{
		if (Box) Box->DestroyComponent();
	}
	SkylineBoxes.Reset();
	SkylineBoxStarts.Reset();
	SkylineParts.Reset();
	SkylineViewScale = ViewDistanceScale();

	CityDetailBuilt = CVarVDSCityDetail.GetValueOnGameThread();
	CityTrimBuilt = WantedCityTrim(*World);
	TrimmedPieces = 0;
	const bool bCheap = CityDetailBuilt == 1;
	// There is no city beside the M1.
	if (CityDetailBuilt <= 0 || bUKBuilt) return;

	// 10 ultra-lightweight pre-assembled CitySampleBuildings BPP_* Packed Level Actors (~57 MB total mesh weight).
	static const TCHAR* LightweightBPPPaths[] = {
		TEXT("/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Tower_CHJ_A01_N1.BPP_Bldg_Hero_Tower_CHJ_A01_N1_C"),
		TEXT("/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Tower_CHJ_B01_N1.BPP_Bldg_Hero_Tower_CHJ_B01_N1_C"),
		TEXT("/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Tower_CHE_B01_N1.BPP_Bldg_Hero_Tower_CHE_B01_N1_C"),
		TEXT("/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_CHH_N1.BPP_Bldg_Hero_CHH_N1_C"),
		TEXT("/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Mid_SFE_C01_N1.BPP_Bldg_Hero_Mid_SFE_C01_N1_C"),
		TEXT("/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Mid_SFC_Triangle_N1.BPP_Bldg_Hero_Mid_SFC_Triangle_N1_C"),
		TEXT("/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_Low_SFD_Long_N1.BPP_Bldg_Hero_Low_SFD_Long_N1_C"),
		TEXT("/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_SFD_RoundSplitTower_N1.BPP_SFD_RoundSplitTower_N1_C"),
		TEXT("/Game/CitySampleBuildings/Building/Library/Kit_Ref_Bldg/LevelInstance/BPP_CHF_Ref_A1_N1.BPP_CHF_Ref_A1_N1_C"),
		TEXT("/Game/CitySampleBuildings/Building/Library/Kit_Hero_Bldg/LevelInstance/BPP_Bldg_Hero_NYG_Modern_Square_A01_N1.BPP_Bldg_Hero_NYG_Modern_Square_A01_N1_C")
	};

	TArray<UClass*> LoadedClasses;
	LoadedClasses.Reserve(UE_ARRAY_COUNT(LightweightBPPPaths));
	for (const TCHAR* Path : LightweightBPPPaths)
	{
		if (UClass* Cls = StaticLoadClass(AActor::StaticClass(), nullptr, Path))
		{
			LoadedClasses.Add(Cls);
		}
	}

	if (LoadedClasses.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[VDSHighwayArena] CitySampleBuildings BPP_* classes not found — skipping Fab skyline."));
		return;
	}

	// The second row takes the tall ones.
	const int32 TallIndices[5] = { 0, 1, 2, 7, 9 };
	TArray<UClass*> TallClasses;
	for (const int32 Index : TallIndices)
	{
		TallClasses.Add(LoadedClasses[Index % LoadedClasses.Num()]);
	}

	// The cheap city leaves out the towers made of very many pieces.
	if (bCheap)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		TArray<UClass*> Light;
		for (UClass* Cls : LoadedClasses)
		{
			// Built only to be counted, and taken away at once.
			AActor* Probe = World->SpawnActor<AActor>(Cls, FVector::ZeroVector, FRotator::ZeroRotator, Params);
			if (!Probe) continue;
			TArray<UStaticMeshComponent*> Meshes;
			Probe->GetComponents<UStaticMeshComponent>(Meshes);
			int32 Instances = 0;
			for (UStaticMeshComponent* Mesh : Meshes)
			{
				const UInstancedStaticMeshComponent* Instanced = Cast<UInstancedStaticMeshComponent>(Mesh);
				Instances += Instanced ? Instanced->GetInstanceCount() : 1;
			}
			Probe->Destroy();
			if (VDS::CityUsesTower(Instances))
			{
				Light.Add(Cls);
			}
			else
			{
				UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] Tower %s left out: %d instances."), *Cls->GetName(), Instances);
			}
		}
		if (Light.Num() > 0)
		{
			LoadedClasses = Light;
			TallClasses.RemoveAll([&Light](UClass* Cls) { return !Light.Contains(Cls); });
			if (TallClasses.Num() == 0) TallClasses = Light;
		}
	}

	const float SidewalkOuterY = HighwayHalfW + 8000.0f; // Well back beyond the embankments, so the city reads as a distant skyline

	UStaticMesh* BoxMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* BoxBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	// Muted concretes and glasses, so that the boxes differ from one tower to the next.
	const FLinearColor BoxColours[] = {
		FLinearColor(0.23f, 0.22f, 0.20f), FLinearColor(0.09f, 0.13f, 0.17f), FLinearColor(0.16f, 0.16f, 0.17f),
		FLinearColor(0.12f, 0.17f, 0.18f), FLinearColor(0.27f, 0.25f, 0.23f) };
	TArray<UMaterialInstanceDynamic*> BoxMaterials;
	// The wall made by tools/unreal/import_scenery.py, if it has been, so that the boxes look like the towers.
	FacadeMaterials.Reset();
	UMaterialInterface* Facade = nullptr;
	if (bCheap && FPackageName::DoesPackageExist(TEXT("/Game/Scenery/M_VDS_Facade")))
	{
		Facade = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Scenery/M_VDS_Facade.M_VDS_Facade"));
	}
	const FLinearColor FacadeTints[] = {
		FLinearColor(1.0f, 0.96f, 0.90f), FLinearColor(0.72f, 0.84f, 1.0f), FLinearColor(0.82f, 0.82f, 0.85f),
		FLinearColor(0.78f, 0.95f, 0.94f), FLinearColor(1.15f, 1.08f, 1.0f) };
	if (bCheap && !Facade && BoxBase)
	{
		for (const FLinearColor& Colour : BoxColours)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BoxBase, this);
			Material->SetVectorParameterValue(TEXT("Color"), Colour);
			BoxMaterials.Add(Material);
		}
	}

	TMap<UClass*, int32> ClassInstances;
	// Each class's size, and the middle of it as seen from the actor, for standing a box in without the tower.
	struct FTowerShape
	{
		FVector Centre;
		FVector Size;
	};
	TMap<UClass*, FTowerShape> TowerShapes;
	int32 TotalComponents = 0;
	int32 TotalInstances = 0;

	auto AddBox = [&](const FVector& Centre, const FVector& Size, float StartCm)
	{
		UStaticMeshComponent* Box = NewObject<UStaticMeshComponent>(this);
		Box->SetMobility(EComponentMobility::Static);
		Box->SetStaticMesh(BoxMesh);
		// The engine cube is 100 cm each way.
		Box->SetRelativeLocation(Centre);
		Box->SetRelativeScale3D(FVector(Size.X * 0.94, Size.Y * 0.94, Size.Z) / 100.0);
		Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		MakeCheapToDraw(*Box);
		const int32 Index = SkylineBoxes.Num();
		if (Facade)
		{
			// Each tower has its own shade of the wall and starts it at its own window.
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Facade, this);
			Material->SetVectorParameterValue(TEXT("Tint"), FacadeTints[Index % static_cast<int32>(UE_ARRAY_COUNT(FacadeTints))]);
			Material->SetVectorParameterValue(TEXT("Offset"), FLinearColor((Index * 11 % 32) / 32.0f, ((Index * 13 + Index / 32) % 32) / 32.0f, 0.0f));
			Material->SetScalarParameterValue(TEXT("Glow"), FacadeGlow);
			Box->SetMaterial(0, Material);
			FacadeMaterials.Add(Material);
		}
		else if (BoxMaterials.Num() > 0) Box->SetMaterial(0, BoxMaterials[Index % BoxMaterials.Num()]);
		Box->RegisterComponent();
		SkylineBoxes.Add(Box);
		SkylineBoxStarts.Add(StartCm);
		ApplyBoxDrawDistance(Index);
	};

	// Counts a tower's parts, and in the cheap city sets how far off each is drawn and stands a box in for it beyond that.
	auto FinishTower = [&](AActor& Bldg, UClass* BldgClass, int32 SideSign, bool bKeepShadow)
	{
		TArray<UStaticMeshComponent*> Meshes;
		Bldg.GetComponents<UStaticMeshComponent>(Meshes);
		int32 Instances = 0;
		const FBox Bounds = TowerBounds(Bldg);
		// A tower that casts a shadow needs its back wall for that.
		if (bCheap && (CityTrimBuilt & 1) != 0 && (!bKeepShadow || !HasShadows())) RemoveBackWall(Bldg, MeasureTower(Bldg, SideSign));
		// Each part's surface, to tell the walls from the rest.
		const int32 FirstPart = SkylineParts.Num();
		TArray<float> Surfaces;
		float LargestSurface = 0.0f;
		float TotalSurface = 0.0f;
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			DimWindows(*Mesh);
		}
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			UInstancedStaticMeshComponent* Instanced = Cast<UInstancedStaticMeshComponent>(Mesh);
			const int32 Count = Instanced ? Instanced->GetInstanceCount() : 1;
			Instances += Count;
			if (!bCheap || !Mesh->GetStaticMesh() || Count == 0) continue;

			float Scale = static_cast<float>(Mesh->GetComponentScale().GetAbsMax());
			if (Instanced)
			{
				Scale = 0.0f;
				FTransform Instance;
				for (int32 i = 0; i < Count; ++i)
				{
					if (Instanced->GetInstanceTransform(i, Instance, true))
					{
						Scale = FMath::Max(Scale, static_cast<float>(Instance.GetScale3D().GetAbsMax()));
					}
				}
			}
			const float Radius = static_cast<float>(Mesh->GetStaticMesh()->GetBounds().SphereRadius) * Scale;
			const float Surface = Count * FMath::Square(Radius);
			Surfaces.Add(Surface);
			LargestSurface = FMath::Max(LargestSurface, Surface);
			TotalSurface += Surface;
			const float PartCm = VDS::CityDrawDistanceCm(Radius);
			SkylineParts.Add({ Mesh, PartCm, PartCm }); // measured to the component's near edge, so no part is closer
			if (!bKeepShadow) Mesh->SetCastShadow(false);
		}
		for (int32 i = FirstPart; i < SkylineParts.Num(); ++i)
		{
			FTowerPart& Part = SkylineParts[i];
			// The walls go all the way to where the box takes over, however small their pieces are.
			if (VDS::CityIsWall(Surfaces[i - FirstPart], LargestSurface, TotalSurface))
			{
				const float OffsetCm = Bounds.IsValid ? static_cast<float>(FVector::Dist(Part.Mesh->Bounds.Origin, Bounds.GetCenter())) : 0.0f;
				Part.PartCm = VDS::CityWallPieceDrawDistanceCm(OffsetCm, static_cast<float>(Part.Mesh->Bounds.SphereRadius));
				Part.ComponentCm = VDS::CityWallComponentLimitCm(OffsetCm, static_cast<float>(Part.Mesh->Bounds.SphereRadius));
			}
			ApplyTowerDrawDistance(Part);
		}
		TotalComponents += Meshes.Num();
		TotalInstances += Instances;
		if (!ClassInstances.Contains(BldgClass))
		{
			ClassInstances.Add(BldgClass, Instances);
			UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] Tower %s: %d mesh components, %d instances."), *BldgClass->GetName(), Meshes.Num(), Instances);
		}

		if (!bCheap || !BoxMesh || !Bounds.IsValid) return;
		// The front rows stand square to the road, so their size is the class's own.
		if (!TowerShapes.Contains(BldgClass))
		{
			const FVector Offset = Bounds.GetCenter() - Bldg.GetActorLocation();
			TowerShapes.Add(BldgClass, { Offset.RotateAngleAxis(-Bldg.GetActorRotation().Yaw, FVector::UpVector), Bounds.GetSize() });
		}
		AddBox(Bounds.GetCenter(), Bounds.GetSize(), VDS::CityBoxStartCm(VDS::CityMaxDrawDistanceCm));
	};

	auto SpawnAlignedBuilding = [&](UClass* BldgClass, float WorldX, float TargetNearY, int32 SideSign, float YawDeg, bool bCenterOnY = false, bool bKeepShadow = false)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FVector InitLoc(WorldX, TargetNearY, 0.0f);
		AActor* Bldg = World->SpawnActor<AActor>(BldgClass, InitLoc, FRotator(0.0f, YawDeg, 0.0f), Params);
		if (!Bldg) return;

		// Disable collision on skyline backdrop buildings to keep Chaos physics 100% focused on the highway.
		Bldg->SetActorEnableCollision(false);

		const FBox Bounds = TowerBounds(*Bldg);
		if (!Bounds.IsValid)
		{
			UE_LOG(LogTemp, Warning, TEXT("[VDSHighwayArena] Tower %s has no size, so it is left out."), *BldgClass->GetName());
			Bldg->Destroy();
			return;
		}
		{
			FVector Adjusted = InitLoc;
			// Flush base directly onto city ground plane (Z = 0).
			Adjusted.Z -= Bounds.Min.Z;
			if (!bCenterOnY)
			{
				// Guarantee the highway-facing wall sits cleanly at TargetNearY without encroaching on sidewalks.
				if (SideSign > 0)
				{
					const float DeltaY = TargetNearY - Bounds.Min.Y;
					Adjusted.Y += DeltaY;
				}
				else
				{
					const float DeltaY = TargetNearY - Bounds.Max.Y;
					Adjusted.Y += DeltaY;
				}
			}
			else
			{
				// Beyond an end of the road, with its near wall at WorldX.
				Adjusted.X += WorldX > 0.0f ? WorldX - Bounds.Min.X : WorldX - Bounds.Max.X;
				Adjusted.Y += TargetNearY - Bounds.GetCenter().Y;
			}
			if (USceneComponent* RootComp = Bldg->GetRootComponent())
			{
				RootComp->SetMobility(EComponentMobility::Movable);
			}
			Bldg->SetActorLocation(Adjusted);
		}

		// In place now, so Static, which is cheaper to draw and shadow. Parents go before their children,
		// as a Static component cannot hang from a Movable one.
		Bldg->SetActorTickEnabled(false);
		if (USceneComponent* RootComp = Bldg->GetRootComponent())
		{
			TArray<USceneComponent*> Parts;
			RootComp->GetChildrenComponents(true, Parts);
			Parts.Insert(RootComp, 0);
			for (USceneComponent* Part : Parts)
			{
				Part->SetMobility(EComponentMobility::Static);
				Part->SetComponentTickEnabled(false);
			}
		}
		SkylineBuildings.Add(Bldg);
		FinishTower(*Bldg, BldgClass, SideSign, bKeepShadow);
	};

	// Front row of the distant skyline on both sides (-8500cm to +25500cm).
	int32 PickIdx = 0;
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		float CurX = -8200.0f + ((Side > 0) ? 900.0f : 0.0f);
		for (int32 Bay = 0; Bay < 10; ++Bay)
		{
			UClass* Cls = LoadedClasses[PickIdx % LoadedClasses.Num()];
			const float Setback = 240.0f + ((Bay % 3) * 260.0f);
			const float NearEdgeY = Side * (SidewalkOuterY + Setback);
			const float Yaw = (Side > 0) ? 180.0f : 0.0f;
			SpawnAlignedBuilding(Cls, CurX, NearEdgeY, Side, Yaw, false, Side > 0);
			CurX += 3450.0f;
			++PickIdx;
		}
	}

	// The towers further off. The cheap city never spawns them, so none of their parts are ever looked at: each is
	// only its box, the size of its class as measured in the front rows.
	auto AddDistantTower = [&](UClass* BldgClass, float WorldX, float TargetNearY, int32 SideSign, float YawDeg, bool bCenterOnY = false)
	{
		if (!bCheap)
		{
			SpawnAlignedBuilding(BldgClass, WorldX, TargetNearY, SideSign, YawDeg, bCenterOnY);
			return;
		}
		const FTowerShape* Shape = TowerShapes.Find(BldgClass);
		if (!Shape || !BoxMesh) return;
		const FVector Offset = Shape->Centre.RotateAngleAxis(YawDeg, FVector::UpVector);
		FVector Size = Shape->Size;
		if (FMath::IsNearlyEqual(FMath::Fmod(YawDeg, 180.0f), 90.0f, 1.0f)) Swap(Size.X, Size.Y);
		// Those beyond an end of the road stand with their near wall at WorldX.
		const double X = bCenterOnY ? WorldX + (WorldX > 0.0f ? 0.5 : -0.5) * Size.X : WorldX + Offset.X;
		const double Y = bCenterOnY ? TargetNearY : TargetNearY + SideSign * Size.Y * 0.5;
		AddBox(FVector(X, Y, Size.Z * 0.5), Size, 0.0f);
	};

	// Second-row tall skyscraper backdrop (gives authentic dense metropolitan skyline depth).
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		for (int32 k = 0; k < 6; ++k)
		{
			UClass* TallClass = TallClasses[(k + (Side > 0 ? 2 : 0)) % TallClasses.Num()];
			const float X = -5500.0f + k * 5400.0f + ((Side > 0) ? 1800.0f : 0.0f);
			const float NearEdgeY = Side * (SidewalkOuterY + 4600.0f + (k % 2) * 1200.0f);
			const float Yaw = ((k & 1) ? 90.0f : 0.0f) + ((Side > 0) ? 180.0f : 0.0f);
			// Mostly behind the front row, so a box will do where triangles cost most.
			if (bCheap && (CityTrimBuilt & 2) != 0) AddDistantTower(TallClass, X, NearEdgeY, Side, Yaw);
			else SpawnAlignedBuilding(TallClass, X, NearEdgeY, Side, Yaw, false, Side > 0);
		}
	}

	// Two smaller groups further along the road.
	for (const float GroupX : { 140000.0f, 280000.0f })
	{
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const float Yaw = (Side > 0) ? 180.0f : 0.0f;
			for (int32 Bay = 0; Bay < 4; ++Bay)
			{
				const float NearEdgeY = Side * (SidewalkOuterY + 240.0f + ((Bay % 3) * 260.0f));
				AddDistantTower(LoadedClasses[PickIdx++ % LoadedClasses.Num()], GroupX + Bay * 3450.0f, NearEdgeY, Side, Yaw);
			}
			AddDistantTower(TallClasses[(Side > 0 ? 3 : 1) % TallClasses.Num()], GroupX + 5200.0f, Side * (SidewalkOuterY + 4600.0f), Side, Yaw);
		}
	}

	// Horizon end-cap towers beyond both ends of the road so there is no bare horizon.
	const float EndCapYs[5] = { -9300.0f, -4600.0f, 0.0f, 4600.0f, 9300.0f };
	for (int32 i = 0; i < 5; ++i)
	{
		AddDistantTower(TallClasses[i % TallClasses.Num()], VDS::Road::MaxX + 5000.0f + ((i & 1) ? 1800.0f : 0.0f), EndCapYs[i], 1, 90.0f * (i % 4), true);
	}
	const float RearCapYs[3] = { -4200.0f, 0.0f, 4200.0f };
	for (int32 i = 0; i < 3; ++i)
	{
		AddDistantTower(TallClasses[(i + 1) % TallClasses.Num()], VDS::Road::MinX - 7500.0f, RearCapYs[i], -1, 90.0f * (i % 4), true);
	}

	UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] Spawned %d CitySampleBuildings BPP_* skyline actors (%d unique lightweight classes)."),
		SkylineBuildings.Num(), LoadedClasses.Num());
	UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] City detail %d, trim %d: %d mesh components, %d instances after %d back wall pieces were left out, %d boxes."),
		CityDetailBuilt, CityTrimBuilt, TotalComponents, TotalInstances, TrimmedPieces, SkylineBoxes.Num());
	ApplyWindowGlow();
}

void AVDSHighwayArena::BuildSignText()
{
	// Invented places. Each is a whole number of gantry spacings from the signs, so the distances agree along the road.
	struct FDestination
	{
		const TCHAR* Exit;
		const TCHAR* Through;
		float ExitX;
		float ThroughX;
	};
	const FDestination Ahead = { TEXT("Exit 4<br>Quillford"), TEXT("Brackenmere"), VDS::Road::GantryX + 7 * VDS::Road::GantrySpacing,
		VDS::Road::GantryX + 8 * VDS::Road::GantrySpacing };
	const FDestination Behind = { TEXT("Exit 3<br>Vellacombe"), TEXT("Tarnwick"), VDS::Road::GantryX - 4 * VDS::Road::GantrySpacing,
		VDS::Road::GantryX - 5 * VDS::Road::GantrySpacing };

	for (UTextRenderComponent* Old : SignLabels)
	{
		if (Old) Old->DestroyComponent();
	}
	SignLabels.Reset();

	// The board's place matches the gantries in BuildRoadStretch.
	auto AddText = [this](const FVector& Place, float YawDeg, const FString& Text, float Size = 52.0f)
	{
		UTextRenderComponent* Label = NewObject<UTextRenderComponent>(this);
		Label->SetupAttachment(RoadVisualMesh);
		Label->SetRelativeLocation(Place - FVector(CentreStretchX, 0.0f, 0.0f));
		Label->SetRelativeRotation(FRotator(0.0f, YawDeg, 0.0f));
		Label->SetHorizontalAlignment(EHTA_Center);
		Label->SetVerticalAlignment(EVRTA_TextCenter);
		Label->SetWorldSize(Size);
		Label->SetTextRenderColor(FColor::White);
		Label->SetText(FText::FromString(Text));
		Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Label->SetCastShadow(false);
		Label->LDMaxDrawDistance = SignTextCullCm;
		Label->RegisterComponent();
		Label->SetCullDistance(SignTextCullCm);
		SignLabels.Add(Label);
	};

	if (bUKBuilt)
	{
		for (const VDSUKMotorway::FSignText& Sign : VDSUKMotorway::SignTexts())
		{
			AddText(Sign.Place, Sign.YawDeg, Sign.Text, Sign.Size);
		}
		return;
	}

	for (const float X : GantryXs())
	{
		for (const float CentreY : { 0.0f, VDS::Road::FarCentreY })
		{
			// The near carriageway drives towards +X. Traffic keeps left, so the exit is on the driver's left board.
			const float Face = CentreY == 0.0f ? -1.0f : 1.0f;
			const FDestination& To = CentreY == 0.0f ? Ahead : Behind;
			const float ExitKm = FMath::Abs(To.ExitX - X) / 100000.0f;
			const float ThroughKm = FMath::Abs(To.ThroughX - X) / 100000.0f;
			// Text reads from the side its X axis points to, which is towards the oncoming driver.
			const float Yaw = Face < 0.0f ? 180.0f : 0.0f;
			AddText(FVector(X + Face * 69.0f, CentreY + Face * 280.0f, 720.0f), Yaw, FString::Printf(TEXT("%s<br>%.1f km"), To.Exit, ExitKm));
			AddText(FVector(X + Face * 69.0f, CentreY - Face * 280.0f, 720.0f), Yaw, FString::Printf(TEXT("%s<br>%.1f km"), To.Through, ThroughKm));
		}
	}
}

void AVDSHighwayArena::BuildStreetFurniture()
{
	const float HalfW = HighwayHalfW;

	for (UInstancedStaticMeshComponent* Old : StreetPropISMs)
	{
		if (Old) Old->DestroyComponent();
	}
	StreetPropISMs.Reset();
	if (bUKBuilt) return;

	auto MakeISM = [&](const TCHAR* Name, const TCHAR* MeshPath) -> UInstancedStaticMeshComponent*
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath);
		if (!Mesh) return nullptr;
		// Hierarchical, so that instances are culled by distance in clusters.
		UInstancedStaticMeshComponent* ISM = NewObject<UHierarchicalInstancedStaticMeshComponent>(this,
			MakeUniqueObjectName(this, UHierarchicalInstancedStaticMeshComponent::StaticClass(), FName(Name)));
		ISM->SetupAttachment(GetRootComponent());
		ISM->SetStaticMesh(Mesh);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetCastShadow(true);
		ISM->SetCullDistances(LampCullStartCm, LampCullEndCm);
		ISM->RegisterComponent();
		StreetPropISMs.Add(ISM);
		return ISM;
	};

	// Note: RootComponent (RoadCollision) is located at (21000, 0, -50).
	// Use AddInstance(Transform, /*bWorldSpace=*/true) so coordinates stay cleanly in world space!
	// Keep only properly grounded freestanding CitySample streetlamps (wall-mounted Kit_PROP_NYA
	// bracket signs were removed so zero props float or clip into skyscraper facades).
	if (UInstancedStaticMeshComponent* LampISM = MakeISM(
		TEXT("UrbanLampISM"),
		TEXT("/Game/CitySampleBuildings/Building/SF/B/Kit_Prop_SFB/Mesh/SM_BLDG_Prop_Lamp_SFB_A01.SM_BLDG_Prop_Lamp_SFB_A01")))
	{
		const FBoxSphereBounds Bounds = LampISM->GetStaticMesh()->GetBounds();
		const float MinZ = Bounds.Origin.Z - Bounds.BoxExtent.Z;
		for (const float X : RoadPositions(VDS::Road::LampX, VDS::Road::LampSpacing, VDS::Road::MinX + 500.0f, VDS::Road::MaxX - 500.0f))
		{
			if (!VDS::HasCityLamp(X)) continue;
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				float GapMin = 0.0f, GapMax = 0.0f;
				if (Side < 0 && GetNearSideGap(RoadLayoutPreset, HalfW + 150.0f, HalfW + 200.0f, GapMin, GapMax)
					&& X > GapMin - 100.0f && X < GapMax + 100.0f) continue;
				const float Edge = (Side < 0) ? HalfW : FarHalfW;
				const FVector Loc(X, Side * (Edge + 175.0f), 16.0f - MinZ);
				const FRotator Rot(0.0f, (Side < 0) ? 90.0f : -90.0f, 0.0f);
				LampISM->AddInstance(FTransform(Rot, Loc, FVector(1.0f)), true);
			}
		}
	}
}

AVDSUrbanPedestrian* AVDSHighwayArena::SpawnPedestrian(int32 SpawnIndex)
{
	const FPedestrianSpawn& Spawn = PedestrianSpawns[SpawnIndex];
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AVDSUrbanPedestrian* Ped = GetWorld()->SpawnActor<AVDSUrbanPedestrian>(Spawn.Start, FRotator(0.0f, Spawn.YawDeg, 0.0f), Params);
	if (Ped)
	{
		Ped->InitialisePedestrian(Spawn.Seed, Spawn.bWalk, Spawn.Start, Spawn.End, Spawn.WalkSpeedCm);
	}
	return Ped;
}

void AVDSHighwayArena::RespawnStruckPedestrians()
{
	if (RoadPeopleSpawned != CVarVDSRoadPeople.GetValueOnGameThread())
	{
		SpawnUrbanPedestrians();
		return;
	}
	for (int32 i = 0; i < UrbanPedestrians.Num() && i < PedestrianSpawns.Num(); ++i)
	{
		AVDSUrbanPedestrian* Ped = UrbanPedestrians[i];
		if (Ped && Ped->IsStandingPerson())
		{
			continue;
		}
		if (Ped)
		{
			Ped->Destroy();
		}
		UrbanPedestrians[i] = SpawnPedestrian(i);
	}
}

void AVDSHighwayArena::SpawnUrbanPedestrians()
{
	UWorld* World = GetWorld();
	if (!World) return;

	for (AVDSUrbanPedestrian* P : UrbanPedestrians)
	{
		if (P) P->Destroy();
	}
	UrbanPedestrians.Reset();
	PedestrianSpawns.Reset();

	const float HalfW = HighwayHalfW;
	int32 Seed = 101;

	auto SpawnPed = [&](const FVector& Pos, float YawDeg, bool bWalk, const FVector& EndPos)
	{
		// Nobody stands or walks in or near the mouth of the side or slip road.
		const double NearY = bWalk ? FMath::Min(Pos.Y, EndPos.Y) : Pos.Y;
		if (Pos.Z < 100.0f && !VDS::IsClearOfOpenings(LayoutOf(RoadLayoutPreset), static_cast<float>(Pos.X),
			static_cast<float>(bWalk ? EndPos.X : Pos.X), static_cast<float>(NearY))) return;

		FPedestrianSpawn Spawn;
		Spawn.Start = Pos;
		Spawn.End = EndPos;
		Spawn.YawDeg = YawDeg;
		Spawn.bWalk = bWalk;
		Spawn.Seed = Seed++;
		Spawn.WalkSpeedCm = 118.0f + (Seed % 4) * 12.0f;
		PedestrianSpawns.Add(Spawn);
		UrbanPedestrians.Add(SpawnPedestrian(PedestrianSpawns.Num() - 1));
	};

	// 18 pedestrians strictly on the elevated sidewalks behind the left & right concrete barriers.
	const float SidewalkXs[9] = { -800.0f, 400.0f, 1600.0f, 3200.0f, 4800.0f, 6400.0f, 8200.0f, 10800.0f, 13400.0f };
	for (int32 i = 0; i < 9 && !bUKBuilt; ++i) // a motorway has no footways
	{
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const float Y = Side * ((Side < 0 ? HalfW : FarHalfW) + 240.0f + ((i + (Side > 0 ? 1 : 0)) % 3) * 55.0f);
			const FVector StartPos(SidewalkXs[i], Y, 16.0f);
			const bool bWalk = ((i + (Side > 0 ? 1 : 0)) % 2 == 0);
			const FVector EndPos = StartPos + FVector(1100.0f, 0.0f, 0.0f);
			const float IdleYaw = (Side < 0) ? 82.0f : -82.0f; // Face toward highway from behind guardrail
			SpawnPed(StartPos, IdleYaw, bWalk, EndPos);
		}
	}

	// 10 pedestrians walking & watching safely from the 3 overhead pedestrian footbridges (Z = 720cm).
	// The three footbridges nearest the start.
	float OverpassWorldXs[3] = { VDS::Road::BridgeX, VDS::Road::BridgeX + VDS::Road::BridgeSpacing, VDS::Road::BridgeX - VDS::Road::BridgeSpacing };
	if (bUKBuilt)
	{
		TArray<float> Nearest(VDS::UK::BridgeXs().data(), static_cast<int32>(VDS::UK::BridgeXs().size()));
		Nearest.Sort([](float A, float B) { return FMath::Abs(A) < FMath::Abs(B); });
		for (int32 i = 0; i < 3; ++i) OverpassWorldXs[i] = Nearest[i];
	}
	const float ParapetX = bUKBuilt ? VDS::UK::BridgeHalfWidth - 60.0f : 135.0f;
	for (int32 b = 0; b < 3; ++b)
	{
		const float BX = OverpassWorldXs[b];
		// Two walking commuters crossing the footbridge
		SpawnPed(FVector(BX - 55.0f, -HalfW - 220.0f, 720.0f), 90.0f, true, FVector(BX - 55.0f, FarHalfW + 220.0f, 720.0f));
		SpawnPed(FVector(BX + 55.0f, FarHalfW + 220.0f, 720.0f), -90.0f, true, FVector(BX + 55.0f, -HalfW - 220.0f, 720.0f));
		// Spectators looking down over the motorway from behind the bridge parapet
		SpawnPed(FVector(BX - ParapetX, -260.0f + b * 140.0f, 720.0f), 180.0f, false, FVector::ZeroVector);
		if (b < 2)
		{
			SpawnPed(FVector(BX + ParapetX, 280.0f - b * 120.0f, 720.0f), 0.0f, false, FVector::ZeroVector);
		}
	}

	UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] Spawned %d safe sidewalk/overpass urban pedestrians."), UrbanPedestrians.Num());

	// Automated test: one person in the path of the car leaving the junction.
	if (FParse::Param(FCommandLine::Get(), TEXT("VDSPersonTest")))
	{
		// Put in by hand, as this one is meant to be in the mouth of the side road.
		const FVector Pos(8000.0f, -950.0f, 0.0f);
		PedestrianSpawns.Add({ Pos, FVector::ZeroVector, 0.0f, Seed++, 0.0f, false });
		UrbanPedestrians.Add(SpawnPedestrian(PedestrianSpawns.Num() - 1));
	}

	RoadPeopleSpawned = CVarVDSRoadPeople.GetValueOnGameThread();
	if (RoadPeopleSpawned > 0)
	{
		for (int32 i = 0; i < 4; ++i)
		{
			const float Side = (i % 2 == 0) ? -1.0f : 1.0f;
			SpawnPed(FVector(VDS::Road::ShoulderPeopleX[i], Side * VDS::Road::ShoulderPeopleY, 0.0f), -Side * 90.0f, false, FVector::ZeroVector);
		}
		for (int32 i = 0; i < UE_ARRAY_COUNT(VDS::UK::WaitingX) && bUKBuilt; ++i)
		{
			for (int32 Way = -1; Way <= 1; Way += 2)
			{
				SpawnPed(FVector(VDS::UK::WaitingX[i] + Way * VDS::UK::WaitingApart, VDS::UK::WaitingY, 0.0f), Way < 0 ? 0.0f : 180.0f, false, FVector::ZeroVector);
			}
		}
		if (RoadPeopleSpawned >= 2)
		{
			SpawnPed(FVector(5600.0f, -700.0f, 0.0f), 90.0f, true, FVector(5600.0f, 700.0f, 0.0f));
			SpawnPed(FVector(13200.0f, 700.0f, 0.0f), -90.0f, true, FVector(13200.0f, -700.0f, 0.0f));
		}
	}
}

void AVDSHighwayArena::EnsureLightingActors()
{
	UWorld* World = GetWorld();
	if (!World) return;

	// Remove Template_Default's brown checkerboard Floor & SkySphere so they never clip through the highway.
	TArray<AActor*> ActorsToDestroy;
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		const FString Name = It->GetName();
		if (Name.Contains(TEXT("Floor")) || Name.Contains(TEXT("SkySphere")))
		{
			ActorsToDestroy.Add(*It);
		}
	}
	for (AActor* A : ActorsToDestroy)
	{
		A->Destroy();
	}

	SkyAtmosphere = Cast<ASkyAtmosphere>(UGameplayStatics::GetActorOfClass(World, ASkyAtmosphere::StaticClass()));
	if (!SkyAtmosphere.IsValid())
	{
		SkyAtmosphere = World->SpawnActor<ASkyAtmosphere>(FVector::ZeroVector, FRotator::ZeroRotator);
	}

	VolumetricCloud = Cast<AVolumetricCloud>(UGameplayStatics::GetActorOfClass(World, AVolumetricCloud::StaticClass()));
	if (!VolumetricCloud.IsValid())
	{
		VolumetricCloud = World->SpawnActor<AVolumetricCloud>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	if (VolumetricCloud.IsValid())
	{
		if (UVolumetricCloudComponent* CloudComp = VolumetricCloud->FindComponentByClass<UVolumetricCloudComponent>())
		{
			if (UMaterialInterface* CloudMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
			{
				CloudComp->SetMaterial(CloudMat);
			}
		}
	}

	SunLight = Cast<ADirectionalLight>(UGameplayStatics::GetActorOfClass(World, ADirectionalLight::StaticClass()));
	if (!SunLight.IsValid())
	{
		SunLight = World->SpawnActor<ADirectionalLight>(FVector(0, 0, 2000), FRotator(-14.0f, -32.0f, 0.0f));
	}
	if (SunLight.IsValid())
	{
		if (UDirectionalLightComponent* DirComp = Cast<UDirectionalLightComponent>(SunLight->GetLightComponent()))
		{
			DirComp->SetMobility(EComponentMobility::Movable);
			DirComp->SetAtmosphereSunLight(true);
			DirComp->SetAtmosphereSunLightIndex(0);
			DirComp->SetCastShadows(true);
		}
	}

	SkyLight = Cast<ASkyLight>(UGameplayStatics::GetActorOfClass(World, ASkyLight::StaticClass()));
	if (!SkyLight.IsValid())
	{
		SkyLight = World->SpawnActor<ASkyLight>(FVector(0, 0, 2200), FRotator::ZeroRotator);
	}
	if (SkyLight.IsValid())
	{
		if (USkyLightComponent* SkyComp = SkyLight->GetLightComponent())
		{
			SkyComp->SetMobility(EComponentMobility::Movable);
			SkyComp->SetRealTimeCapture(CVarVDSRealTimeSky.GetValueOnGameThread() != 0);
			SkyComp->SetIntensity(1.15f);
			SkyComp->RecaptureSky();
		}
	}

	HeightFog = Cast<AExponentialHeightFog>(UGameplayStatics::GetActorOfClass(World, AExponentialHeightFog::StaticClass()));
	if (!HeightFog.IsValid())
	{
		HeightFog = World->SpawnActor<AExponentialHeightFog>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	if (HeightFog.IsValid() && HeightFog->GetComponent())
	{
		HeightFog->GetComponent()->SetMobility(EComponentMobility::Movable);
		HeightFog->GetComponent()->SetVolumetricFog(true);
		HeightFog->GetComponent()->SetVolumetricFogDistance(18000.0f);
	}

	PostProcessVolume = Cast<APostProcessVolume>(UGameplayStatics::GetActorOfClass(World, APostProcessVolume::StaticClass()));
	if (!PostProcessVolume.IsValid())
	{
		PostProcessVolume = World->SpawnActor<APostProcessVolume>(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	if (PostProcessVolume.IsValid())
	{
		PostProcessVolume->bUnbound = true;
		FPostProcessSettings& PP = PostProcessVolume->Settings;
		PP.bOverride_BloomIntensity = true;
		PP.BloomIntensity = 0.26f;
		PP.bOverride_AutoExposureBias = true;
		PP.AutoExposureBias = -0.35f;
		PP.bOverride_VignetteIntensity = true;
		PP.VignetteIntensity = 0.22f;
		PP.bOverride_AmbientOcclusionIntensity = true;
		PP.AmbientOcclusionIntensity = 0.78f;
		PP.bOverride_ColorSaturation = true;
		PP.ColorSaturation = FVector4(1.04, 1.04, 1.05, 1.0);
	}
}

void AVDSHighwayArena::BuildRoadsideBarrels()
{
	UWorld* World = GetWorld();
	if (!World) return;

	// The slip road's merge taper runs on past the gap in the barriers, so keep that clear too.
	const float TaperCm = (ActivePreset == EVDSCrashPreset::SlipRoadMerge) ? MergeTaperCm : 0.0f;

	// Nothing goes where the layout, or the player, has already put something.
	auto IsUsed = [this](float X, float Y, float Half)
	{
		const VDS::LayoutBox Box{ X, Y, 0.0f, { Half, Half } };
		return StagedVehicles.ContainsByPredicate([this, &Box](const FVDSStagedVehicleDef& Def)
				{ return VDS::BoxesTouch(Box, StagedBox(Def, HeroCategory), 10.0f); })
			|| StagedProps.ContainsByPredicate([&Box](const FVDSStagedPropDef& Def) { return VDS::BoxesTouch(Box, StagedBox(Def), 10.0f); });
	};

	RoadsideBarrels.Reset();
	const float BarrelXs[6] = { 2800.0f, 4400.0f, 6200.0f, 8000.0f, 9800.0f, 11800.0f };
	for (float X : BarrelXs)
	{
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			float GapMin = 0.0f, GapMax = 0.0f;
			if (Side < 0 && GetNearSideGap(ActivePreset, HighwayHalfW, HighwayHalfW + 90.0f, GapMin, GapMax)
				&& X > GapMin - 300.0f && X < GapMax + TaperCm + 300.0f) continue;
			if (IsUsed(X, Side * VDS::Road::RoadsideBarrelY, 34.0f)) continue;
			// The drum's axis is its own Y, so it is turned to stand on its end, just clear of the road.
			const FVector Loc(X, Side * VDS::Road::RoadsideBarrelY, 45.0f);
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AVDSDebrisPiece* Barrel = World->SpawnActor<AVDSDebrisPiece>(Loc, FRotator(0.0f, 0.0f, 90.0f), Params))
			{
				Barrel->InitialiseCylinderDebris(34.0f, 88.0f, FLinearColor(0.95f, 0.42f, 0.06f), 42.0f, FVector::ZeroVector, FVector::ZeroVector);
				HandleDebrisSpawned(Barrel);
				RoadsideBarrels.Add(Barrel);
			}
		}
	}

	// 12 breakable steel highway lamp-posts along both shoulders (snap into dynamic physics on hit).
	const float PoleXs[6] = { 1800.0f, 4200.0f, 6600.0f, 9000.0f, 11400.0f, 13800.0f };
	for (float X : PoleXs)
	{
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			float GapMin = 0.0f, GapMax = 0.0f;
			if (Side < 0 && GetNearSideGap(ActivePreset, HighwayHalfW, HighwayHalfW + 90.0f, GapMin, GapMax)
				&& X > GapMin - 300.0f && X < GapMax + TaperCm + 300.0f) continue;
			const float PoleY = Side * VDS::Road::RoadsidePoleY;
			if (IsUsed(X, PoleY, 16.0f)) continue;
			const float PoleYaw = (Side < 0) ? 0.0f : 180.0f;
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AVDSCrashProp* Pole = World->SpawnActor<AVDSCrashProp>(FVector(X, PoleY, 360.0f), FRotator(0.0f, PoleYaw, 0.0f), Params))
			{
				Pole->InitialiseBreakablePole();
				SpawnedProps.Add(Pole);
			}
		}
	}
}

FLinearColor AVDSHighwayArena::PaintColourForIndex(int32 Index)
{
	if (Index == 0) return FLinearColor(0.84f, 0.14f, 0.12f); // Hero red
	// Common car colours as linear values, the commonest repeated.
	const FLinearColor White(0.75f, 0.76f, 0.77f);
	const FLinearColor Silver(0.44f, 0.46f, 0.48f);
	const FLinearColor Grey(0.12f, 0.13f, 0.14f);
	const FLinearColor Black(0.012f, 0.012f, 0.014f);
	const FLinearColor Blue(0.015f, 0.07f, 0.28f);
	const FLinearColor Navy(0.006f, 0.015f, 0.07f);
	const FLinearColor Red(0.36f, 0.012f, 0.012f);
	const FLinearColor Green(0.012f, 0.07f, 0.035f);
	if (VDSColourStyle::IsVibrant())
	{
		// Stronger paint, with enough plain cars between that the road still looks real. Twelve too, as callers count on it.
		const FLinearColor Turquoise(0.0f, 0.34f, 0.40f);
		const FLinearColor Yellow(0.80f, 0.42f, 0.01f);
		const FLinearColor Orange(0.72f, 0.14f, 0.01f);
		const FLinearColor BrightBlue(0.01f, 0.12f, 0.55f);
		const FLinearColor Lime(0.22f, 0.42f, 0.02f);
		const FLinearColor Vibrant[] = { White, BrightBlue, Yellow, Silver, Turquoise, Grey, White, Orange, Black, BrightBlue, Turquoise, Lime };
		static_assert(UE_ARRAY_COUNT(Vibrant) == 12);
		return Vibrant[(Index - 1) % UE_ARRAY_COUNT(Vibrant)];
	}
	const FLinearColor Palette[] = { White, Grey, Black, Silver, Blue, Grey, White, Black, Red, Navy, Silver, Green };
	return Palette[(Index - 1) % UE_ARRAY_COUNT(Palette)];
}

bool AVDSHighwayArena::IsTestRun()
{
	float Speed = 0.0f;
	int32 Number = 0;
	FString Args;
	return FParse::Param(FCommandLine::Get(), TEXT("VDSAutoShowcase"))
		|| FParse::Param(FCommandLine::Get(), TEXT("VDSLayoutCheck"))
		|| FParse::Param(FCommandLine::Get(), TEXT("VDSSpeedTest"))
		|| FParse::Param(FCommandLine::Get(), TEXT("VDSPersonTest"))
		|| FParse::Param(FCommandLine::Get(), TEXT("VDSHandlingTest"))
		|| FParse::Value(FCommandLine::Get(), TEXT("VDSModeBot="), Args, false)
		|| FParse::Value(FCommandLine::Get(), TEXT("VDSTrafficTest="), Args, false)
		|| FParse::Value(FCommandLine::Get(), TEXT("VDSLayoutSpeed="), Speed)
		|| FParse::Value(FCommandLine::Get(), TEXT("VDSLayoutVehicles="), Number);
}

VDS::LayoutSettings AVDSHighwayArena::GetLayoutSettings(EVDSCrashPreset Preset)
{
	if (const VDS::LayoutSettings* Known = LayoutChoices.Find(Preset)) return *Known;

	VDS::LayoutSettings Settings = VDS::GetStandardSettings(LayoutOf(Preset));
	if (!IsTestRun())
	{
		UVDSPlayerSettings::Get()->GetLayoutChoice(LayoutOf(Preset), Settings);
	}
	float Speed = 0.0f;
	if (FParse::Value(FCommandLine::Get(), TEXT("VDSLayoutSpeed="), Speed)) Settings.SpeedKmh = Speed;
	FParse::Value(FCommandLine::Get(), TEXT("VDSLayoutVehicles="), Settings.Vehicles);
	Settings.SpeedKmh = VDS::ClampTrafficSpeed(Settings.SpeedKmh);
	Settings.Vehicles = VDS::ClampVehicleCount(Settings.Vehicles);
	return LayoutChoices.Add(Preset, Settings);
}

void AVDSHighwayArena::SetLayoutSettings(EVDSCrashPreset Preset, const VDS::LayoutSettings& Settings, bool bSave, bool bSaveBoth)
{
	const VDS::LayoutSettings Before = GetLayoutSettings(Preset);
	VDS::LayoutSettings Clamped;
	Clamped.SpeedKmh = VDS::ClampTrafficSpeed(Settings.SpeedKmh);
	Clamped.Vehicles = VDS::ClampVehicleCount(Settings.Vehicles);
	LayoutChoices.Add(Preset, Clamped);
	if (bSave && !IsTestRun())
	{
		// Only what has changed here is saved: the rest may have come from a loaded scene.
		VDS::LayoutSettings Kept = Clamped;
		if (!bSaveBoth)
		{
			VDS::LayoutSettings Saved = VDS::GetStandardSettings(LayoutOf(Preset));
			UVDSPlayerSettings::Get()->GetLayoutChoice(LayoutOf(Preset), Saved);
			Kept = VDS::MergeChangedSettings(Saved, Before, Clamped);
		}
		UVDSPlayerSettings::Get()->SetLayoutChoice(LayoutOf(Preset), Kept);
		VDSGraphics::Save();
	}
	if (Preset != ActivePreset) return;

	StagedTrafficSpeedMps = Clamped.SpeedKmh / 3.6f;
	// Held traffic takes the new speed when it is released.
	if (bTrafficHeld) return;
	for (const FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		AVDSDestructibleVehicle* V = Cast<AVDSDestructibleVehicle>(Def.Actor.Get());
		if (!V || !V->bAIControlled || FindFlowState(V)) continue;
		const float CruiseMps = StagedTrafficSpeedMps * Def.SpeedFactor;
		SetCruiseSpeed(V, CruiseMps);
	}
	// Vehicles sent after the player are not in the staged list.
	if (bFlowing)
	{
		// Each keeps its share of the speed. Runaways keep theirs whole.
		for (auto& Flow : FlowStates)
		{
			if (Flow.Value.bPlans) Flow.Value.WantedMps *= Clamped.SpeedKmh / Before.SpeedKmh;
		}
		return;
	}
	if (!bFeeding) return;
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (!V || !V->bAIControlled
			|| StagedVehicles.ContainsByPredicate([V](const FVDSStagedVehicleDef& Def) { return Def.Actor.Get() == V; })) continue;
		SetCruiseSpeed(V, StagedTrafficSpeedMps);
	}
}

void AVDSHighwayArena::RebuildSoon()
{
	GetWorldTimerManager().SetTimer(RelayoutTimer, this, &AVDSHighwayArena::ApplyWaitingRelayout, RelayoutQuietSec, false);
}

void AVDSHighwayArena::ApplyWaitingRelayout()
{
	if (!GetWorldTimerManager().IsTimerActive(RelayoutTimer)) return;
	GetWorldTimerManager().ClearTimer(RelayoutTimer);
	if (bIsStagingFrozen && NeedsRelayout())
	{
		RebuildFromStagedLayout(true);
	}
}

void AVDSHighwayArena::HoldTraffic()
{
	bTrafficHeld = true;
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (!V || !V->bAIControlled) continue;
		V->TargetCruiseSpeedMps = 0.0f;
		V->ChassisBox->SetPhysicsLinearVelocity(FVector::ZeroVector);
		V->ChassisBox->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	}
}

void AVDSHighwayArena::ReleaseHeldTraffic()
{
	if (!bTrafficHeld) return;
	bTrafficHeld = false;
	for (const FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		AVDSDestructibleVehicle* V = Cast<AVDSDestructibleVehicle>(Def.Actor.Get());
		if (!V || !V->bAIControlled) continue;
		V->TargetCruiseSpeedMps = StagedTrafficSpeedMps * Def.SpeedFactor;
		V->ChassisBox->WakeAllRigidBodies();
	}
}

bool AVDSHighwayArena::IsVehicleCountPending()
{
	return GetLayoutSettings(ActivePreset).Vehicles != BuiltSettings.Vehicles;
}

bool AVDSHighwayArena::NeedsRelayout()
{
	const int32 Layout = LayoutOf(ActivePreset);
	return IsVehicleCountPending() || !FMath::IsNearlyEqual(
		VDS::SpacingStretch(Layout, GetLayoutSettings(ActivePreset).SpeedKmh), VDS::SpacingStretch(Layout, BuiltSettings.SpeedKmh));
}

bool AVDSHighwayArena::IsAtStandardSettings() const
{
	const int32 Layout = LayoutOf(ActivePreset);
	const VDS::LayoutSettings Standard = VDS::GetStandardSettings(Layout);
	return BuiltSettings.Vehicles == Standard.Vehicles
		&& FMath::IsNearlyEqual(VDS::SpacingStretch(Layout, BuiltSettings.SpeedKmh), 1.0f)
		&& FMath::IsNearlyEqual(StagedTrafficSpeedMps * 3.6f, Standard.SpeedKmh, 0.1f);
}

void AVDSHighwayArena::PopulatePresetLayout(EVDSCrashPreset Preset, bool bKeepPlaced)
{
	TArray<FVDSStagedVehicleDef> PlacedVehicles;
	TArray<FVDSStagedPropDef> PlacedProps;
	if (bKeepPlaced)
	{
		PlacedVehicles = StagedVehicles.FilterByPredicate([](const FVDSStagedVehicleDef& Def) { return Def.bPlaced; });
		PlacedProps = StagedProps.FilterByPredicate([](const FVDSStagedPropDef& Def) { return Def.bPlaced; });
	}
	StagedVehicles.Reset();
	StagedProps.Reset();
	bLayoutEdited = PlacedVehicles.Num() + PlacedProps.Num() > 0;

	BuiltSettings = GetLayoutSettings(Preset);
	VDS::TrafficPlan Plan = VDS::DesignLayout(LayoutOf(Preset), BuiltSettings.Vehicles, BuiltSettings.SpeedKmh,
		static_cast<VDS::VehicleCategory>(HeroCategory));
	if (WantsFlowingTraffic(Preset)) VDS::OpenLanesForFlow(Plan);
	LoopMinX = Plan.LoopMinX;
	LoopLength = Plan.LoopLength;

	for (int32 i = 0; i < static_cast<int32>(Plan.Vehicles.size()); ++i)
	{
		const VDS::LayoutVehicle& Planned = Plan.Vehicles[i];
		FVDSStagedVehicleDef Def;
		Def.Location = FVector(Planned.X, Planned.Y, 105.0f);
		Def.YawDeg = Planned.YawDeg;
		Def.Category = static_cast<EVDSVehicleCategory>(Planned.Category);
		Def.SpeedFactor = Planned.SpeedShare;
		Def.bIsPlayer = Planned.bPlayer;
		Def.PaintColour = PaintColourForIndex(i);
		StagedVehicles.Add(Def);
	}

	// Choose each traffic vehicle's model and colour, the same way every time for a layout. No two near each other look alike.
	const FRandomStream Looks(7919 * (static_cast<int32>(Preset) + 1));
	for (int32 i = 0; i < StagedVehicles.Num(); ++i)
	{
		FVDSStagedVehicleDef& Def = StagedVehicles[i];
		if (Def.bIsPlayer) continue;
		Def.MeshVariant = AVDSDestructibleVehicle::PickTrafficMeshVariant(Def.Category, Looks);
		auto IsNearSameModel = [&](const FLinearColor* Colour)
		{
			for (int32 j = 0; j < i; ++j)
			{
				const FVDSStagedVehicleDef& Other = StagedVehicles[j];
				if (!Other.bIsPlayer && Other.Category == Def.Category && Other.MeshVariant == Def.MeshVariant
					&& FMath::Abs(Other.Location.X - Def.Location.X) < 3200.0 && FMath::Abs(Other.Location.Y - Def.Location.Y) < 500.0
					&& (!Colour || Other.PaintColour.Equals(*Colour))) return true;
			}
			return false;
		};
		// Two taxis or police cars look alike whatever their colour.
		if (AVDSDestructibleVehicle::HasFixedLivery(Def.Category, Def.MeshVariant) && IsNearSameModel(nullptr))
		{
			Def.MeshVariant = AVDSDestructibleVehicle::ResolveMeshVariant(Def.Category, 0);
		}
		const int32 FirstColour = Looks.RandRange(1, 12);
		for (int32 Try = 0; Try < 12; ++Try)
		{
			Def.PaintIndex = 1 + (FirstColour + Try) % 12;
			Def.PaintColour = PaintColourForIndex(Def.PaintIndex);
			if (!IsNearSameModel(&Def.PaintColour)) break;
		}
	}

	// Real body sizes are known now, so move things apart.
	std::vector<VDS::Size2> HalfSizes;
	for (const FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		HalfSizes.push_back(StagedHalfSize(Def, HeroCategory));
	}
	std::vector<VDS::LayoutBox> Taken;
	for (const FVDSStagedVehicleDef& Def : PlacedVehicles) Taken.push_back(StagedBox(Def, HeroCategory));
	for (const FVDSStagedPropDef& Def : PlacedProps) Taken.push_back(StagedBox(Def));
	VDS::SpaceLayout(Plan, HalfSizes, Taken);

	for (int32 i = 0; i < StagedVehicles.Num(); ++i)
	{
		StagedVehicles[i].Location = FVector(Plan.Vehicles[i].X, Plan.Vehicles[i].Y, 105.0f);
		StagedVehicles[i].YawDeg = Plan.Vehicles[i].YawDeg;
	}
	for (const VDS::LayoutProp& Planned : Plan.Props)
	{
		FVDSStagedPropDef Def;
		Def.PropType = static_cast<EVDSCrashPropType>(Planned.Type);
		Def.Location = FVector(Planned.X, Planned.Y, Planned.Type == VDS::LayoutPropType::Ramp ? 0.0f : 56.0f);
		Def.YawDeg = Planned.YawDeg;
		StagedProps.Add(Def);
	}
	StagedVehicles.Append(PlacedVehicles);
	StagedProps.Append(PlacedProps);
}

FString AVDSHighwayArena::ValidateStagedLayout() const
{
	VDS::TrafficPlan Plan;
	Plan.Layout = LayoutOf(ActivePreset);
	std::vector<VDS::Size2> HalfSizes;
	for (const FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		const VDS::LayoutBox Box = StagedBox(Def, HeroCategory);
		Plan.Vehicles.push_back({ Box.X, Box.Y, Box.YawDeg,
			static_cast<VDS::VehicleCategory>(Def.bIsPlayer ? HeroCategory : Def.Category), Def.SpeedFactor, Def.bIsPlayer });
		HalfSizes.push_back(Box.Half);
	}
	for (const FVDSStagedPropDef& Def : StagedProps)
	{
		const VDS::LayoutBox Box = StagedBox(Def);
		Plan.Props.push_back({ Box.X, Box.Y, Box.YawDeg, static_cast<VDS::LayoutPropType>(Def.PropType) });
	}
	const std::string Broken = VDS::ValidateLayout(Plan, HalfSizes, BuiltSettings.Vehicles);
	return FString(UTF8_TO_TCHAR(Broken.c_str()));
}

AVDSDestructibleVehicle* AVDSHighwayArena::BuildPreset(EVDSCrashPreset Preset, bool bFreezeForStaging)
{
	ActivePreset = Preset;
	ApplyRoadLayout();
	PopulatePresetLayout(Preset, false);
	return RebuildFromStagedLayout(bFreezeForStaging);
}

AVDSDestructibleVehicle* AVDSHighwayArena::BuildScenario(int32 VehicleCount)
{
	if (VehicleCount >= 80) ActivePreset = EVDSCrashPreset::StressPileup100;
	else if (VehicleCount >= 48) ActivePreset = EVDSCrashPreset::MegaConvoyRamps55;
	else if (VehicleCount >= 35) ActivePreset = EVDSCrashPreset::OncomingHeadOn40;
	else if (VehicleCount >= 22) ActivePreset = EVDSCrashPreset::RushHourGridlock30;
	else ActivePreset = EVDSCrashPreset::HighwayPileup15;

	return BuildPreset(ActivePreset, bIsStagingFrozen);
}

AVDSDestructibleVehicle* AVDSHighwayArena::RebuildFromStagedLayout(bool bFreezeForStaging)
{
	bIsStagingFrozen = bFreezeForStaging;
	if (bRoadBuilt && bUKBuilt != VDSUKMotorway::IsOn())
	{
		SwitchRoadDressing();
	}
	else if (CityDetailBuilt >= 0 && (CityDetailBuilt != CVarVDSCityDetail.GetValueOnGameThread() || CityTrimBuilt != WantedCityTrim(*GetWorld())))
	{
		BuildUrbanSkyline();
	}
	// This rebuild does whatever was waiting.
	GetWorldTimerManager().ClearTimer(RelayoutTimer);
	ClearVehicles();
	ClearProps();
	ClearDebris();

	UWorld* World = GetWorld();
	if (!World) return nullptr;

	// A new number of vehicles, or wider spacing for a higher speed, sets the traffic out again.
	if (NeedsRelayout())
	{
		PopulatePresetLayout(ActivePreset, true);
	}
	StagedTrafficSpeedMps = GetLayoutSettings(ActivePreset).SpeedKmh / 3.6f;

	// Loose limbs, blood and the injury report go; then anyone who was struck stands again.
	if (UVDSInjurySubsystem* Injury = World->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->ResetAll();
	}
	RespawnStruckPedestrians();

	if (UVDSScoringSubsystem* Scoring = World->GetSubsystem<UVDSScoringSubsystem>())
	{
		Scoring->ResetScoring();
	}
	if (UVDSScenarioSubsystem* Scenario = World->GetSubsystem<UVDSScenarioSubsystem>())
	{
		Scenario->LoadDefaultHighwayScenario(FMath::Max(2, StagedVehicles.Num()));
	}

	int32 DriverSeed = 1;
	for (FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		FVector SpawnLoc = Def.Location;
		if (Def.bIsPlayer)
		{
			const VDS::LayoutBox Start = ClearPlayerBox(Def);
			SpawnLoc.X = Start.X;
			SpawnLoc.Y = Start.Y;
		}
		if (AVDSDestructibleVehicle* Veh = SpawnStagedVehicle(Def, SpawnLoc, bFreezeForStaging, DriverSeed))
		{
			++DriverSeed;
			Def.Actor = Veh;
			if (Def.bIsPlayer) PlayerVehicle = Veh;
		}
	}

	for (FVDSStagedPropDef& PDef : StagedProps)
	{
		// At the exact place: the default box overlaps the road before the prop's own shape exists, and would lift it.
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AVDSCrashProp* Prop = World->SpawnActor<AVDSCrashProp>(PDef.Location, FRotator(0.0f, PDef.YawDeg, 0.0f), Params))
		{
			Prop->InitialiseProp(PDef.PropType);
			Prop->OnDebrisSpawned.AddDynamic(this, &AVDSHighwayArena::HandleDebrisSpawned);
			PDef.Actor = Prop;
			SpawnedProps.Add(Prop);
		}
	}

	ActiveVehicleCount = SpawnedVehicles.Num();
	ActivePropCount = SpawnedProps.Num();
	BuildRoadsideBarrels();
	FarTraffic->RebuildForLayout();
#if !UE_BUILD_SHIPPING
	ReportScenery();
#endif
	UpdateVehicleHeadlights();
	if (UVDSChallengeSubsystem* Challenge = World->GetSubsystem<UVDSChallengeSubsystem>())
	{
		if (bFreezeForStaging) Challenge->ClearRun();
		else Challenge->BeginRun(this);
	}
	return PlayerVehicle.Get();
}

AVDSDestructibleVehicle* AVDSHighwayArena::SpawnStagedVehicle(const FVDSStagedVehicleDef& Def, const FVector& Location, bool bFrozen, int32 DriverSeed)
{
	const EVDSVehicleCategory EffectiveCat = Def.bIsPlayer ? HeroCategory : Def.Category;
	const float CruiseMps = Def.bIsPlayer ? 0.0f : (StagedTrafficSpeedMps * Def.SpeedFactor);
	// Start at rest height: anything lower puts tall vehicles inside the road, and physics then throws them out.
	FVector SpawnLoc = Location;
	SpawnLoc.Z = AVDSDestructibleVehicle::GetRideHeightCm(EffectiveCat);
	const FTransform SpawnXform(FRotator(0.0f, Def.YawDeg, 0.0f), SpawnLoc);
	AVDSDestructibleVehicle* Veh = GetWorld()->SpawnActorDeferred<AVDSDestructibleVehicle>(
		AVDSDestructibleVehicle::StaticClass(),
		SpawnXform,
		this,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!Veh) return nullptr;

	// Pre-populate vehicle config before BeginPlay so it builds its exact category once (no redundant Car build).
	Veh->VehicleCategory = EffectiveCat;
	Veh->MeshVariant = Def.bIsPlayer ? AVDSDestructibleVehicle::GetPlayerMeshVariant(EffectiveCat) : Def.MeshVariant;
	Veh->bDestructibleSUV = Def.bIsPlayer && bHeroDestructible;
	Veh->BodyPaintColour = Def.PaintIndex >= 0 ? PaintColourForIndex(Def.PaintIndex) : Def.PaintColour;
	Veh->bAIControlled = !Def.bIsPlayer;
	Veh->TargetCruiseSpeedMps = CruiseMps;
	Veh->LaneCenterYCm = static_cast<float>(Def.bIsPlayer ? Def.Location.Y : Location.Y);
	Veh->RoadFrictionMultiplier = ActiveRoadFriction;
	UGameplayStatics::FinishSpawningActor(Veh, SpawnXform);
	Veh->PlaceOnRoad();

	Veh->SetDesiredHeading(Def.YawDeg, Def.bIsPlayer ? Def.Location : Location);
	Veh->SetStagingFrozen(bFrozen);
	UVDSDriverMeshComponent::AttachDriverToVehicle(Veh, Veh->ChassisBox, EffectiveCat, DriverSeed);
	if (!bFrozen && CruiseMps > 0.1f)
	{
		Veh->ChassisBox->SetPhysicsLinearVelocity(Veh->GetActorForwardVector() * (CruiseMps * 100.0f));
	}
	Veh->OnDebrisSpawned.AddDynamic(this, &AVDSHighwayArena::HandleDebrisSpawned);
	SpawnedVehicles.Add(Veh);
	return Veh;
}

VDS::LayoutBox AVDSHighwayArena::ClearPlayerBox(const FVDSStagedVehicleDef& Player) const
{
	std::vector<VDS::LayoutBox> Others;
	for (const FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		if (!Def.bIsPlayer) Others.push_back(StagedBox(Def, HeroCategory));
	}
	for (const FVDSStagedPropDef& Def : StagedProps) Others.push_back(StagedBox(Def));
	VDS::LayoutBox Box = StagedBox(Player, HeroCategory);
	VDS::MoveClear(LayoutOf(ActivePreset), Box, Others);
	return Box;
}

bool AVDSHighwayArena::FindFreshCarPlace(FVector& OutLocation) const
{
	const FVDSStagedVehicleDef* Def = StagedVehicles.FindByPredicate([](const FVDSStagedVehicleDef& Each) { return Each.bIsPlayer; });
	if (!Def) return false;
	// The start, or a little further back if a wreck has come to rest there.
	const VDS::LayoutBox Start = ClearPlayerBox(*Def);
	const FVector Back = -FRotator(0.0f, Def->YawDeg, 0.0f).Vector();
	for (int32 Try = 0; Try < 4; ++Try)
	{
		VDS::LayoutBox Box = Start;
		Box.X += static_cast<float>(Back.X) * 300.0f * Try; // T-Bone's side road ends 12 m behind the start
		Box.Y += static_cast<float>(Back.Y) * 300.0f * Try;
		if (Try > 0 && ActivePreset == EVDSCrashPreset::JunctionTBone && Box.Y - Box.Half.X < VDS::Road::SideRoadEndY) break;
		const bool bTaken = SpawnedVehicles.ContainsByPredicate([&](const AVDSDestructibleVehicle* V)
		{
			if (!IsValid(V) || V == PlayerVehicle.Get()) return false;
			FTransform Body;
			FVector Half;
			V->GetStrikeBox(Body, Half);
			const VDS::LayoutBox Other{ static_cast<float>(Body.GetLocation().X), static_cast<float>(Body.GetLocation().Y),
				static_cast<float>(Body.Rotator().Yaw), { static_cast<float>(Half.X), static_cast<float>(Half.Y) } };
			return VDS::BoxesTouch(Box, Other, 50.0f);
		}) || SpawnedProps.ContainsByPredicate([&Box](const AVDSCrashProp* Prop)
		{
			return IsValid(Prop) && FVector::Dist2D(Prop->GetActorLocation(), FVector(Box.X, Box.Y, 0.0)) < 450.0;
		});
		if (bTaken) continue;
		OutLocation = FVector(Box.X, Box.Y, 0.0);
		return true;
	}
	return false;
}

AVDSDestructibleVehicle* AVDSHighwayArena::ReplacePlayerVehicle(const FVector& Location)
{
	FVDSStagedVehicleDef* Def = StagedVehicles.FindByPredicate([](const FVDSStagedVehicleDef& Each) { return Each.bIsPlayer; });
	if (!Def) return nullptr;
	// The old one first: the destructible SUV changes how physics runs when it is made and when it goes.
	if (AVDSDestructibleVehicle* Old = PlayerVehicle.Get())
	{
		ClearVDSBlood(*Old);
		SpawnedVehicles.Remove(Old);
		StoppedAtEnd.Remove(Old);
		Old->Destroy();
		++DestroyedSinceCollect;
	}
	PlayerVehicle = SpawnStagedVehicle(*Def, Location, false, SpawnedVehicles.Num() + 1);
	Def->Actor = PlayerVehicle.Get();
	ActiveVehicleCount = SpawnedVehicles.Num();
	if (!PlayerVehicle.IsValid()) return nullptr;
	if (UVDSChallengeSubsystem* Challenge = GetWorld()->GetSubsystem<UVDSChallengeSubsystem>())
	{
		Challenge->ForgetVehicle(PlayerVehicle->GetUniqueID());
		Challenge->NoteFreshCar();
	}
	if (UVDSScoringSubsystem* Scoring = GetWorld()->GetSubsystem<UVDSScoringSubsystem>()) Scoring->ForgetVehicle(PlayerVehicle->GetUniqueID());
	UpdateVehicleHeadlights();
	// What was sent after the last car is far from the start by now.
	if (bFeeding)
	{
		FreshTrafficLeft = VDS::FreshTrafficVehicles;
		bFreshWaits = true;
		GetWorldTimerManager().SetTimerForNextTick(this, &AVDSHighwayArena::SendFreshTraffic);
	}
	return PlayerVehicle.Get();
}

void AVDSHighwayArena::StartDrivingPhase()
{
	ApplyWaitingRelayout();
	bIsStagingFrozen = false;
	for (int32 i = 0; i < SpawnedVehicles.Num(); ++i)
	{
		AVDSDestructibleVehicle* V = SpawnedVehicles[i];
		if (!V) continue;
		V->SetStagingFrozen(false);
		if (V->bAIControlled && V->TargetCruiseSpeedMps > 0.1f)
		{
			V->ChassisBox->SetPhysicsLinearVelocity(V->GetActorForwardVector() * (V->TargetCruiseSpeedMps * 100.0f));
		}
	}
	UpdateVehicleHeadlights();
	if (UVDSChallengeSubsystem* Challenge = GetWorld()->GetSubsystem<UVDSChallengeSubsystem>())
	{
		Challenge->BeginRun(this);
	}
}

void AVDSHighwayArena::FreezeAllForStaging()
{
	bIsStagingFrozen = true;
	ReleaseHeldTraffic();
	CancelRunawayWave();
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (V) V->SetStagingFrozen(true);
	}
	if (UVDSChallengeSubsystem* Challenge = GetWorld()->GetSubsystem<UVDSChallengeSubsystem>())
	{
		Challenge->ClearRun();
	}
}

int32 AVDSHighwayArena::GetHeroChoiceCount()
{
	return UVDSSoftBodyComponent::IsAvailable() ? 6 : 5;
}

FString AVDSHighwayArena::GetHeroChoiceName(int32 Choice)
{
	return Choice == 5 ? FString(TEXT("Destructible SUV")) : StaticEnum<EVDSVehicleCategory>()->GetDisplayNameTextByValue(Choice).ToString();
}

int32 AVDSHighwayArena::GetHeroChoice() const
{
	return bHeroDestructible ? 5 : static_cast<int32>(HeroCategory);
}

void AVDSHighwayArena::SetHeroChoice(int32 Choice)
{
	bHeroDestructible = Choice == 5 && UVDSSoftBodyComponent::IsAvailable();
	HeroCategory = Choice == 5 ? EVDSVehicleCategory::SUV : static_cast<EVDSVehicleCategory>(FMath::Clamp(Choice, 0, 4));
}

void AVDSHighwayArena::CycleHeroVehicleCategory()
{
	SetHeroChoice((GetHeroChoice() + 1) % GetHeroChoiceCount());

	for (FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		if (Def.bIsPlayer)
		{
			Def.Category = HeroCategory;
		}
	}
	if (PlayerVehicle.IsValid())
	{
		const bool bWasSoft = PlayerVehicle->HasSoftBody();
		PlayerVehicle->bDestructibleSUV = bHeroDestructible;
		PlayerVehicle->ConfigureVehicle(HeroCategory, FLinearColor(0.84f, 0.14f, 0.12f), false, 0.0f, static_cast<float>(PlayerVehicle->GetActorLocation().Y),
			AVDSDestructibleVehicle::GetPlayerMeshVariant(HeroCategory));
		// A bigger vehicle may no longer fit where the last one stood.
		const FVDSStagedVehicleDef* Player = StagedVehicles.FindByPredicate([](const FVDSStagedVehicleDef& Def) { return Def.bIsPlayer; });
		if (bIsStagingFrozen && Player)
		{
			const VDS::LayoutBox Start = ClearPlayerBox(*Player);
			PlayerVehicle->SetActorLocation(FVector(Start.X, Start.Y, PlayerVehicle->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		}
		// The soft SUV's centre is far lower than the others', so changing to or from it on the move needs this too.
		if (bIsStagingFrozen || bWasSoft || PlayerVehicle->HasSoftBody()) PlayerVehicle->PlaceOnRoad();
		PlayerVehicle->SetStagingFrozen(bIsStagingFrozen);
		UVDSDriverMeshComponent* Driver = UVDSDriverMeshComponent::AttachDriverToVehicle(PlayerVehicle.Get(), PlayerVehicle->ChassisBox, HeroCategory, 1);
		if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
		{
			Injury->ForgetDriver(Driver);
		}
		UpdateVehicleHeadlights();
	}
}

void AVDSHighwayArena::SpawnRunawayConvoyWave()
{
	UWorld* World = GetWorld();
	if (!World) return;
	ApplyWaitingRelayout();
	if (PendingWave.Num() > 0) return; // the last wave is still arriving

	const float LaneYs[4] = { -540.0f, -180.0f, 180.0f, 540.0f };
	const EVDSVehicleCategory WaveCats[4] = {
		EVDSVehicleCategory::Lorry,
		EVDSVehicleCategory::SUV,
		EVDSVehicleCategory::Bus,
		EVDSVehicleCategory::Lorry
	};

	const float SpawnBaseX = PlayerVehicle.IsValid()
		? FMath::Clamp(static_cast<float>(PlayerVehicle->GetActorLocation().X) - 3600.0f, VDS::Road::MinX + 3000.0f, VDS::Road::MaxX - 3000.0f)
		: -2400.0f;

	for (int32 i = 0; i < 4; ++i)
	{
		// Only the lanes that drive the player's way.
		if (VDS::LaneHeadingDeg(LayoutOf(ActivePreset), i) != 0.0f) continue;
		const FVector Wanted(SpawnBaseX - i * 280.0f, LaneYs[i], AVDSDestructibleVehicle::GetRideHeightCm(WaveCats[i]));
		PendingWave.Add({ WaveCats[i], Wanted, i });
	}
	WaveFramesLeft = 0;
	SpawnNextWaveVehicle();
}

void AVDSHighwayArena::SpawnNextWaveVehicle()
{
	UWorld* World = GetWorld();
	if (!World || PendingWave.Num() == 0) return;

	if (WaveFramesLeft > 0)
	{
		--WaveFramesLeft;
		WaveTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AVDSHighwayArena::SpawnNextWaveVehicle);
		return;
	}

	const FWaveVehicle Next = PendingWave[0];
	PendingWave.RemoveAt(0);
	const float LaneY = static_cast<float>(Next.Location.Y);

	// Move back to a clear place in the lane, stopping while a lorry still fits on the road.
	// Looked for now, as traffic has moved since the wave was called.
	constexpr double MinSpawnX = VDS::Road::MinX + 1000.0f;
	const double HalfLength = AVDSDestructibleVehicle::GetBodyHalfSizeCm(Next.Category).X;
	auto IsClear = [&](double X)
	{
		for (const AVDSDestructibleVehicle* Other : SpawnedVehicles)
		{
			if (Other && FMath::Abs(Other->GetActorLocation().Y - LaneY) < 300.0
				&& FMath::Abs(Other->GetActorLocation().X - X)
					< HalfLength + AVDSDestructibleVehicle::GetBodyHalfSizeCm(Other->VehicleCategory, Other->MeshVariant).X + 50.0) return false;
		}
		for (const AVDSCrashProp* Prop : SpawnedProps)
		{
			if (Prop && FMath::Abs(Prop->GetActorLocation().Y - LaneY) < 300.0
				&& FMath::Abs(Prop->GetActorLocation().X - X) < HalfLength + 420.0) return false;
		}
		return true;
	};
	FVector Loc = Next.Location;
	Loc.X = FMath::Max(Loc.X, MinSpawnX);
	while (Loc.X > MinSpawnX && !IsClear(Loc.X)) Loc.X -= 100.0;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	AVDSDestructibleVehicle* V = IsClear(Loc.X) ? World->SpawnActor<AVDSDestructibleVehicle>(Loc, FRotator::ZeroRotator, Params) : nullptr;
	if (V)
	{
		V->RoadFrictionMultiplier = ActiveRoadFriction;
		V->ConfigureVehicle(Next.Category, PaintColourForIndex(SpawnedVehicles.Num() + Next.Slot + 1), true, WaveSpeedMps, LaneY);
		V->PlaceOnRoad();
		V->SetDesiredHeading(0.0f, Loc);
		V->SetStagingFrozen(false);
		UVDSDriverMeshComponent::AttachDriverToVehicle(V, V->ChassisBox, Next.Category, SpawnedVehicles.Num() + Next.Slot + 7);
		V->ChassisBox->SetPhysicsLinearVelocity(FVector(WaveSpeedMps * 100.0f, 0.0f, 0.0f));
		V->SetHeadlightsEnabled(true, 32000.0f);
		AddFlowState(V, WaveSpeedMps).bPlans = false;
		V->OnDebrisSpawned.AddDynamic(this, &AVDSHighwayArena::HandleDebrisSpawned);
		SpawnedVehicles.Add(V);
		ActiveVehicleCount = SpawnedVehicles.Num();
	}

	if (PendingWave.Num() > 0)
	{
		WaveFramesLeft = WaveFrameGap - 1;
		WaveTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AVDSHighwayArena::SpawnNextWaveVehicle);
	}
}

void AVDSHighwayArena::CancelRunawayWave()
{
	PendingWave.Reset();
	GetWorldTimerManager().ClearTimer(WaveTimer);
}

void AVDSHighwayArena::ResetAllVehiclesAndDebris()
{
	RebuildFromStagedLayout(bIsStagingFrozen);
}

AVDSDestructibleVehicle* AVDSHighwayArena::SpawnEditorVehicleAt(const FVector& WorldLoc, float YawDeg, EVDSVehicleCategory Category, int32 Variant)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	// Sideways vehicles act as parked roadblocks; forward/oncoming vehicles cruise along their heading.
	// Those on a side or slip road stay parked, as they would drive off it.
	const bool bOnCarriageway = FMath::Abs(WorldLoc.Y) <= HighwayHalfW
		|| (WorldLoc.Y >= VDS::Road::FarMinY && WorldLoc.Y <= VDS::Road::FarMaxY);
	const bool bForwardOrOncoming = bOnCarriageway
		&& (FMath::Abs(FMath::FindDeltaAngleDegrees(YawDeg, 0.0f)) <= 35.0f ||
			FMath::Abs(FMath::FindDeltaAngleDegrees(YawDeg, 180.0f)) <= 35.0f);
	const float SpeedFactor = bForwardOrOncoming ? 1.0f : 0.0f;
	const FVector SpawnLoc = FVector(WorldLoc.X, WorldLoc.Y, AVDSDestructibleVehicle::GetRideHeightCm(Category));
	const int32 PaintIndex = SpawnedVehicles.Num() + 1;
	const FLinearColor Paint = PaintColourForIndex(PaintIndex);
	Variant = PlacedVariant(Category, Variant, SpawnedVehicles.Num());

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	if (AVDSDestructibleVehicle* Veh = World->SpawnActor<AVDSDestructibleVehicle>(SpawnLoc, FRotator(0.0f, YawDeg, 0.0f), Params))
	{
		Veh->RoadFrictionMultiplier = ActiveRoadFriction;
		Veh->ConfigureVehicle(Category, Paint, true, StagedTrafficSpeedMps * SpeedFactor, static_cast<float>(SpawnLoc.Y), Variant);
		Veh->PlaceOnRoad();
		Veh->SetDesiredHeading(YawDeg, SpawnLoc);
		Veh->SetStagingFrozen(bIsStagingFrozen);
		UVDSDriverMeshComponent::AttachDriverToVehicle(Veh, Veh->ChassisBox, Category, SpawnedVehicles.Num() + 3);
		Veh->OnDebrisSpawned.AddDynamic(this, &AVDSHighwayArena::HandleDebrisSpawned);
		SpawnedVehicles.Add(Veh);

		FVDSStagedVehicleDef Def;
		Def.Location = SpawnLoc;
		Def.YawDeg = YawDeg;
		Def.Category = Category;
		Def.MeshVariant = Variant;
		Def.SpeedFactor = SpeedFactor;
		Def.bIsPlayer = false;
		Def.PaintColour = Paint;
		Def.PaintIndex = PaintIndex;
		Def.bPlaced = true;
		Def.Actor = Veh;
		StagedVehicles.Add(Def);
		bLayoutEdited = true;

		ActiveVehicleCount = SpawnedVehicles.Num();
		UpdateVehicleHeadlights();
		return Veh;
	}
	return nullptr;
}

AVDSCrashProp* AVDSHighwayArena::SpawnEditorPropAt(const FVector& WorldLoc, float YawDeg, EVDSCrashPropType PropType)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	const float ZOffset = (PropType == EVDSCrashPropType::LaunchRamp) ? 0.0f : 56.0f;
	const FVector SpawnLoc(WorldLoc.X, WorldLoc.Y, ZOffset);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AVDSCrashProp* Prop = World->SpawnActor<AVDSCrashProp>(SpawnLoc, FRotator(0.0f, YawDeg, 0.0f), Params))
	{
		Prop->InitialiseProp(PropType);
		Prop->OnDebrisSpawned.AddDynamic(this, &AVDSHighwayArena::HandleDebrisSpawned);
		SpawnedProps.Add(Prop);

		FVDSStagedPropDef Def;
		Def.Location = SpawnLoc;
		Def.YawDeg = YawDeg;
		Def.PropType = PropType;
		Def.bPlaced = true;
		Def.Actor = Prop;
		StagedProps.Add(Def);
		bLayoutEdited = true;

		ActivePropCount = SpawnedProps.Num();
		return Prop;
	}
	return nullptr;
}

bool AVDSHighwayArena::PlaceStagedObject(EVDSStagingBrush Brush, const FVector& ViewLocation, const FVector& ViewDirection, float TurnDeg, FString& OutMessage)
{
	// The aim goes through vehicles and props to the road surface, so nothing lands on a roof.
	const double Distance = ViewDirection.Z < -0.01 ? -ViewLocation.Z / ViewDirection.Z : -1.0;
	if (Distance <= 0.0 || Distance > MaxAimCm)
	{
		OutMessage = TEXT("Aim at the road");
		return false;
	}
	const FVector Aim = ViewLocation + ViewDirection * Distance;

	ApplyWaitingRelayout();
	const int32 Layout = LayoutOf(ActivePreset);
	// Brushes run through the vehicle categories and then the prop types, in order.
	const bool bVehicle = Brush < EVDSStagingBrush::LaunchRamp;
	const EVDSVehicleCategory Category = static_cast<EVDSVehicleCategory>(Brush);
	const EVDSCrashPropType PropType = static_cast<EVDSCrashPropType>(
		bVehicle ? 0 : static_cast<uint8>(Brush) - static_cast<uint8>(EVDSStagingBrush::LaunchRamp));

	VDS::LayoutBox Box;
	Box.Half = bVehicle ? VehicleHalfSize(Category, PickPlacedVariant(Category, SpawnedVehicles.Num()))
		: VDS::GetPropHalfSize(static_cast<VDS::LayoutPropType>(PropType));
	Box.X = static_cast<float>(Aim.X);
	Box.Y = static_cast<float>(Aim.Y);
	VDS::FitPlacement(Layout, TurnDeg, Box);

	if (!PlaceAt(Brush, Box.X, Box.Y, Box.YawDeg))
	{
		OutMessage = TEXT("That place is taken");
		return false;
	}
	OutMessage = bVehicle ? FString::Printf(TEXT("Placed vehicle (Yaw %.0f deg)"), Box.YawDeg)
		: FString::Printf(TEXT("Placed %s"), *StaticEnum<EVDSCrashPropType>()->GetDisplayNameTextByValue(static_cast<int64>(PropType)).ToString());
	return true;
}

bool AVDSHighwayArena::PlaceAt(EVDSStagingBrush Brush, float X, float Y, float YawDeg, int32 Variant)
{
	ApplyWaitingRelayout();
	const bool bVehicle = Brush < EVDSStagingBrush::LaunchRamp;
	const EVDSVehicleCategory Category = static_cast<EVDSVehicleCategory>(Brush);
	const EVDSCrashPropType PropType = static_cast<EVDSCrashPropType>(
		bVehicle ? 0 : static_cast<uint8>(Brush) - static_cast<uint8>(EVDSStagingBrush::LaunchRamp));

	VDS::LayoutBox Box;
	Box.Half = bVehicle ? VehicleHalfSize(Category, PlacedVariant(Category, Variant, SpawnedVehicles.Num()))
		: VDS::GetPropHalfSize(static_cast<VDS::LayoutPropType>(PropType));
	Box.X = X;
	Box.Y = Y;
	Box.YawDeg = YawDeg;

	constexpr float GapCm = 10.0f;
	bool bTaken = StagedVehicles.ContainsByPredicate([this, &Box](const FVDSStagedVehicleDef& Def)
		{
			VDS::LayoutBox Other = StagedBox(Def, HeroCategory);
			// The player's vehicle may have been moved off its set place.
			const AActor* Actor = Def.Actor.Get();
			if (Def.bIsPlayer && Actor)
			{
				Other.X = static_cast<float>(Actor->GetActorLocation().X);
				Other.Y = static_cast<float>(Actor->GetActorLocation().Y);
			}
			return VDS::BoxesTouch(Box, Other, GapCm);
		})
		|| StagedProps.ContainsByPredicate([&Box](const FVDSStagedPropDef& Def) { return VDS::BoxesTouch(Box, StagedBox(Def), GapCm); });
	float DividerY = 0.0f;
	if (VDS::GetContraflowDivider(LayoutOf(ActivePreset), DividerY) && VDS::BoxesTouch(Box, WorksBarrierBox(), GapCm))
	{
		bTaken = true;
	}
	// The roadside lamp posts and barrels.
	auto Touches = [&Box](const AActor& Actor, float Half)
	{
		const FVector At = Actor.GetActorLocation();
		return VDS::BoxesTouch(Box, { static_cast<float>(At.X), static_cast<float>(At.Y), 0.0f, { Half, Half } }, GapCm);
	};
	for (const AVDSCrashProp* Prop : SpawnedProps)
	{
		if (Prop && Prop->bIsBreakablePole && Touches(*Prop, 16.0f)) bTaken = true;
	}
	for (const TWeakObjectPtr<AVDSDebrisPiece>& Barrel : RoadsideBarrels)
	{
		if (Barrel.IsValid() && Touches(*Barrel.Get(), 34.0f)) bTaken = true;
	}
	if (bTaken) return false;

	const FVector Place(Box.X, Box.Y, 0.0f);
	if (bVehicle) return SpawnEditorVehicleAt(Place, Box.YawDeg, Category, Variant) != nullptr;
	return SpawnEditorPropAt(Place, Box.YawDeg, PropType) != nullptr;
}

float AVDSHighwayArena::GetTrafficFrontX() const
{
	float Front = 0.0f;
	for (const FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		if (Def.bIsPlayer) continue;
		const VDS::OrientedBox Box = VDS::MakeRoadBox(StagedBox(Def, HeroCategory));
		Front = FMath::Max(Front, Box.Centre.x + FMath::Abs(Box.Axis[0].x) * Box.Half.x + FMath::Abs(Box.Axis[1].x) * Box.Half.y);
	}
	return Front;
}

bool AVDSHighwayArena::TouchesSetPiece(const VDS::OrientedBox& Box, float GapCm) const
{
	for (const FVDSStagedPropDef& Def : StagedProps)
	{
		const AActor* Actor = Def.Actor.Get();
		if (!Actor || (!Def.bPlaced && Def.PropType != EVDSCrashPropType::HazardDrumCluster)) continue;
		// Where it is now, since it may have been shoved.
		const FVector At = Actor->GetActorLocation();
		VDS::LayoutBox Prop = StagedBox(Def);
		Prop.X = static_cast<float>(At.X);
		Prop.Y = static_cast<float>(At.Y);
		Prop.YawDeg = static_cast<float>(Actor->GetActorRotation().Yaw);
		VDS::OrientedBox Other = VDS::MakeRoadBox(Prop);
		// Only the plan matters: a car over a ramp is touching it.
		Other.Centre.z = Box.Centre.z;
		if (VDS::BoxesWithin(Box, Other, GapCm)) return true;
	}
	return false;
}

bool AVDSHighwayArena::RemoveNearestVehicle(const FVector& WorldLoc, float MaxDistanceCm)
{
	return RemoveNearestStagedActor(WorldLoc, MaxDistanceCm);
}

bool AVDSHighwayArena::RemoveNearestStagedActor(const FVector& WorldLoc, float MaxDistanceCm, bool bPlacedOnly)
{
	ApplyWaitingRelayout();
	int32 BestVehIdx = INDEX_NONE;
	int32 BestPropIdx = INDEX_NONE;
	float BestDistSq = MaxDistanceCm * MaxDistanceCm;
	auto IsPlaced = [this](const AActor* Actor)
	{
		return StagedVehicles.ContainsByPredicate([Actor](const FVDSStagedVehicleDef& Def) { return Def.bPlaced && Def.Actor.Get() == Actor; })
			|| StagedProps.ContainsByPredicate([Actor](const FVDSStagedPropDef& Def) { return Def.bPlaced && Def.Actor.Get() == Actor; });
	};

	for (int32 i = 0; i < SpawnedVehicles.Num(); ++i)
	{
		AVDSDestructibleVehicle* V = SpawnedVehicles[i];
		if (!V || V == PlayerVehicle.Get() || (bPlacedOnly && !IsPlaced(V))) continue;
		const float DistSq = FVector::DistSquared(V->GetActorLocation(), WorldLoc);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestVehIdx = i;
			BestPropIdx = INDEX_NONE;
		}
	}

	for (int32 i = 0; i < SpawnedProps.Num(); ++i)
	{
		AVDSCrashProp* P = SpawnedProps[i];
		if (!P || (bPlacedOnly && !IsPlaced(P))) continue;
		const float DistSq = FVector::DistSquared(P->GetActorLocation(), WorldLoc);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestPropIdx = i;
			BestVehIdx = INDEX_NONE;
		}
	}

	if (BestVehIdx != INDEX_NONE)
	{
		AVDSDestructibleVehicle* Removed = SpawnedVehicles[BestVehIdx];
		StagedVehicles.RemoveAll([Removed](const FVDSStagedVehicleDef& Def) { return Def.Actor.Get() == Removed; });
		Removed->Destroy();
		SpawnedVehicles.RemoveAt(BestVehIdx);
		CountDestroyedVehicles(1);
		ActiveVehicleCount = SpawnedVehicles.Num();
		bLayoutEdited = true;
		return true;
	}

	if (BestPropIdx != INDEX_NONE)
	{
		AVDSCrashProp* Removed = SpawnedProps[BestPropIdx];
		StagedProps.RemoveAll([Removed](const FVDSStagedPropDef& Def) { return Def.Actor.Get() == Removed; });
		Removed->Destroy();
		SpawnedProps.RemoveAt(BestPropIdx);
		ActivePropCount = SpawnedProps.Num();
		bLayoutEdited = true;
		return true;
	}

	return false;
}

void AVDSHighwayArena::CycleWeather()
{
	const uint8 Next = (static_cast<uint8>(ActiveWeather) + 1) % 4;
	ApplyWeather(static_cast<EVDSWeatherCondition>(Next));
}

void AVDSHighwayArena::ApplyWeather(EVDSWeatherCondition Weather)
{
	ActiveWeather = Weather;
	ApplyEnvironmentLighting();
}

void AVDSHighwayArena::CycleTimeOfDay()
{
	const uint8 Next = (static_cast<uint8>(ActiveTimeOfDay) + 1) % 4;
	ApplyTimeOfDay(static_cast<EVDSTimeOfDay>(Next));
}

void AVDSHighwayArena::ApplyTimeOfDay(EVDSTimeOfDay TimeOfDay)
{
	ActiveTimeOfDay = TimeOfDay;
	ApplyEnvironmentLighting();
}

void AVDSHighwayArena::ApplyForcedConditions()
{
	const int32 WantedTime = FMath::Clamp(CVarVDSForceTime.GetValueOnGameThread(), -1, 3);
	const int32 WantedWeather = FMath::Clamp(CVarVDSForceWeather.GetValueOnGameThread(), -1, 3);
	if (WantedTime == ForcedTime && WantedWeather == ForcedWeather) return;
	if (ForcedTime < 0) TimeBeforeForced = ActiveTimeOfDay;
	if (ForcedWeather < 0) WeatherBeforeForced = ActiveWeather;
	ActiveTimeOfDay = WantedTime >= 0 ? static_cast<EVDSTimeOfDay>(WantedTime) : TimeBeforeForced;
	ActiveWeather = WantedWeather >= 0 ? static_cast<EVDSWeatherCondition>(WantedWeather) : WeatherBeforeForced;
	ForcedTime = WantedTime;
	ForcedWeather = WantedWeather;
	ApplyEnvironmentLighting();
}

void AVDSHighwayArena::ApplyEnvironmentLighting()
{
	float SunIntensity = 5.2f;
	float Pitch = -14.0f;
	float Yaw = -32.0f;
	FLinearColor SunCol(1.0f, 0.78f, 0.56f);
	float SkyIntensity = 1.0f;
	float FogDensity = 0.012f;
	float GantryIntensity = 18000.0f;

	switch (ActiveTimeOfDay)
	{
	case EVDSTimeOfDay::Noon:
		Pitch = -56.0f; Yaw = -28.0f; SunIntensity = 5.4f; SunCol = FLinearColor(1.0f, 0.98f, 0.94f); SkyIntensity = 1.15f; FogDensity = 0.0032f; GantryIntensity = 0.0f;
		break;
	case EVDSTimeOfDay::GoldenHour:
		Pitch = -17.0f; Yaw = -38.0f; SunIntensity = 3.45f; SunCol = FLinearColor(1.0f, 0.84f, 0.66f); SkyIntensity = 0.88f; FogDensity = 0.0040f; GantryIntensity = 0.0f;
		break;
	case EVDSTimeOfDay::Dusk:
		Pitch = -4.5f; Yaw = -45.0f; SunIntensity = 1.5f; SunCol = FLinearColor(0.98f, 0.48f, 0.30f); SkyIntensity = 0.48f; FogDensity = 0.011f; GantryIntensity = 65000.0f;
		break;
	case EVDSTimeOfDay::Midnight:
		Pitch = 35.0f; Yaw = -45.0f; SunIntensity = 0.28f; SunCol = FLinearColor(0.45f, 0.58f, 0.92f); SkyIntensity = 0.22f; FogDensity = 0.012f; GantryIntensity = 115000.0f;
		break;
	}

	const TOptional<FVDSColourStyle> Style = VDSColourStyle::Get(ActiveTimeOfDay, ActiveWeather);
	if (Style)
	{
		Pitch = Style->SunPitch; Yaw = Style->SunYaw; SunIntensity = Style->SunIntensity; SunCol = Style->SunColour; FogDensity = Style->FogDensity;
	}

	float AsphaltWetness = 0.0f;
	switch (ActiveWeather)
	{
	case EVDSWeatherCondition::Clear:
		ActiveRoadFriction = 0.92f;
		AsphaltWetness = 0.0f;
		break;
	case EVDSWeatherCondition::Overcast:
		ActiveRoadFriction = 0.84f; SunIntensity *= 0.45f; FogDensity += 0.012f; AsphaltWetness = 0.25f;
		break;
	case EVDSWeatherCondition::Rain:
		ActiveRoadFriction = 0.56f; SunIntensity *= 0.36f; FogDensity += 0.028f; GantryIntensity = FMath::Max(GantryIntensity, 60000.0f); AsphaltWetness = 0.85f;
		break;
	case EVDSWeatherCondition::Fog:
		ActiveRoadFriction = 0.76f; SunIntensity *= 0.38f; FogDensity += 0.075f; GantryIntensity = FMath::Max(GantryIntensity, 75000.0f); AsphaltWetness = 0.35f;
		break;
	}

	if (AsphaltMID)
	{
		AsphaltMID->SetScalarParameterValue(TEXT("Wetness"), AsphaltWetness);
	}

	// The lit windows of the towers and of the far-off boxes.
	ApplyWindowGlow();

	if (SunLight.IsValid())
	{
		SunLight->SetActorRotation(FRotator(Pitch, Yaw, 0.0f));
		SunLight->GetLightComponent()->SetIntensity(SunIntensity);
		SunLight->GetLightComponent()->SetLightColor(SunCol);
	}
	// More sky light by day, so that shaded cars and barriers keep their colour. Dusk and night stay as dark as they are.
	SkyFillApplied = CVarVDSSkyFill.GetValueOnGameThread();
	// The extra light comes from a blue sky, so it is warmed, or what is in shade turns blue.
	FLinearColor SkyColour = FLinearColor::White;
	if (Style)
	{
		SkyColour = Style->SkyLightColour;
		SkyIntensity = Style->SkyLight * FMath::Max(0.0f, SkyFillApplied);
	}
	else if (ActiveTimeOfDay == EVDSTimeOfDay::Noon)
	{
		SkyColour = FLinearColor(1.0f, 0.88f, 0.74f);
		SkyIntensity *= 2.0f * FMath::Max(0.0f, SkyFillApplied);
	}
	else if (ActiveTimeOfDay == EVDSTimeOfDay::GoldenHour)
	{
		SkyColour = FLinearColor(1.0f, 0.94f, 0.86f);
		SkyIntensity *= 3.0f * FMath::Max(0.0f, SkyFillApplied);
	}
	if (SkyLight.IsValid())
	{
		SkyLight->GetLightComponent()->SetRealTimeCapture(CVarVDSRealTimeSky.GetValueOnGameThread() != 0);
		SkyLight->GetLightComponent()->SetIntensity(SkyIntensity);
		SkyLight->GetLightComponent()->SetLightColor(SkyColour);
	}
	FVDSLookInput Look;
	Look.Time = ActiveTimeOfDay;
	Look.Weather = ActiveWeather;
	Look.Wetness = AsphaltWetness;
	Look.Sun = SunLight.IsValid() ? Cast<UDirectionalLightComponent>(SunLight->GetLightComponent()) : nullptr;
	Look.Clouds = VolumetricCloud.Get();
	Look.RoadLamps = GantryLights;
	Look.Roads = { AsphaltMID };
	WorldLook->Apply(Look);
	// Last, so that it sees the new sky.
	if (SkyLight.IsValid()) SkyLight->GetLightComponent()->RecaptureSky();
	if (HeightFog.IsValid() && HeightFog->GetComponent())
	{
		HeightFog->GetComponent()->SetFogDensity(FogDensity);
		HeightFog->GetComponent()->SetVolumetricFog(true);
	}
	// Higher lamps need more light to reach the road.
	if (bUKBuilt) GantryIntensity *= FMath::Square(VDS::UK::LampZ / 800.0f);
	const bool bGantryOn = GantryIntensity > 100.0f;
	for (USpotLightComponent* Spot : GantryLights)
	{
		if (Spot)
		{
			Spot->SetIntensity(GantryIntensity);
			Spot->SetVisibility(bGantryOn);
		}
	}

	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (V) V->RoadFrictionMultiplier = ActiveRoadFriction;
	}
	UpdateVehicleHeadlights();
	FarTraffic->UpdateLamps();

	if (UWorld* World = GetWorld())
	{
		if (UVDSScenarioSubsystem* Scenario = World->GetSubsystem<UVDSScenarioSubsystem>())
		{
			Scenario->SetEnvironment(ActiveWeather, 14.5f, ActiveRoadFriction);
		}
	}
}

void AVDSHighwayArena::UpdateVehicleHeadlights()
{
	const bool bNeedLights =
		ActiveTimeOfDay == EVDSTimeOfDay::Dusk ||
		ActiveTimeOfDay == EVDSTimeOfDay::Midnight ||
		ActiveWeather == EVDSWeatherCondition::Rain ||
		ActiveWeather == EVDSWeatherCondition::Fog;

	const float Intensity = (ActiveTimeOfDay == EVDSTimeOfDay::Midnight) ? 58000.0f
		: (ActiveTimeOfDay == EVDSTimeOfDay::Dusk ? 40000.0f : 22000.0f);

	TArray<AVDSDestructibleVehicle*> Vehicles;
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (V) Vehicles.Add(V);
	}
	// Vehicles sent after the player come last in the list, so then the lights go to the nearest that still drive.
	if ((bFeeding || bFlowing) && PlayerVehicle.IsValid())
	{
		const FVector Player = PlayerVehicle->GetActorLocation();
		Vehicles.StableSort([&Player](const AVDSDestructibleVehicle& A, const AVDSDestructibleVehicle& B)
		{
			if (A.bYieldedToPhysics != B.bYieldedToPhysics) return !A.bYieldedToPhysics;
			return FVector::DistSquared(A.GetActorLocation(), Player) < FVector::DistSquared(B.GetActorLocation(), Player);
		});
	}
	int32 EnabledCount = 0;
	for (AVDSDestructibleVehicle* V : Vehicles)
	{
		const bool bEnable = bNeedLights && (!V->bAIControlled || EnabledCount < 12);
		V->SetHeadlightsEnabled(bEnable, Intensity);
		if (bEnable && V->bAIControlled) ++EnabledCount;
	}
}

VDS::SavedScene AVDSHighwayArena::CaptureScene(int32 Mode)
{
	ApplyWaitingRelayout();
	const VDS::LayoutSettings Settings = GetLayoutSettings(ActivePreset);
	VDS::SavedScene Scene;
	Scene.Mode = Mode;
	Scene.Layout = LayoutOf(ActivePreset);
	Scene.SpeedKmh = Settings.SpeedKmh;
	Scene.Vehicles = Settings.Vehicles;
	Scene.Hero = GetHeroChoice();
	Scene.TimeOfDay = static_cast<int32>(ActiveTimeOfDay);
	Scene.Weather = static_cast<int32>(ActiveWeather);
	auto Add = [&Scene](int32 Brush, const FVector& Location, float YawDeg, int32 Variant)
	{
		Scene.Objects.push_back({ Brush, static_cast<float>(Location.X), static_cast<float>(Location.Y),
			static_cast<float>(FRotator::NormalizeAxis(YawDeg)), Variant });
	};
	for (const FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		if (Def.bPlaced) Add(static_cast<int32>(Def.Category), Def.Location, Def.YawDeg, Def.MeshVariant);
	}
	for (const FVDSStagedPropDef& Def : StagedProps)
	{
		if (Def.bPlaced) Add(static_cast<int32>(EVDSStagingBrush::LaunchRamp) + static_cast<int32>(Def.PropType), Def.Location, Def.YawDeg, -1);
	}
	return Scene;
}

bool AVDSHighwayArena::PlaceSavedObject(const VDS::SceneObject& Object)
{
	const EVDSStagingBrush Brush = static_cast<EVDSStagingBrush>(Object.Brush);
	const bool bVehicle = Brush < EVDSStagingBrush::LaunchRamp;
	const EVDSVehicleCategory Category = static_cast<EVDSVehicleCategory>(Object.Brush);

	VDS::LayoutBox Box;
	Box.Half = bVehicle ? VehicleHalfSize(Category, PlacedVariant(Category, Object.Variant, SpawnedVehicles.Num()))
		: VDS::GetPropHalfSize(static_cast<VDS::LayoutPropType>(Object.Brush - static_cast<int32>(EVDSStagingBrush::LaunchRamp)));
	Box.X = Object.X;
	Box.Y = Object.Y;
	Box.YawDeg = Object.YawDeg;
	VDS::MoveOntoRoad(LayoutOf(ActivePreset), Box);
	return PlaceAt(Brush, Box.X, Box.Y, Object.YawDeg, Object.Variant);
}

int32 AVDSHighwayArena::PlaceSavedObjects(const std::vector<VDS::SceneObject>& Objects)
{
	auto PlaceAll = [this, &Objects]()
	{
		int32 Placed = 0;
		for (const VDS::SceneObject& Object : Objects)
		{
			if (PlaceSavedObject(Object)) ++Placed;
		}
		return Placed;
	};
	int32 Placed = PlaceAll();
	if (Placed == static_cast<int32>(Objects.size())) return Placed;

	// A change of number or speed sets traffic out round what has been placed, so a scene saved after one may not fit
	// the fresh layout. Place the objects on an empty road, then set the traffic out round them.
	ClearVehicles();
	ClearProps();
	StagedVehicles.RemoveAll([](const FVDSStagedVehicleDef& Def) { return !Def.bIsPlayer; });
	StagedProps.Reset();
	Placed = PlaceAll();
	PopulatePresetLayout(ActivePreset, true);
	RebuildFromStagedLayout(true);
	return Placed;
}

void AVDSHighwayArena::HandleDebrisSpawned(AVDSDebrisPiece* Piece)
{
	if (!Piece) return;
	ActiveDebris.Add(Piece);
	while (ActiveDebris.Num() > MaxPooledDebris)
	{
		if (ActiveDebris[0])
		{
			ActiveDebris[0]->Destroy();
		}
		ActiveDebris.RemoveAt(0);
	}
}

void AVDSHighwayArena::ClearVehicles()
{
	CancelRunawayWave();
	FarTraffic->ClearCars();
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (V) V->Destroy();
	}
	CountDestroyedVehicles(SpawnedVehicles.Num());
	SpawnedVehicles.Reset();
	PlayerVehicle.Reset();
	StoppedAtEnd.Reset();
	bTrafficHeld = false;
	bFeeding = false;
	FreshTrafficLeft = 0;
	bFreshWaits = false;
	bFlowing = false;
	FlowDrivers = 0;
	FlowStates.Reset();
}

void AVDSHighwayArena::CountDestroyedVehicles(int32 Number)
{
	DestroyedSinceCollect += Number;
	if (DestroyedSinceCollect > DestroyedPerCollect && GEngine)
	{
		GEngine->ForceGarbageCollection(true);
		DestroyedSinceCollect = 0;
	}
}

void AVDSHighwayArena::ClearProps()
{
	for (AVDSCrashProp* P : SpawnedProps)
	{
		if (P) P->Destroy();
	}
	SpawnedProps.Reset();
	ActivePropCount = 0;
}

void AVDSHighwayArena::ClearDebris()
{
	for (AVDSDebrisPiece* D : ActiveDebris)
	{
		if (D) D->Destroy();
	}
	ActiveDebris.Reset();
	if (UWorld* World = GetWorld())
	{
		if (UVDSCrashFXSubsystem* FX = World->GetSubsystem<UVDSCrashFXSubsystem>())
		{
			FX->ClearAllFX();
		}
	}
}

void AVDSHighwayArena::SpawnFleetFromSubsystem()
{
	RebuildFromStagedLayout(bIsStagingFrozen);
}
