#include "VDSInjurySubsystem.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSDeformationComponent.h"
#include "VDSDestructibleVehicle.h"
#include "VDSDriverHelper.h"
#include "VDSRagdollComponent.h"
#include "VDSSeveredLimb.h"
#include "Components/BoxComponent.h"
#include "Components/DecalComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/PhysicsAsset.h"

static TAutoConsoleVariable<int32> CVarVDSGore(
	TEXT("vds.Gore"), 1,
	TEXT("0: no blood. 1: blood. 2: more blood, and traumatic amputation, which is otherwise an open fracture."));

namespace
{
	constexpr float PersonRadiusCm = 25.0f;
	constexpr float PersonHalfHeightCm = 90.0f;

	/** The box grown by a person's shape along each of its own axes. */
	VDS::Vec3 GrownByPerson(const FTransform& Box, const FVector& HalfCm, float Radius, float HalfHeight)
	{
		VDS::Vec3 Half;
		float* HalfAxis[3] = { &Half.x, &Half.y, &Half.z };
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			FVector Dir = FVector::ZeroVector;
			Dir[Axis] = 1.0;
			const float Up = FMath::Abs(static_cast<float>(Box.TransformVectorNoScale(Dir).Z));
			*HalfAxis[Axis] = static_cast<float>(HalfCm[Axis]) + Radius * FMath::Sqrt(FMath::Max(0.0f, 1.0f - Up * Up)) + HalfHeight * Up;
		}
		return Half;
	}
	constexpr float LyingRadiusCm = 60.0f;
	constexpr float LyingHalfHeightCm = 25.0f;
	constexpr float MinMoverSpeedCm = 150.0f;
	constexpr float KnockDownImpulseNs = 40.0f;

	constexpr float DriverBloodRangeCm = 4000.0f;
	constexpr float TyreCheckSeconds = 0.05f;
	constexpr float TyreMinSpeedCm = 100.0f;
	constexpr float TyrePoolRangeCm = 800.0f;
	constexpr float TyrePrintCm = 800.0f;
	constexpr float TyrePrintStepCm = 80.0f;

	/** 0 at a gentle knock, 1 at 20 m/s and over. */
	float HitShare(float SpeedMps)
	{
		return FMath::Clamp((SpeedMps - 5.0f) / 15.0f, 0.0f, 1.0f);
	}

	/**
	 * A decal projects along its X. The sheet's +X is taken to run along the decal's Z, turned here towards Along,
	 * or up where Along points into the surface.
	 */
	FRotator DecalFacing(const FVector& Normal, const FVector& Along)
	{
		FVector Flat = FVector::VectorPlaneProject(Along, Normal);
		if (Flat.Size() <= 0.3 * Along.Size())
		{
			Flat = FVector::VectorPlaneProject(FMath::Abs(Normal.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector, Normal);
		}
		return FRotationMatrix::MakeFromXZ(-Normal, Flat.GetSafeNormal()).Rotator();
	}

	/** Whether a wheel has just crossed a pool. Sweep is how far it came to get here. */
	bool RollsThroughPool(const TArray<FVector4>& Pools, const FVector& Ground, const FVector& Sweep)
	{
		for (const FVector4& Pool : Pools)
		{
			const FVector Centre(Pool.X, Pool.Y, Pool.Z);
			if (FMath::Abs(Ground.Z - Centre.Z) < 60.0
				&& FMath::PointDistToSegment(FVector(Centre.X, Centre.Y, Ground.Z), Ground - Sweep, Ground) < Pool.W * 0.7)
			{
				return true;
			}
		}
		return false;
	}
}

int32 UVDSInjurySubsystem::GoreLevel()
{
	return FMath::Clamp(CVarVDSGore.GetValueOnGameThread(), 0, 2);
}

bool UVDSInjurySubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UVDSInjurySubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVDSInjurySubsystem, STATGROUP_Tickables);
}

UPhysicalMaterial* UVDSInjurySubsystem::GetBodyPhysicalMaterial()
{
	if (!BodyPhysicalMaterial)
	{
		BodyPhysicalMaterial = NewObject<UPhysicalMaterial>(this);
		BodyPhysicalMaterial->Friction = 0.6f;
		BodyPhysicalMaterial->Restitution = 0.1f;
	}
	return BodyPhysicalMaterial;
}

void UVDSInjurySubsystem::RegisterMover(UBoxComponent* Box, AVDSDestructibleVehicle* VehicleOrNull)
{
	if (!Box)
	{
		return;
	}
	if (Movers.Max() == 0)
	{
		Movers.Reserve(512);
	}
	Movers.Add({ Box, VehicleOrNull });
}

void UVDSInjurySubsystem::UnregisterMover(UBoxComponent* Box)
{
	Movers.RemoveAllSwap([Box](const FMover& M) { return M.Box.Get() == Box || !M.Box.IsValid(); }, EAllowShrinking::No);
}

