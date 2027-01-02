#include "VDSUrbanPedestrian.h"
#include "VDSPeopleFaces.h"
#include "VDSRagdollComponent.h"
#include "Animation/AnimSequence.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

AVDSUrbanPedestrian::AVDSUrbanPedestrian()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	BodyMeshComp = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("BodyMesh"));
	BodyMeshComp->SetupAttachment(RootScene);
	// UE character skeletal meshes face +Y by default; align to actor +X forward.
	BodyMeshComp->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	BodyMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyMeshComp->SetGenerateOverlapEvents(false);
	BodyMeshComp->SetCastShadow(true);

	TopMeshComp = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("TopClothing"));
	TopMeshComp->SetupAttachment(BodyMeshComp);
	TopMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TopMeshComp->SetCastShadow(true);

	BottomMeshComp = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("BottomClothing"));
	BottomMeshComp->SetupAttachment(BodyMeshComp);
	BottomMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BottomMeshComp->SetCastShadow(true);

	ShoesMeshComp = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("ShoesClothing"));
	ShoesMeshComp->SetupAttachment(BodyMeshComp);
	ShoesMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShoesMeshComp->SetCastShadow(false);

	FaceMeshComp = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("FaceMesh"));
	FaceMeshComp->SetupAttachment(BodyMeshComp);
	FaceMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FaceMeshComp->SetCastShadow(true);

	HeadMeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeadMesh"));
	HeadMeshComp->SetupAttachment(BodyMeshComp);
	HeadMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeadMeshComp->SetCastShadow(true);

	HairHelmetComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HairHelmet"));
	HairHelmetComp->SetupAttachment(BodyMeshComp);
	HairHelmetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HairHelmetComp->SetCastShadow(false);

	for (USkeletalMeshComponent* C : { BodyMeshComp.Get(), TopMeshComp.Get(), BottomMeshComp.Get(), ShoesMeshComp.Get(), FaceMeshComp.Get() })
	{
		C->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		C->bUseScreenRenderStateForUpdate = true; // otherwise shadow passes keep off-screen pedestrians animating
		C->bEnableUpdateRateOptimizations = true;
		C->SetVisibleInRayTracing(false);
	}
	HeadMeshComp->SetVisibleInRayTracing(false);
	HairHelmetComp->SetVisibleInRayTracing(false);

	RagdollComp = CreateDefaultSubobject<UVDSRagdollComponent>(TEXT("Ragdoll"));
}

bool AVDSUrbanPedestrian::IsStandingPerson() const
{
	return RagdollComp->IsStanding() && RagdollComp->GetInjuries().MaxAis() == 0;
}

