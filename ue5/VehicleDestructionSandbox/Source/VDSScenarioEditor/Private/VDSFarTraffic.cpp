#include "VDSFarTraffic.h"
#include "VDSChallengeSubsystem.h"
#include "VDSCrashProp.h"
#include "VDSDebrisPiece.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "Core/CityDetail.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

static TAutoConsoleVariable<int32> CVarVDSFarTraffic(
	TEXT("vds.FarTraffic"), 0,
	TEXT("Cars passing on the far carriageway, 0 to 60. Off by default: 40 add about 550 draw calls a frame. Applies on the next layout build or restart."));
static TAutoConsoleVariable<int32> CVarVDSFarTrafficLooks(
	TEXT("vds.FarTrafficLooks"), 4,
	TEXT("How many kinds of car pass on the far carriageway, 1 to 10. Each kind adds draw calls. Applies with vds.FarTraffic."));
static TAutoConsoleVariable<int32> CVarVDSFarTrafficExtras(
	TEXT("vds.FarTrafficExtras"), 0,
	TEXT("Costly parts of the far cars, added together. 1: glass. 2: motion vectors, for cleaner edges as they move. Applies with vds.FarTraffic."));

namespace VDSFarTrafficSetup
{
	constexpr int32 SolidCount = 6;
	constexpr float LookEverySec = 0.2f;
	constexpr int32 CullCm = 95000;
	constexpr double LargeDebrisCm = 50.0;
	const TCHAR* const PartNames[] = { TEXT("IntactBody"), TEXT("IntactGlass"),
		TEXT("IntactWheel_0"), TEXT("IntactWheel_1"), TEXT("IntactWheel_2"), TEXT("IntactWheel_3") };
}

namespace VDSFarTrafficSetup
{
	/** Driving itself along, unhurt. The player's vehicle never counts as this. */
	bool IsCruising(const AVDSHighwayArena& Arena, const AVDSDestructibleVehicle& Vehicle)
	{
		return &Vehicle != Arena.GetPlayerVehicle() && Vehicle.bAIControlled && !Vehicle.bYieldedToPhysics
			&& Vehicle.TargetCruiseSpeedMps > 0.1f && Vehicle.GetDamagePercent() <= 0.0f;
	}

	/** The box that holds the whole vehicle: the soft SUV's chassis is only its core. */
	FBox StrikeBounds(const AVDSDestructibleVehicle& Vehicle)
	{
		FTransform Transform;
		FVector Half;
		Vehicle.GetStrikeBox(Transform, Half);
		return FBox(-Half, Half).TransformBy(FTransform(Transform.GetRotation(), Transform.GetLocation()));
	}

	float ViewScale()
	{
		const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ViewDistanceScale"));
		return Variable ? Variable->GetFloat() : 1.0f;
	}

	int32 UnscaledCull(float Scale)
	{
		return FMath::RoundToInt32(VDS::CityUnscaledCm(static_cast<float>(CullCm), Scale));
	}
}

UVDSFarTraffic::UVDSFarTraffic()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics; // the solid boxes move before the physics step
	PrimaryComponentTick.bTickEvenWhenPaused = true; // to still the motion vectors when the game pauses

	// Found here so that it is packaged.
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	LampMesh = Cube.Object;
}

void UVDSFarTraffic::ClearCars()
{
	for (UInstancedStaticMeshComponent* Meshes : PartMeshes)
	{
		if (Meshes) Meshes->DestroyComponent();
	}
	for (UBoxComponent* Box : SolidBoxes)
	{
		if (Box) Box->DestroyComponent();
	}
	if (FrontLamps) FrontLamps->DestroyComponent();
	if (RearLamps) RearLamps->DestroyComponent();
	PartMeshes.Reset();
	SolidBoxes.Reset();
	FrontLamps = nullptr;
	RearLamps = nullptr;
	Parts.Reset();
	LookBounds.Reset();
	LookGroundZ.Reset();
	BoxCar.Reset();
	Obstacles.clear();
	Traffic.Clear();
	Drawn.clear();
	bDrawnMoving = false;
	bTryAgain = false;
}

