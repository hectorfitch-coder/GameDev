#include "VDSHighwayArena.h"
#include "VDSChallengeSubsystem.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSCrashProp.h"
#include "VDSDebrisPiece.h"
#include "VDSDestructibleVehicle.h"
#include "VDSDriverHelper.h"
#include "VDSInjurySubsystem.h"
#include "VDSRagdollComponent.h"
#include "VDSScenarioSubsystem.h"
#include "VDSScoringSubsystem.h"
#include "VDSSoftBody.h"
#include "VDSUrbanPedestrian.h"
#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "TimerManager.h"

namespace
{
	// All in world cm. +X is the direction of traffic and -Y is the near side, where the side and slip roads join.
	constexpr float HighwayHalfW = 1000.0f;
	// Older presets were laid out on a 16 m road. Their vehicles, barrels and posts keep those positions.
	constexpr float LegacyHalfW = 800.0f;
	constexpr float EmbankmentToeY = 4500.0f;
	constexpr float SideRoadEndY = -4400.0f;

	// Junction T-Bone: the hero drives +Y in the left-hand lane of a two-lane side road.
	constexpr float TBoneHeroX = 8000.0f;
	constexpr float TBoneHeroY = -3200.0f;
	constexpr float SideRoadCentreX = TBoneHeroX - 250.0f;
	constexpr float SideRoadHalfW = 500.0f;
	constexpr float SideRoadGapHalfW = 600.0f;

	// Slip-Road Merge: a single-lane on-ramp whose centreline crosses the highway edge at MergeX.
	constexpr float MergeX = 7000.0f;
	constexpr float SlipYawDeg = 15.0f;
	constexpr float SlipHalfW = 350.0f;
	constexpr float SlipRunUp = 2500.0f;
	constexpr float MergeTaperCm = 2600.0f;

	// Junction traffic goes round a loop of this length, which keeps each lane's spacing and gaps.
	constexpr float TrafficLoopMinX = -8000.0f;
	constexpr float TrafficLoopLength = 24000.0f;

	constexpr float RoadblockPastJunctionCm = 6000.0f;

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

	FTransform GetHeroStart(EVDSCrashPreset Preset)
	{
		if (Preset == EVDSCrashPreset::JunctionTBone)
		{
			return FTransform(FRotator(0.0f, 90.0f, 0.0f), FVector(TBoneHeroX, TBoneHeroY, 105.0f));
		}
		if (Preset == EVDSCrashPreset::SlipRoadMerge)
		{
			const float Angle = FMath::DegreesToRadians(SlipYawDeg);
			return FTransform(FRotator(0.0f, SlipYawDeg, 0.0f),
				FVector(MergeX - SlipRunUp * FMath::Cos(Angle), -HighwayHalfW - SlipRunUp * FMath::Sin(Angle), 105.0f));
		}
		return FTransform(FVector(0.0f, -180.0f, 105.0f));
	}
}

static TAutoConsoleVariable<int32> CVarVDSRoadPeople(
	TEXT("vds.RoadPeople"), 1,
	TEXT("0: people only on pavements and bridges. 1: also on the hard shoulders. 2: also crossing the carriageway. Applies on the next rebuild."));

