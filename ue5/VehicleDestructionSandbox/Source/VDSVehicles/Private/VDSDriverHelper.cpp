#include "VDSDriverHelper.h"
#include "VDSDestructibleVehicle.h"
#include "VDSPeopleFaces.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

UVDSDriverMeshComponent::UVDSDriverMeshComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false; // only while slumping
	SetMobility(EComponentMobility::Movable);
}

FVector UVDSDriverMeshComponent::GetCabinSeatOffsetForCategory(EVDSVehicleCategory Category)
{
	// Local offsets relative to ChassisBox centre (+X forward, -Y left-hand drive seat, +Z up).
	// Legs are hidden at thigh_l/thigh_r so only torso+head render inside the cabin.
	// Head top Z must stay comfortably below each City Sample vehicle's roof & glass top line:
	//   Car   (scale 0.80, roof ~ +31cm, glass top ~ +23cm) -> head top ~ +12cm
	//   SUV   (scale 0.86, roof ~ +48cm, glass top ~ +40cm) -> head top ~ +26cm
	//   Van   (scale 0.86, roof ~ +71cm)                    -> head top ~ +32cm
	//   Bus   (scale 0.88, roof ~ +84cm, glass top ~ +45cm) -> head top ~ +28cm
	//   Lorry (scale 0.88, roof ~ +128cm, glass top ~ +63cm)-> head top ~ +46cm
	switch (Category)
	{
	case EVDSVehicleCategory::SUV:
		return FVector(-10.0f, -38.0f, -124.0f);
	case EVDSVehicleCategory::Van:
		return FVector(78.0f, -44.0f, -118.0f);
	case EVDSVehicleCategory::Bus:
		return FVector(310.0f, -56.0f, -125.0f);
	case EVDSVehicleCategory::Lorry:
		return FVector(165.0f, -56.0f, -107.0f);
	case EVDSVehicleCategory::Car:
	default:
		return FVector(-14.0f, -34.0f, -127.0f);
	}
}

UVDSDriverMeshComponent* UVDSDriverMeshComponent::AttachDriverToVehicle(
	AActor* VehicleActor,
	USceneComponent* InParentComponent,
	EVDSVehicleCategory Category,
	int32 VariantSeed)
{
	if (!VehicleActor || !InParentComponent)
	{
		return nullptr;
	}

	// Reuse existing driver component if already attached to this vehicle.
	if (UVDSDriverMeshComponent* Existing = VehicleActor->FindComponentByClass<UVDSDriverMeshComponent>())
	{
		Existing->ConfigureForVehicleCategory(Category, VariantSeed);
		return Existing;
	}

	UVDSDriverMeshComponent* DriverComp = NewObject<UVDSDriverMeshComponent>(VehicleActor, TEXT("VDSDriverMeshComponent"));
	if (!DriverComp)
	{
		return nullptr;
	}

	DriverComp->SetupAttachment(InParentComponent);
	DriverComp->RegisterComponent();
	DriverComp->ConfigureForVehicleCategory(Category, VariantSeed);
	return DriverComp;
}

