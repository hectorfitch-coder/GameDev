#include "VDSSeveredLimb.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSRagdollComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

void UVDSLimbMeshComponent::RefreshBoneTransforms(FActorComponentTickFunction* TickFunction)
{
	if (Pose.Num() == 0 || Pose.Num() != GetNumComponentSpaceTransforms())
	{
		Super::RefreshBoneTransforms(TickFunction);
		return;
	}
	TArray<FTransform>& Out = GetEditableComponentSpaceTransforms();
	for (int32 i = 0; i < Pose.Num(); ++i)
	{
		Out[i] = Pose[i];
	}
	bNeedToFlipSpaceBaseBuffers = true;
	FinalizeBoneTransform();
	UpdateBounds();
	MarkRenderTransformDirty();
	MarkRenderDynamicDataDirty();
	RefreshFollowerComponents();
}

AVDSSeveredLimb::AVDSSeveredLimb()
{
	PrimaryActorTick.bCanEverTick = false;
	Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
	Capsule->InitCapsuleSize(6.0f, 25.0f);
	Capsule->SetGenerateOverlapEvents(false);
	SetRootComponent(Capsule);
}

UStaticMeshComponent* AVDSSeveredLimb::AddWoundCap(USceneComponent* Parent, FName Bone, const FVector& Location)
{
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!Sphere || !Parent)
	{
		return nullptr;
	}
	UStaticMeshComponent* Cap = NewObject<UStaticMeshComponent>(Parent->GetOwner());
	Cap->SetStaticMesh(Sphere);
	Cap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Cap->SetCastShadow(false);
	Cap->RegisterComponent();
	// Flat across the line from the parent bone to the cut.
	const FVector Along = (Location - (Bone.IsNone() ? Parent->GetComponentLocation() : Parent->GetSocketLocation(Bone))).GetSafeNormal();
	Cap->SetWorldLocationAndRotation(Location, FRotationMatrix::MakeFromZ(Along.IsNearlyZero() ? FVector::UpVector : Along).Rotator());
	Cap->SetWorldScale3D(FVector(0.11f, 0.11f, 0.05f));
	Cap->AttachToComponent(Parent, FAttachmentTransformRules::KeepWorldTransform, Bone);
	if (UMaterialInterface* Skin = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_SkinTone.M_VDS_SkinTone")))
	{
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Skin, Cap);
		Material->SetVectorParameterValue(TEXT("SkinColor"), FLinearColor(0.11f, 0.004f, 0.004f));
		Cap->SetMaterial(0, Material);
	}
	return Cap;
}

void AVDSSeveredLimb::StartBleeding(float InGroundZ)
{
	BleedLeft = 3.0f;
	GroundZ = InGroundZ;
}

void AVDSSeveredLimb::Bleed(float DeltaTime, UVDSCrashFXSubsystem& FX)
{
	if (BleedLeft <= 0.0f)
	{
		return;
	}
	BleedLeft -= DeltaTime;
	BleedWait -= DeltaTime;
	const FVector Velocity = Capsule->GetPhysicsLinearVelocity();
	if (BleedWait <= 0.0f && Velocity.SizeSquared() > FMath::Square(150.0))
	{
		BleedWait = 0.05f;
		// The cut is the capsule's lower end.
		const FVector Cut = Capsule->GetComponentLocation() - Capsule->GetUpVector() * Capsule->GetScaledCapsuleHalfHeight();
		FX.SpawnBloodDrip(Cut, Velocity * 0.6f, GroundZ);
	}
}

