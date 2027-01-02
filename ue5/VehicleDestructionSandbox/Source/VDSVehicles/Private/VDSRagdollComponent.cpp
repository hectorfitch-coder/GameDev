#include "VDSRagdollComponent.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSInjurySubsystem.h"
#include "VDSMusicSubsystem.h"
#include "VDSSeveredLimb.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"

namespace
{
	const FName PersonHullTag(TEXT("VDSPersonHull"));
	constexpr float MinImpactDeltaV = 1.5f;

	/** Cut bone and the region it belongs to, in VDS::LimbCut order. */
	const TCHAR* const CutBones[static_cast<int32>(VDS::LimbCut::Count)] = {
		TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("upperarm_l"), TEXT("upperarm_r"),
		TEXT("calf_l"), TEXT("calf_r"), TEXT("thigh_l"), TEXT("thigh_r") };
}

void VDSSetPersonCollision(UPrimitiveComponent* Component)
{
	Component->SetCollisionObjectType(ECC_VDSPerson);
	Component->SetCollisionResponseToAllChannels(ECR_Ignore);
	// Not ECC_Vehicle: only the soft SUV's own boxes use it, and people are pushed by the person hull instead.
	for (const ECollisionChannel Channel : { ECC_WorldStatic, ECC_WorldDynamic, ECC_PhysicsBody, ECC_VDSPerson })
	{
		Component->SetCollisionResponseToChannel(Channel, ECR_Block);
	}
}

UVDSRagdollComponent::UVDSRagdollComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UVDSRagdollComponent::Setup(USkeletalMeshComponent* InBody, USkeletalMeshComponent* Top, USkeletalMeshComponent* Bottom, USkeletalMeshComponent* Shoes, USkeletalMeshComponent* InFace, bool bFemale, int32 Seed)
{
	Body = InBody;
	TopClothing = Top;
	BottomClothing = Bottom;
	ShoesClothing = Shoes;
	Face = InFace;
	for (USkeletalMeshComponent* C : { Top, Bottom, Shoes, InFace })
	{
		if (C)
		{
			C->bUseBoundsFromLeaderPoseComponent = true;
		}
	}

	// Normal build to match the meshes, plus or minus 12 percent.
	FRandomStream Random(Seed * 7919);
	Profile.bFemale = bFemale;
	Profile.MassKg = (bFemale ? 65.0f : 80.0f) * Random.FRandRange(0.88f, 1.12f);
	Profile.Tolerance = Random.FRandRange(0.8f, 1.25f);
	Injuries.Reset(Profile);
	FMemory::Memzero(DecalAis);
	FMemory::Memzero(ProbeWheels);
	GroundZ = static_cast<float>(GetOwner()->GetActorLocation().Z);

	if (UVDSInjurySubsystem* Subsystem = GetInjurySubsystem())
	{
		Subsystem->RegisterPerson(this);
	}
}

void UVDSRagdollComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UVDSInjurySubsystem* Subsystem = GetInjurySubsystem())
	{
		Subsystem->UnregisterPerson(this);
	}
	Super::EndPlay(EndPlayReason);
}

UVDSInjurySubsystem* UVDSRagdollComponent::GetInjurySubsystem() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UVDSInjurySubsystem>() : nullptr;
}

FVector UVDSRagdollComponent::GetCentre() const
{
	if (State == EState::Standing || !Body || ProbeCount == 0)
	{
		return GetOwner()->GetActorLocation() + FVector(0.0f, 0.0f, 90.0f);
	}
	return Body->GetBoneTransform(ProbeBone[0]).GetLocation(); // the pelvis
}

bool UVDSRagdollComponent::CanBeStruck() const
{
	return GetWorld()->GetTimeSeconds() - LastStrikeTime > 0.3;
}

bool UVDSRagdollComponent::RegionForBone(FName Bone, VDS::BodyRegion& Out) const
{
	using VDS::BodyRegion;
	struct FEntry { const TCHAR* Name; BodyRegion Region; };
	static const FEntry Entries[] = {
		{ TEXT("head"), BodyRegion::Head }, { TEXT("neck_01"), BodyRegion::Neck },
		{ TEXT("pelvis"), BodyRegion::Pelvis }, { TEXT("spine_05"), BodyRegion::Chest },
		{ TEXT("clavicle_l"), BodyRegion::Chest }, { TEXT("clavicle_r"), BodyRegion::Chest },
		{ TEXT("spine_01"), BodyRegion::Abdomen },
		{ TEXT("upperarm_l"), BodyRegion::UpperArmL }, { TEXT("upperarm_r"), BodyRegion::UpperArmR },
		{ TEXT("lowerarm_l"), BodyRegion::ForearmL }, { TEXT("lowerarm_r"), BodyRegion::ForearmR },
		{ TEXT("hand_l"), BodyRegion::ForearmL }, { TEXT("hand_r"), BodyRegion::ForearmR },
		{ TEXT("thigh_l"), BodyRegion::ThighL }, { TEXT("thigh_r"), BodyRegion::ThighR },
		{ TEXT("calf_l"), BodyRegion::ShinL }, { TEXT("calf_r"), BodyRegion::ShinR },
		{ TEXT("foot_l"), BodyRegion::ShinL }, { TEXT("foot_r"), BodyRegion::ShinR },
		{ TEXT("ball_l"), BodyRegion::ShinL }, { TEXT("ball_r"), BodyRegion::ShinR } };

	// spine_02 is the middle trunk on the crowd skeleton and the upper trunk on the mannequin.
	static const FName Spine02(TEXT("spine_02"));
	if (Bone == Spine02)
	{
		Out = bHasSpine05 ? BodyRegion::Abdomen : BodyRegion::Chest;
		return true;
	}
	for (const FEntry& E : Entries)
	{
		if (Bone == FName(E.Name))
		{
			Out = E.Region;
			return true;
		}
	}
	return false;
}

float UVDSRagdollComponent::RegionMassKg(VDS::BodyRegion Region) const
{
	return Profile.MassKg * VDS::SegmentMassFraction(Region, Profile.bFemale);
}