void UVDSFarTraffic::RebuildForLayout()
{
	ClearCars();
	const AVDSHighwayArena* Arena = Cast<AVDSHighwayArena>(GetOwner());
	// A car may not have set its meshes up yet, so a failure is tried once more on the next tick.
	if (Arena && !Build(*Arena)) bTryAgain = true;
}

UInstancedStaticMeshComponent* UVDSFarTraffic::MakeMeshes(UStaticMesh* Mesh)
{
	UInstancedStaticMeshComponent* Meshes = NewObject<UInstancedStaticMeshComponent>(GetOwner());
	Meshes->SetStaticMesh(Mesh);
	Meshes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Meshes->SetGenerateOverlapEvents(false);
	Meshes->SetCanEverAffectNavigation(false);
	Meshes->SetCastShadow(false);
	Meshes->bVisibleInRayTracing = false;
	Meshes->bAffectDistanceFieldLighting = false;
	Meshes->bAffectDynamicIndirectLighting = false;
	const int32 Cull = VDSFarTrafficSetup::UnscaledCull(CullScale);
	Meshes->SetCullDistances(Cull, Cull);
	// Instances are placed in the world, so the component stays at its origin.
	Meshes->SetupAttachment(GetOwner()->GetRootComponent());
	Meshes->SetUsingAbsoluteLocation(true);
	Meshes->SetUsingAbsoluteRotation(true);
	Meshes->SetUsingAbsoluteScale(true);
	Meshes->RegisterComponent();
	return Meshes;
}

void UVDSFarTraffic::UpdateCullDistances()
{
	const float Scale = VDSFarTrafficSetup::ViewScale();
	if (Scale == CullScale) return;
	CullScale = Scale;
	const int32 Cull = VDSFarTrafficSetup::UnscaledCull(Scale);
	for (UInstancedStaticMeshComponent* Meshes : PartMeshes) Meshes->SetCullDistances(Cull, Cull);
	if (FrontLamps) FrontLamps->SetCullDistances(Cull, Cull);
	if (RearLamps) RearLamps->SetCullDistances(Cull, Cull);
}

bool UVDSFarTraffic::CanInstance(const UStaticMeshComponent& Source)
{
	bool bCan = true;
	for (int32 Slot = 0; Slot < Source.GetNumMaterials(); ++Slot)
	{
		const UMaterialInterface* Material = Source.GetMaterial(Slot);
		if (!Material || Material->CheckMaterialUsage_Concurrent(MATUSAGE_InstancedStaticMeshes)) continue;
		bCan = false;
		bool bAlready = false;
		Refused.Add(Material->GetPathName(), &bAlready);
		if (!bAlready)
		{
			UE_LOG(LogTemp, Warning, TEXT("[VDSFarTraffic] %s is not marked for instanced meshes, so the glass or the cars using it are left out of the far traffic."), *Material->GetPathName());
		}
	}
	return bCan;
}