AVDSHighwayArena::AVDSHighwayArena()
{
	PrimaryActorTick.bCanEverTick = false;

	RoadCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("RoadCollision"));
	RoadCollision->InitBoxExtent(FVector(RoadLengthCm * 0.5f, 6000.0f, 50.0f));
	RoadCollision->SetRelativeLocation(FVector(RoadLengthCm * 0.35f, 0.0f, -50.0f));
	RoadCollision->SetCollisionProfileName(TEXT("BlockAll"));
	SetRootComponent(RoadCollision);

	LeftBarrierCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("LeftBarrierCollision"));
	LeftBarrierCollision->SetupAttachment(RoadCollision);
	LeftBarrierCollision->InitBoxExtent(FVector(RoadLengthCm * 0.5f, 45.0f, 80.0f));
	LeftBarrierCollision->SetRelativeLocation(FVector(0.0f, -RoadWidthCm * 0.5f - 45.0f, 110.0f));
	LeftBarrierCollision->SetCollisionProfileName(TEXT("BlockAll"));

	RightBarrierCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("RightBarrierCollision"));
	RightBarrierCollision->SetupAttachment(RoadCollision);
	RightBarrierCollision->InitBoxExtent(FVector(RoadLengthCm * 0.5f, 45.0f, 80.0f));
	RightBarrierCollision->SetRelativeLocation(FVector(0.0f, RoadWidthCm * 0.5f + 45.0f, 110.0f));
	RightBarrierCollision->SetCollisionProfileName(TEXT("BlockAll"));

	LeftBarrierBeyondGapCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("LeftBarrierBeyondGapCollision"));
	LeftBarrierBeyondGapCollision->SetupAttachment(RoadCollision);
	LeftBarrierBeyondGapCollision->InitBoxExtent(FVector(100.0f, 45.0f, 80.0f));
	LeftBarrierBeyondGapCollision->SetRelativeLocation(FVector(0.0f, -RoadWidthCm * 0.5f - 45.0f, 110.0f));
	LeftBarrierBeyondGapCollision->SetCollisionProfileName(TEXT("BlockAll"));
	LeftBarrierBeyondGapCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// The foot of the drawn embankments, so nothing drives into them.
	LeftEmbankmentCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("LeftEmbankmentCollision"));
	RightEmbankmentCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("RightEmbankmentCollision"));
	for (UBoxComponent* Bank : { LeftEmbankmentCollision.Get(), RightEmbankmentCollision.Get() })
	{
		Bank->SetupAttachment(RoadCollision);
		Bank->InitBoxExtent(FVector(RoadLengthCm * 0.5f, 100.0f, 80.0f));
		Bank->SetRelativeLocation(FVector(0.0f, (Bank == LeftEmbankmentCollision.Get() ? -1.0f : 1.0f) * (EmbankmentToeY + 100.0f), 110.0f));
		Bank->SetCollisionProfileName(TEXT("BlockAll"));
	}

	RoadVisualMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RoadVisualMesh"));
	RoadVisualMesh->SetupAttachment(RoadCollision);
	RoadVisualMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 50.0f));
	RoadVisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RoadVisualMesh->bUseAsyncCooking = false;

	// The same places and sizes as the visuals in BuildHighwayGeometry.
	{
		const float HalfLen = RoadLengthCm * 0.5f;
		const float HalfW = RoadWidthCm * 0.5f;
		auto AddPersonOnly = [this](const FVector& Centre, const FVector& Half)
		{
			UBoxComponent* Box = CreateDefaultSubobject<UBoxComponent>(FName(*FString::Printf(TEXT("PersonOnlyCollider%d"), PersonOnlyColliders.Num())));
			Box->SetupAttachment(RoadVisualMesh);
			Box->InitBoxExtent(Half);
			Box->SetRelativeLocation(Centre);
			Box->SetCollisionObjectType(ECC_WorldStatic);
			Box->SetCollisionResponseToAllChannels(ECR_Ignore);
			Box->SetCollisionResponseToChannel(ECC_VDSPerson, ECR_Block);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Box->SetGenerateOverlapEvents(false);
			PersonOnlyColliders.Add(Box);
		};
		AddPersonOnly(FVector(0.0f, -HalfW - 480.0f, 8.0f), FVector(HalfLen, 395.0f, 8.0f));
		AddPersonOnly(FVector(0.0f,  HalfW + 480.0f, 8.0f), FVector(HalfLen, 395.0f, 8.0f));
		for (const float WorldX : { 2600.0f, 9600.0f, 17600.0f })
		{
			const float LX = WorldX - RoadLengthCm * 0.35f;
			AddPersonOnly(FVector(LX, 0.0f, 702.0f), FVector(210.0f, HalfW + 520.0f, 18.0f));
			AddPersonOnly(FVector(LX - 196.0f, 0.0f, 756.0f), FVector(14.0f, HalfW + 520.0f, 36.0f));
			AddPersonOnly(FVector(LX + 196.0f, 0.0f, 756.0f), FVector(14.0f, HalfW + 520.0f, 36.0f));
		}
	}

	// 10 MegaLights-ready gantry highway spotlights (5 gantries x 2 downward lamps).
	const float GantryXs[5] = { -16500.0f, -7500.0f, 1500.0f, 10500.0f, 19500.0f };
	for (int32 g = 0; g < 5; ++g)
	{
		for (int32 s = 0; s < 2; ++s)
		{
			const FName LightName(*FString::Printf(TEXT("GantryLight_%d_%d"), g, s));
			USpotLightComponent* Spot = CreateDefaultSubobject<USpotLightComponent>(LightName);
			Spot->SetupAttachment(RoadVisualMesh);
			Spot->SetRelativeLocation(FVector(GantryXs[g], (s == 0) ? -420.0f : 420.0f, 750.0f));
			Spot->SetRelativeRotation(FRotator(-82.0f, 0.0f, 0.0f));
			Spot->SetInnerConeAngle(28.0f);
			Spot->SetOuterConeAngle(58.0f);
			Spot->SetAttenuationRadius(3200.0f);
			Spot->SetLightColor(FLinearColor(1.0f, 0.88f, 0.68f));
			Spot->SetIntensity(0.0f);
			Spot->SetCastShadows(true);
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
	BuildHighwayGeometry();
	BuildUrbanSkyline();
	BuildStreetFurniture();
	SpawnUrbanPedestrians();
	EnsureLightingActors();
	ApplyEnvironmentLighting();
	GetWorldTimerManager().SetTimer(TrafficRecycleTimer, this, &AVDSHighwayArena::RecycleTraffic, 0.25f, true);
}

void AVDSHighwayArena::ApplyRoadLayout()
{
	// The older presets share one road, so switching between them changes nothing.
	const bool bSame = RoadLayoutPreset == ActivePreset || (!HasSideRoad(RoadLayoutPreset) && !HasSideRoad(ActivePreset));
	RoadLayoutPreset = ActivePreset;
	if (bSame) return;

	BuildHighwayGeometry();
	BuildStreetFurniture();
	SpawnUrbanPedestrians();
	ApplyEnvironmentLighting(); // the asphalt material instance was recreated
}

float AVDSHighwayArena::GetRoadblockLineX() const
{
	return (ActivePreset == EVDSCrashPreset::SlipRoadMerge ? MergeX : SideRoadCentreX) + RoadblockPastJunctionCm;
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

void AVDSHighwayArena::RecycleTraffic()
{
	if (bIsStagingFrozen || !HasSideRoad(ActivePreset)) return;

	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (!V || !V->bAIControlled || V->bYieldedToPhysics || V->TargetCruiseSpeedMps <= 0.1f) continue;
		const FVector Loc = V->GetActorLocation();
		if (Loc.X < TrafficLoopMinX + TrafficLoopLength || FMath::Abs(Loc.Y) > HighwayHalfW
			|| FMath::Abs(V->GetActorRotation().Yaw) > 20.0f) continue;
		// Never take a car away near the player, unless it is about to run off the end of the road.
		if (PlayerVehicle.IsValid() && Loc.X < 48000.0
			&& FMath::Abs(Loc.X - PlayerVehicle->GetActorLocation().X) < 10000.0) continue;

		const FVector NewLoc(Loc.X - TrafficLoopLength, V->LaneCenterYCm, Loc.Z);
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

void AVDSHighwayArena::BuildHighwayGeometry()
{
	struct FHighwaySectionBuf
	{
		TArray<FVector> Verts;
		TArray<int32> Tris;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FLinearColor> Colors;
		TArray<FProcMeshTangent> Tangents;
	};

	// 0: Urban park/verge ground, 1: Asphalt deck, 2: Lane lines, 3: Concrete barriers & retaining walls,
	// 4: Steel gantries & pedestrian railings, 5: Motorway signs, 6: Elevated sidewalks & overpass decks,
	// 7: Emissive lamp/overpass light strips.
	FHighwaySectionBuf Secs[8];

	// Corners are local to RoadVisualMesh.
	auto AddFace = [&](int32 SecIdx, const FVector& P0, const FVector& P1, const FVector& P2, const FVector& P3,
		const FVector& FaceNormal, const FLinearColor& Col, float UVScale)
	{
		FHighwaySectionBuf& S = Secs[SecIdx];
		auto AddQuad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N)
		{
			const int32 Base = S.Verts.Num();
			S.Verts.Add(A); S.Verts.Add(B); S.Verts.Add(C); S.Verts.Add(D);
			const FVector TangentDir = (B - A).GetSafeNormal();
			for (int32 i = 0; i < 4; ++i)
			{
				const FVector P = S.Verts[Base + i];
				const FVector2D UV = (FMath::Abs(N.Z) > 0.5f)
					? FVector2D(P.X * UVScale, P.Y * UVScale)
					: (FMath::Abs(N.X) > 0.5f ? FVector2D(P.Y * UVScale, P.Z * UVScale) : FVector2D(P.X * UVScale, P.Z * UVScale));
				S.Normals.Add(N);
				S.Colors.Add(Col);
				S.UVs.Add(UV);
				S.Tangents.Add(FProcMeshTangent(TangentDir, false));
			}
			S.Tris.Add(Base); S.Tris.Add(Base + 2); S.Tris.Add(Base + 1);
			S.Tris.Add(Base); S.Tris.Add(Base + 3); S.Tris.Add(Base + 2);
		};
		AddQuad(P0, P1, P2, P3, FaceNormal);
	};

	auto AddBox = [&](int32 SecIdx, const FVector& Center, const FVector& Half, const FLinearColor& Col, float UVScale = 0.004f)
	{
		auto AddQuad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N)
		{
			AddFace(SecIdx, Center + A, Center + B, Center + C, Center + D, N, Col, UVScale);
		};
		// UE5 front-face winding (clockwise in left-handed space): outward normal == cross(B-A, C-A).
		AddQuad({ Half.X,-Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { 1, 0, 0 });
		AddQuad({-Half.X, Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, {-1, 0, 0 });
		AddQuad({ Half.X, Half.Y,-Half.Z }, {-Half.X, Half.Y,-Half.Z }, {-Half.X, Half.Y, Half.Z }, { Half.X, Half.Y, Half.Z }, { 0, 1, 0 });
		AddQuad({-Half.X,-Half.Y,-Half.Z }, { Half.X,-Half.Y,-Half.Z }, { Half.X,-Half.Y, Half.Z }, {-Half.X,-Half.Y, Half.Z }, { 0,-1, 0 });
		AddQuad({-Half.X,-Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { Half.X, Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, { 0, 0, 1 });
		AddQuad({-Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, { 0, 0,-1 });
	};

	const float HalfLen = RoadLengthCm * 0.5f;
	const float HalfW = RoadWidthCm * 0.5f;
	// RoadVisualMesh is offset by RoadCollision's relative X (+21000 cm), so local X = world X - 21000 cm.
	const float ArenaOffsetX = RoadLengthCm * 0.35f;
	const float MinX = ArenaOffsetX - HalfLen;
	const float MaxX = ArenaOffsetX + HalfLen;
	const EVDSCrashPreset Layout = RoadLayoutPreset;

	// A solid with a sloping or angled top: four corners in world XY (Z = top), with sides down to BottomZ.
	auto AddSlab = [&](int32 SecIdx, FVector A, FVector B, FVector C, FVector D, float BottomZ, const FLinearColor& Col, float UVScale = 0.004f)
	{
		A.X -= ArenaOffsetX; B.X -= ArenaOffsetX; C.X -= ArenaOffsetX; D.X -= ArenaOffsetX;
		if (FVector::CrossProduct(B - A, C - A).Z < 0.0)
		{
			Swap(B, D);
		}
		FVector Top = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		if (Top.IsNearlyZero()) Top = FVector::UpVector;
		AddFace(SecIdx, A, B, C, D, Top, Col, UVScale);
		const FVector Corners[4] = { A, B, C, D };
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector P = Corners[i];
			const FVector Q = Corners[(i + 1) % 4];
			const FVector N = FVector(Q.Y - P.Y, P.X - Q.X, 0.0).GetSafeNormal();
			AddFace(SecIdx, FVector(P.X, P.Y, BottomZ), FVector(Q.X, Q.Y, BottomZ), Q, P, N, Col, UVScale);
		}
	};

	// A painted line between two points on the road.
	auto AddLine = [&](const FVector2D& From, const FVector2D& To, float HalfWidth, const FLinearColor& Col)
	{
		const FVector2D Dir = (To - From).GetSafeNormal();
		const FVector2D Side = FVector2D(-Dir.Y, Dir.X) * HalfWidth;
		AddSlab(2, FVector(From.X - Side.X, From.Y - Side.Y, 1.7f), FVector(To.X - Side.X, To.Y - Side.Y, 1.7f),
			FVector(To.X + Side.X, To.Y + Side.Y, 1.7f), FVector(From.X + Side.X, From.Y + Side.Y, 1.7f), 0.3f, Col);
	};

	// A straight run along the road, given in world X.
	auto AddRun = [&](int32 SecIdx, float X0, float X1, float Y, float Z, float HalfY, float HalfZ, const FLinearColor& Col, float UVScale = 0.004f)
	{
		if (X1 - X0 > 1.0f)
		{
			AddBox(SecIdx, FVector((X0 + X1) * 0.5f - ArenaOffsetX, Y, Z), FVector((X1 - X0) * 0.5f, HalfY, HalfZ), Col, UVScale);
		}
	};
	// The same on the near side, broken where the side or slip road passes through.
	auto AddNearRun = [&](int32 SecIdx, float CentreY, float Z, float HalfY, float HalfZ, const FLinearColor& Col, float UVScale = 0.004f)
	{
		float GapMin = 0.0f, GapMax = 0.0f;
		if (GetNearSideGap(Layout, CentreY - HalfY, CentreY + HalfY, GapMin, GapMax))
		{
			AddRun(SecIdx, MinX, GapMin, -CentreY, Z, HalfY, HalfZ, Col, UVScale);
			AddRun(SecIdx, GapMax, MaxX, -CentreY, Z, HalfY, HalfZ, Col, UVScale);
		}
		else
		{
			AddRun(SecIdx, MinX, MaxX, -CentreY, Z, HalfY, HalfZ, Col, UVScale);
		}
	};
	auto InNearGap = [&](float WorldX, float InnerY, float OuterY)
	{
		float GapMin = 0.0f, GapMax = 0.0f;
		return GetNearSideGap(Layout, InnerY, OuterY, GapMin, GapMax) && WorldX > GapMin - 20.0f && WorldX < GapMax + 20.0f;
	};

	// Section 0: Open grass, with embankments closing in both sides of the motorway.
	const FLinearColor GrassCol(0.22f, 0.25f, 0.22f);
	AddBox(0, FVector(0.0f, 0.0f, -10.0f), FVector(HalfLen * 1.8f, 32000.0f, 6.0f), GrassCol, 0.0012f);
	for (float Side = -1.0f; Side <= 1.0f; Side += 2.0f)
	{
		AddSlab(0, FVector(MinX, Side * EmbankmentToeY, 0.0f), FVector(MaxX, Side * EmbankmentToeY, 0.0f),
			FVector(MaxX, Side * 5600.0f, 450.0f), FVector(MinX, Side * 5600.0f, 450.0f), -10.0f, GrassCol, 0.0012f);
		AddSlab(0, FVector(MinX, Side * 5600.0f, 450.0f), FVector(MaxX, Side * 5600.0f, 450.0f),
			FVector(MaxX, Side * 6600.0f, 450.0f), FVector(MinX, Side * 6600.0f, 450.0f), -10.0f, GrassCol, 0.0012f);
	}

	// Section 1: Asphalt motorway surface (top at Z=0).
	AddBox(1, FVector(0.0f, 0.0f, -2.0f), FVector(HalfLen, HalfW, 2.0f), FLinearColor(0.08f, 0.085f, 0.095f), 0.0025f);

	// Section 2: Yellow hard-shoulder lines + white dashed lane dividers (vertex-coloured PBR).
	const FLinearColor ShoulderCol(0.92f, 0.72f, 0.12f);
	const FLinearColor DashCol(0.92f, 0.92f, 0.94f);
	AddBox(2, FVector(0.0f, 725.0f, 1.0f), FVector(HalfLen, 13.0f, 0.7f), ShoulderCol);
	{
		// The near-side line becomes a broken one across the mouth of a joining road.
		float GapMin = 0.0f, GapMax = 0.0f;
		if (GetNearSideGap(Layout, HalfW, HalfW, GapMin, GapMax))
		{
			const float BrokenMax = (Layout == EVDSCrashPreset::SlipRoadMerge) ? GapMax + 2600.0f : GapMax;
			AddRun(2, MinX, GapMin, -725.0f, 1.0f, 13.0f, 0.7f, ShoulderCol);
			AddRun(2, BrokenMax, MaxX, -725.0f, 1.0f, 13.0f, 0.7f, ShoulderCol);
			for (float X = GapMin; X < BrokenMax - 100.0f; X += 300.0f)
			{
				AddRun(2, X, X + 150.0f, -725.0f, 1.0f, 13.0f, 0.7f, DashCol);
			}
		}
		else
		{
			AddRun(2, MinX, MaxX, -725.0f, 1.0f, 13.0f, 0.7f, ShoulderCol);
		}
	}
	for (float X = -HalfLen + 400.0f; X < HalfLen - 400.0f; X += 1200.0f)
	{
		for (float Y : { -360.0f, 0.0f, 360.0f })
		{
			AddBox(2, FVector(X, Y, 1.0f), FVector(280.0f, 10.0f, 0.7f), DashCol);
		}
	}

	if (Layout == EVDSCrashPreset::JunctionTBone)
	{
		const float X0 = SideRoadCentreX - SideRoadHalfW;
		const float X1 = SideRoadCentreX + SideRoadHalfW;
		AddSlab(1, FVector(X0, SideRoadEndY, 0.0f), FVector(X1, SideRoadEndY, 0.0f),
			FVector(X1, -HalfW, 0.0f), FVector(X0, -HalfW, 0.0f), -4.0f, FLinearColor(0.08f, 0.085f, 0.095f), 0.0025f);
		for (float X : { X0 + 25.0f, X1 - 25.0f })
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
			for (float X = SideRoadCentreX; X < X1 - 60.0f; X += 110.0f)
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
	else if (Layout == EVDSCrashPreset::SlipRoadMerge)
	{
		const float Angle = FMath::DegreesToRadians(SlipYawDeg);
		const float HalfAlongX = SlipHalfW / FMath::Sin(Angle);
		const float EndX = MergeX - (-HalfW - SideRoadEndY) / FMath::Tan(Angle);
		AddSlab(1, FVector(EndX - HalfAlongX, SideRoadEndY, 0.0f), FVector(EndX + HalfAlongX, SideRoadEndY, 0.0f),
			FVector(MergeX + HalfAlongX, -HalfW, 0.0f), FVector(MergeX - HalfAlongX, -HalfW, 0.0f), -4.0f, FLinearColor(0.08f, 0.085f, 0.095f), 0.0025f);
		const float Inset = HalfAlongX - 90.0f;
		AddLine(FVector2D(EndX - Inset, SideRoadEndY), FVector2D(MergeX - Inset, -HalfW), 10.0f, DashCol);
		AddLine(FVector2D(EndX + Inset, SideRoadEndY), FVector2D(MergeX + Inset, -HalfW), 10.0f, DashCol);
		// Merge taper: the outer edge runs across the hard shoulder into the nearside lane.
		AddLine(FVector2D(MergeX + Inset, -HalfW), FVector2D(MergeX + HalfAlongX + MergeTaperCm, -725.0f), 10.0f, DashCol);
	}

	// Section 3: Concrete barriers along both hard shoulders (1.05m tall).
	const FLinearColor ConcreteCol(0.46f, 0.48f, 0.51f);
	AddNearRun(3, HalfW + 45.0f, 52.5f, 45.0f, 52.5f, ConcreteCol);
	AddBox(3, FVector(0.0f, HalfW + 45.0f, 52.5f), FVector(HalfLen, 45.0f, 52.5f), ConcreteCol, 0.004f);

	// Section 6: Narrow footways behind both barriers (top at Z = +16cm). Grass lies beyond them.
	const FLinearColor SidewalkCol(0.28f, 0.30f, 0.33f);
	const FLinearColor KerbStripCol(0.20f, 0.22f, 0.25f);
	AddNearRun(6, HalfW + 255.0f, 8.0f, 165.0f, 8.0f, SidewalkCol, 0.0035f);
	AddBox(6, FVector(0.0f, HalfW + 255.0f, 8.0f), FVector(HalfLen, 165.0f, 8.0f), SidewalkCol, 0.0035f);

	// Concrete expansion seams along both footways for grounded scale.
	for (float X = -HalfLen + 1000.0f; X < HalfLen - 1000.0f; X += 450.0f)
	{
		if (!InNearGap(X + ArenaOffsetX, HalfW + 90.0f, HalfW + 420.0f))
		{
			AddBox(6, FVector(X, -HalfW - 255.0f, 16.4f), FVector(6.0f, 165.0f, 0.5f), KerbStripCol, 0.004f);
		}
		AddBox(6, FVector(X, HalfW + 255.0f, 16.4f), FVector(6.0f, 165.0f, 0.5f), KerbStripCol, 0.004f);
	}

	// Pedestrian safety steel guardrails along the inner edge of both footways.
	const FLinearColor SteelCol(0.32f, 0.35f, 0.39f);
	AddNearRun(4, HalfW + 102.0f, 112.0f, 4.0f, 4.0f, SteelCol, 0.006f);
	AddBox(4, FVector(0.0f, HalfW + 102.0f, 112.0f), FVector(HalfLen, 4.0f, 4.0f), SteelCol, 0.006f);
	for (float X = -HalfLen + 1000.0f; X < HalfLen - 1000.0f; X += 600.0f)
	{
		if (!InNearGap(X + ArenaOffsetX, HalfW + 98.0f, HalfW + 106.0f))
		{
			AddBox(4, FVector(X, -HalfW - 102.0f, 64.0f), FVector(4.0f, 4.0f, 48.0f), SteelCol, 0.006f);
		}
		AddBox(4, FVector(X, HalfW + 102.0f, 64.0f), FVector(4.0f, 4.0f, 48.0f), SteelCol, 0.006f);
	}

	// Barrier collision matches what is drawn, gap included.
	{
		auto PlaceNearBarrier = [&](UBoxComponent* Box, float X0, float X1)
		{
			Box->SetBoxExtent(FVector((X1 - X0) * 0.5f, 45.0f, 80.0f));
			Box->SetRelativeLocation(FVector((X0 + X1) * 0.5f - ArenaOffsetX, -HalfW - 45.0f, 110.0f));
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		};
		float GapMin = 0.0f, GapMax = 0.0f;
		if (GetNearSideGap(Layout, HalfW, HalfW + 90.0f, GapMin, GapMax))
		{
			PlaceNearBarrier(LeftBarrierCollision, MinX, GapMin);
			PlaceNearBarrier(LeftBarrierBeyondGapCollision, GapMax, MaxX);
		}
		else
		{
			PlaceNearBarrier(LeftBarrierCollision, MinX, MaxX);
			LeftBarrierBeyondGapCollision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}

	// 3 Architectural Urban Overpass / Pedestrian Bridges spanning the motorway (6.85m clear headroom).
	const float OverpassWorldXs[3] = { 2600.0f, 9600.0f, 17600.0f };
	const FLinearColor WarmLampCol(1.0f, 0.86f, 0.62f);
	for (float WorldX : OverpassWorldXs)
	{
		const float LX = WorldX - ArenaOffsetX;
		// Twin concrete support piers outside both Jersey barriers
		AddBox(3, FVector(LX, -HalfW - 175.0f, 350.0f), FVector(85.0f, 60.0f, 350.0f), ConcreteCol, 0.003f);
		AddBox(3, FVector(LX,  HalfW + 175.0f, 350.0f), FVector(85.0f, 60.0f, 350.0f), ConcreteCol, 0.003f);
		// Main overpass girder deck (top surface at Z = 720cm for overhead pedestrians)
		AddBox(6, FVector(LX, 0.0f, 702.0f), FVector(210.0f, HalfW + 520.0f, 18.0f), SidewalkCol, 0.003f);
		// Concrete bridge parapets + upper steel pedestrian guardrails on both edges of the bridge
		AddBox(3, FVector(LX - 196.0f, 0.0f, 756.0f), FVector(14.0f, HalfW + 520.0f, 36.0f), ConcreteCol, 0.004f);
		AddBox(3, FVector(LX + 196.0f, 0.0f, 756.0f), FVector(14.0f, HalfW + 520.0f, 36.0f), ConcreteCol, 0.004f);
		AddBox(4, FVector(LX - 196.0f, 0.0f, 822.0f), FVector(5.0f, HalfW + 520.0f, 4.0f), SteelCol, 0.006f);
		AddBox(4, FVector(LX + 196.0f, 0.0f, 822.0f), FVector(5.0f, HalfW + 520.0f, 4.0f), SteelCol, 0.006f);
		// Warm LED under-bridge illumination strip
		AddBox(7, FVector(LX, 0.0f, 681.0f), FVector(14.0f, HalfW - 120.0f, 3.0f), WarmLampCol, 0.01f);
	}

	// Section 4: Steel overhead gantries. Section 5: Green motorway signs with white borders.
	const FLinearColor SignGreen(0.04f, 0.30f, 0.14f);
	const FLinearColor SignBorder(0.90f, 0.92f, 0.94f);
	for (float X = -HalfLen + 4500.0f; X < HalfLen - 3000.0f; X += 9000.0f)
	{
		AddBox(4, FVector(X, -HalfW - 120.0f, 410.0f), FVector(45.0f, 45.0f, 410.0f), SteelCol, 0.004f);
		AddBox(4, FVector(X,  HalfW + 120.0f, 410.0f), FVector(45.0f, 45.0f, 410.0f), SteelCol, 0.004f);
		AddBox(4, FVector(X, 0.0f, 790.0f), FVector(40.0f, HalfW + 165.0f, 35.0f), SteelCol, 0.004f);

		AddBox(5, FVector(X - 52.0f, -280.0f, 720.0f), FVector(10.0f, 232.0f, 105.0f), SignBorder);
		AddBox(5, FVector(X - 57.0f, -280.0f, 720.0f), FVector(10.0f, 218.0f, 92.0f), SignGreen);
		AddBox(5, FVector(X - 52.0f,  280.0f, 720.0f), FVector(10.0f, 232.0f, 105.0f), SignBorder);
		AddBox(5, FVector(X - 57.0f,  280.0f, 720.0f), FVector(10.0f, 218.0f, 92.0f), SignGreen);

		// Gantry luminaire strips
		AddBox(7, FVector(X, -420.0f, 752.0f), FVector(16.0f, 85.0f, 4.0f), WarmLampCol, 0.01f);
		AddBox(7, FVector(X,  420.0f, 752.0f), FVector(16.0f, 85.0f, 4.0f), WarmLampCol, 0.01f);
	}

	RoadVisualMesh->ClearAllMeshSections();
	const TCHAR* MatPaths[8] = {
		TEXT("/Game/Materials/M_VDS_Grass.M_VDS_Grass"),
		TEXT("/Game/Materials/M_VDS_Asphalt.M_VDS_Asphalt"),
		TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR"),
		TEXT("/Game/Materials/M_VDS_Concrete.M_VDS_Concrete"),
		TEXT("/Game/Materials/M_VDS_Steel.M_VDS_Steel"),
		TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR"),
		TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR"),
		TEXT("/Game/Materials/M_VDS_LampGlow.M_VDS_LampGlow")
	};
	UMaterialInterface* ConcreteMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_Concrete.M_VDS_Concrete"));
	UMaterialInterface* EmissiveMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_Emissive.M_VDS_Emissive"));
	UMaterialInterface* FallbackMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	for (int32 i = 0; i < 8; ++i)
	{
		RoadVisualMesh->CreateMeshSection_LinearColor(
			i, Secs[i].Verts, Secs[i].Tris, Secs[i].Normals, Secs[i].UVs, Secs[i].Colors, Secs[i].Tangents, false);
		UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, MatPaths[i]);
		if (!Mat && i == 6) Mat = ConcreteMat;
		if (!Mat && i == 7) Mat = EmissiveMat;
		if (!Mat) Mat = FallbackMat;

		if (i == 1 && Mat)
		{
			AsphaltMID = UMaterialInstanceDynamic::Create(Mat, this);
			RoadVisualMesh->SetMaterial(i, AsphaltMID ? static_cast<UMaterialInterface*>(AsphaltMID) : Mat);
		}
		else
		{
			RoadVisualMesh->SetMaterial(i, Mat);
		}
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

	const float HalfW = RoadWidthCm * 0.5f;
	const float SidewalkOuterY = HalfW + 8000.0f; // Well back beyond the embankments, so the city reads as a distant skyline

	auto SpawnAlignedBuilding = [&](UClass* BldgClass, float WorldX, float TargetNearY, int32 SideSign, float YawDeg, bool bCenterOnY = false)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FVector InitLoc(WorldX, TargetNearY, 0.0f);
		AActor* Bldg = World->SpawnActor<AActor>(BldgClass, InitLoc, FRotator(0.0f, YawDeg, 0.0f), Params);
		if (!Bldg) return;

		// Disable collision on skyline backdrop buildings to keep Chaos physics 100% focused on the highway.
		Bldg->SetActorEnableCollision(false);

		const FBox Bounds = Bldg->GetComponentsBoundingBox(true);
		if (Bounds.IsValid)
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
			if (USceneComponent* RootComp = Bldg->GetRootComponent())
			{
				RootComp->SetMobility(EComponentMobility::Movable);
			}
			Bldg->SetActorLocation(Adjusted);
		}
		SkylineBuildings.Add(Bldg);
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
			SpawnAlignedBuilding(Cls, CurX, NearEdgeY, Side, Yaw, false);
			CurX += 3450.0f;
			++PickIdx;
		}
	}

	// Second-row tall skyscraper backdrop (gives authentic dense metropolitan skyline depth).
	const int32 TallIndices[5] = { 0, 1, 2, 7, 9 };
	for (int32 Side = -1; Side <= 1; Side += 2)
	{
		for (int32 k = 0; k < 6; ++k)
		{
			const int32 ClsIdx = TallIndices[(k + (Side > 0 ? 2 : 0)) % 5] % LoadedClasses.Num();
			const float X = -5500.0f + k * 5400.0f + ((Side > 0) ? 1800.0f : 0.0f);
			const float NearEdgeY = Side * (SidewalkOuterY + 4600.0f + (k % 2) * 1200.0f);
			const float Yaw = ((k & 1) ? 90.0f : 0.0f) + ((Side > 0) ? 180.0f : 0.0f);
			SpawnAlignedBuilding(LoadedClasses[ClsIdx], X, NearEdgeY, Side, Yaw, false);
		}
	}

	// Horizon end-cap towers beyond both ends of the road so there is no bare horizon.
	const float EndCapYs[5] = { -9300.0f, -4600.0f, 0.0f, 4600.0f, 9300.0f };
	for (int32 i = 0; i < 5; ++i)
	{
		const int32 ClsIdx = TallIndices[i % 5] % LoadedClasses.Num();
		SpawnAlignedBuilding(LoadedClasses[ClsIdx], 56000.0f + ((i & 1) ? 1800.0f : 0.0f), EndCapYs[i], 1, 90.0f * (i % 4), true);
	}
	const float RearCapYs[3] = { -4200.0f, 0.0f, 4200.0f };
	for (int32 i = 0; i < 3; ++i)
	{
		const int32 ClsIdx = TallIndices[(i + 1) % 5] % LoadedClasses.Num();
		SpawnAlignedBuilding(LoadedClasses[ClsIdx], -16500.0f, RearCapYs[i], -1, 90.0f * (i % 4), true);
	}

	UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] Spawned %d CitySampleBuildings BPP_* skyline actors (%d unique lightweight classes)."),
		SkylineBuildings.Num(), LoadedClasses.Num());
}

void AVDSHighwayArena::BuildStreetFurniture()
{
	const float HalfW = RoadWidthCm * 0.5f;

	for (UInstancedStaticMeshComponent* Old : StreetPropISMs)
	{
		if (Old) Old->DestroyComponent();
	}
	StreetPropISMs.Reset();

	auto MakeISM = [&](const TCHAR* Name, const TCHAR* MeshPath) -> UInstancedStaticMeshComponent*
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath);
		if (!Mesh) return nullptr;
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, MakeUniqueObjectName(this, UInstancedStaticMeshComponent::StaticClass(), FName(Name)));
		ISM->SetupAttachment(GetRootComponent());
		ISM->SetStaticMesh(Mesh);
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetCastShadow(true);
		ISM->RegisterComponent();
		StreetPropISMs.Add(ISM);
		return ISM;
	};

	// Note: RootComponent (RoadCollision) is located at (RoadLengthCm * 0.35, 0, -50).
	// Use AddInstance(Transform, /*bWorldSpace=*/true) so coordinates stay cleanly in world space!
	// Keep only properly grounded freestanding CitySample streetlamps (wall-mounted Kit_PROP_NYA
	// bracket signs were removed so zero props float or clip into skyscraper facades).
	if (UInstancedStaticMeshComponent* LampISM = MakeISM(
		TEXT("UrbanLampISM"),
		TEXT("/Game/CitySampleBuildings/Building/SF/B/Kit_Prop_SFB/Mesh/SM_BLDG_Prop_Lamp_SFB_A01.SM_BLDG_Prop_Lamp_SFB_A01")))
	{
		const FBoxSphereBounds Bounds = LampISM->GetStaticMesh()->GetBounds();
		const float MinZ = Bounds.Origin.Z - Bounds.BoxExtent.Z;
		for (float X = -6000.0f; X <= 22000.0f; X += 2200.0f)
		{
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				float GapMin = 0.0f, GapMax = 0.0f;
				if (Side < 0 && GetNearSideGap(RoadLayoutPreset, HalfW + 150.0f, HalfW + 200.0f, GapMin, GapMax)
					&& X > GapMin - 100.0f && X < GapMax + 100.0f) continue;
				const FVector Loc(X, Side * (HalfW + 175.0f), 16.0f - MinZ);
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

	const float HalfW = RoadWidthCm * 0.5f;
	int32 Seed = 101;

	auto SpawnPed = [&](const FVector& Pos, float YawDeg, bool bWalk, const FVector& EndPos)
	{
		// Nobody stands or walks where the side or slip road crosses the near footway.
		float GapMin = 0.0f, GapMax = 0.0f;
		if (Pos.Y < -HalfW && Pos.Z < 100.0f && GetNearSideGap(RoadLayoutPreset, HalfW + 220.0f, HalfW + 370.0f, GapMin, GapMax)
			&& FMath::Max(Pos.X, bWalk ? EndPos.X : Pos.X) > GapMin - 60.0f && Pos.X < GapMax + 60.0f) return;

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
	for (int32 i = 0; i < 9; ++i)
	{
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const float Y = Side * (HalfW + 240.0f + ((i + (Side > 0 ? 1 : 0)) % 3) * 55.0f);
			const FVector StartPos(SidewalkXs[i], Y, 16.0f);
			const bool bWalk = ((i + (Side > 0 ? 1 : 0)) % 2 == 0);
			const FVector EndPos = StartPos + FVector(1100.0f, 0.0f, 0.0f);
			const float IdleYaw = (Side < 0) ? 82.0f : -82.0f; // Face toward highway from behind guardrail
			SpawnPed(StartPos, IdleYaw, bWalk, EndPos);
		}
	}

	// 10 pedestrians walking & watching safely from the 3 overhead pedestrian footbridges (Z = 720cm).
	const float OverpassWorldXs[3] = { 2600.0f, 9600.0f, 17600.0f };
	for (int32 b = 0; b < 3; ++b)
	{
		const float BX = OverpassWorldXs[b];
		// Two walking commuters crossing the footbridge
		SpawnPed(FVector(BX - 55.0f, -HalfW - 220.0f, 720.0f), 90.0f, true, FVector(BX - 55.0f, HalfW + 220.0f, 720.0f));
		SpawnPed(FVector(BX + 55.0f,  HalfW + 220.0f, 720.0f), -90.0f, true, FVector(BX + 55.0f, -HalfW - 220.0f, 720.0f));
		// Spectators looking down over the motorway from behind the bridge parapet
		SpawnPed(FVector(BX - 135.0f, -260.0f + b * 140.0f, 720.0f), 180.0f, false, FVector::ZeroVector);
		if (b < 2)
		{
			SpawnPed(FVector(BX + 135.0f, 280.0f - b * 120.0f, 720.0f), 0.0f, false, FVector::ZeroVector);
		}
	}

	UE_LOG(LogTemp, Display, TEXT("[VDSHighwayArena] Spawned %d safe sidewalk/overpass urban pedestrians."), UrbanPedestrians.Num());

	// Automated test: one person in the path of the car leaving the junction.
	if (FParse::Param(FCommandLine::Get(), TEXT("VDSPersonTest")))
	{
		SpawnPed(FVector(8000.0f, -950.0f, 0.0f), 0.0f, false, FVector::ZeroVector);
	}

	RoadPeopleSpawned = CVarVDSRoadPeople.GetValueOnGameThread();
	if (RoadPeopleSpawned > 0)
	{
		const float ShoulderXs[4] = { 1200.0f, 4200.0f, 7400.0f, 11800.0f };
		for (int32 i = 0; i < 4; ++i)
		{
			const float Side = (i % 2 == 0) ? -1.0f : 1.0f;
			SpawnPed(FVector(ShoulderXs[i], Side * 740.0f, 0.0f), -Side * 90.0f, false, FVector::ZeroVector);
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
			SkyComp->SetRealTimeCapture(true);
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

	const float BarrelXs[6] = { 2800.0f, 4400.0f, 6200.0f, 8000.0f, 9800.0f, 11800.0f };
	for (float X : BarrelXs)
	{
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			float GapMin = 0.0f, GapMax = 0.0f;
			if (Side < 0 && GetNearSideGap(ActivePreset, HighwayHalfW, HighwayHalfW + 90.0f, GapMin, GapMax)
				&& X > GapMin - 300.0f && X < GapMax + TaperCm + 300.0f) continue;
			const FVector Loc(X, Side * (LegacyHalfW - 60.0f), 58.0f);
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AVDSDebrisPiece* Barrel = World->SpawnActor<AVDSDebrisPiece>(Loc, FRotator::ZeroRotator, Params))
			{
				Barrel->InitialiseCylinderDebris(34.0f, 88.0f, FLinearColor(0.95f, 0.42f, 0.06f), 42.0f, FVector::ZeroVector, FVector::ZeroVector);
				HandleDebrisSpawned(Barrel);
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
			const float PoleY = Side * (LegacyHalfW - 52.0f);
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
	const FLinearColor Palette[] = { White, Grey, Black, Silver, Blue, Grey, White, Black, Red, Navy, Silver, Green };
	return Palette[(Index - 1) % UE_ARRAY_COUNT(Palette)];
}

void AVDSHighwayArena::PopulatePresetLayout(EVDSCrashPreset Preset)
{
	StagedVehicles.Reset();
	StagedProps.Reset();
	bLayoutEdited = false;

	const float LaneYs[4] = { -540.0f, -180.0f, 180.0f, 540.0f };
	const EVDSVehicleCategory StandardCycle[8] = {
		EVDSVehicleCategory::Car, EVDSVehicleCategory::SUV, EVDSVehicleCategory::Car, EVDSVehicleCategory::Van,
		EVDSVehicleCategory::Car, EVDSVehicleCategory::Bus, EVDSVehicleCategory::SUV, EVDSVehicleCategory::Lorry
	};
	const EVDSVehicleCategory ConvoyCycle[8] = {
		EVDSVehicleCategory::Lorry, EVDSVehicleCategory::Bus, EVDSVehicleCategory::Lorry, EVDSVehicleCategory::SUV,
		EVDSVehicleCategory::Bus, EVDSVehicleCategory::Lorry, EVDSVehicleCategory::Van, EVDSVehicleCategory::Lorry
	};

	auto AddVeh = [&](const FVector& Loc, float YawDeg, EVDSVehicleCategory Cat, float SpeedFactor, bool bPlayer, int32 ColourIdx)
	{
		FVDSStagedVehicleDef Def;
		Def.Location = Loc;
		Def.YawDeg = YawDeg;
		Def.Category = Cat;
		Def.SpeedFactor = SpeedFactor;
		Def.bIsPlayer = bPlayer;
		Def.PaintColour = PaintColourForIndex(bPlayer ? 0 : ColourIdx);
		StagedVehicles.Add(Def);
	};

	auto AddProp = [&](const FVector& Loc, float YawDeg, EVDSCrashPropType Type)
	{
		FVDSStagedPropDef Def;
		Def.Location = Loc;
		Def.YawDeg = YawDeg;
		Def.PropType = Type;
		StagedProps.Add(Def);
	};

	// The hero's position and heading come from the road layout.
	const FTransform HeroStart = GetHeroStart(Preset);
	AddVeh(HeroStart.GetLocation(), static_cast<float>(HeroStart.Rotator().Yaw), HeroCategory, 0.0f, true, 0);

	// One lane of junction traffic, from the front vehicle backwards. All types hold the same speed, so spacing holds.
	int32 StreamIdx = 1;
	auto AddStream = [&](int32 Lane, float FrontX, float SpacingCm, int32 Count)
	{
		// Mostly cars, some SUVs and vans, the odd bus or lorry.
		using C = EVDSVehicleCategory;
		const C Cats[16] = { C::Car, C::SUV, C::Car, C::Car, C::Van, C::Car, C::SUV, C::Car,
			C::Lorry, C::Car, C::Van, C::Car, C::SUV, C::Car, C::Bus, C::Car };
		for (int32 n = 0; n < Count; ++n, ++StreamIdx)
		{
			AddVeh(FVector(FrontX - n * SpacingCm, LaneYs[Lane], 105.0f), 0.0f, Cats[StreamIdx % 16], 0.75f, false, StreamIdx);
		}
	};

	if (Preset == EVDSCrashPreset::JunctionTBone)
	{
		// Lanes are staggered by a quarter of the spacing, so some lane is always in the way at full throttle.
		// The empty stretch behind the last vehicle is the gap for a player who waits.
		AddStream(0, 6510.0f, 2400.0f, 6);
		AddStream(1, 6790.0f, 2400.0f, 6);
		AddStream(2, 4680.0f, 2400.0f, 6);
		AddStream(3, 4990.0f, 2400.0f, 6);
	}
	else if (Preset == EVDSCrashPreset::SlipRoadMerge)
	{
		AddStream(0, 4570.0f, 1500.0f, 8);
		AddStream(1, 4150.0f, 1500.0f, 8);
		AddStream(2, 4300.0f, 3000.0f, 4);
		AddStream(3, 5800.0f, 3000.0f, 4);
	}
	else if (Preset == EVDSCrashPreset::HighwayPileup15)
	{
		for (int32 i = 1; i < 15; ++i)
		{
			const int32 Lane = i % 4;
			const int32 Row = (i - 1) / 4;
			AddVeh(FVector(2800.0f + Row * 1250.0f, LaneYs[Lane], 105.0f), 0.0f, StandardCycle[i % 8], (Row < 2) ? 0.35f : 0.72f, false, i);
		}
		AddProp(FVector(1850.0f, LaneYs[1], 0.0f), 0.0f, EVDSCrashPropType::LaunchRamp);
		AddProp(FVector(4600.0f, 0.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
	}
	else if (Preset == EVDSCrashPreset::RushHourGridlock30)
	{
		for (int32 i = 1; i < 30; ++i)
		{
			const int32 Lane = i % 4;
			const int32 Row = (i - 1) / 4;
			AddVeh(FVector(2400.0f + Row * 850.0f, LaneYs[Lane], 105.0f), 0.0f, StandardCycle[i % 8], (Row < 3) ? 0.12f : 0.48f, false, i);
		}
		AddProp(FVector(2050.0f, LaneYs[0], 56.0f), 0.0f, EVDSCrashPropType::ConcreteBlockade);
		AddProp(FVector(2050.0f, LaneYs[3], 56.0f), 0.0f, EVDSCrashPropType::ConcreteBlockade);
		AddProp(FVector(3800.0f, -180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
		AddProp(FVector(5800.0f,  180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
	}
	else if (Preset == EVDSCrashPreset::OncomingHeadOn40)
	{
		for (int32 i = 1; i < 40; ++i)
		{
			const int32 Lane = i % 4;
			const int32 Row = (i - 1) / 4;
			const bool bOncoming = (Lane >= 2);
			const float X = bOncoming ? (6400.0f + Row * 1300.0f) : (2600.0f + Row * 1250.0f);
			const float Yaw = bOncoming ? 180.0f : 0.0f;
			AddVeh(FVector(X, LaneYs[Lane], 105.0f), Yaw, StandardCycle[i % 8], bOncoming ? 1.0f : 0.55f, false, i);
		}
		AddProp(FVector(1900.0f, LaneYs[2], 0.0f), 0.0f, EVDSCrashPropType::LaunchRamp);
		AddProp(FVector(4200.0f, 0.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
		AddProp(FVector(7600.0f, 180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
	}
	else if (Preset == EVDSCrashPreset::MegaConvoyRamps55)
	{
		// Two jackknifed sideways lorries forming an unmissable wall across the highway.
		AddVeh(FVector(4200.0f, -220.0f, 105.0f), 90.0f, EVDSVehicleCategory::Lorry, 0.0f, false, 1);
		AddVeh(FVector(5100.0f,  260.0f, 105.0f), 90.0f, EVDSVehicleCategory::Lorry, 0.0f, false, 2);
		for (int32 i = 3; i < 55; ++i)
		{
			const int32 Lane = i % 4;
			const int32 Row = (i - 3) / 4;
			const bool bOncoming = (Lane == 3);
			const float X = (bOncoming ? 9200.0f : 6000.0f) + Row * 1400.0f;
			AddVeh(FVector(X, LaneYs[Lane], 105.0f), bOncoming ? 180.0f : 0.0f, ConvoyCycle[i % 8], bOncoming ? 1.0f : 0.45f, false, i);
		}
		AddProp(FVector(1950.0f, LaneYs[1], 0.0f), 0.0f, EVDSCrashPropType::LaunchRamp);
		AddProp(FVector(3100.0f, LaneYs[2], 0.0f), 0.0f, EVDSCrashPropType::LaunchRamp);
		AddProp(FVector(4000.0f, -540.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
		AddProp(FVector(4700.0f,  0.0f,   56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
		AddProp(FVector(6900.0f, -180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
		AddProp(FVector(8600.0f,  360.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
	}
	else // StressPileup100
	{
		for (int32 i = 1; i < 100; ++i)
		{
			const int32 Lane = i % 4;
			const int32 Row = (i - 1) / 4;
			const bool bOncoming = (Lane >= 2);
			const float X = (bOncoming ? 6400.0f : 2600.0f) + Row * 1100.0f;
			AddVeh(FVector(X, LaneYs[Lane], 105.0f), bOncoming ? 180.0f : 0.0f, StandardCycle[i % 8], bOncoming ? 0.95f : 0.55f, false, i);
		}
		AddProp(FVector(1900.0f, LaneYs[1], 0.0f), 0.0f, EVDSCrashPropType::LaunchRamp);
		AddProp(FVector(5200.0f, LaneYs[2], 0.0f), 0.0f, EVDSCrashPropType::LaunchRamp);
		AddProp(FVector(4200.0f, -180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
		AddProp(FVector(6800.0f,  180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
		AddProp(FVector(9600.0f, -180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
		AddProp(FVector(12200.0f, 180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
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
			Def.PaintColour = PaintColourForIndex(1 + (FirstColour + Try) % 12);
			if (!IsNearSameModel(&Def.PaintColour)) break;
		}
	}

	// The rows above suit cars. Move longer vehicles apart so nothing starts inside anything else.
	auto HalfSize = [](const FVDSStagedVehicleDef& Def)
	{
		const FVector2D Half = AVDSDestructibleVehicle::GetBodyHalfSizeCm(Def.Category,
			Def.bIsPlayer ? AVDSDestructibleVehicle::GetPlayerMeshVariant(Def.Category) : Def.MeshVariant);
		const bool bSideways = FMath::Abs(FMath::Sin(FMath::DegreesToRadians(Def.YawDeg))) > 0.7f;
		return bSideways ? FVector2D(Half.Y, Half.X) : Half;
	};
	TArray<int32> Order;
	for (int32 i = 0; i < StagedVehicles.Num(); ++i)
	{
		FVDSStagedVehicleDef& Def = StagedVehicles[i];
		// Keep vehicles parked across the road between the barriers. The hero may start off the highway.
		if (!Def.bIsPlayer)
		{
			const float MaxY = FMath::Max(0.0f, LegacyHalfW - static_cast<float>(HalfSize(Def).Y) - 10.0f);
			Def.Location.Y = FMath::Clamp(static_cast<float>(Def.Location.Y), -MaxY, MaxY);
		}
		Order.Add(i);
	}
	Order.Sort([this](int32 L, int32 R) { return StagedVehicles[L].Location.X < StagedVehicles[R].Location.X; });
	for (int32 n = 1; n < Order.Num(); ++n)
	{
		FVDSStagedVehicleDef& Def = StagedVehicles[Order[n]];
		const FVector2D Half = HalfSize(Def);
		for (int32 m = 0; m < n; ++m)
		{
			const FVDSStagedVehicleDef& Behind = StagedVehicles[Order[m]];
			const FVector2D BehindHalf = HalfSize(Behind);
			if (FMath::Abs(Def.Location.Y - Behind.Location.Y) < Half.Y + BehindHalf.Y + 20.0f)
			{
				Def.Location.X = FMath::Max(Def.Location.X, Behind.Location.X + Half.X + BehindHalf.X + 150.0f);
			}
		}
	}
	// Put each prop in the free spot nearest its design position. Drums explode at the first touch.
	auto PropHalfSize = [](EVDSCrashPropType Type)
	{
		return Type == EVDSCrashPropType::LaunchRamp ? FVector2D(370.0, 220.0)
			: Type == EVDSCrashPropType::ConcreteBlockade ? FVector2D(60.0, 210.0)
			: FVector2D(95.0, 95.0);
	};
	for (int32 p = 0; p < StagedProps.Num(); ++p)
	{
		FVDSStagedPropDef& Prop = StagedProps[p];
		const FVector2D PropHalf = PropHalfSize(Prop.PropType);
		const bool bDrums = Prop.PropType == EVDSCrashPropType::HazardDrumCluster;
		auto IsFree = [&](double X)
		{
			if (bDrums)
			{
				// Traffic must not drive into drums by itself and blow up the scene before the player gets there,
				// and drums must not block the player's run-up to the ramp.
				if (X < 2400.0 && FMath::Abs(Prop.Location.Y - LaneYs[1]) < 260.0) return false;
				for (const FVDSStagedVehicleDef& Def : StagedVehicles)
				{
					if (Def.bIsPlayer || Def.SpeedFactor <= 0.0f) continue;
					const bool bSameWay = FMath::Abs(Def.YawDeg) < 45.0f;
					const bool bOncoming = FMath::Abs(Def.YawDeg) > 135.0f;
					if (((bSameWay && Def.Location.X < X) || (bOncoming && Def.Location.X > X)) && FMath::Abs(Prop.Location.Y - Def.Location.Y) < HalfSize(Def).Y + PropHalf.Y + 25.0) return false;
				}
			}
			auto Overlaps = [&](const FVector& Loc, const FVector2D& Half)
			{
				return FMath::Abs(X - Loc.X) < Half.X + PropHalf.X + 60.0 && FMath::Abs(Prop.Location.Y - Loc.Y) < Half.Y + PropHalf.Y + 10.0;
			};
			for (const FVDSStagedVehicleDef& Def : StagedVehicles)
			{
				if (Overlaps(Def.Location, HalfSize(Def))) return false;
			}
			for (int32 q = 0; q < p; ++q)
			{
				if (Overlaps(StagedProps[q].Location, PropHalfSize(StagedProps[q].PropType))) return false;
			}
			return true;
		};
		const double StartX = Prop.Location.X;
		const double TryYs[] = { Prop.Location.Y, LaneYs[3], LaneYs[2], LaneYs[0] };
		bool bPlaced = false;
		// With oncoming traffic, one lane at a time would send drums past the far end of it.
		const bool bNearestFirst = bDrums && StagedVehicles.ContainsByPredicate([](const FVDSStagedVehicleDef& Def)
		{
			return Def.SpeedFactor > 0.0f && FMath::Abs(Def.YawDeg) > 135.0f;
		});
		const int32 Lanes = bDrums ? 4 : 1;
		for (int32 Try = 0; Try < Lanes * 1200 && !bPlaced; ++Try)
		{
			Prop.Location.Y = TryYs[bNearestFirst ? Try % Lanes : Try / 1200];
			const int32 Step = bNearestFirst ? Try / Lanes : Try % 1200;
			for (const double X : { StartX - 25.0 * Step, StartX + 25.0 * Step })
			{
				if (X > 500.0 && IsFree(X)) { Prop.Location.X = X; bPlaced = true; break; }
			}
		}
	}
}

AVDSDestructibleVehicle* AVDSHighwayArena::BuildPreset(EVDSCrashPreset Preset, bool bFreezeForStaging)
{
	ActivePreset = Preset;
	ApplyRoadLayout();
	PopulatePresetLayout(Preset);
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
	ClearVehicles();
	ClearProps();
	ClearDebris();

	UWorld* World = GetWorld();
	if (!World) return nullptr;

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
		const EVDSVehicleCategory EffectiveCat = Def.bIsPlayer ? HeroCategory : Def.Category;
		const float CruiseMps = Def.bIsPlayer ? 0.0f : (StagedTrafficSpeedMps * Def.SpeedFactor);
		// Start at rest height: anything lower puts tall vehicles inside the road, and physics then throws them out.
		FVector SpawnLoc = Def.Location;
		SpawnLoc.Z = AVDSDestructibleVehicle::GetRideHeightCm(EffectiveCat);
		const FTransform SpawnXform(FRotator(0.0f, Def.YawDeg, 0.0f), SpawnLoc);
		if (AVDSDestructibleVehicle* Veh = World->SpawnActorDeferred<AVDSDestructibleVehicle>(
			AVDSDestructibleVehicle::StaticClass(),
			SpawnXform,
			this,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn))
		{
			// Pre-populate vehicle config before BeginPlay so it builds its exact category once (no redundant Car build).
			Veh->VehicleCategory = EffectiveCat;
			Veh->MeshVariant = Def.bIsPlayer ? AVDSDestructibleVehicle::GetPlayerMeshVariant(EffectiveCat) : Def.MeshVariant;
			Veh->bDestructibleSUV = Def.bIsPlayer && bHeroDestructible;
			Veh->BodyPaintColour = Def.PaintColour;
			Veh->bAIControlled = !Def.bIsPlayer;
			Veh->TargetCruiseSpeedMps = CruiseMps;
			Veh->LaneCenterYCm = static_cast<float>(Def.Location.Y);
			Veh->RoadFrictionMultiplier = ActiveRoadFriction;
			UGameplayStatics::FinishSpawningActor(Veh, SpawnXform);
			Veh->PlaceOnRoad();

			Veh->SetDesiredHeading(Def.YawDeg, Def.Location);
			Veh->SetStagingFrozen(bFreezeForStaging);
			UVDSDriverMeshComponent::AttachDriverToVehicle(Veh, Veh->ChassisBox, EffectiveCat, DriverSeed++);
			if (!bFreezeForStaging && CruiseMps > 0.1f)
			{
				Veh->ChassisBox->SetPhysicsLinearVelocity(Veh->GetActorForwardVector() * (CruiseMps * 100.0f));
			}
			Veh->OnDebrisSpawned.AddDynamic(this, &AVDSHighwayArena::HandleDebrisSpawned);
			Def.Actor = Veh;
			SpawnedVehicles.Add(Veh);
			if (Def.bIsPlayer)
			{
				PlayerVehicle = Veh;
			}
		}
	}

	for (FVDSStagedPropDef& PDef : StagedProps)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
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
	UpdateVehicleHeadlights();
	if (UVDSChallengeSubsystem* Challenge = World->GetSubsystem<UVDSChallengeSubsystem>())
	{
		if (bFreezeForStaging) Challenge->ClearRun();
		else Challenge->BeginRun(this);
	}
	return PlayerVehicle.Get();
}

void AVDSHighwayArena::StartDrivingPhase()
{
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

void AVDSHighwayArena::AdjustTrafficSpeedMps(float DeltaMps)
{
	StagedTrafficSpeedMps = FMath::Clamp(StagedTrafficSpeedMps + DeltaMps, 10.0f, 45.0f);
	for (int32 i = 0; i < SpawnedVehicles.Num() && i < StagedVehicles.Num(); ++i)
	{
		if (SpawnedVehicles[i] && SpawnedVehicles[i]->bAIControlled)
		{
			SpawnedVehicles[i]->TargetCruiseSpeedMps = StagedTrafficSpeedMps * StagedVehicles[i].SpeedFactor;
		}
	}
}

void AVDSHighwayArena::SpawnRunawayConvoyWave()
{
	UWorld* World = GetWorld();
	if (!World) return;

	const float LaneYs[4] = { -540.0f, -180.0f, 180.0f, 540.0f };
	const EVDSVehicleCategory WaveCats[4] = {
		EVDSVehicleCategory::Lorry,
		EVDSVehicleCategory::SUV,
		EVDSVehicleCategory::Bus,
		EVDSVehicleCategory::Lorry
	};

	const float SpawnBaseX = PlayerVehicle.IsValid()
		? FMath::Clamp(static_cast<float>(PlayerVehicle->GetActorLocation().X) - 3600.0f, -14000.0f, 8000.0f)
		: -2400.0f;
	constexpr float WaveSpeedMps = 36.0f; // ~130 km/h runaway convoy

	for (int32 i = 0; i < 4; ++i)
	{
		FVector Loc(SpawnBaseX - i * 280.0f, LaneYs[i], AVDSDestructibleVehicle::GetRideHeightCm(WaveCats[i]));
		if (HasSideRoad(ActivePreset))
		{
			// The junction presets have traffic behind the player, so move back to a clear place in the lane.
			// Stop while a lorry still fits on the road, which starts at X = -9000.
			constexpr double MinSpawnX = -8300.0;
			const double HalfLength = AVDSDestructibleVehicle::GetBodyHalfSizeCm(WaveCats[i]).X;
			auto IsClear = [&](double X)
			{
				for (const AVDSDestructibleVehicle* Other : SpawnedVehicles)
				{
					if (Other && FMath::Abs(Other->GetActorLocation().Y - LaneYs[i]) < 300.0
						&& FMath::Abs(Other->GetActorLocation().X - X)
							< HalfLength + AVDSDestructibleVehicle::GetBodyHalfSizeCm(Other->VehicleCategory, Other->MeshVariant).X + 50.0) return false;
				}
				return true;
			};
			Loc.X = FMath::Max(Loc.X, MinSpawnX);
			while (Loc.X > MinSpawnX && !IsClear(Loc.X)) Loc.X -= 100.0;
			if (!IsClear(Loc.X)) continue;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		if (AVDSDestructibleVehicle* V = World->SpawnActor<AVDSDestructibleVehicle>(Loc, FRotator::ZeroRotator, Params))
		{
			V->RoadFrictionMultiplier = ActiveRoadFriction;
			V->ConfigureVehicle(WaveCats[i], PaintColourForIndex(SpawnedVehicles.Num() + i + 1), true, WaveSpeedMps, LaneYs[i]);
			V->PlaceOnRoad();
			V->SetDesiredHeading(0.0f, Loc);
			V->SetStagingFrozen(false);
			UVDSDriverMeshComponent::AttachDriverToVehicle(V, V->ChassisBox, WaveCats[i], SpawnedVehicles.Num() + i + 7);
			V->ChassisBox->SetPhysicsLinearVelocity(FVector(WaveSpeedMps * 100.0f, 0.0f, 0.0f));
			V->SetHeadlightsEnabled(true, 32000.0f);
			V->OnDebrisSpawned.AddDynamic(this, &AVDSHighwayArena::HandleDebrisSpawned);
			SpawnedVehicles.Add(V);
		}
	}
	ActiveVehicleCount = SpawnedVehicles.Num();
}

void AVDSHighwayArena::ResetAllVehiclesAndDebris()
{
	RebuildFromStagedLayout(bIsStagingFrozen);
}

AVDSDestructibleVehicle* AVDSHighwayArena::SpawnEditorVehicleAt(const FVector& WorldLoc, float YawDeg, EVDSVehicleCategory Category)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	// Sideways vehicles act as parked roadblocks; forward/oncoming vehicles cruise along their heading.
	const bool bForwardOrOncoming =
		FMath::Abs(FMath::FindDeltaAngleDegrees(YawDeg, 0.0f)) <= 35.0f ||
		FMath::Abs(FMath::FindDeltaAngleDegrees(YawDeg, 180.0f)) <= 35.0f;
	const float SpeedFactor = bForwardOrOncoming ? 1.0f : 0.0f;
	const FVector SpawnLoc = FVector(WorldLoc.X, WorldLoc.Y, AVDSDestructibleVehicle::GetRideHeightCm(Category));
	const FLinearColor Paint = PaintColourForIndex(SpawnedVehicles.Num() + 1);
	const int32 Variant = AVDSDestructibleVehicle::PickTrafficMeshVariant(Category, FRandomStream(31 * SpawnedVehicles.Num() + 3));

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
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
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

bool AVDSHighwayArena::RemoveNearestVehicle(const FVector& WorldLoc, float MaxDistanceCm)
{
	return RemoveNearestStagedActor(WorldLoc, MaxDistanceCm);
}

bool AVDSHighwayArena::RemoveNearestStagedActor(const FVector& WorldLoc, float MaxDistanceCm, bool bPlacedOnly)
{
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

	if (SunLight.IsValid())
	{
		SunLight->SetActorRotation(FRotator(Pitch, Yaw, 0.0f));
		SunLight->GetLightComponent()->SetIntensity(SunIntensity);
		SunLight->GetLightComponent()->SetLightColor(SunCol);
	}
	if (SkyLight.IsValid())
	{
		SkyLight->GetLightComponent()->SetIntensity(SkyIntensity);
		SkyLight->GetLightComponent()->RecaptureSky();
	}
	if (HeightFog.IsValid() && HeightFog->GetComponent())
	{
		HeightFog->GetComponent()->SetFogDensity(FogDensity);
		HeightFog->GetComponent()->SetVolumetricFog(true);
	}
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

	int32 EnabledCount = 0;
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (!V) continue;
		const bool bEnable = bNeedLights && (!V->bAIControlled || EnabledCount < 12);
		V->SetHeadlightsEnabled(bEnable, Intensity);
		if (bEnable && V->bAIControlled) ++EnabledCount;
	}
}

bool AVDSHighwayArena::SaveQuickScenario()
{
	if (UWorld* World = GetWorld())
	{
		if (UVDSScenarioSubsystem* Scenario = World->GetSubsystem<UVDSScenarioSubsystem>())
		{
			return Scenario->SaveScenarioToFile(TEXT("quick"));
		}
	}
	return false;
}

bool AVDSHighwayArena::LoadQuickScenario()
{
	if (UWorld* World = GetWorld())
	{
		if (UVDSScenarioSubsystem* Scenario = World->GetSubsystem<UVDSScenarioSubsystem>())
		{
			if (Scenario->LoadScenarioFromFile(TEXT("quick")))
			{
				ResetAllVehiclesAndDebris();
				return true;
			}
		}
	}
	return false;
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
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (V) V->Destroy();
	}
	SpawnedVehicles.Reset();
	PlayerVehicle.Reset();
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