bool UVDSRagdollComponent::ActivateRagdoll()
{
	if (State == EState::Active)
	{
		return true;
	}
	AActor* Owner = GetOwner();
	if (!Body || !Body->GetSkeletalMeshAsset() || bGivenUp)
	{
		return false;
	}
	UVDSInjurySubsystem* Subsystem = GetInjurySubsystem();
	if (!Subsystem)
	{
		return false;
	}

	if (State == EState::Standing)
	{
		Owner->SetActorTickEnabled(false); // stop the patrol
		for (USkeletalMeshComponent* C : { Body.Get(), TopClothing.Get(), BottomClothing.Get(), ShoesClothing.Get(), Face.Get() })
		{
			if (C)
			{
				C->bEnableUpdateRateOptimizations = false;
				C->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			}
		}
		Body->bPauseAnims = true;
		// An off-screen pedestrian's bones may be stale; the bodies are created where the bones are.
		Body->RefreshBoneTransforms();
	}
	Body->bNoSkeletonUpdate = false;
	Body->SetComponentTickEnabled(true);
	Body->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);

	VDSSetPersonCollision(Body);
	Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	if (Body->Bodies.Num() == 0 && Body->GetSkeletalMeshAsset()->GetName() == TEXT("SK_Mannequin"))
	{
		Body->SetPhysicsAsset(LoadObject<UPhysicsAsset>(nullptr, TEXT("/Game/AnimStarterPack/UE4_Mannequin/Mesh/SK_Mannequin_PhysicsAsset.SK_Mannequin_PhysicsAsset")));
	}
	if (Body->Bodies.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[VDSRagdoll] %s has no physics asset; it cannot fall."), *Body->GetSkeletalMeshAsset()->GetName());
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		bGivenUp = true;
		return false;
	}

	SetUpBodies();
	Body->SetSimulatePhysics(true);
	Body->SetAllBodiesSimulatePhysics(true);
	// Only this call: SetNotifyRigidBodyCollision first would leave every body filtered without contact events.
	Body->SetAllBodiesNotifyRigidBodyCollision(true);
	Body->OnComponentHit.AddUniqueDynamic(this, &UVDSRagdollComponent::HandleBodyHit);
	Body->WakeAllRigidBodies();

	State = EState::Active;
	ActiveSeconds = 0.0f;
	StillSeconds = 0.0f;
	ContactCount = 0;
	TwitchSeconds = 0.0f;
	bTwitchDecided = false;
	bAtRest = false;

	// A frozen person's lost limbs are lost again on the new bodies.
	for (int32 i = 0; i < static_cast<int32>(VDS::LimbCut::Count); ++i)
	{
		if (SeveredMask & (1u << i))
		{
			Body->HideBoneByName(CutBones[i], PBO_Term);
		}
	}
	if (SeveredMask != 0)
	{
		RenewHitEvents();
	}
	Subsystem->NotifyActivated(this);
	ApplyJointState();
	return true;
}

void UVDSRagdollComponent::SetUpBodies()
{
	const UPhysicsAsset* Asset = Body->GetPhysicsAsset();
	bHasSpine05 = Asset && Asset->FindBodyIndex(TEXT("spine_05")) != INDEX_NONE;

	// Some regions have more than one body; this is each body's share of its region.
	auto Share = [](FName Bone) -> float
	{
		static const FName ClavL(TEXT("clavicle_l")), ClavR(TEXT("clavicle_r")), HandL(TEXT("hand_l")), HandR(TEXT("hand_r"));
		static const FName FootL(TEXT("foot_l")), FootR(TEXT("foot_r")), BallL(TEXT("ball_l")), BallR(TEXT("ball_r"));
		if (Bone == ClavL || Bone == ClavR) return 0.1f;
		if (Bone == HandL || Bone == HandR) return 0.27f;
		if (Bone == FootL || Bone == FootR) return 0.22f;
		if (Bone == BallL || Bone == BallR) return 0.035f;
		return 1.0f;
	};

	float Total = 0.0f;
	VDS::BodyRegion Region;
	for (const FBodyInstance* BodyInst : Body->Bodies)
	{
		if (BodyInst && BodyInst->BodySetup.IsValid() && RegionForBone(BodyInst->BodySetup->BoneName, Region))
		{
			Total += RegionMassKg(Region) * Share(BodyInst->BodySetup->BoneName);
		}
	}
	const float Normalise = Total > 0.0f ? Profile.MassKg / Total : 1.0f;

	ProbeCount = 0;
	BodyVelocity.Init(FVector::ZeroVector, Body->Bodies.Num());
	UPhysicalMaterial* Material = GetInjurySubsystem()->GetBodyPhysicalMaterial();
	for (FBodyInstance* BodyInst : Body->Bodies)
	{
		if (!BodyInst || !BodyInst->IsValidBodyInstance() || !BodyInst->BodySetup.IsValid())
		{
			continue;
		}
		const FName Bone = BodyInst->BodySetup->BoneName;
		const bool bKnown = RegionForBone(Bone, Region);
		BodyInst->SetMassOverride(bKnown ? FMath::Max(0.3f, RegionMassKg(Region) * Share(Bone) * Normalise) : 0.5f, true);
		BodyInst->UpdateMassProperties();
		BodyInst->SetMaxDepenetrationVelocity(300.0f);
		BodyInst->SetUseCCD(bKnown && (Region == VDS::BodyRegion::Pelvis || Region == VDS::BodyRegion::Chest || Region == VDS::BodyRegion::Head));
		BodyInst->SetPhysMaterialOverride(Material);
		if (bKnown && ProbeCount < MaxProbes)
		{
			ProbeName[ProbeCount] = Bone;
			ProbeBone[ProbeCount] = Body->GetBoneIndex(Bone);
			ProbeRegion[ProbeCount] = Region;
			// The pelvis goes first: GetCentre uses it.
			if (Region == VDS::BodyRegion::Pelvis && ProbeCount > 0)
			{
				Swap(ProbeName[0], ProbeName[ProbeCount]);
				Swap(ProbeBone[0], ProbeBone[ProbeCount]);
				Swap(ProbeRegion[0], ProbeRegion[ProbeCount]);
			}
			++ProbeCount;
		}
	}
}