bool UVDSFarTraffic::Build(const AVDSHighwayArena& Arena)
{
	using namespace VDSFarTrafficSetup;
	const int32 Count = FMath::Clamp(CVarVDSFarTraffic.GetValueOnGameThread(), 0, VDS::MaxFarCars);
	const int32 Layout = UVDSChallengeSubsystem::GetLayoutIndex(Arena.ActivePreset);
	float DividerY = 0.0f;
	if (Count == 0 || VDS::GetContraflowDivider(Layout, DividerY)) return true;

	CullScale = ViewScale();
	const int32 MaxLooks = FMath::Clamp(CVarVDSFarTrafficLooks.GetValueOnGameThread(), 1, 10);
	const int32 Extras = CVarVDSFarTrafficExtras.GetValueOnGameThread();
	TArray<FString> Seen;
	TArray<FString> PartKeys; // as PartMeshes
	std::vector<VDS::FarLook> Kinds;
	for (const AVDSDestructibleVehicle* Vehicle : Arena.GetVehicles())
	{
		if (!Vehicle || Vehicle == Arena.GetPlayerVehicle() || LookBounds.Num() >= MaxLooks) continue;

		TInlineComponentArray<UStaticMeshComponent*> Meshes(Vehicle);
		UStaticMeshComponent* Found[UE_ARRAY_COUNT(PartNames)] = {};
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			for (int32 i = 0; i < UE_ARRAY_COUNT(PartNames); ++i)
			{
				if (Mesh->GetFName() == FName(PartNames[i]) && Mesh->GetVisibleFlag() && Mesh->GetStaticMesh()) Found[i] = Mesh;
			}
		}
		// The body and all four wheels, or it is not an undamaged car. The glass is optional.
		if (!Found[0] || !Found[2] || !Found[3] || !Found[4] || !Found[5]) continue;
		// A car without its body or a wheel is left out; only the glass may be missing.
		bool bDrawable = true;
		for (const int32 i : { 0, 2, 3, 4, 5 }) bDrawable = CanInstance(*Found[i]) && bDrawable;
		if (!bDrawable) continue;

		FString Key = Found[0]->GetStaticMesh()->GetPathName();
		for (const float Value : Found[0]->GetCustomPrimitiveData().Data) Key += FString::Printf(TEXT(" %.3f"), Value);
		if (Seen.Contains(Key)) continue;
		Seen.Add(Key);

		const int32 Look = LookBounds.Num();
		FBox Bounds(ForceInit);
		double WheelBottom = TNumericLimits<double>::Max();
		for (int32 i = 0; i < UE_ARRAY_COUNT(PartNames); ++i)
		{
			UStaticMeshComponent* Source = Found[i];
			if (!Source) continue;
			const FTransform FromCar = Source->GetComponentTransform().GetRelativeTransform(Vehicle->GetActorTransform());
			const FBox PartBounds = Source->GetStaticMesh()->GetBoundingBox().TransformBy(FromCar);
			Bounds += PartBounds;
			if (i >= 2) WheelBottom = FMath::Min(WheelBottom, PartBounds.Min.Z);
			if (i == 1 && ((Extras & 1) == 0 || !CanInstance(*Source))) continue;

			// Parts that look the same share a component, so that all the wheels of a kind are drawn at once.
			const TArray<float>& Data = Source->GetCustomPrimitiveData().Data;
			FString PartKey = i == 0 ? TEXT("body ") : TEXT("part ");
			if (FromCar.GetDeterminant() < 0.0) PartKey += TEXT("mirrored ");
			PartKey += Source->GetStaticMesh()->GetPathName();
			for (int32 Slot = 0; Slot < Source->GetNumMaterials(); ++Slot) PartKey += TEXT(" ") + GetPathNameSafe(Source->GetMaterial(Slot));
			for (const float Value : Data) PartKey += FString::Printf(TEXT(" %.3f"), Value);
			int32 Component = PartKeys.IndexOfByKey(PartKey);
			if (Component == INDEX_NONE)
			{
				UInstancedStaticMeshComponent* Copy = MakeMeshes(Source->GetStaticMesh());
				for (int32 Slot = 0; Slot < Source->GetNumMaterials(); ++Slot)
				{
					Copy->SetMaterial(Slot, Source->GetMaterial(Slot));
				}
				for (int32 Index = 0; Index < Data.Num(); ++Index)
				{
					Copy->SetCustomPrimitiveDataFloat(Index, Data[Index]);
				}
				if (i == 0) Copy->SetCastShadow(true);
				Component = PartMeshes.Add(Copy);
				PartKeys.Add(PartKey);
			}
			FPart Part{ Component, Look, FromCar };
			if (i >= 2)
			{
				// The axle lies along the mesh's Y, so its radius is the larger of the other two half sizes.
				const FVector Half = Source->GetStaticMesh()->GetBoundingBox().GetExtent();
				Part.Axle = PartBounds.GetCenter();
				Part.RadiusCm = FMath::Max(Half.X, Half.Z) * FromCar.GetScale3D().Z;
			}
			Parts.Add(Part);
		}
		LookBounds.Add(Bounds);
		LookGroundZ.Add(static_cast<float>(-WheelBottom));
		Kinds.push_back({ static_cast<float>(Bounds.GetSize().X),
			static_cast<float>(FMath::Max(-Bounds.Min.Y, Bounds.Max.Y)) });
	}
	if (Kinds.empty()) return false;

	const AVDSDestructibleVehicle* Player = Arena.GetPlayerVehicle();
	GatherObstacles(Arena);
	Traffic.Reset(Count, Kinds, static_cast<uint32>(Layout + 1),
		Player ? static_cast<float>(Player->GetActorLocation().X) : 0.0f, Obstacles);

	// The lamps: small glowing blocks at each end.
	UMaterialInterface* Glow = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Scenery/M_VDS_FarLamp.M_VDS_FarLamp"));
	if (!Glow && !bWarnedNoLampMaterial)
	{
		bWarnedNoLampMaterial = true;
		UE_LOG(LogTemp, Warning, TEXT("[VDSFarTraffic] M_VDS_FarLamp is missing from /Game/Scenery, so the far cars have no lamps."));
	}
	auto MakeLamps = [this, Glow](const FLinearColor& Colour, float Strength)
	{
		UInstancedStaticMeshComponent* Lamps = MakeMeshes(LampMesh);
		if (UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Glow, this))
		{
			Material->SetVectorParameterValue(TEXT("GlowColor"), Colour);
			Material->SetScalarParameterValue(TEXT("GlowStrength"), Strength);
			Lamps->SetMaterial(0, Material);
		}
		Lamps->SetVisibility(false);
		return Lamps;
	};
	if (LampMesh && Glow)
	{
		FrontLamps = MakeLamps(FLinearColor(1.0f, 0.92f, 0.8f), 8.0f);
		RearLamps = MakeLamps(FLinearColor(1.0f, 0.02f, 0.01f), 4.0f);
	}

	for (int32 i = 0; i < SolidCount; ++i)
	{
		UBoxComponent* Box = NewObject<UBoxComponent>(GetOwner());
		Box->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Box->SetGenerateOverlapEvents(false);
		Box->SetCanEverAffectNavigation(false);
		Box->SetupAttachment(GetOwner()->GetRootComponent());
		Box->SetUsingAbsoluteLocation(true);
		Box->SetUsingAbsoluteRotation(true);
		Box->SetUsingAbsoluteScale(true);
		Box->RegisterComponent();
		SolidBoxes.Add(Box);
		BoxCar.Add(INDEX_NONE);
	}

	// One instance for each car; Draw moves them.
	for (const FPart& Part : Parts)
	{
		for (const VDS::FarCar& Car : Traffic.GetCars())
		{
			if (Car.Look == Part.Look) PartMeshes[Part.Component]->AddInstance(FTransform::Identity, true);
		}
	}
	for (int32 i = 0; FrontLamps && RearLamps && i < 2 * static_cast<int32>(Traffic.GetCars().size()); ++i)
	{
		FrontLamps->AddInstance(FTransform::Identity, true);
		RearLamps->AddInstance(FTransform::Identity, true);
	}
	// Only now that the instances exist, so that each gets a previous transform.
	bMotionVectors = (Extras & 2) != 0;
	for (UInstancedStaticMeshComponent* Meshes : PartMeshes) Meshes->SetHasPerInstancePrevTransforms(bMotionVectors);
	if (FrontLamps) FrontLamps->SetHasPerInstancePrevTransforms(bMotionVectors);
	if (RearLamps) RearLamps->SetHasPerInstancePrevTransforms(bMotionVectors);
	UpdateLamps();
	Draw(true);
	return true;
}

