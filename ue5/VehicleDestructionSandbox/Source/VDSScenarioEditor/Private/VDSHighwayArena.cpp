#include "VDSHighwayArena.h"
#include "VDSDebrisPiece.h"
#include "VDSDestructibleVehicle.h"
#include "VDSScenarioSubsystem.h"
#include "VDSScoringSubsystem.h"
#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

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
}

void AVDSHighwayArena::BeginPlay()
{
	Super::BeginPlay();
	BuildHighwayGeometry();
	EnsureLightingActors();
	ApplyWeather(ActiveWeather);
}

void AVDSHighwayArena::BuildHighwayGeometry()
{
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	auto AddBox = [&](const FVector& Center, const FVector& Half, const FLinearColor& Col)
	{
		auto AddQuad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N)
		{
			const int32 Base = Verts.Num();
			Verts.Add(Center + A); Verts.Add(Center + B); Verts.Add(Center + C); Verts.Add(Center + D);
			for (int32 i = 0; i < 4; ++i) { Normals.Add(N); Colors.Add(Col); UVs.Add(FVector2D::ZeroVector); Tangents.Add(FProcMeshTangent(1, 0, 0)); }
			Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
			Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
		};
		AddQuad({ Half.X,-Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { 1, 0, 0 });
		AddQuad({-Half.X, Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, {-1, 0, 0 });
		AddQuad({-Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, { 0, 1, 0 });
		AddQuad({ Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { 0,-1, 0 });
		AddQuad({-Half.X,-Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { Half.X, Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, { 0, 0, 1 });
	};

	const float HalfLen = RoadLengthCm * 0.5f;
	const float HalfW = RoadWidthCm * 0.5f;

	// Surrounding ground plane so the horizon looks grounded.
	AddBox(FVector(0.0f, 0.0f, -6.0f), FVector(HalfLen, 4000.0f, 4.0f), FLinearColor(0.22f, 0.25f, 0.18f));
	// Asphalt 4-lane highway surface.
	AddBox(FVector(0.0f, 0.0f, -2.0f), FVector(HalfLen, HalfW, 2.0f), FLinearColor(0.09f, 0.095f, 0.105f));

	// Shoulder solid lines (left & right).
	const FLinearColor ShoulderCol(0.88f, 0.72f, 0.18f);
	AddBox(FVector(0.0f, -HalfW + 65.0f, 1.0f), FVector(HalfLen, 12.0f, 0.6f), ShoulderCol);
	AddBox(FVector(0.0f,  HalfW - 65.0f, 1.0f), FVector(HalfLen, 12.0f, 0.6f), ShoulderCol);

	// Dashed white lane dividers (3 inner lines for 4 lanes).
	const float DividerYs[3] = { -360.0f, 0.0f, 360.0f };
	const FLinearColor DashCol(0.92f, 0.92f, 0.94f);
	for (float X = -HalfLen + 400.0f; X < HalfLen - 400.0f; X += 1200.0f)
	{
		for (float Y : DividerYs)
		{
			AddBox(FVector(X, Y, 1.0f), FVector(280.0f, 9.0f, 0.6f), DashCol);
		}
	}

	// Concrete Jersey barriers along both shoulders.
	const FLinearColor ConcreteCol(0.58f, 0.59f, 0.57f);
	AddBox(FVector(0.0f, -HalfW - 45.0f, 65.0f), FVector(HalfLen, 45.0f, 65.0f), ConcreteCol);
	AddBox(FVector(0.0f,  HalfW + 45.0f, 65.0f), FVector(HalfLen, 45.0f, 65.0f), ConcreteCol);

	// Overhead highway gantries every 90 m for strong speed/distance perception.
	const FLinearColor SteelCol(0.32f, 0.35f, 0.39f);
	const FLinearColor SignGreen(0.06f, 0.32f, 0.16f);
	for (float X = -HalfLen + 4500.0f; X < HalfLen - 3000.0f; X += 9000.0f)
	{
		AddBox(FVector(X, -HalfW - 120.0f, 410.0f), FVector(45.0f, 45.0f, 410.0f), SteelCol);
		AddBox(FVector(X,  HalfW + 120.0f, 410.0f), FVector(45.0f, 45.0f, 410.0f), SteelCol);
		AddBox(FVector(X, 0.0f, 790.0f), FVector(40.0f, HalfW + 165.0f, 35.0f), SteelCol);
		AddBox(FVector(X - 55.0f, -280.0f, 720.0f), FVector(12.0f, 220.0f, 95.0f), SignGreen);
		AddBox(FVector(X - 55.0f,  280.0f, 720.0f), FVector(12.0f, 220.0f, 95.0f), SignGreen);
	}

	RoadVisualMesh->ClearAllMeshSections();
	RoadVisualMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false);

	if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		RoadVisualMesh->SetMaterial(0, Mat);
	}
}

void AVDSHighwayArena::EnsureLightingActors()
{
	UWorld* World = GetWorld();
	if (!World) return;

	SunLight = Cast<ADirectionalLight>(UGameplayStatics::GetActorOfClass(World, ADirectionalLight::StaticClass()));
	if (!SunLight.IsValid())
	{
		SunLight = World->SpawnActor<ADirectionalLight>(FVector(0, 0, 2000), FRotator(-42.0f, -35.0f, 0.0f));
		if (SunLight.IsValid())
		{
			SunLight->GetLightComponent()->SetMobility(EComponentMobility::Movable);
			SunLight->GetLightComponent()->SetIntensity(3.4f);
		}
	}

	SkyLight = Cast<ASkyLight>(UGameplayStatics::GetActorOfClass(World, ASkyLight::StaticClass()));
	if (!SkyLight.IsValid())
	{
		SkyLight = World->SpawnActor<ASkyLight>(FVector(0, 0, 2200), FRotator::ZeroRotator);
		if (SkyLight.IsValid())
		{
			SkyLight->GetLightComponent()->SetMobility(EComponentMobility::Movable);
			SkyLight->GetLightComponent()->SetIntensity(1.1f);
			SkyLight->GetLightComponent()->RecaptureSky();
		}
	}

	HeightFog = Cast<AExponentialHeightFog>(UGameplayStatics::GetActorOfClass(World, AExponentialHeightFog::StaticClass()));
	if (!HeightFog.IsValid())
	{
		HeightFog = World->SpawnActor<AExponentialHeightFog>(FVector::ZeroVector, FRotator::ZeroRotator);
		if (HeightFog.IsValid())
		{
			HeightFog->GetComponent()->SetMobility(EComponentMobility::Movable);
		}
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
			const FVector Loc(X, Side * (RoadWidthCm * 0.5f - 105.0f), 58.0f);
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AVDSDebrisPiece* Barrel = World->SpawnActor<AVDSDebrisPiece>(Loc, FRotator::ZeroRotator, Params))
			{
				Barrel->InitialiseCylinderDebris(34.0f, 88.0f, FLinearColor(0.95f, 0.42f, 0.06f), 42.0f, FVector::ZeroVector, FVector::ZeroVector);
				HandleDebrisSpawned(Barrel);
			}
		}
	}
}

FLinearColor AVDSHighwayArena::PaintColourForIndex(int32 Index, EVDSVehicleCategory Category)
{
	if (Index == 0) return FLinearColor(0.84f, 0.14f, 0.12f); // Hero red SUV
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

AVDSDestructibleVehicle* AVDSHighwayArena::BuildScenario(int32 VehicleCount)
{
	ActiveVehicleCount = FMath::Clamp(VehicleCount, 2, 100);
	ClearVehicles();
	ClearDebris();

	UWorld* World = GetWorld();
	if (!World) return nullptr;

	if (UVDSScoringSubsystem* Scoring = World->GetSubsystem<UVDSScoringSubsystem>())
	{
		Scoring->ResetScoring();
	}
	if (UVDSScenarioSubsystem* Scenario = World->GetSubsystem<UVDSScenarioSubsystem>())
	{
		Scenario->LoadDefaultHighwayScenario(ActiveVehicleCount);
	}

	const float LaneYs[4] = { -540.0f, -180.0f, 180.0f, 540.0f };
	const EVDSVehicleCategory Cycle[8] = {
		EVDSVehicleCategory::Car, EVDSVehicleCategory::SUV, EVDSVehicleCategory::Car, EVDSVehicleCategory::Van,
		EVDSVehicleCategory::Car, EVDSVehicleCategory::Bus, EVDSVehicleCategory::SUV, EVDSVehicleCategory::Lorry
	};

	for (int32 i = 0; i < ActiveVehicleCount; ++i)
	{
		const bool bIsPlayer = (i == 0);
		const int32 Lane = bIsPlayer ? 1 : (i % 4);
		const int32 Row = bIsPlayer ? 0 : ((i - 1) / 4);
		const EVDSVehicleCategory Cat = bIsPlayer ? EVDSVehicleCategory::SUV : Cycle[i % 8];

		// Extra spacing for long buses & lorries to avoid spawn overlap.
		const float X = bIsPlayer ? 0.0f : (2600.0f + Row * 1450.0f);
		const float Y = LaneYs[Lane];
		const float Z = 105.0f;
		const float SpeedMps = bIsPlayer ? 0.0f : ((Row < 3) ? 8.0f : 14.0f + Lane * 1.2f);

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		if (AVDSDestructibleVehicle* Veh = World->SpawnActor<AVDSDestructibleVehicle>(FVector(X, Y, Z), FRotator::ZeroRotator, Params))
		{
			Veh->RoadFrictionMultiplier = ActiveRoadFriction;
			Veh->ConfigureVehicle(Cat, PaintColourForIndex(i, Cat), !bIsPlayer, SpeedMps, Y);
			Veh->ChassisBox->SetPhysicsLinearVelocity(FVector(SpeedMps * 100.0f, 0.0f, 0.0f));
			Veh->OnDebrisSpawned.AddDynamic(this, &AVDSHighwayArena::HandleDebrisSpawned);
			SpawnedVehicles.Add(Veh);
			if (bIsPlayer)
			{
				PlayerVehicle = Veh;
			}
		}
	}

	BuildRoadsideBarrels();
	return PlayerVehicle.Get();
}

void AVDSHighwayArena::ResetAllVehiclesAndDebris()
{
	ClearDebris();
	if (UWorld* World = GetWorld())
	{
		if (UVDSScoringSubsystem* Scoring = World->GetSubsystem<UVDSScoringSubsystem>())
		{
			Scoring->ResetScoring();
		}
	}
	BuildScenario(ActiveVehicleCount);
}

AVDSDestructibleVehicle* AVDSHighwayArena::SpawnEditorVehicleAt(const FVector& WorldLoc, float YawDeg, EVDSVehicleCategory Category)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	if (AVDSDestructibleVehicle* Veh = World->SpawnActor<AVDSDestructibleVehicle>(WorldLoc + FVector(0, 0, 115.0f), FRotator(0.0f, YawDeg, 0.0f), Params))
	{
		Veh->RoadFrictionMultiplier = ActiveRoadFriction;
		Veh->ConfigureVehicle(Category, PaintColourForIndex(SpawnedVehicles.Num(), Category), true, 12.0f, static_cast<float>(WorldLoc.Y));
		Veh->OnDebrisSpawned.AddDynamic(this, &AVDSHighwayArena::HandleDebrisSpawned);
		SpawnedVehicles.Add(Veh);
		ActiveVehicleCount = SpawnedVehicles.Num();
		return Veh;
	}
	return nullptr;
}

bool AVDSHighwayArena::RemoveNearestVehicle(const FVector& WorldLoc, float MaxDistanceCm)
{
	int32 BestIdx = INDEX_NONE;
	float BestDistSq = MaxDistanceCm * MaxDistanceCm;

	for (int32 i = 0; i < SpawnedVehicles.Num(); ++i)
	{
		AVDSDestructibleVehicle* V = SpawnedVehicles[i];
		if (!V || V == PlayerVehicle.Get()) continue;
		const float DistSq = FVector::DistSquared(V->GetActorLocation(), WorldLoc);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			BestIdx = i;
		}
	}

	if (BestIdx != INDEX_NONE)
	{
		SpawnedVehicles[BestIdx]->Destroy();
		SpawnedVehicles.RemoveAt(BestIdx);
		ActiveVehicleCount = SpawnedVehicles.Num();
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
	float SunIntensity = 3.6f;
	float FogDensity = 0.008f;
	FLinearColor SunCol(1.0f, 0.96f, 0.88f);
	float Pitch = -42.0f;

	switch (Weather)
	{
	case EVDSWeatherCondition::Clear:
		ActiveRoadFriction = 0.92f; SunIntensity = 3.6f; FogDensity = 0.008f; SunCol = FLinearColor(1.0f, 0.96f, 0.88f); Pitch = -42.0f;
		break;
	case EVDSWeatherCondition::Overcast:
		ActiveRoadFriction = 0.84f; SunIntensity = 1.6f; FogDensity = 0.025f; SunCol = FLinearColor(0.76f, 0.80f, 0.88f); Pitch = -55.0f;
		break;
	case EVDSWeatherCondition::Rain:
		ActiveRoadFriction = 0.56f; SunIntensity = 1.1f; FogDensity = 0.055f; SunCol = FLinearColor(0.62f, 0.72f, 0.86f); Pitch = -60.0f;
		break;
	case EVDSWeatherCondition::Fog:
		ActiveRoadFriction = 0.76f; SunIntensity = 0.95f; FogDensity = 0.14f; SunCol = FLinearColor(0.80f, 0.82f, 0.86f); Pitch = -28.0f;
		break;
	}

	if (SunLight.IsValid())
	{
		SunLight->SetActorRotation(FRotator(Pitch, -35.0f, 0.0f));
		SunLight->GetLightComponent()->SetIntensity(SunIntensity);
		SunLight->GetLightComponent()->SetLightColor(SunCol);
	}
	if (HeightFog.IsValid())
	{
		HeightFog->GetComponent()->SetFogDensity(FogDensity);
	}
	for (AVDSDestructibleVehicle* V : SpawnedVehicles)
	{
		if (V) V->RoadFrictionMultiplier = ActiveRoadFriction;
	}
	if (UWorld* World = GetWorld())
	{
		if (UVDSScenarioSubsystem* Scenario = World->GetSubsystem<UVDSScenarioSubsystem>())
		{
			Scenario->SetEnvironment(Weather, 14.5f, ActiveRoadFriction);
		}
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

void AVDSHighwayArena::ClearDebris()
{
	for (AVDSDebrisPiece* D : ActiveDebris)
	{
		if (D) D->Destroy();
	}
	ActiveDebris.Reset();
}

void AVDSHighwayArena::SpawnFleetFromSubsystem()
{
	BuildScenario(ActiveVehicleCount);
}