void UVDSRagdollComponent::RecordBodyVelocities()
{
	for (int32 i = 0; i < BodyVelocity.Num() && i < Body->Bodies.Num(); ++i)
	{
		const FBodyInstance* BodyInst = Body->Bodies[i];
		BodyVelocity[i] = BodyInst && BodyInst->IsValidBodyInstance() ? BodyInst->GetUnrealWorldVelocity() : FVector::ZeroVector;
	}
}

void UVDSRagdollComponent::RenewHitEvents()
{
	// Off then on: setting a flag that is already set does nothing.
	Body->SetAllBodiesNotifyRigidBodyCollision(false);
	Body->SetAllBodiesNotifyRigidBodyCollision(true);
}

void UVDSRagdollComponent::Freeze()
{
	if (State != EState::Active)
	{
		return;
	}
	State = EState::Frozen;
	TwitchSeconds = 0.0f;
	ContactCount = 0;
	bAtRest = false;
	// Stop bone updates first, or the body snaps back to its standing pose.
	Body->bNoSkeletonUpdate = true;
	Body->SetComponentTickEnabled(false);
	Body->SetAllBodiesSimulatePhysics(false);
	Body->SetSimulatePhysics(false);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FindHolder();
}

void UVDSRagdollComponent::FindHolder()
{
	FrozenSeconds = 0.0f;
	bHeld = false;
	Holder.Reset();
	const FVector Pelvis = GetCentre();
	const UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>();
	FHitResult Ground;
	if (!FX || FX->TraceBlood(Pelvis + FVector(0.0, 0.0, 10.0), Pelvis - FVector(0.0, 0.0, 45.0), Ground))
	{
		return;
	}
	double Nearest = FMath::Square(60.0);
	for (TActorIterator<AVDSDestructibleVehicle> It(GetWorld()); It; ++It)
	{
		const UBoxComponent* Box = It->ChassisBox;
		if (!Box)
		{
			continue;
		}
		// The box ends below the roof, and a van's well below it.
		const FVector Local = Box->GetComponentTransform().InverseTransformPositionNoScale(Pelvis).GetAbs() - Box->GetScaledBoxExtent();
		const double DistSq = FVector(FMath::Max(Local.X, 0.0), FMath::Max(Local.Y, 0.0), FMath::Max(Local.Z - 150.0, 0.0)).SizeSquared();
		if (DistSq < Nearest)
		{
			Nearest = DistSq;
			Holder = *It;
			HolderPos = Box->GetComponentLocation();
			bHeld = true;
		}
	}
	// Frozen in the air because others had to move: it goes on falling. Twice at most, as it may lie on a loose thing.
	if (!bHeld && AirWakes < 2)
	{
		++AirWakes;
		bHeld = true;
	}
}

void UVDSRagdollComponent::EndRest()
{
	if (IsResting())
	{
		Freeze();
	}
}

void UVDSRagdollComponent::Strike(AVDSDestructibleVehicle* Vehicle, const FVector& Point, const FVector& Normal, const FVector& VehicleVelocity, float ClosingMps)
{
	const EVDSVehicleCategory Category = Vehicle ? Vehicle->VehicleCategory : EVDSVehicleCategory::Car;
	VDS::StrikeInput Input;
	Input.SpeedMps = ClosingMps;
	Input.BonnetEdgeM = (Category == EVDSVehicleCategory::SUV) ? 0.95f : 0.75f;
	Input.bFlatFront = Category == EVDSVehicleCategory::Van || Category == EVDSVehicleCategory::Bus || Category == EVDSVehicleCategory::Lorry;
	// The normal pointing towards the person's right means the vehicle is on their left.
	Input.bFromLeft = FVector::DotProduct(Normal, GetOwner()->GetActorRightVector()) > 0.0;

	EndRest();
	const float FeetZ = static_cast<float>(GetCentre().Z) - 90.0f;
	const bool bWasStanding = State == EState::Standing;
	LastStrikeTime = GetWorld()->GetTimeSeconds();
	if (Vehicle)
	{
		Vehicle->SetPersonHullActive(true);
	}
	if (ActivateRagdoll())
	{
		// Parts at bonnet height or below take the car's speed; the head lags, so the body wraps onto the bonnet.
		const float EdgeCm = Input.BonnetEdgeM * 100.0f;
		// The closing speed is passed on in full; sliding along the bodywork only by friction (pedestrian on car, about 0.2).
		const FVector NormalVelocity = Normal * (ClosingMps * 100.0f);
		const FVector Launch = NormalVelocity + (VehicleVelocity - NormalVelocity) * 0.2f;
		// A blow off the middle also turns the whole body, either way.
		const float Turn = (FMath::RandBool() ? 2.5f : -2.5f) * FMath::Clamp(ClosingMps / 20.0f, 0.0f, 1.0f) * FMath::FRandRange(0.4f, 1.0f);
		const FVector Centre = GetCentre();
		for (FBodyInstance* BodyInst : Body->Bodies)
		{
			if (!BodyInst || !BodyInst->IsValidBodyInstance())
			{
				continue;
			}
			const FVector At = BodyInst->GetUnrealWorldTransform().GetLocation();
			float Take = 1.0f;
			if (!Input.bFlatFront && bWasStanding)
			{
				const float Height = static_cast<float>(At.Z) - FeetZ;
				Take = FMath::Lerp(1.0f, 0.25f, FMath::Clamp((Height - EdgeCm) / FMath::Max(1.0f, 170.0f - EdgeCm), 0.0f, 1.0f));
			}
			FVector Velocity = Launch * Take;
			Velocity.Z += ClosingMps * 100.0f * 0.1f * Take;
			Velocity += FVector::CrossProduct(FVector(0.0f, 0.0f, Turn), At - Centre);
			BodyInst->SetLinearVelocity(Velocity, false);
		}
		RecordBodyVelocities();
	}

	const VDS::StrikeResult Result = VDS::MakeVehicleStrike(Input);
	// What this strike alone does, which decides whether it draws blood.
	VDS::InjuryModel ThisStrike;
	ThisStrike.Reset(Profile);
	for (int32 i = 0; i < Result.Count; ++i)
	{
		Injuries.ApplyImpact(Result.Impacts[i]);
		ThisStrike.ApplyImpact(Result.Impacts[i]);
	}
	ApplyInjuryChanges();

	UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>();
	if (FX && LastStrikeTime - LastHitSoundTime >= 0.25)
	{
		LastHitSoundTime = LastStrikeTime;
		FX->PlayBodyHit(Point, ClosingMps);
	}
	// A person is not something the chassis hits, so the music hears of it from here.
	UVDSMusicSubsystem* Music = Vehicle && !Vehicle->bAIControlled ? GetWorld()->GetSubsystem<UVDSMusicSubsystem>() : nullptr;
	if (Music)
	{
		Music->ReportPlayerHit(ClosingMps);
	}
	if (UVDSInjurySubsystem* Subsystem = ThisStrike.MaxAis() >= 2 ? GetInjurySubsystem() : nullptr)
	{
		Subsystem->BloodFromStrike(Vehicle, Point, Normal, VehicleVelocity, ClosingMps);
	}
}