void AVDSUrbanPedestrian::InitialisePedestrian(
	int32 VariantSeed,
	bool bShouldWalk,
	const FVector& InPatrolStart,
	const FVector& InPatrolEnd,
	float InWalkSpeedCmPerSec)
{
	bIsWalking = bShouldWalk && (FVector::DistSquared(InPatrolStart, InPatrolEnd) > 2500.0f);
	PatrolStart = InPatrolStart;
	PatrolEnd = InPatrolEnd;
	WalkSpeedCm = FMath::Max(60.0f, InWalkSpeedCmPerSec);
	PatrolAlpha = FMath::Fmod(FMath::Abs(VariantSeed) * 0.27f, 1.0f);
	PatrolDirection = ((VariantSeed & 2) != 0) ? 1.0f : -1.0f;

	const bool bFemale = ((VariantSeed & 1) != 0);

	const TCHAR* BodyPath = bFemale
		? TEXT("/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_body.f_tal_nrw_body")
		: TEXT("/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_body.m_tal_nrw_body");

	const TCHAR* MaleTops[2] = {
		TEXT("/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_crewneck.m_tal_nrw_crewneck"),
		TEXT("/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_buttonDown.m_tal_nrw_buttonDown")
	};
	const TCHAR* MaleBottoms[2] = {
		TEXT("/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_jeansLong.m_tal_nrw_jeansLong"),
		TEXT("/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_slacks.m_tal_nrw_slacks")
	};
	const TCHAR* FemaleTops[2] = {
		TEXT("/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_turtleneck.f_tal_nrw_turtleneck"),
		TEXT("/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_scoopneck_blazer.f_tal_nrw_scoopneck_blazer")
	};
	const TCHAR* FemaleBottoms[2] = {
		TEXT("/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_jeans.f_tal_nrw_jeans"),
		TEXT("/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_skirt.f_tal_nrw_skirt")
	};

	const int32 OutfitIdx = FMath::Abs(VariantSeed >> 1) % 2;
	const TCHAR* TopPath = bFemale ? FemaleTops[OutfitIdx] : MaleTops[OutfitIdx];
	const TCHAR* BottomPath = bFemale ? FemaleBottoms[(VariantSeed >> 2) % 2] : MaleBottoms[(VariantSeed >> 2) % 2];
	const TCHAR* ShoesPath = bFemale
		? TEXT("/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_dressFlats.f_tal_nrw_dressFlats")
		: TEXT("/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_loafers.m_tal_nrw_loafers");

	USkeletalMesh* BodySK = LoadObject<USkeletalMesh>(nullptr, BodyPath);
	const bool bUsingCrowd = (BodySK != nullptr);

	if (bUsingCrowd)
	{
		BodyMeshComp->SetSkeletalMeshAsset(BodySK);

		if (USkeletalMesh* TopSK = LoadObject<USkeletalMesh>(nullptr, TopPath))
		{
			TopMeshComp->SetSkeletalMeshAsset(TopSK);
			TopMeshComp->SetLeaderPoseComponent(BodyMeshComp);
		}
		if (USkeletalMesh* BottomSK = LoadObject<USkeletalMesh>(nullptr, BottomPath))
		{
			BottomMeshComp->SetSkeletalMeshAsset(BottomSK);
			BottomMeshComp->SetLeaderPoseComponent(BodyMeshComp);
		}
		if (USkeletalMesh* ShoesSK = LoadObject<USkeletalMesh>(nullptr, ShoesPath))
		{
			ShoesMeshComp->SetSkeletalMeshAsset(ShoesSK);
			ShoesMeshComp->SetLeaderPoseComponent(BodyMeshComp);
		}

		// Attach lightweight head + Helmet_LOD5 hair using exact bind-pose head bone transform
		// (MetaHuman head bone axes are NOT world Z-up, so we convert from character-root space
		// via HeadRefCompXform.Inverse() for millimeter-exact placement on both male & female rigs).
		const FName HeadSocket = BodyMeshComp->DoesSocketExist(TEXT("head")) ? FName(TEXT("head")) : FName(NAME_None);
		FTransform HeadRefCompXform;
		const bool bHasHeadRefXform = VDSHeadAtRest(*BodySK, HeadRefCompXform);

		const TCHAR* HairPath = bFemale
			? (((VariantSeed >> 2) & 1)
				? TEXT("/Game/CitySampleCrowd/Character/Female/f_003/Hair/Helmets/Hair_S_LowPonytail_Helmet_LOD5.Hair_S_LowPonytail_Helmet_LOD5")
				: TEXT("/Game/CitySampleCrowd/Character/Female/f_005/Hair/Helmets/Hair_M_BobCurly_Helmet_LOD5.Hair_M_BobCurly_Helmet_LOD5"))
			: TEXT("/Game/CitySampleCrowd/Character/Male/m_001/Hair/Helmets/Hair_S_AfroFade_Helmet_LOD5.Hair_S_AfroFade_Helmet_LOD5");

		const FVDSFace Person = VDSFindFace(bFemale, VariantSeed);
		if (Person.Face)
		{
			VDSPutOnFace(Person, FaceMeshComp, BodyMeshComp);
		}
		UStaticMesh* HairSM = Person.Hair ? Person.Hair : LoadObject<UStaticMesh>(nullptr, HairPath);
		const FVector HairBoundsOrigin = HairSM ? HairSM->GetBounds().Origin : FVector(0.0f, 0.0f, bFemale ? 156.0f : 168.0f);

		// A plain head, for a copy of the game without the faces.
		if (UStaticMesh* SphereMesh = Person.Face ? nullptr : LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
		{
			if (HeadSocket != NAME_None && bHasHeadRefXform)
			{
				HeadMeshComp->AttachToComponent(BodyMeshComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, HeadSocket);
				// In BodyMeshComp bind-pose component space: +Y is forward, +Z is up.
				// Place head sphere centered on the neck/head pivot slightly upward inside the skull cap.
				const FVector HeadCenterComp = HeadRefCompXform.GetLocation() + FVector(0.0f, 1.4f, 7.2f);
				const FTransform HeadDesiredComp(FQuat::Identity, HeadCenterComp, FVector(0.155f, 0.175f, 0.195f));
				const FTransform HeadInBone = HeadDesiredComp * HeadRefCompXform.Inverse();
				HeadMeshComp->SetRelativeTransform(HeadInBone);
			}
			else
			{
				HeadMeshComp->SetRelativeLocation(FVector(0.0f, 1.4f, bFemale ? 154.0f : 164.0f));
				HeadMeshComp->SetRelativeScale3D(FVector(0.155f, 0.175f, 0.195f));
			}
			HeadMeshComp->SetStaticMesh(SphereMesh);

			UMaterialInterface* SkinBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_SkinTone.M_VDS_SkinTone"));
			if (!SkinBase)
			{
				SkinBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
			}
			if (SkinBase)
			{
				static const FLinearColor SkinPalette[5] = {
					FLinearColor(0.68f, 0.48f, 0.36f),
					FLinearColor(0.54f, 0.35f, 0.24f),
					FLinearColor(0.36f, 0.22f, 0.15f),
					FLinearColor(0.74f, 0.56f, 0.44f),
					FLinearColor(0.46f, 0.30f, 0.21f)
				};
				UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(SkinBase, this);
				const FLinearColor Tone = SkinPalette[FMath::Abs(VariantSeed) % 5];
				MID->SetVectorParameterValue(TEXT("SkinColor"), Tone);
				MID->SetVectorParameterValue(TEXT("Color"), Tone);
				HeadMeshComp->SetMaterial(0, MID);
			}
		}

		if (HairSM)
		{
			if (HeadSocket != NAME_None && bHasHeadRefXform)
			{
				HairHelmetComp->AttachToComponent(BodyMeshComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, HeadSocket);
				// Helmet_LOD5 meshes are authored in BodyMeshComp bind-pose component space (Z ~ 153-172cm),
				// so their exact local transform in head-bone space is simply HeadRefCompXform.Inverse().
				const FTransform HairInBone = FTransform::Identity * HeadRefCompXform.Inverse();
				HairHelmetComp->SetRelativeTransform(HairInBone);
			}
			else if (HairBoundsOrigin.Z <= 80.0f)
			{
				HairHelmetComp->SetRelativeLocation(FVector(0.0f, 0.0f, bFemale ? 156.0f : 168.0f));
			}
			HairHelmetComp->SetStaticMesh(HairSM);
		}

		// Choose civilian idle / phone / walk animation.
		const TCHAR* AnimPath = nullptr;
		if (bIsWalking)
		{
			AnimPath = bFemale
				? TEXT("/Game/CitySampleCrowd/Character/Anims/Loco/FTN_Set/FTN_N_Walk_F.FTN_N_Walk_F")
				: TEXT("/Game/CitySampleCrowd/Character/Anims/Loco/MTN_Set/MTN_N_Walk_F_VarB.MTN_N_Walk_F_VarB");
		}
		else if (bFemale)
		{
			AnimPath = ((VariantSeed % 3) == 0)
				? TEXT("/Game/CitySampleCrowd/Character/Anims/Loco/FTN_Set/FTN_CellPhoneIdle_1.FTN_CellPhoneIdle_1")
				: TEXT("/Game/CitySampleCrowd/Character/Anims/Loco/FTN_Set/FTN_N_Idle_Base.FTN_N_Idle_Base");
		}
		else
		{
			const int32 IdlePick = FMath::Abs(VariantSeed) % 3;
			if (IdlePick == 0) AnimPath = TEXT("/Game/CitySampleCrowd/Character/Anims/Loco/MTN_Set/MTN_Phone_LookAt_A.MTN_Phone_LookAt_A");
			else if (IdlePick == 1) AnimPath = TEXT("/Game/CitySampleCrowd/Character/Anims/Loco/MTN_Set/MTN_Cup_Hold_A.MTN_Cup_Hold_A");
			else AnimPath = TEXT("/Game/CitySampleCrowd/Character/Anims/Loco/MTN_Set/MTN_N_Idle.MTN_N_Idle");
		}

		if (UAnimSequence* Anim = LoadObject<UAnimSequence>(nullptr, AnimPath))
		{
			BodyMeshComp->PlayAnimation(Anim, true);
			BodyMeshComp->SetPosition(FMath::Fmod(FMath::Abs(VariantSeed) * 0.61f, 3.0f), false);
		}
	}
	else
	{
		// Lightweight fallback: AnimStarterPack SK_Mannequin (zero Groom, DX11 safe).
		if (USkeletalMesh* MannequinSK = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/AnimStarterPack/UE4_Mannequin/Mesh/SK_Mannequin.SK_Mannequin")))
		{
			BodyMeshComp->SetSkeletalMeshAsset(MannequinSK);
		}
		HeadMeshComp->SetVisibility(false);
		HairHelmetComp->SetVisibility(false);
	}

	if (bIsWalking)
	{
		const FVector InitPos = FMath::Lerp(PatrolStart, PatrolEnd, PatrolAlpha);
		const FVector Dir = ((PatrolDirection > 0.0f) ? (PatrolEnd - PatrolStart) : (PatrolStart - PatrolEnd)).GetSafeNormal();
		SetActorLocationAndRotation(InitPos, Dir.Rotation());
		SetActorTickEnabled(true);
	}
	else
	{
		SetActorTickEnabled(false);
	}

	TArray<UPrimitiveComponent*> Prims;
	GetComponents<UPrimitiveComponent>(Prims);
	for (UPrimitiveComponent* P : Prims)
	{
		P->SetCullDistance(15000.0f);
	}

	RagdollComp->Setup(BodyMeshComp, TopMeshComp, BottomMeshComp, ShoesMeshComp, FaceMeshComp, bFemale, VariantSeed);
}

void AVDSUrbanPedestrian::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bIsWalking)
	{
		return;
	}

	const float SegmentLen = FVector::Dist(PatrolStart, PatrolEnd);
	if (SegmentLen < 50.0f)
	{
		return;
	}

	PatrolAlpha += (PatrolDirection * WalkSpeedCm * DeltaSeconds) / SegmentLen;
	if (PatrolAlpha >= 1.0f)
	{
		PatrolAlpha = 1.0f;
		PatrolDirection = -1.0f;
	}
	else if (PatrolAlpha <= 0.0f)
	{
		PatrolAlpha = 0.0f;
		PatrolDirection = 1.0f;
	}

	const FVector Pos = FMath::Lerp(PatrolStart, PatrolEnd, PatrolAlpha);
	const FVector Dir = ((PatrolDirection > 0.0f) ? (PatrolEnd - PatrolStart) : (PatrolStart - PatrolEnd)).GetSafeNormal();
	SetActorLocationAndRotation(Pos, Dir.Rotation());
}