void UVDSDriverMeshComponent::ConfigureForVehicleCategory(EVDSVehicleCategory Category, int32 VariantSeed)
{
	FVector Seat = GetCabinSeatOffsetForCategory(Category);
	const AVDSDestructibleVehicle* Vehicle = Cast<AVDSDestructibleVehicle>(GetOwner());
	if (Vehicle)
	{
		Vehicle->AdjustDriverSeat(Seat);
	}
	SetRelativeLocation(Seat);
	// Skeletal meshes in UE face +Y by default; rotate -90 deg Yaw so driver faces +X (vehicle forward).
	SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	// Slightly compact scale so torso & head tuck neatly inside vehicle cabins below the roofline.
	float Scale = 0.86f;
	switch (Category)
	{
	case EVDSVehicleCategory::Car:   Scale = 0.80f; break;
	case EVDSVehicleCategory::SUV:   Scale = 0.86f; break;
	case EVDSVehicleCategory::Van:   Scale = 0.86f; break;
	case EVDSVehicleCategory::Bus:   Scale = 0.88f; break;
	case EVDSVehicleCategory::Lorry: Scale = 0.88f; break;
	}
	if (Vehicle && Vehicle->HasSoftBody())
	{
		Scale = 0.82f;
	}
	SetRelativeScale3D(FVector(Scale));
	SeatedLocation = GetRelativeLocation();
	SeatedRotation = GetRelativeRotation();
	SlumpAlpha = 0.0f;
	SetComponentTickEnabled(false);

	VDS::BodyProfile Profile;
	Profile.bFemale = (VariantSeed & 1) != 0;
	Profile.MassKg = Profile.bFemale ? 65.0f : 80.0f;
	Injuries.Reset(Profile);

	if (!bVisualsBuilt)
	{
		BuildDriverVisuals(VariantSeed);
	}
}

namespace
{
	// Drivers sit behind glass, so they are not missed at a distance or in reflections. Each has a moving skeleton,
	// which would otherwise be posed at any distance and rebuilt for ray tracing.
	constexpr float DriverCullDistanceCm = 6000.0f;

	// Drivers hold one still pose. The ticks that are left only change the level of detail, each driver at its own moment.
	float DriverTickSeconds(int32 VariantSeed)
	{
		return 0.4f + 0.02f * (FMath::Abs(VariantSeed) % 11);
	}
}