void UVDSFarTraffic::UpdateLamps()
{
	const AVDSHighwayArena* Arena = Cast<AVDSHighwayArena>(GetOwner());
	if (!Arena) return;
	const bool bLit = Arena->ActiveTimeOfDay == EVDSTimeOfDay::Dusk || Arena->ActiveTimeOfDay == EVDSTimeOfDay::Midnight;
	if (FrontLamps) FrontLamps->SetVisibility(bLit);
	if (RearLamps) RearLamps->SetVisibility(bLit);
}

FTransform UVDSFarTraffic::CarTransform(const VDS::FarCar& Car) const
{
	const FVector Location(Car.X, VDS::FarLaneY(Car.Lane), LookGroundZ[Car.Look]);
	// A car waiting for room is shrunk to nothing.
	return FTransform(FRotator(0.0f, 180.0f, 0.0f), Location, Car.bShown ? FVector::OneVector : FVector::ZeroVector);
}

void UVDSFarTraffic::Draw(bool bStill)
{
	const std::vector<VDS::FarCar>& Cars = Traffic.GetCars();
	// A car that has just appeared, or has been put somewhere else, was not moving there.
	std::vector<VDS::FarCar> Before = Cars;
	for (size_t i = 0; !bStill && i < Cars.size() && i < Drawn.size(); ++i)
	{
		if (Drawn[i].bShown && Cars[i].bShown && FMath::Abs(Drawn[i].X - Cars[i].X) < 1000.0) Before[i] = Drawn[i];
	}
	Drawn = Cars;
	bDrawnMoving = !bStill;

	// The components are at the world's origin, so these local transforms are world ones too.
	auto Update = [this](UInstancedStaticMeshComponent& Meshes, const TArray<FTransform>& Places, const TArray<FTransform>& Previous)
	{
		if (bMotionVectors) Meshes.BatchUpdateInstancesTransforms(0, Places, Previous, false, false, true);
		else Meshes.BatchUpdateInstancesTransforms(0, Places, false, false, true);
		// The instances are sent without remaking the render state; the bounds they are culled by are sent here.
		Meshes.UpdateBounds();
		Meshes.MarkRenderTransformDirty();
	};

	TArray<FTransform> Places;
	TArray<FTransform> Previous;
	auto PartPlace = [this](const FPart& Part, const VDS::FarCar& Car)
	{
		FTransform InCar = Part.FromCar;
		if (Part.RadiusCm > 0.0)
		{
			// Rolled about the car's own Y through the axle, which takes the top forward on either side.
			const FQuat Roll(FVector::YAxisVector, FMath::Fmod(Car.DrivenCm / Part.RadiusCm, UE_DOUBLE_TWO_PI));
			InCar *= FTransform(Roll, Part.Axle - Roll.RotateVector(Part.Axle));
		}
		return InCar * CarTransform(Car);
	};
	for (int32 Component = 0; Component < PartMeshes.Num(); ++Component)
	{
		Places.Reset();
		Previous.Reset();
		for (const FPart& Part : Parts)
		{
			if (Part.Component != Component) continue;
			for (size_t i = 0; i < Cars.size(); ++i)
			{
				if (Cars[i].Look != Part.Look) continue;
				Places.Add(PartPlace(Part, Cars[i]));
				Previous.Add(PartPlace(Part, Before[i]));
			}
		}
		if (Places.Num() > 0) Update(*PartMeshes[Component], Places, Previous);
	}

	if (!FrontLamps || !RearLamps || Cars.empty()) return;
	const FVector LampScale(0.06f, 0.2f, 0.1f); // of a 1 m cube
	for (const bool bFront : { true, false })
	{
		Places.Reset();
		Previous.Reset();
		for (size_t i = 0; i < Cars.size(); ++i)
		{
			const FBox& Bounds = LookBounds[Cars[i].Look];
			const double Along = bFront ? Bounds.Max.X - 2.0 : Bounds.Min.X + 2.0;
			const double Height = Bounds.Min.Z + FMath::Min(75.0, Bounds.GetSize().Z * 0.45);
			const double Across = Bounds.GetSize().Y * 0.25; // the size takes in the mirrors, and the nose narrows
			for (const double Side : { -Across, Across })
			{
				const FTransform Lamp(FQuat::Identity, FVector(Along, Side, Height), LampScale);
				Places.Add(Lamp * CarTransform(Cars[i]));
				Previous.Add(Lamp * CarTransform(Before[i]));
			}
		}
		Update(bFront ? *FrontLamps : *RearLamps, Places, Previous);
	}
}

