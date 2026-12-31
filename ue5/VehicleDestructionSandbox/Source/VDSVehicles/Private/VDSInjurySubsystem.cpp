#include "VDSInjurySubsystem.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSDeformationComponent.h"
#include "VDSDestructibleVehicle.h"
#include "VDSDriverHelper.h"
#include "VDSRagdollComponent.h"
#include "VDSSeveredLimb.h"
#include "Components/BoxComponent.h"
#include "Components/DecalComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

static TAutoConsoleVariable<int32> CVarVDSGore(
	TEXT("vds.Gore"), 1,
	TEXT("1: blood marks and traumatic amputation. 0: neither; an amputating hit is an open fracture."));

namespace
{
	constexpr float PersonRadiusCm = 25.0f;
	constexpr float PersonHalfHeightCm = 90.0f;
	constexpr float LyingRadiusCm = 60.0f;
	constexpr float LyingHalfHeightCm = 25.0f;
	constexpr float MinMoverSpeedCm = 150.0f;
	constexpr float KnockDownImpulseNs = 40.0f;
}

bool UVDSInjurySubsystem::IsGoreEnabled()
{
	return CVarVDSGore.GetValueOnGameThread() != 0;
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

void UVDSInjurySubsystem::RegisterPerson(UVDSRagdollComponent* Person)
{
	if (ActiveOrder.Max() == 0)
	{
		ActiveOrder.Reserve(MaxActiveRagdolls + 1);
		People.Reserve(64);
	}
	People.AddUnique(Person);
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
	bSummaryDirty = true;
}

void UVDSInjurySubsystem::AddBlood(const FVector& Pos, float RadiusCm)
{
	if (IsGoreEnabled())
	{
		if (UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>())
		{
			FX->AddBloodMark(Pos, Pos, RadiusCm);
		}
	}
}

void UVDSInjurySubsystem::AddBloodSmear(const FVector& A, const FVector& B, float WidthCm)
{
	if (IsGoreEnabled())
	{
		if (UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>())
		{
			FX->AddBloodMark(A, B, WidthCm * 0.5f);
		}
	}
}

UDecalComponent* UVDSInjurySubsystem::AddBloodDecal(USceneComponent* Parent, FName Bone, const FVector& Location, const FRotator& Rotation, float SizeCm)
{
	if (!IsGoreEnabled() || !Parent)
	{
		return nullptr;
	}
	if (!bDecalMaterialTried)
	{
		bDecalMaterialTried = true;
		DecalMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_BloodDecal.M_VDS_BloodDecal"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!DecalMaterial)
		{
			UE_LOG(LogTemp, Warning, TEXT("[VDSInjury] M_VDS_BloodDecal is missing; no blood on clothing. Run tools/assets/build_crash_assets.py."));
		}
	}
	if (!DecalMaterial)
	{
		return nullptr;
	}
	Decals.RemoveAll([](const TObjectPtr<UDecalComponent>& D) { return !IsValid(D); });
	while (Decals.Num() >= MaxDecals)
	{
		Decals[0]->DestroyComponent();
		Decals.RemoveAt(0);
	}
	UDecalComponent* Decal = UGameplayStatics::SpawnDecalAttached(
		DecalMaterial, FVector(14.0f, SizeCm, SizeCm), Parent, Bone, Location, Rotation, EAttachLocation::KeepWorldPosition);
	if (Decal)
	{
		Decal->SetFadeScreenSize(0.002f);
		Decals.Add(Decal);
	}
	return Decal;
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

void UVDSInjurySubsystem::ClearGore()
{
	for (AVDSSeveredLimb* Limb : Limbs)
	{
		if (IsValid(Limb))
		{
			Limb->Destroy();
		}
	}
	Limbs.Reset();
	for (UDecalComponent* Decal : Decals)
	{
		if (IsValid(Decal))
		{
			Decal->DestroyComponent();
		}
	}
	Decals.Reset();
	if (UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>())
	{
		FX->ClearBlood();
	}
	for (const TWeakObjectPtr<UVDSRagdollComponent>& P : People)
	{
		if (P.IsValid())
		{
			P->HideWoundCaps();
		}
	}
}

void UVDSInjurySubsystem::ForgetDriver(UVDSDriverMeshComponent* Driver)
{
	HurtDrivers.Remove(Driver);
	if (PlayerDriver.Get() == Driver)
	{
		PlayerDriver.Reset();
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

	const bool bGore = IsGoreEnabled();
	if (bGore != bGoreWasEnabled)
	{
		bGoreWasEnabled = bGore;
		if (!bGore)
		{
			ClearGore();
		}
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
			if (!Person || Person->IsActive())
			{
				continue;
			}
			const FVector PersonPos = Person->GetCentre();
			if (FVector::DistSquared(PersonPos, Centre) > Reach * Reach || !Person->CanBeStruck())
			{
				continue;
			}

			// The box grown by the person's shape along each of its own axes.
			const float Radius = Person->IsStanding() ? PersonRadiusCm : LyingRadiusCm;
			const float HalfHeight = Person->IsStanding() ? PersonHalfHeightCm : LyingHalfHeightCm;
			VDS::Vec3 Half;
			float* HalfAxis[3] = { &Half.x, &Half.y, &Half.z };
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				FVector Dir = FVector::ZeroVector;
				Dir[Axis] = 1.0;
				const float Up = FMath::Abs(static_cast<float>(BoxXform.TransformVectorNoScale(Dir).Z));
				*HalfAxis[Axis] = static_cast<float>(Extent[Axis]) + Radius * FMath::Sqrt(FMath::Max(0.0f, 1.0f - Up * Up)) + HalfHeight * Up;
			}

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
		bAnyActive |= P.IsValid() && P->IsActive();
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
				if (P.IsValid() && P->IsActive() && FVector::DistSquared(P->GetCentre(), Pos) < Range * Range)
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

void UVDSInjurySubsystem::DescribeInjuries(const VDS::InjuryModel& Model, int32 MaxLines, TArray<FString>& OutLines)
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
				Kind = IsGoreEnabled() ? TEXT("traumatic amputation") : TEXT("open fracture");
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
			Summary.LimbsLost += IsGoreEnabled() ? P->GetLimbsLost() : 0;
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
			DescribeInjuries(Model, 4, Summary.LastInjuries);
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