void UVDSRagdollComponent::StrikeByObject(const FVector& Point, const FVector& ImpulseNs, float ClosingMps, float ObjectMassKg, bool bKnockDown)
{
	LastStrikeTime = GetWorld()->GetTimeSeconds();
	EndRest();

	VDS::RegionImpact Impact;
	Impact.Kind = VDS::ImpactKind::Hard;
	if (State == EState::Standing)
	{
		const float Height = static_cast<float>(Point.Z - GetOwner()->GetActorLocation().Z);
		const bool bLeft = FVector::DotProduct(Point - GetOwner()->GetActorLocation(), GetOwner()->GetActorRightVector()) < 0.0;
		if (Height < 50.0f) Impact.Region = bLeft ? VDS::BodyRegion::ShinL : VDS::BodyRegion::ShinR;
		else if (Height < 90.0f) Impact.Region = bLeft ? VDS::BodyRegion::ThighL : VDS::BodyRegion::ThighR;
		else if (Height < 110.0f) Impact.Region = VDS::BodyRegion::Pelvis;
		else if (Height < 145.0f) Impact.Region = VDS::BodyRegion::Chest;
		else Impact.Region = VDS::BodyRegion::Head;
	}
	else
	{
		Impact.Region = VDS::BodyRegion::Pelvis;
		double Best = TNumericLimits<double>::Max();
		for (int32 i = 0; i < ProbeCount; ++i)
		{
			const double DistSq = FVector::DistSquared(Body->GetBoneTransform(ProbeBone[i]).GetLocation(), Point);
			if (DistSq < Best)
			{
				Best = DistSq;
				Impact.Region = ProbeRegion[i];
			}
		}
	}
	// A light object passes on less speed than a heavy one.
	Impact.DeltaVMps = ClosingMps * ObjectMassKg / FMath::Max(1.0f, ObjectMassKg + RegionMassKg(Impact.Region));
	Impact.bEdgeContact = true;

	if (bKnockDown && ActivateRagdoll())
	{
		// Shared by the whole body: an impulse on one light segment would tear it away from the rest.
		Body->SetAllPhysicsLinearVelocity(ImpulseNs * (100.0f / FMath::Max(1.0f, Profile.MassKg)), true);
		RecordBodyVelocities();
	}
	Injuries.ApplyImpact(Impact);
	ApplyInjuryChanges();
}

void UVDSRagdollComponent::Blast(const FVector& Direction, float SpeedMps)
{
	LastStrikeTime = GetWorld()->GetTimeSeconds();
	EndRest();
	if (ActivateRagdoll())
	{
		Body->SetAllPhysicsLinearVelocity(Direction * (SpeedMps * 100.0f), true);
		RecordBodyVelocities();
	}
	for (const VDS::BodyRegion Region : { VDS::BodyRegion::Chest, VDS::BodyRegion::Head })
	{
		VDS::RegionImpact Impact;
		Impact.Region = Region;
		Impact.Kind = VDS::ImpactKind::Blast;
		Impact.DeltaVMps = SpeedMps;
		Injuries.ApplyImpact(Impact);
	}
	ApplyInjuryChanges();
}

void UVDSRagdollComponent::HandleBodyHit(UPrimitiveComponent* /*HitComponent*/, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	// Nothing touches a frozen body, so nothing hurts one at rest through here either.
	if (State != EState::Active || bAtRest || !OtherComp || OtherActor == GetOwner())
	{
		return;
	}
	if (OtherComp->GetCollisionObjectType() == ECC_WorldStatic && FMath::Abs(Hit.ImpactNormal.Z) > 0.7)
	{
		GroundZ = static_cast<float>(Hit.ImpactPoint.Z);
	}
	VDS::BodyRegion Region;
	if (!RegionForBone(Hit.MyBoneName, Region))
	{
		return;
	}
	const bool bHull = OtherComp->ComponentHasTag(PersonHullTag);
	if (bHull && !CanBeStruck())
	{
		return; // already counted by Strike
	}
	float DeltaV = static_cast<float>(NormalImpulse.Size() * 0.01) / FMath::Max(0.5f, RegionMassKg(Region));
	// The impulse includes load passed on from joined segments, so cap it at the speed the part had
	// relative to what it hit (1.1 allows for restitution). The hull is attached and not simulating,
	// so its own velocity reads zero; the vehicle's is the real one.
	const int32 BodyIndex = Body->GetPhysicsAsset() ? Body->GetPhysicsAsset()->FindBodyIndex(Hit.MyBoneName) : INDEX_NONE;
	if (BodyVelocity.IsValidIndex(BodyIndex))
	{
		const FVector OtherVelocity = OtherComp->IsSimulatingPhysics() || !OtherActor ? OtherComp->GetComponentVelocity() : OtherActor->GetVelocity();
		DeltaV = FMath::Min(DeltaV, static_cast<float>(1.1 * 0.01 * (BodyVelocity[BodyIndex] - OtherVelocity).Size()));
	}
	if (DeltaV < MinImpactDeltaV)
	{
		return;
	}
	VDS::RegionImpact Impact;
	Impact.Region = Region;
	Impact.Kind = (bHull || OtherComp->GetCollisionObjectType() == ECC_VDSPerson) ? VDS::ImpactKind::Padded : VDS::ImpactKind::Hard;
	Impact.DeltaVMps = DeltaV;
	const uint8 Before = Injuries.Get(Region).Ais;
	// Joints and bodies must not be changed inside the physics callback; Update does that.
	bInjuryPending |= Injuries.ApplyImpact(Impact) > Before;

	const bool bBlood = Injuries.MaxAis() >= 2 && UVDSInjurySubsystem::IsGoreEnabled();
	if (DeltaV >= 4.0f || bBlood)
	{
		int32 Slot = ContactCount;
		if (ContactCount < MaxContacts)
		{
			++ContactCount;
		}
		else
		{
			// The hardest few are kept.
			Slot = 0;
			for (int32 i = 1; i < MaxContacts; ++i)
			{
				Slot = Contacts[i].SpeedMps < Contacts[Slot].SpeedMps ? i : Slot;
			}
			if (Contacts[Slot].SpeedMps >= DeltaV)
			{
				return;
			}
		}
		FContact& Contact = Contacts[Slot];
		Contact.Point = Hit.ImpactPoint;
		Contact.Normal = Hit.ImpactNormal;
		Contact.Other = OtherComp;
		Contact.SpeedMps = DeltaV;
	}
}