void UVDSFarTraffic::GatherObstacles(const AVDSHighwayArena& Arena)
{
	Obstacles.clear();
	auto AddBox = [this](const FBox& Box, float ChaseCmS)
	{
		// On the far side, and on or near the road rather than in the air.
		if (Box.Max.Y <= VDS::Road::FarMinY || Box.Min.Z > 250.0) return;
		Obstacles.push_back({ static_cast<float>(Box.Min.X), static_cast<float>(Box.Max.X),
			static_cast<float>(Box.Min.Y), static_cast<float>(Box.Max.Y), ChaseCmS });
	};
	for (const AVDSDestructibleVehicle* Vehicle : Arena.GetVehicles())
	{
		if (!Vehicle || !Vehicle->ChassisBox) continue;
		const float Chase = VDSFarTrafficSetup::IsCruising(Arena, *Vehicle) ? static_cast<float>(-Vehicle->GetVelocity().X) : 0.0f;
		AddBox(VDSFarTrafficSetup::StrikeBounds(*Vehicle), Chase);
	}
	// Props standing in the far lanes; the posts at the verge are outside them.
	for (const AVDSCrashProp* Prop : Arena.GetProps())
	{
		if (!IsValid(Prop) || !Prop->CollisionBox) continue;
		if (FMath::Abs(Prop->GetActorLocation().Y - VDS::Road::FarCentreY) > 2.0f * VDS::Road::LaneWidth) continue;
		// A ramp is solid by its mesh; its box is off and not its size.
		const bool bRamp = Prop->PropType == EVDSCrashPropType::LaunchRamp && Prop->VisualMesh;
		AddBox(bRamp ? Prop->VisualMesh->Bounds.GetBox() : Prop->CollisionBox->Bounds.GetBox(), 0.0f);
	}
	for (const AVDSDebrisPiece* Piece : Arena.GetDebris())
	{
		if (!IsValid(Piece) || Piece->GetActorLocation().Y <= VDS::Road::FarMinY) continue;
		const FBox Box = Piece->GetComponentsBoundingBox(true);
		if (Box.IsValid && Box.GetSize().GetMax() >= VDSFarTrafficSetup::LargeDebrisCm) AddBox(Box, 0.0f);
	}
}