AVDSSeveredLimb* AVDSSeveredLimb::Spawn(
	UWorld* World, USkeletalMeshComponent* Body, USkeletalMeshComponent* ClothingA, USkeletalMeshComponent* ClothingB,
	FName CutBone, float MassKg, const FVector& Velocity, const FVector& AngularVelocityDeg)
{
	USkeletalMesh* Mesh = Body ? Body->GetSkeletalMeshAsset() : nullptr;
	const int32 CutIndex = Body ? Body->GetBoneIndex(CutBone) : INDEX_NONE;
	if (!World || !Mesh || CutIndex == INDEX_NONE)
	{
		return nullptr;
	}
	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	const bool bArm = CutBone.ToString().Contains(TEXT("arm"));
	const bool bLeft = CutBone.ToString().EndsWith(TEXT("_l"));
	const FName EndBone = bArm ? FName(bLeft ? TEXT("hand_l") : TEXT("hand_r")) : FName(bLeft ? TEXT("foot_l") : TEXT("foot_r"));

	const FVector Start = Body->GetBoneTransform(CutIndex).GetLocation();
	const int32 EndIndex = Body->GetBoneIndex(EndBone);
	const FVector End = EndIndex != INDEX_NONE ? Body->GetBoneTransform(EndIndex).GetLocation() : Start - FVector(0.0f, 0.0f, 40.0f);
	const FVector Axis = (End - Start).GetSafeNormal();
	const float Radius = bArm ? 5.0f : 7.0f;
	const float HalfHeight = FMath::Max(Radius + 1.0f, static_cast<float>(FVector::Dist(Start, End)) * 0.5f);
	const FTransform CapsuleXform(FRotationMatrix::MakeFromZ(Axis.IsNearlyZero() ? FVector::UpVector : Axis).ToQuat(), (Start + End) * 0.5f);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AVDSSeveredLimb* Actor = World->SpawnActor<AVDSSeveredLimb>(CapsuleXform.GetLocation(), CapsuleXform.Rotator(), Params);
	if (!Actor)
	{
		return nullptr;
	}
	UCapsuleComponent* Root = Actor->Capsule;
	Root->SetCapsuleSize(Radius, HalfHeight);
	VDSSetPersonCollision(Root);
	Root->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Root->SetSimulatePhysics(true);
	Root->SetMassOverrideInKg(NAME_None, MassKg, true);
	Root->SetPhysicsLinearVelocity(Velocity);
	Root->SetPhysicsAngularVelocityInDegrees(AngularVelocityDeg);

	// Keep the limb's pose; put every other bone at the cut with no size.
	UVDSLimbMeshComponent* LimbMesh = NewObject<UVDSLimbMeshComponent>(Actor);
	Actor->Limb = LimbMesh;
	LimbMesh->SetSkinnedAssetAndUpdate(Mesh);
	LimbMesh->SetupAttachment(Root);
	LimbMesh->RegisterComponent();
	LimbMesh->SetWorldTransform(Body->GetComponentTransform());
	for (int32 i = 0; i < Body->GetNumMaterials(); ++i)
	{
		LimbMesh->SetMaterial(i, Body->GetMaterial(i));
	}
	const TArray<FTransform>& Source = Body->GetComponentSpaceTransforms();
	if (Source.Num() == Skeleton.GetNum())
	{
		const FTransform AtCut(FQuat::Identity, Source[CutIndex].GetLocation(), FVector::ZeroVector);
		LimbMesh->Pose.SetNumUninitialized(Source.Num());
		for (int32 i = 0; i < Source.Num(); ++i)
		{
			const bool bPartOfLimb = i == CutIndex || Skeleton.BoneIsChildOf(i, CutIndex);
			// A part already cut off further down stays off.
			const bool bBoneHidden = i < Body->GetBoneVisibilityStates().Num() && Body->GetBoneVisibilityStates()[i] != BVS_Visible;
			LimbMesh->Pose[i] = (bPartOfLimb && !bBoneHidden) ? Source[i] : AtCut;
		}
	}
	LimbMesh->RefreshBoneTransforms();

	for (USkeletalMeshComponent* Clothing : { ClothingA, ClothingB })
	{
		if (!Clothing || !Clothing->GetSkeletalMeshAsset())
		{
			continue;
		}
		USkeletalMeshComponent* Copy = NewObject<USkeletalMeshComponent>(Actor);
		Copy->SetSkeletalMeshAsset(Clothing->GetSkeletalMeshAsset());
		Copy->SetupAttachment(LimbMesh);
		Copy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Copy->bUseBoundsFromLeaderPoseComponent = true;
		Copy->RegisterComponent();
		Copy->SetLeaderPoseComponent(LimbMesh);
		for (int32 i = 0; i < Clothing->GetNumMaterials(); ++i)
		{
			Copy->SetMaterial(i, Clothing->GetMaterial(i));
		}
	}
	LimbMesh->RefreshBoneTransforms();
	AddWoundCap(Root, NAME_None, Start);
	return Actor;
}