void UVDSRagdollComponent::UseContacts()
{
	const int32 Count = ContactCount;
	ContactCount = 0;
	UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>();
	UVDSInjurySubsystem* Subsystem = GetInjurySubsystem();
	if (!FX || !Subsystem)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bBlood = Injuries.MaxAis() >= 2 && UVDSInjurySubsystem::IsGoreEnabled();
	const FVector Centre = GetCentre();
	for (int32 i = 0; i < Count; ++i)
	{
		const FContact& Contact = Contacts[i];
		if (Contact.SpeedMps >= 4.0f && Now - LastHitSoundTime >= 0.25)
		{
			LastHitSoundTime = Now;
			FX->PlayBodyHit(Contact.Point, Contact.SpeedMps);
		}
		UPrimitiveComponent* Other = Contact.Other.Get();
		if (!bBlood || !Other || Other->GetCollisionObjectType() == ECC_VDSPerson
			|| Now - LastMarkTime < 0.12 || FVector::DistSquared(Contact.Point, LastMarkPos) < FMath::Square(25.0))
		{
			continue;
		}
		// Towards the body, whichever way the contact gave it.
		const FVector Normal = FVector::DotProduct(Contact.Normal, Centre - Contact.Point) < 0.0 ? -Contact.Normal : Contact.Normal;
		if (Other->ComponentHasTag(PersonHullTag))
		{
			AVDSDestructibleVehicle* Vehicle = Cast<AVDSDestructibleVehicle>(Other->GetOwner());
			if (!Vehicle)
			{
				continue;
			}
			Subsystem->AddCarStain(Vehicle, Contact.Point, Normal, Vehicle->GetVelocity(), Contact.SpeedMps);
		}
		else if (FMath::Abs(Normal.Z) <= 0.7)
		{
			Subsystem->AddSurfaceSplat(Other, Contact.Point, Normal, Contact.SpeedMps);
		}
		else if (Contact.SpeedMps >= 3.0f)
		{
			FX->AddBloodMark(EVDSBloodMark::Splat, Contact.Point, Contact.Point, FMath::FRandRange(10.0f, 20.0f));
			FX->SpawnBloodBurst(Contact.Point + Normal * 5.0f, Normal, FVector::ZeroVector, 0.15f);
		}
		else
		{
			continue;
		}
		LastMarkTime = Now;
		LastMarkPos = Contact.Point;
	}
}

void UVDSRagdollComponent::PulseStumps(float DeltaTime)
{
	UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>();
	bool bLeft = false;
	for (int32 i = 0; i < StumpCount; ++i)
	{
		FStump& Stump = Stumps[i];
		if (Stump.PulsesLeft <= 0)
		{
			continue;
		}
		Stump.Wait -= DeltaTime;
		if (Stump.Wait <= 0.0f && FX && Body)
		{
			const FTransform Bone = Body->GetBoneTransform(Stump.Bone);
			FX->SpawnBloodBurst(Bone.TransformPosition(Stump.Offset), Bone.TransformVectorNoScale(Stump.Direction),
				FVector::ZeroVector, 0.05f * Stump.PulsesLeft, 0.4f + 0.1f * Stump.PulsesLeft, false);
			Stump.Wait = 0.75f;
			--Stump.PulsesLeft;
		}
		bLeft |= Stump.PulsesLeft > 0;
	}
	if (!bLeft)
	{
		StumpCount = 0;
	}
}

void UVDSRagdollComponent::UpdateTwitch(float DeltaTime)
{
	const VDS::Consciousness Status = Injuries.Status();
	if ((Status != VDS::Consciousness::Hurt && Status != VDS::Consciousness::Unconscious) || !UVDSInjurySubsystem::IsGoreEnabled()
		|| ProbeCount == 0)
	{
		TwitchSeconds = 0.0f;
		return;
	}
	if (!bTwitchDecided)
	{
		// Once, when they have come to rest on the ground.
		const FBodyInstance* Root = Body->GetBodyInstance(ProbeName[0]);
		if (!Root || Body->GetBoneTransform(ProbeBone[0]).GetLocation().Z - GroundZ >= 45.0
			|| Root->GetUnrealWorldVelocity().SizeSquared() >= FMath::Square(100.0))
		{
			return;
		}
		bTwitchDecided = true;
		UVDSInjurySubsystem* Subsystem = GetInjurySubsystem();
		if (!Subsystem || !Subsystem->TryStartTwitch(this))
		{
			return;
		}
		bTwitchWeak = Status == VDS::Consciousness::Unconscious;
		TwitchSeconds = bTwitchWeak ? 3.0f : FMath::FRandRange(3.0f, 6.0f);
		TwitchesLeft = bTwitchWeak ? FMath::RandRange(1, 2) : MAX_int32;
		TwitchWait = FMath::FRandRange(0.5f, 0.9f);
		return;
	}
	if (TwitchSeconds <= 0.0f)
	{
		return;
	}
	// Knocked out on the way: no more moving.
	if (!bTwitchWeak && Status == VDS::Consciousness::Unconscious)
	{
		TwitchSeconds = 0.0f;
		return;
	}
	TwitchSeconds -= DeltaTime;
	TwitchWait -= DeltaTime;
	if (TwitchWait > 0.0f || TwitchesLeft <= 0)
	{
		return;
	}
	TwitchWait = FMath::FRandRange(0.5f, 0.9f);
	--TwitchesLeft;
	static const FName Movable[] = { TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r"),
		TEXT("upperarm_l"), TEXT("upperarm_r"), TEXT("head") };
	const int32 Parts = bTwitchWeak ? 1 : FMath::RandRange(1, 2);
	for (int32 i = 0; i < Parts; ++i)
	{
		FBodyInstance* Part = Body->GetBodyInstance(Movable[FMath::RandRange(0, static_cast<int32>(UE_ARRAY_COUNT(Movable)) - 1)]);
		if (Part && Part->IsValidBodyInstance())
		{
			const float Rate = bTwitchWeak ? FMath::FRandRange(0.4f, 0.7f) : FMath::FRandRange(0.8f, 1.6f);
			Part->SetAngularVelocityInRadians(FMath::VRand() * Rate, true);
			Part->WakeInstance();
		}
	}
}