void UVDSDriverMeshComponent::BuildDriverVisuals(int32 VariantSeed)
{
	bVisualsBuilt = true;
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	const bool bFemale = ((VariantSeed & 1) != 0);

	// Lightweight CitySampleCrowd clothed body (zero 87 MB Groom FaceMesh — 100% DX11 SM5 safe).
	const TCHAR* BodyPath = bFemale
		? TEXT("/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_body.f_tal_nrw_body")
		: TEXT("/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_body.m_tal_nrw_body");

	const TCHAR* MaleTops[2] = {
		TEXT("/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_crewneck.m_tal_nrw_crewneck"),
		TEXT("/Game/CitySampleCrowd/Character/Male/NormalWeight/Meshes/m_tal_nrw_buttonDown.m_tal_nrw_buttonDown")
	};
	const TCHAR* FemaleTops[2] = {
		TEXT("/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_turtleneck.f_tal_nrw_turtleneck"),
		TEXT("/Game/CitySampleCrowd/Character/Female/NormalWeight/Meshes/f_tal_nrw_scoopneck_blazer.f_tal_nrw_scoopneck_blazer")
	};
	const TCHAR* TopPath = bFemale ? FemaleTops[(VariantSeed >> 1) % 2] : MaleTops[(VariantSeed >> 1) % 2];

	const TCHAR* IdleAnimPath = bFemale
		? TEXT("/Game/CitySampleCrowd/Character/Anims/Loco/FTN_Set/FTN_N_Idle_Base.FTN_N_Idle_Base")
		: TEXT("/Game/CitySampleCrowd/Character/Anims/Loco/MTN_Set/MTN_N_Idle.MTN_N_Idle");

	USkeletalMesh* BodySK = LoadObject<USkeletalMesh>(nullptr, BodyPath);
	USkeletalMesh* TopSK = LoadObject<USkeletalMesh>(nullptr, TopPath);
	UAnimSequence* IdleAnim = LoadObject<UAnimSequence>(nullptr, IdleAnimPath);

	bool bUsingCrowd = (BodySK != nullptr);
	if (!bUsingCrowd)
	{
		// Automatic lightweight fallback: AnimStarterPack SK_Mannequin (3.7 MB, zero Groom).
		BodySK = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/AnimStarterPack/UE4_Mannequin/Mesh/SK_Mannequin.SK_Mannequin"));
	}

	if (BodySK)
	{
		BodyMeshComp = NewObject<USkeletalMeshComponent>(Owner);
		BodyMeshComp->SetupAttachment(this);
		BodyMeshComp->SetSkeletalMeshAsset(BodySK);
		BodyMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BodyMeshComp->SetCastShadow(false);
		BodyMeshComp->SetCullDistance(DriverCullDistanceCm);
		BodyMeshComp->bVisibleInRayTracing = false;
		BodyMeshComp->SetVisibility(true);
		BodyMeshComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		BodyMeshComp->SetComponentTickInterval(DriverTickSeconds(VariantSeed));
		BodyMeshComp->RegisterComponent();

		if (bUsingCrowd && IdleAnim)
		{
			BodyMeshComp->PlayAnimation(IdleAnim, true);
			BodyMeshComp->SetPosition(FMath::Fmod(VariantSeed * 0.73f, 2.5f), false);
			BodyMeshComp->bPauseAnims = true;
		}
		// Hide legs below hips so nothing ever protrudes beneath vehicle undercarriages/tarmac.
		BodyMeshComp->HideBoneByName(TEXT("thigh_l"), PBO_None);
		BodyMeshComp->HideBoneByName(TEXT("thigh_r"), PBO_None);
		BodyMeshComp->RefreshBoneTransforms(); // apply the hidden legs now, before the driver is first seen

		if (bUsingCrowd && TopSK)
		{
			TopClothingComp = NewObject<USkeletalMeshComponent>(Owner);
			TopClothingComp->SetupAttachment(BodyMeshComp);
			TopClothingComp->SetSkeletalMeshAsset(TopSK);
			TopClothingComp->SetLeaderPoseComponent(BodyMeshComp);
			TopClothingComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			TopClothingComp->SetCastShadow(false);
			TopClothingComp->SetCullDistance(DriverCullDistanceCm);
			TopClothingComp->bVisibleInRayTracing = false;
			TopClothingComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
			TopClothingComp->SetComponentTickInterval(DriverTickSeconds(VariantSeed));
			TopClothingComp->RegisterComponent();
			TopClothingComp->HideBoneByName(TEXT("thigh_l"), PBO_None);
			TopClothingComp->HideBoneByName(TEXT("thigh_r"), PBO_None);
		}

		const FVDSFace Person = bUsingCrowd ? VDSFindFace(bFemale, VariantSeed) : FVDSFace();
		if (Person.Face)
		{
			FaceMeshComp = NewObject<USkeletalMeshComponent>(Owner);
			FaceMeshComp->SetupAttachment(BodyMeshComp);
			VDSPutOnFace(Person, FaceMeshComp, BodyMeshComp);
			FaceMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			FaceMeshComp->SetCastShadow(false);
			FaceMeshComp->SetCullDistance(DriverCullDistanceCm);
			FaceMeshComp->bVisibleInRayTracing = false;
			FaceMeshComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
			FaceMeshComp->SetComponentTickInterval(DriverTickSeconds(VariantSeed));
			FaceMeshComp->RegisterComponent();
		}

		// For CitySampleCrowd headless body, attach lightweight skin-toned head + Helmet_LOD5 static hair
		// in character-root space (matching authored HairBoundsOrigin Z ~ 153-172cm) to avoid rotated bone axes.
		if (bUsingCrowd)
		{
			const TCHAR* HairPath = bFemale
				? (((VariantSeed >> 2) & 1)
					? TEXT("/Game/CitySampleCrowd/Character/Female/f_003/Hair/Helmets/Hair_S_LowPonytail_Helmet_LOD5.Hair_S_LowPonytail_Helmet_LOD5")
					: TEXT("/Game/CitySampleCrowd/Character/Female/f_005/Hair/Helmets/Hair_M_BobCurly_Helmet_LOD5.Hair_M_BobCurly_Helmet_LOD5"))
				: TEXT("/Game/CitySampleCrowd/Character/Male/m_001/Hair/Helmets/Hair_S_AfroFade_Helmet_LOD5.Hair_S_AfroFade_Helmet_LOD5");
			UStaticMesh* HairSM = Person.Hair ? Person.Hair : LoadObject<UStaticMesh>(nullptr, HairPath);
			const FVector HairOrigin = HairSM ? HairSM->GetBounds().Origin : FVector(0.0f, 0.0f, bFemale ? 160.0f : 166.0f);

			// A plain head, for a copy of the game without the faces.
			UStaticMesh* SphereMesh = Person.Face ? nullptr : LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
			if (SphereMesh)
			{
				HeadMeshComp = NewObject<UStaticMeshComponent>(Owner);
				HeadMeshComp->SetupAttachment(BodyMeshComp);
				HeadMeshComp->SetRelativeLocation(FVector(HairOrigin.X, HairOrigin.Y, HairOrigin.Z - 2.0f));
				HeadMeshComp->SetRelativeScale3D(FVector(0.18f, 0.16f, 0.22f));
				HeadMeshComp->SetStaticMesh(SphereMesh);
				HeadMeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				HeadMeshComp->SetCastShadow(false);
				HeadMeshComp->SetCullDistance(DriverCullDistanceCm);
				HeadMeshComp->bVisibleInRayTracing = false;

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
				HeadMeshComp->RegisterComponent();
			}

			if (HairSM)
			{
				HairHelmetComp = NewObject<UStaticMeshComponent>(Owner);
				// Authored in character-root space (Z ~ 153-172cm); zero offset sits flush on the plain head.
				FTransform HeadAtRest;
				if (Person.Face && VDSHeadAtRest(*BodySK, HeadAtRest))
				{
					// A real face follows the head bone, so its hair does too.
					HairHelmetComp->SetupAttachment(BodyMeshComp, TEXT("head"));
					HairHelmetComp->SetRelativeTransform(HeadAtRest.Inverse());
				}
				else
				{
					HairHelmetComp->SetupAttachment(BodyMeshComp);
					if (HairOrigin.Z <= 80.0f)
					{
						HairHelmetComp->SetRelativeLocation(FVector(0.0f, 0.0f, bFemale ? 158.0f : 165.0f));
					}
				}
				HairHelmetComp->SetStaticMesh(HairSM);
				HairHelmetComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				HairHelmetComp->SetCastShadow(false);
				HairHelmetComp->SetCullDistance(DriverCullDistanceCm);
				HairHelmetComp->bVisibleInRayTracing = false;
				HairHelmetComp->RegisterComponent();
			}
		}
	}
}