void UVDSFarTraffic::ChooseSolidCars(const AVDSHighwayArena& Arena)
{
	// Only for the player, and for vehicles that have crashed or stopped: one still cruising must not run into a box.
	const AVDSDestructibleVehicle* Player = Arena.GetPlayerVehicle();
	TArray<FVector2D> AtPlayer;
	TArray<FVector2D> AtOthers;
	for (const AVDSDestructibleVehicle* Vehicle : Arena.GetVehicles())
	{
		if (!Vehicle || Vehicle->GetActorLocation().Y <= VDS::Road::FarMinY || VDSFarTrafficSetup::IsCruising(Arena, *Vehicle)) continue;
		(Vehicle == Player ? AtPlayer : AtOthers).Add(FVector2D(Vehicle->GetActorLocation()));
	}

	// The shown far cars nearest the player come first, then those nearest the others.
	const std::vector<VDS::FarCar>& Cars = Traffic.GetCars();
	TArray<int32> Wanted;
	for (const TArray<FVector2D>* Points : { &AtPlayer, &AtOthers })
	{
		TArray<TPair<double, int32>> Near;
		for (int32 i = 0; Points->Num() > 0 && i < static_cast<int32>(Cars.size()); ++i)
		{
			if (!Cars[i].bShown || Wanted.Contains(i)) continue;
			double Best = TNumericLimits<double>::Max();
			for (const FVector2D& At : *Points)
			{
				Best = FMath::Min(Best, FVector2D::DistSquared(At, FVector2D(Cars[i].X, VDS::FarLaneY(Cars[i].Lane))));
			}
			Near.Emplace(Best, i);
		}
		Near.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
		for (int32 i = 0; i < Near.Num() && Wanted.Num() < SolidBoxes.Num(); ++i) Wanted.Add(Near[i].Value);
	}

	// Boxes keep their cars; the freed ones take the newcomers.
	for (int32& Car : BoxCar)
	{
		if (Wanted.Remove(Car) == 0) Car = INDEX_NONE;
	}
	for (int32 i = 0; i < BoxCar.Num(); ++i)
	{
		if (BoxCar[i] != INDEX_NONE) continue;
		SolidBoxes[i]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (Wanted.Num() > 0) BoxCar[i] = Wanted.Pop();
	}
}

