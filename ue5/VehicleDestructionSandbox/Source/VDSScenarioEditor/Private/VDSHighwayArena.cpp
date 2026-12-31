#include "VDSHighwayArena.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSCrashProp.h"
#include "VDSDebrisPiece.h"
#include "VDSDestructibleVehicle.h"
#include "VDSDriverHelper.h"
#include "VDSInjurySubsystem.h"
#include "VDSRagdollComponent.h"
#include "VDSScenarioSubsystem.h"
#include "VDSScoringSubsystem.h"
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
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

static TAutoConsoleVariable<int32> CVarVDSRoadPeople(
	TEXT("vds.RoadPeople"), 0,
	TEXT("1: also place people on the hard shoulders and crossing the carriageway. Applies on the next rebuild."));

AVDSHighwayArena::AVDSHighwayArena()
{
	PrimaryActorTick.bCanEverTick = false;

	RoadCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("RoadCollision"));
	RoadCollision->InitBoxExtent(FVector(RoadLengthCm * 0.5f, 4000.0f, 50.0f));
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
	BuildHighwayGeometry();
	BuildUrbanSkyline();
	BuildStreetFurniture();
	SpawnUrbanPedestrians();
	EnsureLightingActors();
	ApplyEnvironmentLighting();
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

	auto AddBox = [&](int32 SecIdx, const FVector& Center, const FVector& Half, const FLinearColor& Col, float UVScale = 0.004f)
	{
		FHighwaySectionBuf& S = Secs[SecIdx];
		auto AddQuad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N)
		{
			const int32 Base = S.Verts.Num();
			S.Verts.Add(Center + A); S.Verts.Add(Center + B); S.Verts.Add(Center + C); S.Verts.Add(Center + D);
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

	// Section 0: Wide outer city ground plane (extends far to horizon under skyline blocks).
	AddBox(0, FVector(0.0f, 0.0f, -10.0f), FVector(HalfLen * 1.8f, 32000.0f, 6.0f), FLinearColor(0.22f, 0.25f, 0.22f), 0.0012f);

	// Section 1: Asphalt 4-lane urban motorway surface (top at Z=0).
	AddBox(1, FVector(0.0f, 0.0f, -2.0f), FVector(HalfLen, HalfW, 2.0f), FLinearColor(0.08f, 0.085f, 0.095f), 0.0025f);

	// Section 2: Crisp yellow shoulder lines + white dashed lane dividers (vertex-coloured PBR).
	const FLinearColor ShoulderCol(0.92f, 0.72f, 0.12f);
	AddBox(2, FVector(0.0f, -HalfW + 65.0f, 1.0f), FVector(HalfLen, 13.0f, 0.7f), ShoulderCol);
	AddBox(2, FVector(0.0f,  HalfW - 65.0f, 1.0f), FVector(HalfLen, 13.0f, 0.7f), ShoulderCol);

	const float DividerYs[3] = { -360.0f, 0.0f, 360.0f };
	const FLinearColor DashCol(0.92f, 0.92f, 0.94f);
	for (float X = -HalfLen + 400.0f; X < HalfLen - 400.0f; X += 1200.0f)
	{
		for (float Y : DividerYs)
		{
			AddBox(2, FVector(X, Y, 1.0f), FVector(280.0f, 10.0f, 0.7f), DashCol);
		}
	}

	// Section 3: Concrete Jersey barriers along both shoulders (cool weathered concrete, 1.05m tall).
	const FLinearColor ConcreteCol(0.46f, 0.48f, 0.51f);
	AddBox(3, FVector(0.0f, -HalfW - 45.0f, 52.5f), FVector(HalfLen, 45.0f, 52.5f), ConcreteCol, 0.004f);
	AddBox(3, FVector(0.0f,  HalfW + 45.0f, 52.5f), FVector(HalfLen, 45.0f, 52.5f), ConcreteCol, 0.004f);

	// Section 6: Cooler weathered urban concrete sidewalks behind both barriers (top at Z = +16cm) + wide urban plaza apron.
	const FLinearColor SidewalkCol(0.28f, 0.30f, 0.33f);
	const FLinearColor KerbStripCol(0.20f, 0.22f, 0.25f);
	AddBox(6, FVector(0.0f, -HalfW - 480.0f, 8.0f), FVector(HalfLen, 395.0f, 8.0f), SidewalkCol, 0.0035f);
	AddBox(6, FVector(0.0f,  HalfW + 480.0f, 8.0f), FVector(HalfLen, 395.0f, 8.0f), SidewalkCol, 0.0035f);
	AddBox(6, FVector(0.0f, -HalfW - 5600.0f, -2.0f), FVector(HalfLen * 1.4f, 4750.0f, 2.0f), KerbStripCol, 0.0018f);
	AddBox(6, FVector(0.0f,  HalfW + 5600.0f, -2.0f), FVector(HalfLen * 1.4f, 4750.0f, 2.0f), KerbStripCol, 0.0018f);

	// Subtle architectural concrete expansion seams along both sidewalks for grounded scale.
	for (float X = -HalfLen + 1000.0f; X < HalfLen - 1000.0f; X += 450.0f)
	{
		AddBox(6, FVector(X, -HalfW - 480.0f, 16.4f), FVector(6.0f, 395.0f, 0.5f), KerbStripCol, 0.004f);
		AddBox(6, FVector(X,  HalfW + 480.0f, 16.4f), FVector(6.0f, 395.0f, 0.5f), KerbStripCol, 0.004f);
	}

	// Pedestrian safety steel guardrails along inner edge of both elevated sidewalks.
	const FLinearColor SteelCol(0.32f, 0.35f, 0.39f);
	AddBox(4, FVector(0.0f, -HalfW - 102.0f, 112.0f), FVector(HalfLen, 4.0f, 4.0f), SteelCol, 0.006f);
	AddBox(4, FVector(0.0f,  HalfW + 102.0f, 112.0f), FVector(HalfLen, 4.0f, 4.0f), SteelCol, 0.006f);
	for (float X = -HalfLen + 1000.0f; X < HalfLen - 1000.0f; X += 600.0f)
	{
		AddBox(4, FVector(X, -HalfW - 102.0f, 64.0f), FVector(4.0f, 4.0f, 48.0f), SteelCol, 0.006f);
		AddBox(4, FVector(X,  HalfW + 102.0f, 64.0f), FVector(4.0f, 4.0f, 48.0f), SteelCol, 0.006f);
	}

	// 3 Architectural Urban Overpass / Pedestrian Bridges spanning the motorway (6.85m clear headroom).
	// Note: RoadVisualMesh is offset by RoadCollision's relative X (+21000 cm), so local X = world X - 21000 cm.
	const float ArenaOffsetX = RoadLengthCm * 0.35f;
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
	const float SidewalkOuterY = HalfW + 880.0f; // Extra +300cm setback so zero awnings/canopies overhang sidewalks or lamps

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

	// Front-row urban canyon flanking BOTH sides of the motorway (-8500cm to +25500cm).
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

	// Horizon end-cap towers at far end (+32500cm) and rear (-15500cm) so ZERO bare void horizon is visible.
	const float EndCapYs[5] = { -6200.0f, -3100.0f, 0.0f, 3100.0f, 6200.0f };
	for (int32 i = 0; i < 5; ++i)
	{
		const int32 ClsIdx = TallIndices[i % 5] % LoadedClasses.Num();
		SpawnAlignedBuilding(LoadedClasses[ClsIdx], 32500.0f + ((i & 1) ? 1800.0f : 0.0f), EndCapYs[i], 1, 90.0f * (i % 4), true);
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

	auto MakeISM = [&](const TCHAR* Name, const TCHAR* MeshPath) -> UInstancedStaticMeshComponent*
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath);
		if (!Mesh) return nullptr;
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this, Name);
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
	if (bRoadPeopleSpawned != (CVarVDSRoadPeople.GetValueOnGameThread() != 0))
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

	// Off by default until the owner has agreed to people within reach of the traffic.
	bRoadPeopleSpawned = CVarVDSRoadPeople.GetValueOnGameThread() != 0;
	if (bRoadPeopleSpawned)
	{
		const float ShoulderXs[4] = { 1200.0f, 4200.0f, 7400.0f, 11800.0f };
		for (int32 i = 0; i < 4; ++i)
		{
			const float Side = (i % 2 == 0) ? -1.0f : 1.0f;
			SpawnPed(FVector(ShoulderXs[i], Side * 740.0f, 0.0f), -Side * 90.0f, false, FVector::ZeroVector);
		}
		SpawnPed(FVector(5600.0f, -700.0f, 0.0f), 90.0f, true, FVector(5600.0f, 700.0f, 0.0f));
		SpawnPed(FVector(13200.0f, 700.0f, 0.0f), -90.0f, true, FVector(13200.0f, -700.0f, 0.0f));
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

	const float BarrelXs[6] = { 2800.0f, 4400.0f, 6200.0f, 8000.0f, 9800.0f, 11800.0f };
	for (float X : BarrelXs)
	{
		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			const FVector Loc(X, Side * (RoadWidthCm * 0.5f - 60.0f), 58.0f);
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
			const float PoleY = Side * (RoadWidthCm * 0.5f - 52.0f);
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

FLinearColor AVDSHighwayArena::PaintColourForIndex(int32 Index, EVDSVehicleCategory Category)
{
	if (Index == 0) return FLinearColor(0.84f, 0.14f, 0.12f); // Hero red
	if (Category == EVDSVehicleCategory::Bus) return FLinearColor(0.90f, 0.68f, 0.10f);
	if (Category == EVDSVehicleCategory::Lorry) return FLinearColor(0.18f, 0.34f, 0.68f);
	static const FLinearColor Palette[] = {
		FLinearColor(0.16f, 0.42f, 0.78f),
		FLinearColor(0.85f, 0.87f, 0.90f),
		FLinearColor(0.15f, 0.58f, 0.36f),
		FLinearColor(0.28f, 0.30f, 0.34f),
		FLinearColor(0.88f, 0.48f, 0.12f),
		FLinearColor(0.56f, 0.18f, 0.52f)
	};
	return Palette[Index % UE_ARRAY_COUNT(Palette)];
}

void AVDSHighwayArena::PopulatePresetLayout(EVDSCrashPreset Preset)
{
	StagedVehicles.Reset();
	StagedProps.Reset();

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
		Def.PaintColour = PaintColourForIndex(bPlayer ? 0 : ColourIdx, Cat);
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

	// Hero player vehicle always starts at X=0 in Lane 1.
	AddVeh(FVector(0.0f, LaneYs[1], 105.0f), 0.0f, HeroCategory, 0.0f, true, 0);

	if (Preset == EVDSCrashPreset::HighwayPileup15)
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
			const bool bOncoming = (Lane == 3 && Row >= 4);
			const float X = bOncoming ? (9200.0f + (Row - 4) * 1550.0f) : (6000.0f + Row * 1400.0f);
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
			const bool bOncoming = (Lane >= 2 && Row >= 6);
			const float X = bOncoming ? (11000.0f + (Row - 6) * 1100.0f) : (2600.0f + Row * 1100.0f);
			AddVeh(FVector(X, LaneYs[Lane], 105.0f), bOncoming ? 180.0f : 0.0f, StandardCycle[i % 8], bOncoming ? 0.95f : 0.55f, false, i);
		}
		AddProp(FVector(1900.0f, LaneYs[1], 0.0f), 0.0f, EVDSCrashPropType::LaunchRamp);
		AddProp(FVector(5200.0f, LaneYs[2], 0.0f), 0.0f, EVDSCrashPropType::LaunchRamp);
		AddProp(FVector(4200.0f, -180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
		AddProp(FVector(6800.0f,  180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
		AddProp(FVector(9600.0f, -180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
		AddProp(FVector(12200.0f, 180.0f, 56.0f), 0.0f, EVDSCrashPropType::HazardDrumCluster);
	}

	// The rows above suit cars. Move longer vehicles apart so nothing starts inside anything else.
	auto HalfSize = [](const FVDSStagedVehicleDef& Def)
	{
		const FVector2D Half = AVDSDestructibleVehicle::GetBodyHalfSizeCm(Def.Category);
		const bool bSideways = FMath::Abs(FMath::Sin(FMath::DegreesToRadians(Def.YawDeg))) > 0.7f;
		return bSideways ? FVector2D(Half.Y, Half.X) : Half;
	};
	TArray<int32> Order;
	for (int32 i = 0; i < StagedVehicles.Num(); ++i)
	{
		FVDSStagedVehicleDef& Def = StagedVehicles[i];
		// Keep vehicles parked across the road between the barriers.
		const float MaxY = FMath::Max(0.0f, RoadWidthCm * 0.5f - static_cast<float>(HalfSize(Def).Y) - 10.0f);
		Def.Location.Y = FMath::Clamp(static_cast<float>(Def.Location.Y), -MaxY, MaxY);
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
					const bool bSameWay = FMath::Abs(Def.YawDeg) < 45.0f && !Def.bIsPlayer && Def.SpeedFactor > 0.0f;
					if (bSameWay && Def.Location.X < X && FMath::Abs(Prop.Location.Y - Def.Location.Y) < HalfSize(Def).Y + PropHalf.Y + 25.0) return false;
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
		for (int32 y = 0; y < (bDrums ? 4 : 1) && !bPlaced; ++y)
		{
			Prop.Location.Y = TryYs[y];
			for (int32 Step = 0; Step < 1200 && !bPlaced; ++Step)
			{
				for (const double X : { StartX - 25.0 * Step, StartX + 25.0 * Step })
				{
					if (X > 500.0 && IsFree(X)) { Prop.Location.X = X; bPlaced = true; break; }
				}
			}
		}
	}
}

AVDSDestructibleVehicle* AVDSHighwayArena::BuildPreset(EVDSCrashPreset Preset, bool bFreezeForStaging)
{
	ActivePreset = Preset;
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
	for (const FVDSStagedVehicleDef& Def : StagedVehicles)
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
			SpawnedVehicles.Add(Veh);
			if (Def.bIsPlayer)
			{
				PlayerVehicle = Veh;
			}
		}
	}

	for (const FVDSStagedPropDef& PDef : StagedProps)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		if (AVDSCrashProp* Prop = World->SpawnActor<AVDSCrashProp>(PDef.Location, FRotator(0.0f, PDef.YawDeg, 0.0f), Params))
		{
			Prop->InitialiseProp(PDef.PropType);
			Prop->OnDebrisSpawned.AddDynamic(this, &AVDSHighwayArena::HandleDebrisSpawned);
			SpawnedProps.Add(Prop);
		}
	}

	ActiveVehicleCount = SpawnedVehicles.Num();
	ActivePropCount = SpawnedProps.Num();
	BuildRoadsideBarrels();
	UpdateVehicleHeadlights();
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
}

void AVDSHighwayArena::FreezeAllForStaging()
{
	bIsStagingFrozen = true;
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (V) V->SetStagingFrozen(true);
	}
}

void AVDSHighwayArena::CycleHeroVehicleCategory()
{
	const uint8 Next = (static_cast<uint8>(HeroCategory) + 1) % 5;
	HeroCategory = static_cast<EVDSVehicleCategory>(Next);

	for (FVDSStagedVehicleDef& Def : StagedVehicles)
	{
		if (Def.bIsPlayer)
		{
			Def.Category = HeroCategory;
		}
	}
	if (PlayerVehicle.IsValid())
	{
		PlayerVehicle->ConfigureVehicle(HeroCategory, FLinearColor(0.84f, 0.14f, 0.12f), false, 0.0f, static_cast<float>(PlayerVehicle->GetActorLocation().Y));
		if (bIsStagingFrozen) PlayerVehicle->PlaceOnRoad();
		PlayerVehicle->SetStagingFrozen(bIsStagingFrozen);
		UVDSDriverMeshComponent::AttachDriverToVehicle(PlayerVehicle.Get(), PlayerVehicle->ChassisBox, HeroCategory, 1);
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
		const FVector Loc(SpawnBaseX - i * 280.0f, LaneYs[i], AVDSDestructibleVehicle::GetRideHeightCm(WaveCats[i]));
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		if (AVDSDestructibleVehicle* V = World->SpawnActor<AVDSDestructibleVehicle>(Loc, FRotator::ZeroRotator, Params))
		{
			V->RoadFrictionMultiplier = ActiveRoadFriction;
			V->ConfigureVehicle(WaveCats[i], PaintColourForIndex(SpawnedVehicles.Num() + i, WaveCats[i]), true, WaveSpeedMps, LaneYs[i]);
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
	const FLinearColor Paint = PaintColourForIndex(SpawnedVehicles.Num(), Category);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	if (AVDSDestructibleVehicle* Veh = World->SpawnActor<AVDSDestructibleVehicle>(SpawnLoc, FRotator(0.0f, YawDeg, 0.0f), Params))
	{
		Veh->RoadFrictionMultiplier = ActiveRoadFriction;
		Veh->ConfigureVehicle(Category, Paint, true, StagedTrafficSpeedMps * SpeedFactor, static_cast<float>(SpawnLoc.Y));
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
		Def.SpeedFactor = SpeedFactor;
		Def.bIsPlayer = false;
		Def.PaintColour = Paint;
		StagedVehicles.Add(Def);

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
		StagedProps.Add(Def);

		ActivePropCount = SpawnedProps.Num();
		return Prop;
	}
	return nullptr;
}

bool AVDSHighwayArena::RemoveNearestVehicle(const FVector& WorldLoc, float MaxDistanceCm)
{
	return RemoveNearestStagedActor(WorldLoc, MaxDistanceCm);
}

bool AVDSHighwayArena::RemoveNearestStagedActor(const FVector& WorldLoc, float MaxDistanceCm)
{
	int32 BestVehIdx = INDEX_NONE;
	int32 BestPropIdx = INDEX_NONE;
	float BestDistSq = MaxDistanceCm * MaxDistanceCm;

	for (int32 i = 0; i < SpawnedVehicles.Num(); ++i)
	{
		AVDSDestructibleVehicle* V = SpawnedVehicles[i];
		if (!V || V == PlayerVehicle.Get()) continue;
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
		if (!P) continue;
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
		const FVector Loc = SpawnedVehicles[BestVehIdx]->GetActorLocation();
		SpawnedVehicles[BestVehIdx]->Destroy();
		SpawnedVehicles.RemoveAt(BestVehIdx);
		for (int32 j = StagedVehicles.Num() - 1; j >= 0; --j)
		{
			if (!StagedVehicles[j].bIsPlayer && FVector::DistSquared(StagedVehicles[j].Location, Loc) < 40000.0f)
			{
				StagedVehicles.RemoveAt(j);
				break;
			}
		}
		ActiveVehicleCount = SpawnedVehicles.Num();
		return true;
	}

	if (BestPropIdx != INDEX_NONE)
	{
		const FVector Loc = SpawnedProps[BestPropIdx]->GetActorLocation();
		SpawnedProps[BestPropIdx]->Destroy();
		SpawnedProps.RemoveAt(BestPropIdx);
		for (int32 j = StagedProps.Num() - 1; j >= 0; --j)
		{
			if (FVector::DistSquared(StagedProps[j].Location, Loc) < 40000.0f)
			{
				StagedProps.RemoveAt(j);
				break;
			}
		}
		ActivePropCount = SpawnedProps.Num();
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