void UVDSRagdollComponent::CheckWheels(const AVDSDestructibleVehicle& Vehicle, float DeltaTime)
{
	if (!Body || ProbeCount == 0)
	{
		return;
	}
	const FVector VehicleVelocity = Vehicle.GetVelocity();
	const FVector Forward = Vehicle.GetActorForwardVector();
	const FVector Right = Vehicle.GetActorRightVector();
	const float Sweep = static_cast<float>(FVector::DotProduct(VehicleVelocity, Forward)) * FMath::Min(DeltaTime, 0.1f);

	bool bCrushed = false;
	for (int32 Wheel = 0; Wheel < 4; ++Wheel)
	{
		FVector Ground;
		float HalfWidth = 0.0f, Radius = 0.0f, Load = 0.0f;
		if (!Vehicle.GetWheelPatch(Wheel, Ground, HalfWidth, Radius, Load))
		{
			continue;
		}
		for (int32 i = 0; i < ProbeCount; ++i)
		{
			const FVector Offset = Body->GetBoneTransform(ProbeBone[i]).GetLocation() - Ground;
			const float Along = static_cast<float>(FVector::DotProduct(Offset, Forward));
			const float Across = static_cast<float>(FVector::DotProduct(Offset, Right));
			// The wheel has just travelled Sweep along its path, so look that far behind it as well.
			const bool bUnder = Offset.Z < 40.0 && Offset.Z > -30.0
				&& FMath::Abs(Across) < HalfWidth + 6.0f
				&& Along < 0.6f * Radius + FMath::Max(0.0f, -Sweep)
				&& Along > -0.6f * Radius - FMath::Max(0.0f, Sweep);
			const uint8 Bit = static_cast<uint8>(1 << Wheel);
			if (ProbeVehicle[i].Get() != &Vehicle)
			{
				if (!bUnder)
				{
					continue;
				}
				ProbeVehicle[i] = &Vehicle;
				ProbeWheels[i] = 0;
			}
			if (!bUnder)
			{
				ProbeWheels[i] &= static_cast<uint8>(~Bit);
				continue;
			}
			if (ProbeWheels[i] & Bit)
			{
				continue; // one load per part per pass
			}
			ProbeWheels[i] |= Bit;

			VDS::RegionImpact Impact;
			Impact.Region = ProbeRegion[i];
			Impact.Kind = VDS::ImpactKind::Crush;
			Impact.ForceN = Load;
			Injuries.ApplyImpact(Impact);
			bCrushed = true;
		}
	}
	if (bCrushed)
	{
		// A frozen person being run over comes back to life as a ragdoll so the wheel can move them.
		EndRest();
		ActivateRagdoll();
		ApplyInjuryChanges();
	}
}

void UVDSRagdollComponent::ApplyInjuryChanges()
{
	bInjuryPending = false;

	// Knocked out or killed by something too light to push them over: they still fall.
	const VDS::Consciousness Status = Injuries.Status();
	if (State == EState::Standing && (Status == VDS::Consciousness::Unconscious || Status == VDS::Consciousness::Dead))
	{
		ActivateRagdoll();
	}

	VDS::LimbCut Cut;
	while (Injuries.ConsumeSever(Cut))
	{
		// Below full gore the hit stays an open fracture.
		if (UVDSInjurySubsystem::CanSever() && State == EState::Active)
		{
			SeverLimb(Cut);
		}
	}
	ApplyJointState();

	UVDSInjurySubsystem* Subsystem = GetInjurySubsystem();
	if (!Subsystem || !Body)
	{
		return;
	}
	// Blood on clothing where the injury has got worse.
	const int32 MaxParts = UVDSInjurySubsystem::CanSever() ? 7 : 4;
	int32 DecalCount = 0;
	for (int32 r = 0; r < VDS::RegionCount; ++r)
	{
		DecalCount += DecalAis[r] > 0 ? 1 : 0;
	}
	for (int32 i = 0; i < ProbeCount && State == EState::Active; ++i)
	{
		const int32 Region = static_cast<int32>(ProbeRegion[i]);
		const uint8 Ais = Injuries.Get(ProbeRegion[i]).Ais;
		if (Ais < 2 || Ais <= DecalAis[Region] || (DecalAis[Region] == 0 && DecalCount >= MaxParts))
		{
			continue;
		}
		const FVector Location = Body->GetBoneTransform(ProbeBone[i]).GetLocation();
		const FRotator Rotation(FMath::FRandRange(-60.0f, 60.0f), FMath::FRandRange(-180.0f, 180.0f), FMath::FRandRange(-180.0f, 180.0f));
		// A round or a thrown splat, from the sheet's first two rows.
		if (Subsystem->AddStain(Body, ProbeName[i], Location, Rotation, 8.0f + 4.0f * Ais, 14.0f, FMath::RandRange(0, 7)))
		{
			DecalCount += DecalAis[Region] == 0 ? 1 : 0;
			DecalAis[Region] = Ais;
		}
	}
	Subsystem->NotifyInjury(this);
}