void UVDSFarTraffic::DropSolidBoxes()
{
	for (int32 i = 0; i < SolidBoxes.Num(); ++i)
	{
		SolidBoxes[i]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BoxCar[i] = INDEX_NONE;
	}
}

void UVDSFarTraffic::MoveSolidBoxes(const AVDSHighwayArena& Arena)
{
	for (int32 i = 0; i < SolidBoxes.Num(); ++i)
	{
		UBoxComponent* Box = SolidBoxes[i];
		const VDS::FarCar* Car = BoxCar[i] == INDEX_NONE ? nullptr : &Traffic.GetCars()[BoxCar[i]];
		if (!Car || !Car->bShown)
		{
			Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			continue;
		}
		const FBox& Bounds = LookBounds[Car->Look];
		const FTransform Place = CarTransform(*Car);
		const FVector Centre = Place.TransformPosition(Bounds.GetCenter());
		const bool bOn = Box->IsCollisionEnabled() && FVector::DistSquared(Centre, Box->GetComponentLocation()) < FMath::Square(1000.0);
		if (!bOn) Box->SetBoxExtent(Bounds.GetExtent(), false);
		Box->SetWorldLocationAndRotation(Centre, Place.GetRotation(), false, nullptr,
			bOn ? ETeleportType::None : ETeleportType::TeleportPhysics);
		if (bOn) continue;

		// Never made solid on top of a vehicle, which the physics would throw out.
		Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		const FBox Space(Centre - Bounds.GetExtent(), Centre + Bounds.GetExtent());
		const bool bTaken = Arena.GetVehicles().ContainsByPredicate([&Space](const AVDSDestructibleVehicle* Vehicle)
		{
			return Vehicle && Vehicle->ChassisBox && VDSFarTrafficSetup::StrikeBounds(*Vehicle).Intersect(Space);
		});
		if (!bTaken) Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	}
}

void UVDSFarTraffic::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const AVDSHighwayArena* Arena = Cast<AVDSHighwayArena>(GetOwner());
	if (!Arena) return;
	if (bTryAgain)
	{
		bTryAgain = false;
		if (!Build(*Arena))
		{
			UE_LOG(LogTemp, Display, TEXT("[VDSFarTraffic] No traffic car has shared meshes to take, so there is no far traffic."));
		}
	}
	if (Traffic.GetCars().empty()) return;
	UpdateCullDistances();

	const bool bPaused = GetWorld()->IsPaused();
	if (bPaused || Arena->bIsStagingFrozen)
	{
		bool bChanged = false;
		if (!bPaused)
		{
			// Nothing drives, but things are placed and removed.
			SinceLook += DeltaTime;
			if (SinceLook >= VDSFarTrafficSetup::LookEverySec)
			{
				SinceLook = 0.0f;
				GatherObstacles(*Arena);
				bChanged = Traffic.Settle(Obstacles);
				DropSolidBoxes();
			}
		}
		if (bChanged || bDrawnMoving) Draw(true);
		return;
	}

	// Something over the barrier is followed every frame.
	const bool bOver = Arena->GetVehicles().ContainsByPredicate([](const AVDSDestructibleVehicle* Vehicle)
	{
		return Vehicle && Vehicle->GetActorLocation().Y > VDS::Road::FarMinY;
	});
	SinceLook += DeltaTime;
	if (bOver || SinceLook >= VDSFarTrafficSetup::LookEverySec)
	{
		SinceLook = 0.0f;
		GatherObstacles(*Arena);
		ChooseSolidCars(*Arena);
	}

	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const AVDSDestructibleVehicle* Player = Arena->GetPlayerVehicle();
	const float CameraX = PC && PC->PlayerCameraManager ? static_cast<float>(PC->PlayerCameraManager->GetCameraLocation().X)
		: Player ? static_cast<float>(Player->GetActorLocation().X) : 0.0f;
	Traffic.Step(DeltaTime, CameraX, Obstacles);
	MoveSolidBoxes(*Arena);
	Draw(false);
}