UBoxComponent* UVDSInjurySubsystem::GetMover(int32 Index, AVDSDestructibleVehicle*& OutVehicle) const
{
	OutVehicle = Movers[Index].Vehicle.Get();
	return Movers[Index].Box.Get();
}

void UVDSInjurySubsystem::RegisterPerson(UVDSRagdollComponent* Person)
{
	if (ActiveOrder.Max() == 0)
	{
		ActiveOrder.Reserve(MaxActiveRagdolls + 1);
		People.Reserve(64);
	}
	People.AddUnique(Person);
	if (!bMannequinPhysicsSought)
	{
		bMannequinPhysicsSought = true;
		MannequinPhysics = LoadObject<UPhysicsAsset>(nullptr,
			TEXT("/Game/AnimStarterPack/UE4_Mannequin/Mesh/SK_Mannequin_PhysicsAsset.SK_Mannequin_PhysicsAsset"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
}

void UVDSInjurySubsystem::UnregisterPerson(UVDSRagdollComponent* Person)
{
	People.Remove(Person);
	ActiveOrder.Remove(Person);
}

void UVDSInjurySubsystem::NotifyActivated(UVDSRagdollComponent* Person)
{
	ActiveOrder.RemoveAll([Person](const TWeakObjectPtr<UVDSRagdollComponent>& P)
	{
		if (P.IsValid() && P.Get() != Person && P->IsResting())
		{
			P->Freeze();
		}
		return !P.IsValid() || P.Get() == Person || !P->IsActive();
	});
	while (ActiveOrder.Num() >= MaxActiveRagdolls)
	{
		ActiveOrder[0]->Freeze();
		ActiveOrder.RemoveAt(0);
	}
	ActiveOrder.Add(Person);
}

void UVDSInjurySubsystem::NotifyInjury(UVDSRagdollComponent* Person)
{
	LastPerson = Person;
	bSummaryDirty = true;
}

void UVDSInjurySubsystem::ReportDriver(AVDSDestructibleVehicle* Vehicle, UVDSDriverMeshComponent* Driver)
{
	if (!Vehicle || !Driver || Driver->GetInjuries().MaxAis() == 0)
	{
		return;
	}
	HurtDrivers.AddUnique(Driver);
	if (!Vehicle->bAIControlled)
	{
		PlayerDriver = Driver;
	}
	AddDriverBlood(Vehicle, Driver);
	bSummaryDirty = true;
}

void UVDSInjurySubsystem::AddBlood(const FVector& Pos, float RadiusCm)
{
	if (IsGoreEnabled())
	{
		if (UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>())
		{
			FX->AddBloodMark(EVDSBloodMark::Pool, Pos, Pos, RadiusCm);
		}
	}
}

void UVDSInjurySubsystem::AddBloodSmear(const FVector& A, const FVector& B, float WidthCm)
{
	if (IsGoreEnabled())
	{
		if (UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>())
		{
			FX->AddBloodMark(EVDSBloodMark::Smear, A, B, WidthCm * 0.5f);
		}
	}
}

UDecalComponent* UVDSInjurySubsystem::AddStain(USceneComponent* Parent, FName Bone, const FVector& Location, const FRotator& Rotation,
	float HalfCm, float DepthCm, int32 Cell)
{
	UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>();
	UMaterialInterface* Material = IsGoreEnabled() && Parent && FX ? FX->GetBloodStainMaterial() : nullptr;
	if (!Material)
	{
		return nullptr;
	}
	const int32 Max = MaxStains();
	while (Decals.Num() > 0 && (Decals.Num() >= Max || SpareDecals.Num() == 0))
	{
		UDecalComponent* Oldest = Decals[0];
		Decals.RemoveAt(0);
		ReleaseStain(Oldest);
	}
	if (SpareDecals.Num() == 0)
	{
		return nullptr; // blood was turned on this very frame
	}
	UDecalComponent* Decal = SpareDecals.Pop(EAllowShrinking::No);
	Decal->DecalSize = FVector(DepthCm, HalfCm, HalfCm);
	Decal->SetWorldLocationAndRotation(Location, Rotation);
	Decal->SetWorldScale3D(FVector::OneVector);
	Decal->AttachToComponent(Parent, FAttachmentTransformRules::KeepWorldTransform, Bone);
	// The material reads the cell of the sheet from red and green, and its strength from alpha.
	Decal->SetDecalColor(FLinearColor((Cell % 4) * 0.25f, (Cell / 4) * 0.25f, 0.0f, 1.0f));
	Decal->SetVisibility(true);
	Decal->MarkRenderStateDirty(); // for the size
	Decals.Add(Decal);
	return Decal;
}

UMaterialInterface* UVDSInjurySubsystem::GetWoundMaterial() const
{
	return WoundMaterial;
}

int32 UVDSInjurySubsystem::MaxStains() const
{
	return FMath::Max(12, FMath::RoundToInt32((CanSever() ? MaxDecalsFull : MaxDecalsLow) * UVDSCrashFXSubsystem::EffectsScale()));
}

void UVDSInjurySubsystem::ReleaseStain(UDecalComponent* Decal)
{
	if (IsValid(Decal))
	{
		Decal->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
		Decal->SetVisibility(false);
		SpareDecals.Add(Decal);
	}
}

void UVDSInjurySubsystem::PrepareGore(int32 Level)
{
	// A stain whose car or person has gone would hang in the air.
	for (int32 i = Decals.Num() - 1; i >= 0; --i)
	{
		UDecalComponent* Decal = Decals[i];
		if (!IsValid(Decal) || !IsValid(Decal->GetAttachParent()))
		{
			Decals.RemoveAt(i, EAllowShrinking::No);
			ReleaseStain(Decal);
		}
	}

	const UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>();
	UMaterialInterface* Material = FX ? FX->GetLoadedBloodStainMaterial() : nullptr;
	const int32 Wanted = MaxStains();
	if (Material && Decals.Num() + SpareDecals.Num() < Wanted)
	{
		if (!IsValid(StainActor))
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			StainActor = GetWorld()->SpawnActor<AActor>(Params);
		}
		SpareDecals.Reserve(Wanted);
		Decals.Reserve(Wanted);
		while (StainActor && Decals.Num() + SpareDecals.Num() < Wanted)
		{
			UDecalComponent* Decal = NewObject<UDecalComponent>(StainActor);
			Decal->SetDecalMaterial(Material);
			Decal->SetFadeScreenSize(0.004f);
			Decal->SetVisibility(false);
			Decal->RegisterComponent();
			SpareDecals.Add(Decal);
		}
	}

	if (Level >= 2 && !WoundMesh)
	{
		WoundMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		if (UMaterialInterface* Skin = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_SkinTone.M_VDS_SkinTone")))
		{
			WoundMaterial = UMaterialInstanceDynamic::Create(Skin, this);
			WoundMaterial->SetVectorParameterValue(TEXT("SkinColor"), FLinearColor(0.11f, 0.004f, 0.004f));
		}
	}
}

void UVDSInjurySubsystem::BloodFromStrike(AVDSDestructibleVehicle* Vehicle, const FVector& Point, const FVector& Normal,
	const FVector& Velocity, float ClosingMps)
{
	UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>();
	if (!IsGoreEnabled() || !FX)
	{
		return;
	}
	FX->SpawnBloodBurst(Point, Normal, Velocity, FMath::Lerp(0.15f, 1.0f, HitShare(ClosingMps)));
	const int32 Count = CanSever() ? FMath::RandRange(3, 4) : 1;
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector Off = i == 0 ? FVector::ZeroVector : FVector::VectorPlaneProject(FMath::VRand() * 35.0f, Normal);
		// The first has a body to it, and the rest may be fine spatter.
		AddCarStain(Vehicle, Point + Off, Normal, Velocity, ClosingMps, i == 0 ? 4 + FMath::RandRange(0, 3) : -1);
	}
}

void UVDSInjurySubsystem::AddCarStain(AVDSDestructibleVehicle* Vehicle, const FVector& Point, const FVector& Normal,
	const FVector& Travel, float SpeedMps, int32 Cell)
{
	if (Vehicle && Vehicle->ChassisBox)
	{
		// A thrown shape, its tail along the way the car is going.
		AddStain(Vehicle->ChassisBox, NAME_None, Point, DecalFacing(Normal, Travel),
			FMath::Lerp(18.0f, 55.0f, HitShare(SpeedMps)) * (CanSever() ? 0.8f : 0.5f), 35.0f, Cell >= 0 ? Cell : 4 + FMath::RandRange(0, 7));
	}
}

void UVDSInjurySubsystem::AddSurfaceSplat(USceneComponent* Surface, const FVector& Point, const FVector& Normal, float SpeedMps)
{
	AddStain(Surface, NAME_None, Point, DecalFacing(Normal, FMath::VRand()),
		FMath::Lerp(15.0f, 45.0f, HitShare(SpeedMps)) * 0.5f, 14.0f, FMath::RandRange(0, 3));
}

void UVDSInjurySubsystem::AddDriverBlood(AVDSDestructibleVehicle* Vehicle, UVDSDriverMeshComponent* Driver)
{
	const UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>();
	USkeletalMeshComponent* Body = Driver->GetBody();
	if (!IsGoreEnabled() || Driver->GetInjuries().MaxAis() < 3 || !Body || !FX
		|| (Vehicle->bAIControlled && FX->DistanceToListener(Vehicle->GetActorLocation()) > DriverBloodRangeCm))
	{
		return;
	}
	// Once for each driver.
	if (Decals.ContainsByPredicate([Body](const TObjectPtr<UDecalComponent>& D) { return IsValid(D) && D->GetAttachParent() == Body; }))
	{
		return;
	}
	const FName Chest = Body->GetBoneIndex(TEXT("spine_04")) != INDEX_NONE ? TEXT("spine_04") : TEXT("spine_03");
	const FName Bones[2] = { TEXT("head"), Chest };
	const FVector Forward = Vehicle->GetActorForwardVector();
	for (int32 i = 0; i < 2; ++i)
	{
		if (Body->GetBoneIndex(Bones[i]) == INDEX_NONE)
		{
			continue;
		}
		UDecalComponent* Decal = AddStain(Body, Bones[i], Body->GetBoneTransform(Body->GetBoneIndex(Bones[i])).GetLocation(),
			DecalFacing(Forward, FVector::UpVector), i == 0 ? 9.0f : 14.0f, 14.0f, FMath::RandRange(0, 7));
		// Hidden with the driver, who is not drawn in first person; showing the driver again shows it too.
		if (Decal && !Driver->GetVisibleFlag())
		{
			Decal->SetVisibility(false);
		}
	}
}

bool UVDSInjurySubsystem::TryStartTwitch(UVDSRagdollComponent* Person)
{
	Twitching.RemoveAll([](const TWeakObjectPtr<UVDSRagdollComponent>& P) { return !P.IsValid() || !P->IsTwitching(); });
	if (Twitching.Num() >= MaxTwitching)
	{
		return false;
	}
	Twitching.AddUnique(Person);
	return true;
}

UVDSRagdollComponent* UVDSInjurySubsystem::FindStandingPerson(const FVector& Near) const
{
	UVDSRagdollComponent* Best = nullptr;
	double BestSq = TNumericLimits<double>::Max();
	for (const TWeakObjectPtr<UVDSRagdollComponent>& P : People)
	{
		if (P.IsValid() && P->IsStanding())
		{
			const double DistSq = FVector::DistSquared(P->GetCentre(), Near);
			if (DistSq < BestSq)
			{
				BestSq = DistSq;
				Best = P.Get();
			}
		}
	}
	return Best;
}

UVDSRagdollComponent* UVDSInjurySubsystem::FindStandingPersonInPath(const FTransform& Box, const FVector& HalfCm,
	const FVector& Travel, FVector& OutNormal, float& OutAlong) const
{
	const VDS::Vec3 Half = GrownByPerson(Box, HalfCm, PersonRadiusCm, PersonHalfHeightCm);
	// As the box sees it, the person comes towards it.
	const FVector Towards = -Box.InverseTransformVectorNoScale(Travel);
	const VDS::Vec3 Delta(static_cast<float>(Towards.X), static_cast<float>(Towards.Y), static_cast<float>(Towards.Z));
	UVDSRagdollComponent* Best = nullptr;
	for (const TWeakObjectPtr<UVDSRagdollComponent>& P : People)
	{
		if (!P.IsValid() || !P->IsStanding() || !P->CanBeStruck())
		{
			continue;
		}
		const FVector Local = Box.InverseTransformPositionNoScale(P->GetCentre());
		float T = 0.0f;
		VDS::Vec3 N;
		if (VDS::SweptBoxHit(VDS::Vec3(static_cast<float>(Local.X), static_cast<float>(Local.Y), static_cast<float>(Local.Z)),
			Delta, Half, T, N) && (!Best || T < OutAlong))
		{
			Best = P.Get();
			OutAlong = T;
			OutNormal = Box.TransformVectorNoScale(FVector(N.x, N.y, N.z));
		}
	}
	return Best;
}

void UVDSInjurySubsystem::UpdateTyrePrints(UVDSCrashFXSubsystem& FX, float Seconds)
{
	FX.GetBloodPools(Pools);

	for (FTyreTrail& Trail : TyreTrails)
	{
		AVDSDestructibleVehicle* Vehicle = Trail.Vehicle.Get();
		if (!Vehicle)
		{
			continue;
		}
		const FVector Velocity = Vehicle->GetVelocity();
		const bool bMoving = Velocity.SizeSquared() > FMath::Square(TyreMinSpeedCm);
		bool bPrinting = false;
		for (int32 Wheel = 0; Wheel < 4 && bMoving; ++Wheel)
		{
			FVector Ground;
			float HalfWidth = 0.0f, Radius = 0.0f, Load = 0.0f;
			if (!Vehicle->GetWheelPatch(Wheel, Ground, HalfWidth, Radius, Load))
			{
				continue;
			}
			float& Left = Trail.LeftCm[Wheel];
			if (RollsThroughPool(Pools, Ground, Velocity * Seconds))
			{
				Left = TyrePrintCm;
				Trail.Last[Wheel] = Ground;
			}
			else if (Left > 0.0f)
			{
				double Dist = FVector::Dist(Trail.Last[Wheel], Ground);
				if (Dist > 500.0)
				{
					Left = 0.0f; // the car was moved, as by a reset
				}
				while (Left > 0.0f && Dist >= TyrePrintStepCm)
				{
					const FVector End = Trail.Last[Wheel] + (Ground - Trail.Last[Wheel]) * (TyrePrintStepCm / Dist);
					FX.AddBloodMark(EVDSBloodMark::TyrePrint, Trail.Last[Wheel], End, HalfWidth, 0.8f * Left / TyrePrintCm);
					Trail.Last[Wheel] = End;
					Left -= TyrePrintStepCm;
					Dist -= TyrePrintStepCm;
				}
			}
			bPrinting |= Left > 0.0f;
		}
		if (!bPrinting)
		{
			Trail.Vehicle.Reset();
		}
	}

	if (Pools.Num() == 0)
	{
		return;
	}
	for (const FMover& Mover : Movers)
	{
		AVDSDestructibleVehicle* Vehicle = Mover.Vehicle.Get();
		if (!Vehicle || Vehicle->GetVelocity().SizeSquared() <= FMath::Square(TyreMinSpeedCm))
		{
			continue;
		}
		const FVector Position = Vehicle->GetActorLocation();
		if (!Pools.ContainsByPredicate([&Position](const FVector4& Pool)
			{
				return FVector::DistSquared(Position, FVector(Pool.X, Pool.Y, Pool.Z)) < FMath::Square(TyrePoolRangeCm);
			}))
		{
			continue;
		}
		FTyreTrail* Free = nullptr;
		bool bTracked = false;
		for (FTyreTrail& Trail : TyreTrails)
		{
			bTracked |= Trail.Vehicle.Get() == Vehicle;
			if (!Free && !Trail.Vehicle.IsValid())
			{
				Free = &Trail;
			}
		}
		if (bTracked || !Free)
		{
			continue;
		}
		for (int32 Wheel = 0; Wheel < 4; ++Wheel)
		{
			FVector Ground;
			float HalfWidth = 0.0f, Radius = 0.0f, Load = 0.0f;
			const bool bOnPool = Vehicle->GetWheelPatch(Wheel, Ground, HalfWidth, Radius, Load)
				&& RollsThroughPool(Pools, Ground, Vehicle->GetVelocity() * Seconds);
			if (bOnPool && !Free->Vehicle.IsValid())
			{
				*Free = FTyreTrail();
				Free->Vehicle = Vehicle;
			}
			if (bOnPool)
			{
				Free->LeftCm[Wheel] = TyrePrintCm;
				Free->Last[Wheel] = Ground;
			}
		}
	}
}

void UVDSInjurySubsystem::RegisterLimb(AVDSSeveredLimb* Limb)
{
	Limbs.RemoveAll([](const TObjectPtr<AVDSSeveredLimb>& L) { return !IsValid(L); });
	while (Limbs.Num() >= MaxLooseLimbs)
	{
		Limbs[0]->Destroy();
		Limbs.RemoveAt(0);
	}
	Limbs.Add(Limb);
}

void UVDSInjurySubsystem::RemoveLimbs()
{
	for (AVDSSeveredLimb* Limb : Limbs)
	{
		if (IsValid(Limb))
		{
			Limb->Destroy();
		}
	}
	Limbs.Reset();
	for (const TWeakObjectPtr<UVDSRagdollComponent>& P : People)
	{
		if (P.IsValid())
		{
			P->HideWoundCaps();
		}
	}
}

void UVDSInjurySubsystem::ClearGore()
{
	RemoveLimbs();
	for (FTyreTrail& Trail : TyreTrails)
	{
		Trail.Vehicle.Reset();
	}
	for (UDecalComponent* Decal : Decals)
	{
		ReleaseStain(Decal);
	}
	Decals.Reset();
	if (UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>())
	{
		FX->ClearBlood();
	}
}

void UVDSInjurySubsystem::ForgetDriver(UVDSDriverMeshComponent* Driver)
{
	HurtDrivers.Remove(Driver);
	if (PlayerDriver.Get() == Driver)
	{
		PlayerDriver.Reset();
	}
	// A reset car is the same actor, so the blood on it and on its driver goes too.
	if (const AActor* Car = Driver ? Driver->GetOwner() : nullptr)
	{
		Decals.RemoveAll([this, Car](const TObjectPtr<UDecalComponent>& D)
		{
			if (!IsValid(D))
			{
				return true;
			}
			const USceneComponent* Parent = D->GetAttachParent();
			if (!Parent || Parent->GetOwner() != Car)
			{
				return false;
			}
			ReleaseStain(D);
			return true;
		});
		for (FTyreTrail& Trail : TyreTrails)
		{
			if (Trail.Vehicle.Get() == Car)
			{
				Trail.Vehicle.Reset();
			}
		}
	}
	bSummaryDirty = true;
}

void UVDSInjurySubsystem::ResetAll()
{
	ClearGore();
	HurtDrivers.Reset();
	PlayerDriver.Reset();
	LastPerson.Reset();
	ActiveOrder.Reset();
	Summary = FVDSInjurySummary();
	bSummaryDirty = false;
}

void UVDSInjurySubsystem::ApplyShockwave(const FVector& Origin, float RadiusCm, float PeakSpeedCmPerSec)
{
	for (int32 i = 0; i < People.Num(); ++i)
	{
		UVDSRagdollComponent* Person = People[i].Get();
		if (!Person)
		{
			continue;
		}
		const FVector Offset = Person->GetCentre() - Origin;
		const float Dist = static_cast<float>(Offset.Size());
		if (Dist >= RadiusCm)
		{
			continue;
		}
		// The same speed and falloff as the cars get.
		const float Speed = PeakSpeedCmPerSec * (1.0f - Dist / RadiusCm);
		if (Speed >= 200.0f)
		{
			Person->Blast((Offset.GetSafeNormal() + FVector(0.0f, 0.0f, 0.55f)).GetSafeNormal(), Speed * 0.01f);
		}
	}
}

void UVDSInjurySubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const int32 Level = GoreLevel();
	if (Level != GoreLevelSeen)
	{
		if (Level == 0)
		{
			ClearGore();
		}
		else if (GoreLevelSeen >= 2)
		{
			RemoveLimbs(); // what else is there stays
		}
		GoreLevelSeen = Level;
		bSummaryDirty = true;
	}

	if (People.Num() > 0 && DeltaTime > 0.0f)
	{
		for (int32 i = People.Num() - 1; i >= 0; --i)
		{
			if (UVDSRagdollComponent* Person = People[i].Get())
			{
				Person->Update(DeltaTime);
			}
			else
			{
				People.RemoveAtSwap(i, EAllowShrinking::No);
			}
		}
		DetectStrikes(DeltaTime);
		DetectRunOvers(DeltaTime);
		UpdatePersonHulls();
	}

	if (UVDSCrashFXSubsystem* FX = Level > 0 ? GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr)
	{
		// Here and not when the level starts, as the player's own setting is applied after that.
		FX->EnsureBloodLoaded();
		PrepareGore(Level);
		if (Level >= 2)
		{
			for (AVDSSeveredLimb* Limb : Limbs)
			{
				if (IsValid(Limb))
				{
					Limb->Bleed(DeltaTime, *FX);
				}
			}
		}
		TyreSeconds += DeltaTime;
		if (TyreSeconds >= TyreCheckSeconds)
		{
			UpdateTyrePrints(*FX, FMath::Min(TyreSeconds, 0.25f));
			TyreSeconds = 0.0f;
		}
	}

	if (bSummaryDirty)
	{
		bSummaryDirty = false;
		RebuildSummary();
	}
}

void UVDSInjurySubsystem::DetectStrikes(float DeltaTime)
{
	const float Dt = FMath::Min(DeltaTime, 0.1f);
	constexpr float LookAheadSeconds = 1.0f / 60.0f;

	// By index, on a copy: a strike can break panels and glass, which adds and removes movers.
	for (int32 MoverIndex = 0; MoverIndex < Movers.Num(); ++MoverIndex)
	{
		const FMover Mover = Movers[MoverIndex];
		UBoxComponent* Box = Mover.Box.Get();
		if (!Box || !Box->IsSimulatingPhysics())
		{
			continue;
		}
		const FVector MoverVel = Box->GetPhysicsLinearVelocity();
		const float SpeedSq = static_cast<float>(MoverVel.SizeSquared());
		if (SpeedSq < MinMoverSpeedCm * MinMoverSpeedCm)
		{
			continue;
		}
		FTransform BoxXform = Box->GetComponentTransform();
		FVector Extent = Box->GetScaledBoxExtent();
		if (const AVDSDestructibleVehicle* Striker = Mover.Vehicle.Get())
		{
			Striker->GetStrikeBox(BoxXform, Extent);
		}
		const FVector Centre = BoxXform.GetLocation();
		const float Reach = static_cast<float>(Extent.Size()) + FMath::Sqrt(SpeedSq) * (Dt + LookAheadSeconds) + 150.0f;

		for (int32 i = 0; i < People.Num(); ++i)
		{
			if (!Mover.Box.IsValid())
			{
				break; // destroyed by the previous strike
			}
			UVDSRagdollComponent* Person = People[i].Get();
			if (!Person || (Person->IsActive() && !Person->IsResting()))
			{
				continue;
			}
			const FVector PersonPos = Person->GetCentre();
			if (FVector::DistSquared(PersonPos, Centre) > Reach * Reach || !Person->CanBeStruck())
			{
				continue;
			}

			const float Radius = Person->IsStanding() ? PersonRadiusCm : LyingRadiusCm;
			const float HalfHeight = Person->IsStanding() ? PersonHalfHeightCm : LyingHalfHeightCm;
			const VDS::Vec3 Half = GrownByPerson(BoxXform, Extent, Radius, HalfHeight);

			// Sweep from where the person was relative to the box to where they will be, so nothing tunnels.
			const FVector Local = BoxXform.InverseTransformPositionNoScale(PersonPos);
			const FVector LocalVel = BoxXform.InverseTransformVectorNoScale(MoverVel);
			const FVector Start = Local + LocalVel * Dt;
			const FVector Delta = -LocalVel * (Dt + LookAheadSeconds);
			float T = 0.0f;
			VDS::Vec3 N;
			if (!VDS::SweptBoxHit(
				VDS::Vec3(static_cast<float>(Start.X), static_cast<float>(Start.Y), static_cast<float>(Start.Z)),
				VDS::Vec3(static_cast<float>(Delta.X), static_cast<float>(Delta.Y), static_cast<float>(Delta.Z)),
				Half, T, N))
			{
				continue;
			}

			const FVector Normal = BoxXform.TransformVectorNoScale(FVector(N.x, N.y, N.z));
			const FVector LocalContact(
				FMath::Clamp(Local.X, -Extent.X, Extent.X),
				FMath::Clamp(Local.Y, -Extent.Y, Extent.Y),
				FMath::Clamp(Local.Z, -Extent.Z, Extent.Z));
			const FVector Point = BoxXform.TransformPositionNoScale(LocalContact);
			const FVector PointVel = Box->GetPhysicsLinearVelocityAtPoint(Point);
			const float ClosingCm = static_cast<float>(FVector::DotProduct(PointVel, Normal));
			if (ClosingCm < MinMoverSpeedCm)
			{
				continue;
			}
			const float ClosingMps = ClosingCm * 0.01f;
			const float PersonMass = Person->GetMassKg();
			const float MoverMass = Box->GetMass();
			const float ImpulseNs = ClosingMps * PersonMass * MoverMass / FMath::Max(1.0f, MoverMass + PersonMass);

			if (AVDSDestructibleVehicle* Vehicle = Mover.Vehicle.Get())
			{
				Person->Strike(Vehicle, Point, Normal, PointVel, ClosingMps);
				// The car loses that momentum once. The person hull cannot push back.
				const FVector OnCar = -Normal * (ImpulseNs * 100.0f);
				Vehicle->ApplyPersonImpact(Point, OnCar);
			}
			else
			{
				Person->StrikeByObject(Point, Normal * ImpulseNs, ClosingMps, MoverMass, ImpulseNs >= KnockDownImpulseNs);
			}
		}
	}
}

void UVDSInjurySubsystem::DetectRunOvers(float DeltaTime)
{
	for (const FMover& Mover : Movers)
	{
		AVDSDestructibleVehicle* Vehicle = Mover.Vehicle.Get();
		if (!Vehicle || Vehicle->bStagingFrozen || !Vehicle->ChassisBox)
		{
			continue;
		}
		const FVector VehiclePos = Vehicle->GetActorLocation();
		FTransform StrikeXform;
		FVector StrikeHalf;
		Vehicle->GetStrikeBox(StrikeXform, StrikeHalf);
		const float Reach = static_cast<float>(StrikeHalf.Size()) + 200.0f;
		for (int32 i = 0; i < People.Num(); ++i)
		{
			UVDSRagdollComponent* Person = People[i].Get();
			if (Person && !Person->IsStanding() && FVector::DistSquared(Person->GetCentre(), VehiclePos) < Reach * Reach)
			{
				Person->CheckWheels(*Vehicle, DeltaTime);
			}
		}
	}
}

void UVDSInjurySubsystem::UpdatePersonHulls()
{
	bool bAnyActive = false;
	for (const TWeakObjectPtr<UVDSRagdollComponent>& P : ActiveOrder)
	{
		bAnyActive |= P.IsValid() && P->IsActive() && !P->IsResting();
	}
	if (!bAnyActive && !bHullsOn)
	{
		return;
	}
	bHullsOn = false;
	for (const FMover& Mover : Movers)
	{
		AVDSDestructibleVehicle* Vehicle = Mover.Vehicle.Get();
		UBoxComponent* Box = Mover.Box.Get();
		if (!Vehicle || !Box)
		{
			continue;
		}
		bool bWanted = false;
		if (bAnyActive)
		{
			const float Range = 1500.0f + static_cast<float>(Vehicle->GetVelocity().Size()) * 0.25f;
			const FVector Pos = Box->GetComponentLocation();
			for (const TWeakObjectPtr<UVDSRagdollComponent>& P : ActiveOrder)
			{
				if (P.IsValid() && P->IsActive() && !P->IsResting() && FVector::DistSquared(P->GetCentre(), Pos) < Range * Range)
				{
					bWanted = true;
					break;
				}
			}
		}
		Vehicle->SetPersonHullActive(bWanted);
		bHullsOn |= bWanted;
	}
}

const TCHAR* UVDSInjurySubsystem::StatusWord(VDS::Consciousness Status)
{
	switch (Status)
	{
	case VDS::Consciousness::Dead:        return TEXT("dead");
	case VDS::Consciousness::Unconscious: return TEXT("unconscious");
	case VDS::Consciousness::Hurt:        return TEXT("hurt, conscious");
	default:                              return TEXT("unhurt");
	}
}

void UVDSInjurySubsystem::DescribeInjuries(const VDS::InjuryModel& Model, int32 MaxLines, TArray<FString>& OutLines, const UVDSRagdollComponent* Person)
{
	static const TCHAR* Names[VDS::RegionCount] = {
		TEXT("Head"), TEXT("Neck"), TEXT("Chest"), TEXT("Abdomen"), TEXT("Pelvis"),
		TEXT("Left upper arm"), TEXT("Right upper arm"), TEXT("Left forearm"), TEXT("Right forearm"),
		TEXT("Left thigh"), TEXT("Right thigh"), TEXT("Left shin"), TEXT("Right shin") };
	static const TCHAR* Words[7] = { TEXT("none"), TEXT("minor"), TEXT("moderate"), TEXT("serious"), TEXT("severe"), TEXT("critical"), TEXT("unsurvivable") };

	OutLines.Reset();
	for (int32 Ais = 6; Ais >= 1; --Ais)
	{
		for (int32 r = 0; r < VDS::RegionCount && OutLines.Num() < MaxLines; ++r)
		{
			const VDS::BodyRegion Region = static_cast<VDS::BodyRegion>(r);
			const VDS::RegionInjury& Injury = Model.Get(Region);
			if (Injury.Ais != Ais)
			{
				continue;
			}
			const TCHAR* Kind = TEXT("bruising");
			if (Injury.bSevered)
			{
				Kind = CanSever() && Person && Person->HasLostLimb(Region) ? TEXT("traumatic amputation") : TEXT("open fracture");
			}
			else if (Injury.bFractured)
			{
				if (Region == VDS::BodyRegion::Head) Kind = TEXT("skull fracture");
				else if (Region == VDS::BodyRegion::Chest) Kind = TEXT("rib fractures");
				else if (Region >= VDS::BodyRegion::UpperArmL && Ais >= 3) Kind = TEXT("open fracture");
				else Kind = TEXT("fracture");
			}
			else if (Ais >= 2)
			{
				Kind = (Region == VDS::BodyRegion::Head) ? TEXT("concussion") : TEXT("injury");
			}
			OutLines.Add(FString::Printf(TEXT("%s: %s (%s)"), Names[r], Kind, Words[Ais]));
		}
	}
}

void UVDSInjurySubsystem::RebuildSummary()
{
	Summary = FVDSInjurySummary();
	auto Count = [this](VDS::Consciousness Status)
	{
		if (Status == VDS::Consciousness::Hurt) ++Summary.Hurt;
		else if (Status == VDS::Consciousness::Unconscious) ++Summary.Unconscious;
		else if (Status == VDS::Consciousness::Dead) ++Summary.Dead;
	};
	for (const TWeakObjectPtr<UVDSRagdollComponent>& P : People)
	{
		if (P.IsValid())
		{
			Count(P->GetInjuries().Status());
			Summary.LimbsLost += CanSever() ? P->GetLimbsLost() : 0;
		}
	}
	for (const TWeakObjectPtr<UVDSDriverMeshComponent>& D : HurtDrivers)
	{
		if (D.IsValid())
		{
			Count(D->GetInjuries().Status());
		}
	}
	if (const UVDSRagdollComponent* Last = LastPerson.Get())
	{
		const VDS::InjuryModel& Model = Last->GetInjuries();
		if (Model.MaxAis() > 0)
		{
			Summary.LastPersonLine = FString::Printf(TEXT("Latest: %s"), StatusWord(Model.Status()));
			DescribeInjuries(Model, 4, Summary.LastInjuries, Last);
		}
	}
	if (const UVDSDriverMeshComponent* Driver = PlayerDriver.Get())
	{
		TArray<FString> Lines;
		DescribeInjuries(Driver->GetInjuries(), 1, Lines);
		Summary.DriverLine = FString::Printf(TEXT("Your driver: %s. %s"),
			StatusWord(Driver->GetInjuries().Status()), Lines.Num() > 0 ? *Lines[0] : TEXT(""));
	}
}