void UVDSRagdollComponent::ApplyJointState()
{
	if (State != EState::Active || !Body)
	{
		return;
	}
	const VDS::Consciousness Status = Injuries.Status();
	// Muscle tone: some bracing if lightly hurt, fading over 4 s; none when unconscious or dead.
	const bool bTone = (Status == VDS::Consciousness::Hurt || Status == VDS::Consciousness::Unhurt) && Injuries.MaxAis() <= 2;
	const float Tone = bTone ? FMath::Clamp(1.0f - ToneSeconds / 4.0f, 0.0f, 1.0f) : 0.0f;
	Body->bUpdateJointsFromAnimation = Tone > 0.0f;

	auto Broken = [this](VDS::BodyRegion Region) { return Injuries.Get(Region).bFractured; };
	using VDS::BodyRegion;
	const bool bElbowL = Broken(BodyRegion::UpperArmL) || Broken(BodyRegion::ForearmL);
	const bool bElbowR = Broken(BodyRegion::UpperArmR) || Broken(BodyRegion::ForearmR);
	const bool bKneeL = Broken(BodyRegion::ThighL) || Broken(BodyRegion::ShinL);
	const bool bKneeR = Broken(BodyRegion::ThighR) || Broken(BodyRegion::ShinR);
	static const FName LowerArmL(TEXT("lowerarm_l")), LowerArmR(TEXT("lowerarm_r")), CalfL(TEXT("calf_l")), CalfR(TEXT("calf_r"));

	for (FConstraintInstance* Joint : Body->Constraints)
	{
		if (!Joint || !Joint->IsValidConstraintInstance())
		{
			continue;
		}
		const FName Bone = Joint->GetChildBoneName();
		const bool bBroken = (Bone == LowerArmL && bElbowL) || (Bone == LowerArmR && bElbowR)
			|| (Bone == CalfL && bKneeL) || (Bone == CalfR && bKneeR);
		if (bBroken)
		{
			// The bone has no joint mid-shaft, so the break shows as the nearest joint bending the wrong way.
			Joint->SetAngularSwing1Limit(ACM_Limited, 70.0f);
			Joint->SetAngularSwing2Limit(ACM_Limited, 70.0f);
			Joint->SetAngularTwistLimit(ACM_Limited, 45.0f);
		}
		const bool bElbow = Bone == LowerArmL || Bone == LowerArmR;
		const float Spring = bBroken ? 0.0f : Tone * (bElbow ? 200.0f : 60.0f);
		Joint->SetAngularDriveMode(EAngularDriveMode::TwistAndSwing);
		Joint->SetOrientationDriveTwistAndSwing(Spring > 0.0f, Spring > 0.0f);
		Joint->SetAngularVelocityDriveTwistAndSwing(true, true);
		Joint->SetAngularDriveParams(Spring, Spring > 0.0f ? 8.0f : (bBroken ? 1.0f : 3.0f), 0.0f);
	}
}

void UVDSRagdollComponent::SeverLimb(VDS::LimbCut Cut)
{
	const int32 Index = static_cast<int32>(Cut);
	const FName CutBone(CutBones[Index]);
	const int32 BoneIndex = Body->GetBoneIndex(CutBone);
	const FBodyInstance* CutBody = Body->GetBodyInstance(CutBone);
	if (BoneIndex == INDEX_NONE || !CutBody || !CutBody->IsValidBodyInstance())
	{
		return;
	}
	const bool bArm = Index < static_cast<int32>(VDS::LimbCut::KneeL);
	const bool bWholeLimb = Cut == VDS::LimbCut::ShoulderL || Cut == VDS::LimbCut::ShoulderR || Cut == VDS::LimbCut::HipL || Cut == VDS::LimbCut::HipR;
	const float MassKg = Profile.MassKg * (bArm ? (bWholeLimb ? 0.05f : 0.022f) : (bWholeLimb ? 0.19f : 0.058f));

	const FVector CutLocation = Body->GetBoneTransform(BoneIndex).GetLocation();
	const FVector Velocity = CutBody->GetUnrealWorldVelocity();
	const FName ParentBone = Body->GetParentBone(CutBone);
	const FVector Spin(FMath::FRandRange(-360.0f, 360.0f), FMath::FRandRange(-360.0f, 360.0f), FMath::FRandRange(-360.0f, 360.0f));
	const FVector Outwards = (CutLocation - Body->GetSocketLocation(ParentBone)).GetSafeNormal();

	// The limb copies the pose, so it is made before the body's own bones are hidden.
	AVDSSeveredLimb* Limb = AVDSSeveredLimb::Spawn(
		GetWorld(), Body,
		bArm ? TopClothing.Get() : BottomClothing.Get(), bArm ? nullptr : ShoesClothing.Get(),
		CutBone, MassKg, Velocity, Spin);
	Body->HideBoneByName(CutBone, PBO_Term);
	RenewHitEvents();
	SeveredMask |= 1u << Index;
	++LimbsLost;

	if (UStaticMeshComponent* Cap = AVDSSeveredLimb::AddWoundCap(Body, ParentBone, CutLocation))
	{
		WoundCaps.Add(Cap);
	}
	if (UVDSInjurySubsystem* Subsystem = GetInjurySubsystem())
	{
		if (Limb)
		{
			Subsystem->RegisterLimb(Limb);
			Limb->StartBleeding(GroundZ);
		}
		Subsystem->AddBlood(FVector(CutLocation.X, CutLocation.Y, GroundZ), 30.0f);
	}
	if (UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>())
	{
		FX->SpawnBloodBurst(CutLocation, Outwards, Velocity, 1.0f);
	}
	const int32 ParentIndex = Body->GetBoneIndex(ParentBone);
	if (ParentIndex != INDEX_NONE && StumpCount < MaxStumps)
	{
		const FTransform Parent = Body->GetBoneTransform(ParentIndex);
		FStump& Stump = Stumps[StumpCount++];
		Stump.Bone = ParentIndex;
		Stump.Offset = Parent.InverseTransformPosition(CutLocation);
		Stump.Direction = Parent.InverseTransformVectorNoScale(Outwards);
		Stump.PulsesLeft = 6;
		Stump.Wait = 0.75f;
	}
}