void UVDSDriverMeshComponent::SetFirstPersonHidden(bool bHidden)
{
	SetVisibility(!bHidden, true);
}

void UVDSDriverMeshComponent::ApplyCrash(float DeltaVMps, float CabinCrushM)
{
	Injuries.ApplyBeltedCrash(DeltaVMps, CabinCrushM);
	const VDS::Consciousness Status = Injuries.Status();
	if (SlumpAlpha < 1.0f && (Status == VDS::Consciousness::Unconscious || Status == VDS::Consciousness::Dead))
	{
		SetComponentTickEnabled(true);
	}
}

void UVDSDriverMeshComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	SlumpAlpha = FMath::Min(1.0f, SlumpAlpha + DeltaTime / 0.4f);
	// Held by the belt: the body folds forwards and sideways about the hips. No ragdoll in the cabin.
	const FVector Pivot = SeatedLocation + FVector(0.0f, 0.0f, 90.0f * GetRelativeScale3D().Z);
	const FQuat Tilt = FQuat(FVector::ForwardVector, FMath::DegreesToRadians(12.0f * SlumpAlpha))
		* FQuat(FVector::RightVector, FMath::DegreesToRadians(28.0f * SlumpAlpha));
	SetRelativeLocationAndRotation(Pivot + Tilt.RotateVector(SeatedLocation - Pivot), Tilt * SeatedRotation.Quaternion());
	if (SlumpAlpha >= 1.0f)
	{
		SetComponentTickEnabled(false);
	}
}