bool UVDSRagdollComponent::HasLostLimb(VDS::BodyRegion Region) const
{
	using VDS::BodyRegion;
	using VDS::LimbCut;
	auto Off = [this](LimbCut Cut) { return (SeveredMask & (1u << static_cast<uint32>(Cut))) != 0; };
	switch (Region)
	{
	case BodyRegion::UpperArmL: return Off(LimbCut::ShoulderL);
	case BodyRegion::UpperArmR: return Off(LimbCut::ShoulderR);
	case BodyRegion::ForearmL:  return Off(LimbCut::ElbowL) || Off(LimbCut::ShoulderL);
	case BodyRegion::ForearmR:  return Off(LimbCut::ElbowR) || Off(LimbCut::ShoulderR);
	case BodyRegion::ThighL:    return Off(LimbCut::HipL);
	case BodyRegion::ThighR:    return Off(LimbCut::HipR);
	case BodyRegion::ShinL:     return Off(LimbCut::KneeL) || Off(LimbCut::HipL);
	case BodyRegion::ShinR:     return Off(LimbCut::KneeR) || Off(LimbCut::HipR);
	default:                    return false;
	}
}

void UVDSRagdollComponent::HideWoundCaps()
{
	StumpCount = 0;
	for (UStaticMeshComponent* Cap : WoundCaps)
	{
		if (IsValid(Cap))
		{
			Cap->SetVisibility(false);
		}
	}
}

void UVDSRagdollComponent::Update(float DeltaTime)
{
	// The same blow hurts as much at every level. A body that has lost a limb may still fall another way.
	Injuries.SetSeverEase(UVDSInjurySubsystem::CanSever() ? 0.65f : 1.0f);
	if (StumpCount > 0)
	{
		PulseStumps(DeltaTime);
	}
	if (State == EState::Frozen && bHeld)
	{
		// Not at once, or more people than may move at a time would take turns every frame.
		FrozenSeconds += DeltaTime;
		const AVDSDestructibleVehicle* Car = Holder.Get();
		if (FrozenSeconds >= 0.5f
			&& (!Car || !Car->ChassisBox || FVector::DistSquared(Car->ChassisBox->GetComponentLocation(), HolderPos) > FMath::Square(20.0)))
		{
			bHeld = false;
			ActivateRagdoll();
		}
	}
	if (State != EState::Active)
	{
		return;
	}
	if (bInjuryPending)
	{
		ApplyInjuryChanges();
	}

	if (ContactCount > 0)
	{
		UseContacts();
	}

	ActiveSeconds += DeltaTime;
	if (Body->bUpdateJointsFromAnimation)
	{
		ToneSeconds += DeltaTime;
		ToneRefreshSeconds += DeltaTime;
		if (ToneRefreshSeconds >= 0.25f)
		{
			ToneRefreshSeconds = 0.0f;
			ApplyJointState();
		}
	}
	UpdateBlood(DeltaTime);
	RecordBodyVelocities();

	const FBodyInstance* Root = ProbeCount > 0 ? Body->GetBodyInstance(ProbeName[0]) : nullptr;
	const bool bStill = !Root || Root->GetUnrealWorldVelocity().SizeSquared() < 64.0;
	StillSeconds = bStill ? StillSeconds + DeltaTime : 0.0f;
	// Rest is measured the same at every gore level, and any moving about comes after it.
	if (!bAtRest && StillSeconds >= 1.0f)
	{
		bAtRest = true;
		// All but the ground passes through, as through a frozen body. Only those lying on the ground stay moving.
		for (const ECollisionChannel Channel : { ECC_WorldDynamic, ECC_PhysicsBody, ECC_VDSPerson })
		{
			Body->SetCollisionResponseToChannel(Channel, ECR_Ignore);
		}
	}
	if (bAtRest)
	{
		UpdateTwitch(DeltaTime);
	}
	if ((StillSeconds >= 1.0f && !IsTwitching()) || ActiveSeconds >= 15.0f)
	{
		Freeze();
	}
}

void UVDSRagdollComponent::UpdateBlood(float DeltaTime)
{
	if (ProbeCount == 0 || Injuries.MaxAis() < 2 || !UVDSInjurySubsystem::IsGoreEnabled())
	{
		return;
	}
	UVDSInjurySubsystem* Subsystem = GetInjurySubsystem();
	const FBodyInstance* Root = Body->GetBodyInstance(ProbeName[0]);
	if (!Subsystem || !Root)
	{
		return;
	}
	const FVector Pelvis = Body->GetBoneTransform(ProbeBone[0]).GetLocation();
	const bool bOnGround = Pelvis.Z - GroundZ < 45.0;
	const float Speed = static_cast<float>(Root->GetUnrealWorldVelocity().Size());
	const FVector Mark(Pelvis.X, Pelvis.Y, GroundZ);
	SlowSeconds = Speed < 30.0f ? SlowSeconds + DeltaTime : 0.0f;
	if (bOnGround && Speed > 50.0f)
	{
		const double Dist = bHasSmearPos ? FVector::Dist(Mark, LastSmearPos) : 0.0;
		if (!bHasSmearPos || Dist > 100.0)
		{
			LastSmearPos = Mark;
			bHasSmearPos = true;
		}
		else if (Dist >= 10.0)
		{
			Subsystem->AddBloodSmear(LastSmearPos, Mark, 8.0f + 3.0f * Injuries.MaxAis());
			LastSmearPos = Mark;
		}
	}
	// One held up on a car or a barrier drips onto what is below.
	else if (SlowSeconds > (bOnGround ? 0.0f : 0.3f) && PoolCount < MaxPools
		&& (PoolCount == 0 || FVector::DistSquared(Pelvis, LastPoolPos) > FMath::Square(150.0)
			|| (bOnGround && LastPoolPos.Z - Pelvis.Z > 30.0))) // slid off what held it up
	{
		++PoolCount;
		LastPoolPos = Pelvis;
		// Under the worst-hurt part. The ground below is found when the pool is added.
		FVector Under = Pelvis;
		uint8 Worst = 0;
		for (int32 i = 0; i < ProbeCount; ++i)
		{
			const uint8 Ais = Injuries.Get(ProbeRegion[i]).Ais;
			if (Ais > Worst)
			{
				Worst = Ais;
				const FVector Part = Body->GetBoneTransform(ProbeBone[i]).GetLocation();
				Under = Part;
			}
		}
		if (bOnGround) Under.Z = GroundZ;
		const float Scale = UVDSInjurySubsystem::CanSever() ? 1.4f : 1.0f;
		Subsystem->AddBlood(Under, (15.0f + 12.0f * Injuries.MaxAis()) * Scale);
	}
}
