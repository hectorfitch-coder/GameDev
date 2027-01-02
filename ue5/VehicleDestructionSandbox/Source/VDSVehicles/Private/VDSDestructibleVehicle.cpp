#include "VDSDestructibleVehicle.h"
#include "VDSInjurySubsystem.h"
#include "VDSRagdollComponent.h"
#include "VDSSoftBody.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "VDSCarMeshComponent.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSCrashSkip.h"
#include "VDSCrashProp.h"
#include "VDSDebrisPiece.h"
#include "VDSDeformationComponent.h"
#include "VDSDriverHelper.h"
#include "VDSMusicSubsystem.h"
#include "VDSVolume.h"
#include "Core/CarHandling.h"
#include "Core/DeformationLattice.h"
#include "Camera/CameraComponent.h"
#include "Containers/ArrayView.h"
#include "Components/AudioComponent.h"
#include "GameFramework/WorldSettings.h"
#include "Components/BoxComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "PhysicsEngine/BodyInstance.h"
#include "KismetProceduralMeshLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Sound/SoundBase.h"
#include "StaticMeshResources.h"

static TAutoConsoleVariable<int32> CVarVDSIntactMeshes(
	TEXT("vds.IntactMeshes"), 1,
	TEXT("1: undamaged cars show shared meshes. 0: every car always shows its own deformable copy. Read when a car is configured."));

static TAutoConsoleVariable<int32> CVarVDSTrimTraffic(
	TEXT("vds.TrimTraffic"), 1,
	TEXT("1: cameras and sounds of traffic leave the scene. Read when a car is configured."));

static TAutoConsoleVariable<int32> CVarVDSPrepareCars(
	TEXT("vds.PrepareCars"), 1,
	TEXT("1: cars the player is about to reach get their deformable copy before the hit, one a frame. 0: at the hit."));

static TAutoConsoleVariable<int32> CVarVDSHandling(
	TEXT("vds.Handling"), 1,
	TEXT("1: the player's car steers with its front wheels and has tyre grip, see Core/CarHandling.h. 0: as up to test 6, which slides."));

static TAutoConsoleVariable<int32> CVarVDSHungParts(
	TEXT("vds.HungParts"), 24,
	TEXT("How many doors, bonnets, boot lids and bumpers may hang from damaged cars at once. 0: they stay shut until they come off."));

static TAutoConsoleVariable<int32> CVarVDSCarDistanceLevels(
	TEXT("vds.CarDistanceLevels"), 1,
	TEXT("1: undamaged cars use their simpler meshes far away, where tools/assets/add_car_lods.py has made them. 0: full detail at any distance. Nanite ignores this. Read when a car is configured."));

// -VDSOldCars, from Play-Pileup-Lab-DLSS-Safe.bat: vds.IntactMeshes and vds.TrimTraffic count as 0 for the whole run.
static bool UseOldCars()
{
	static const bool bOldCars = FParse::Param(FCommandLine::Get(), TEXT("VDSOldCars"));
	return bOldCars;
}

AVDSDestructibleVehicle::AVDSDestructibleVehicle()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessAI = EAutoPossessAI::Disabled;

	ChassisBox = CreateDefaultSubobject<UBoxComponent>(TEXT("ChassisBox"));
	ChassisBox->InitBoxExtent(FVector(225.0f, 92.5f, 52.0f));
	ChassisBox->SetCollisionProfileName(TEXT("PhysicsActor"));
	ChassisBox->SetGenerateOverlapEvents(false); // nothing listens for overlaps
	ChassisBox->SetSimulatePhysics(true);
	ChassisBox->SetEnableGravity(true);
	ChassisBox->SetNotifyRigidBodyCollision(true);
	ChassisBox->SetLinearDamping(0.08f);
	ChassisBox->SetAngularDamping(0.55f);
	ChassisBox->SetMaxDepenetrationVelocity(NAME_None, AVDSDebrisPiece::MaxDepenetrationCmPerSec);
	SetRootComponent(ChassisBox);

	BodyMesh = CreateDefaultSubobject<UVDSCarMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(ChassisBox);
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyMesh->bUseAsyncCooking = false;

	BonnetMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("BonnetMesh"));
	BonnetMesh->SetupAttachment(ChassisBox);
	BonnetMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BonnetMesh->bUseAsyncCooking = false;

	FrontBumperMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("FrontBumperMesh"));
	FrontBumperMesh->SetupAttachment(ChassisBox);
	FrontBumperMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FrontBumperMesh->bUseAsyncCooking = false;

	RearBumperMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RearBumperMesh"));
	RearBumperMesh->SetupAttachment(ChassisBox);
	RearBumperMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RearBumperMesh->bUseAsyncCooking = false;

	LeftDoorMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("LeftDoorMesh"));
	LeftDoorMesh->SetupAttachment(ChassisBox);
	LeftDoorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	LeftDoorMesh->bUseAsyncCooking = false;

	RightDoorMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RightDoorMesh"));
	RightDoorMesh->SetupAttachment(ChassisBox);
	RightDoorMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RightDoorMesh->bUseAsyncCooking = false;

	WheelMeshes.SetNum(4);
	for (int32 i = 0; i < 4; ++i)
	{
		const FName WheelName(*FString::Printf(TEXT("WheelMesh_%d"), i));
		UVDSSettledMeshComponent* Wheel = CreateDefaultSubobject<UVDSSettledMeshComponent>(WheelName);
		Wheel->SetSettled(true); // a damaged wheel tilts or loses its tyre, but keeps its shape
		WheelMeshes[i] = Wheel;
		WheelMeshes[i]->SetupAttachment(ChassisBox);
		WheelMeshes[i]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		WheelMeshes[i]->bUseAsyncCooking = false;
	}

	auto AddIntactMesh = [this](const FName Name, USceneComponent* Parent)
	{
		UStaticMeshComponent* Mesh = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Mesh->SetupAttachment(Parent);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetGenerateOverlapEvents(false);
		Mesh->SetCanEverAffectNavigation(false);
		Mesh->SetVisibility(false);
		return Mesh;
	};
	IntactBody = AddIntactMesh(TEXT("IntactBody"), ChassisBox);
	IntactGlass = AddIntactMesh(TEXT("IntactGlass"), ChassisBox);
	for (int32 i = 0; i < 4; ++i)
	{
		IntactWheels.Add(AddIntactMesh(FName(*FString::Printf(TEXT("IntactWheel_%d"), i)), WheelMeshes[i]));
	}

	DeformationComponent = CreateDefaultSubobject<UVDSDeformationComponent>(TEXT("DeformationComponent"));

	ChaseSpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("ChaseSpringArm"));
	ChaseSpringArm->SetupAttachment(ChassisBox);
	ChaseSpringArm->TargetArmLength = 780.0f;
	ChaseSpringArm->SocketOffset = FVector(0.0f, 0.0f, 220.0f);
	ChaseSpringArm->bEnableCameraLag = true;
	ChaseSpringArm->CameraLagSpeed = 6.5f;
	ChaseSpringArm->bInheritPitch = false;
	ChaseSpringArm->bInheritRoll = false;
	ChaseSpringArm->bInheritYaw = true;
	ChaseSpringArm->SetRelativeRotation(FRotator(-12.0f, 0.0f, 0.0f));

	ChaseCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ChaseCamera"));
	ChaseCamera->SetupAttachment(ChaseSpringArm, USpringArmComponent::SocketName);

	FirstPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
	FirstPersonCamera->SetupAttachment(ChassisBox);
	FirstPersonCamera->SetRelativeLocation(FVector(20.0f, -35.0f, 68.0f));
	FirstPersonCamera->SetActive(false);

	ExteriorSpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("ExteriorSpringArm"));
	ExteriorSpringArm->SetupAttachment(ChassisBox);
	ExteriorSpringArm->TargetArmLength = 460.0f;
	ExteriorSpringArm->bInheritPitch = false;
	ExteriorSpringArm->bInheritRoll = false;
	ExteriorSpringArm->bInheritYaw = true;
	ExteriorSpringArm->SetRelativeRotation(FRotator(-14.0f, -128.0f, 0.0f));

	ExteriorCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ExteriorCamera"));
	ExteriorCamera->SetupAttachment(ExteriorSpringArm, USpringArmComponent::SocketName);
	ExteriorCamera->SetActive(false);

	LeftHeadlight = CreateDefaultSubobject<USpotLightComponent>(TEXT("LeftHeadlight"));
	LeftHeadlight->SetupAttachment(ChassisBox);
	LeftHeadlight->SetVisibility(false);
	LeftHeadlight->SetCastShadows(true);
	LeftHeadlight->SetInnerConeAngle(16.0f);
	LeftHeadlight->SetOuterConeAngle(36.0f);
	LeftHeadlight->SetAttenuationRadius(6500.0f);
	LeftHeadlight->SetLightColor(FLinearColor(1.0f, 0.96f, 0.86f));
	LeftHeadlight->SetIntensity(24000.0f);

	RightHeadlight = CreateDefaultSubobject<USpotLightComponent>(TEXT("RightHeadlight"));
	RightHeadlight->SetupAttachment(ChassisBox);
	RightHeadlight->SetVisibility(false);
	RightHeadlight->SetCastShadows(true);
	RightHeadlight->SetInnerConeAngle(16.0f);
	RightHeadlight->SetOuterConeAngle(36.0f);
	RightHeadlight->SetAttenuationRadius(6500.0f);
	RightHeadlight->SetLightColor(FLinearColor(1.0f, 0.96f, 0.86f));
	RightHeadlight->SetIntensity(24000.0f);
}

void AVDSDestructibleVehicle::BeginPlay()
{
	Super::BeginPlay();

	ChassisBox->SetPhysMaterialOverride(AVDSDebrisPiece::GetCrashMaterial(AVDSDebrisPiece::ESurface::Vehicle));
	ChassisBox->OnComponentHit.AddDynamic(this, &AVDSDestructibleVehicle::HandleChassisHit);
	if (DeformationComponent)
	{
		// HandleChassisHit passes hits on. The component's own handler would count each one twice.
		ChassisBox->OnComponentHit.RemoveAll(DeformationComponent);
		DeformationComponent->OnPanelDetached.AddDynamic(this, &AVDSDestructibleVehicle::HandlePanelDetached);
		DeformationComponent->OnGlassShattered.AddDynamic(this, &AVDSDestructibleVehicle::HandleGlassShattered);
		DeformationComponent->OnMeshNeeded.BindUObject(this, &AVDSDestructibleVehicle::ShowDeformableBody);
		DeformationComponent->AddTickPrerequisiteActor(this); // so that crumpling and lost parts share one mesh update
	}

	ConfigureVehicle(VehicleCategory, BodyPaintColour, bAIControlled, TargetCruiseSpeedMps, LaneCenterYCm, MeshVariant);

	// People are pushed by the person hull, not by this flat-sided box. Set here because the profile applies late.
	ChassisBox->SetCollisionResponseToChannel(ECC_VDSPerson, ECR_Ignore);
	if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->RegisterMover(ChassisBox, this);
	}
}

void AVDSDestructibleVehicle::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->UnregisterMover(ChassisBox);
	}
	ClearHungParts();
	Super::EndPlay(EndPlayReason);
}

bool AVDSDestructibleVehicle::GetWheelPatch(int32 Index, FVector& OutWorld, float& OutHalfWidthCm, float& OutRadiusCm, float& OutLoadN) const
{
	if (Index < 0 || Index >= 4 || !bWheelAttached[Index] || !WheelMeshes.IsValidIndex(Index) || !WheelMeshes[Index])
	{
		return false;
	}
	OutWorld = WheelMeshes[Index]->GetComponentLocation() - GetActorUpVector() * WheelRadiusCm;
	OutHalfWidthCm = WheelWidthCm * 0.5f;
	OutRadiusCm = WheelRadiusCm;
	OutLoadN = ChassisMassKg * 9.81f * 0.25f;
	return true;
}

void AVDSDestructibleVehicle::SetPersonHullActive(bool bActive)
{
	if (bActive == bPersonHullActive)
	{
		return;
	}
	bPersonHullActive = bActive;
	if (bActive && PersonHullBoxes.Num() == 0)
	{
		auto AddHull = [this](const FVector& Centre, const FVector& Half)
		{
			UBoxComponent* Box = NewObject<UBoxComponent>(this);
			Box->SetupAttachment(ChassisBox);
			Box->BodyInstance.bAutoWeld = false; // mass and handling must not change
			Box->SetBoxExtent(Half, false);
			Box->SetRelativeLocation(Centre);
			Box->SetCollisionObjectType(ECC_WorldDynamic);
			Box->SetCollisionResponseToAllChannels(ECR_Ignore);
			Box->SetCollisionResponseToChannel(ECC_VDSPerson, ECR_Block);
			Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Box->SetGenerateOverlapEvents(false);
			Box->ComponentTags.Add(TEXT("VDSPersonHull"));
			Box->RegisterComponent();
			PersonHullBoxes.Add(Box);
		};
		// Underside 30 cm above the road, so a lying body goes under it to the wheels.
		const float GroundRest = WheelLocalOffsets[0].Z - (SuspensionRestLengthCm - 980.0f / 88.0f) - WheelRadiusCm;
		const float Bottom = GroundRest + 30.0f;
		const float Height = RestChassisHalfCm.Z / 0.42f;
		const float Roof = GroundRest + Height;
		const float HalfL = RestChassisHalfCm.X;
		const float HalfW = RestChassisHalfCm.Y;
		if (VehicleCategory == EVDSVehicleCategory::Car || VehicleCategory == EVDSVehicleCategory::SUV)
		{
			const float Waist = GroundRest + 0.52f * Height;
			AddHull(FVector(0.0f, 0.0f, (Bottom + Waist) * 0.5f), FVector(HalfL, HalfW, FMath::Max(5.0f, (Waist - Bottom) * 0.5f)));
			// Cabin from 0.42 of the length behind the middle to 0.18 ahead of it.
			AddHull(FVector(-0.24f * HalfL, 0.0f, (Waist + Roof) * 0.5f), FVector(0.6f * HalfL, HalfW * 0.88f, FMath::Max(5.0f, (Roof - Waist) * 0.5f)));
		}
		else
		{
			AddHull(FVector(0.0f, 0.0f, (Bottom + Roof) * 0.5f), FVector(HalfL, HalfW, (Roof - Bottom) * 0.5f));
		}
	}
	for (UBoxComponent* Box : PersonHullBoxes)
	{
		Box->SetCollisionEnabled(bActive ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		Box->SetAllUseCCD(bActive);
		if (bActive)
		{
			Box->SetNotifyRigidBodyCollision(true);
		}
	}
}

void AVDSDestructibleVehicle::UpdateDriverCrash(float DeltaSeconds)
{
	const FVector Velocity = ChassisBox->GetPhysicsLinearVelocity();
	if (CrashWindowLeft > 0.0f && !VDSCrashSkip::Is(VDSCrashSkip::Drivers))
	{
		PeakDeltaVCm = FMath::Max(PeakDeltaVCm, static_cast<float>((Velocity - PreCrashVelocity).Size()));
		// The soft car crushes over many frames, so its hits are judged by the speed lost and not by one push.
		if (SoftBody && !bHeavyImpactSent && PeakDeltaVCm > 1500.0f)
		{
			bHeavyImpactSent = true;
			OnHeavyImpact.Broadcast(PeakDeltaVCm * 0.01f);
		}
		CrashWindowLeft -= DeltaSeconds;
		if (CrashWindowLeft <= 0.0f)
		{
			if (UVDSDriverMeshComponent* Driver = FindComponentByClass<UVDSDriverMeshComponent>())
			{
				float CrushM = 0.0f;
				const FVector Seat = Driver->GetRelativeLocation() + FVector(0.0f, 0.0f, 80.0f * Driver->GetRelativeScale3D().Z);
				if (SoftBody)
				{
					CrushM = SoftBody->GetCrushNearM(Seat, 60.0f);
				}
				else if (DeformationComponent)
				{
					CrushM = static_cast<float>(DeformationComponent->EvaluateLocalDisplacementCm(Seat).Size()) * 0.01f;
				}
				Driver->ApplyCrash(PeakDeltaVCm * 0.01f, CrushM);
				if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
				{
					Injury->ReportDriver(this, Driver);
				}
			}
		}
	}
	LastTickVelocity = Velocity;
}

namespace
{
	UMaterialInterface* LoadVDSMaterial(const TCHAR* AssetPath)
	{
		if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, AssetPath))
		{
			return Mat;
		}
		if (UMaterialInterface* Basic = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			return Basic;
		}
		return LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial"));
	}
}

void AVDSDestructibleVehicle::ApplyBodyMaterial()
{
	if (BodyMesh)
	{
		BodyMesh->SetMaterial(0, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_CarPaint.M_VDS_CarPaint")));
		BodyMesh->SetMaterial(1, LoadVDSMaterial(bGlassCrackedMaterialApplied
			? TEXT("/Game/Materials/M_VDS_CrackedGlass.M_VDS_CrackedGlass")
			: TEXT("/Game/Materials/M_VDS_CarGlass.M_VDS_CarGlass")));
		BodyMesh->SetMaterial(2, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_Rubber.M_VDS_Rubber")));
		BodyMesh->SetMaterial(3, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_Emissive.M_VDS_Emissive")));
	}
	if (BonnetMesh)
	{
		BonnetMesh->SetMaterial(0, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_CarPaint.M_VDS_CarPaint")));
	}
	if (FrontBumperMesh)
	{
		FrontBumperMesh->SetMaterial(0, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_Rubber.M_VDS_Rubber")));
	}
	if (RearBumperMesh)
	{
		RearBumperMesh->SetMaterial(0, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_Rubber.M_VDS_Rubber")));
	}
	if (LeftDoorMesh)
	{
		LeftDoorMesh->SetMaterial(0, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_CarPaint.M_VDS_CarPaint")));
	}
	if (RightDoorMesh)
	{
		RightDoorMesh->SetMaterial(0, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_CarPaint.M_VDS_CarPaint")));
	}
	for (auto& W : WheelMeshes)
	{
		ApplyWheelMaterial(W);
	}
}

void AVDSDestructibleVehicle::ApplyWheelMaterial(UProceduralMeshComponent* WheelComp)
{
	if (WheelComp)
	{
		WheelComp->SetMaterial(0, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_Rubber.M_VDS_Rubber")));
		WheelComp->SetMaterial(1, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_Alloy.M_VDS_Alloy")));
	}
}

namespace
{
	struct FVDSWheelSpec
	{
		float RadiusCm;
		float WidthCm;
		float SuspensionRestCm;
	};

	FVDSWheelSpec GetWheelSpec(EVDSVehicleCategory Category)
	{
		switch (Category)
		{
		case EVDSVehicleCategory::SUV:   return { 40.0f, 26.0f, 52.0f };
		case EVDSVehicleCategory::Van:   return { 38.0f, 25.0f, 50.0f };
		case EVDSVehicleCategory::Bus:   return { 52.0f, 32.0f, 58.0f };
		case EVDSVehicleCategory::Lorry: return { 56.0f, 34.0f, 62.0f };
		default:                         return { 34.0f, 22.0f, 44.0f };
		}
	}
}

float AVDSDestructibleVehicle::GetRideHeightCm(EVDSVehicleCategory Category)
{
	const FVDSWheelSpec Wheel = GetWheelSpec(Category);
	const VDS::VehicleSpec Spec = VDS::GetVehicleSpec(static_cast<VDS::VehicleCategory>(static_cast<uint8>(Category)));
	const float AnchorBelowCentre = Spec.DimensionsMeters.y * 100.0f * 0.42f * 0.65f;
	constexpr float StaticSagCm = 980.0f / (4.0f * 22.0f); // gravity / (4 wheels x spring rate per kg)
	return AnchorBelowCentre + Wheel.SuspensionRestCm + Wheel.RadiusCm - StaticSagCm;
}

void AVDSDestructibleVehicle::ConfigureVehicle(
	EVDSVehicleCategory InCategory,
	const FLinearColor& InPaintColour,
	bool bInAIControlled,
	float InCruiseSpeedMps,
	float InLaneYCm,
	int32 InMeshVariant)
{
	VehicleCategory = InCategory;
	MeshVariant = ResolveMeshVariant(InCategory, InMeshVariant);
	BodyPaintColour = InPaintColour;
	bAIControlled = bInAIControlled;
	TargetCruiseSpeedMps = InCruiseSpeedMps;
	LaneCenterYCm = InLaneYCm;
	bYieldedToPhysics = false;
	CrashWindowLeft = 0.0f;
	LastTickVelocity = FVector::ZeroVector;
	// Put the cameras back before they are placed again for this vehicle.
	if (bFirstPersonShaken && FirstPersonCamera)
	{
		FirstPersonCamera->SetRelativeLocationAndRotation(FirstPersonRestLocation, FirstPersonRestRotation);
	}
	bFirstPersonShaken = false;
	for (UCameraComponent* Camera : { ChaseCamera.Get(), ExteriorCamera.Get() })
	{
		if (Camera) Camera->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	Shake.Reset();
	ImpactFXGate.Reset();
	LoopDipAge = 100.0f;
	bAudioInitialised = false; // the engine sounds depend on the kind of vehicle
	// The hull is shaped for the old body.
	SetPersonHullActive(false);
	for (UBoxComponent* Box : PersonHullBoxes)
	{
		if (Box) Box->DestroyComponent();
	}
	PersonHullBoxes.Reset();

	// Shadow-casting headlights on every car are very expensive: only the player's cast shadows.
	for (USpotLightComponent* Light : { LeftHeadlight.Get(), RightHeadlight.Get() })
	{
		if (Light)
		{
			Light->SetCastShadows(!bInAIControlled);
			Light->SetAttenuationRadius(bInAIControlled ? 2500.0f : 6500.0f);
			// Lamps as wide as a real one give soft edges, and the player's beams show in the air. The older shadows of DX11
			// would take a bumper in front of a wide lamp for a wide blocker.
			Light->SetSourceRadius(GetWorld() && GetWorld()->GetFeatureLevel() >= ERHIFeatureLevel::SM6 ? 7.0f : 0.0f);
			Light->SetVolumetricScatteringIntensity(bInAIControlled ? 1.0f : 1.8f);
		}
	}

	// Only the player's car is ever looked through.
	for (USpringArmComponent* Arm : { ChaseSpringArm.Get(), ExteriorSpringArm.Get() })
	{
		if (Arm)
		{
			Arm->SetComponentTickEnabled(!bInAIControlled);
		}
	}
	SetPlayerPartsActive(!bInAIControlled || UseOldCars() || CVarVDSTrimTraffic.GetValueOnGameThread() == 0);
	RestTimer = 0.0f;

	if (SoftBody)
	{
		SoftBody->GiveBack();
		SoftBody->DestroyComponent();
		SoftBody = nullptr;
	}
	if (bDestructibleSUV && !bInAIControlled && InCategory == EVDSVehicleCategory::SUV)
	{
		SoftBody = UVDSSoftBodyComponent::TryCreate(*this); // null if it is not installed: the ordinary SUV follows
	}

	const VDS::VehicleSpec Spec = VDS::GetVehicleSpec(static_cast<VDS::VehicleCategory>(static_cast<uint8>(InCategory)));
	// Core spec uses (X=Width, Y=Height, Z=Length) in metres; UE uses (X=Length, Y=Width, Z=Height) in cm.
	ChassisDimensionsCm = FVector(Spec.DimensionsMeters.z * 100.0f, Spec.DimensionsMeters.x * 100.0f, Spec.DimensionsMeters.y * 100.0f);
	ChassisMassKg = Spec.MassKg;

	const FVDSWheelSpec Wheel = GetWheelSpec(InCategory);
	WheelRadiusCm = Wheel.RadiusCm;
	WheelWidthCm = Wheel.WidthCm;
	SuspensionRestLengthCm = Wheel.SuspensionRestCm;

	const FVector BoxHalf(ChassisDimensionsCm.X * 0.5f, ChassisDimensionsCm.Y * 0.5f, ChassisDimensionsCm.Z * 0.42f);
	RestChassisHalfCm = BoxHalf;
	ChassisBox->SetBoxExtent(BoxHalf, true);
	ChassisBox->SetMassOverrideInKg(NAME_None, ChassisMassKg, true);
	ChassisBox->SetCenterOfMass(FVector(0.0f, 0.0f, -BoxHalf.Z * 0.45f));

	const float AxleX = ChassisDimensionsCm.X * 0.32f;
	const float TrackY = ChassisDimensionsCm.Y * 0.46f;
	const float AnchorZ = -BoxHalf.Z * 0.65f;
	WheelLocalOffsets[0] = FVector( AxleX, -TrackY, AnchorZ);
	WheelLocalOffsets[1] = FVector( AxleX,  TrackY, AnchorZ);
	WheelLocalOffsets[2] = FVector(-AxleX, -TrackY, AnchorZ);
	WheelLocalOffsets[3] = FVector(-AxleX,  TrackY, AnchorZ);

	for (int32 i = 0; i < 4; ++i)
	{
		bWheelAttached[i] = true;
		bTyreBlown[i] = false;
		WheelDamage[i] = 0.0f;
		WheelCamberDeg[i] = 0.0f;
		WheelToeDeg[i] = 0.0f;
		bWheelLocked[i] = false;
		bHadLastSkid[i] = false;
		if (WheelMeshes[i])
		{
			WheelMeshes[i]->SetVisibility(true);
			UVDSSettledMeshComponent::SetSectionShown(WheelMeshes[i], 0, true);
		}
	}

	EngineHealth = 1.0f;
	bHasBentAxle = false;
	bHasBlownTyre = false;
	bFluidLeaking = false;
	bEngineOnFire = false;
	HeadlightHealth[0] = 1.0f;
	HeadlightHealth[1] = 1.0f;
	PuddlesSpawned = 0;
	FluidLeakAccum = 0.0f;
	FireAccum = 0.0f;
	FireScorchId = 0;
	FireScorchAge = 0.0f;
	FireRestSeconds = 0.0f;
	FireScorchCount = 0;
	bFireScorchTried = false;
	SteeringBias = 0.0f;
	Handling = VDS::CarHandlingState();
	WheelSteerDeg = 0.0f;
	for (float& Slip : TyreSlipDeg) Slip = 0.0f;
	bBonnetAttached = true;
	bFrontBumperAttached = true;
	bRearBumperAttached = true;
	bLeftDoorAttached = true;
	bRightDoorAttached = true;
	BonnetFlapAngleDeg = 0.0f;
	BonnetFlapVelDeg = 0.0f;
	LeftDoorSwingDeg = 0.0f;
	RightDoorSwingDeg = 0.0f;
	LeftDoorSwingVel = 0.0f;
	RightDoorSwingVel = 0.0f;
	LastYawDeg = static_cast<float>(GetActorRotation().Yaw);
	LastForwardSpeedCm = 0.0f;
	bGlassCrackedMaterialApplied = false;
	LooseParts.Reset();
	ClearHungParts();
	LastColliderShrinkRatio = 0.0f;
	CameraFovKick = 0.0f;
	SpeedFov = 0.0f;
	bScrapeContact = false;
	ScrapeCorner = 0;
	ScrapeSparkAccum = 0.0f;
	RimContactMask = 0;
	SmokeAge = -1.0f;
	SmokeStage = 0;
	SmokeAccum = 0.0f;
	TrafficSmokeLeft = 0.0f;
	CurrentMaxSlip = 0.0f;
	bCurrentlyScraping = false;
	ScrapeHold = 0.0f;
	ResetAftermathSounds();

	if (BonnetMesh) BonnetMesh->SetVisibility(true);
	if (FrontBumperMesh) { FrontBumperMesh->SetVisibility(true); FrontBumperMesh->SetRelativeRotation(FRotator::ZeroRotator); }
	if (RearBumperMesh) { RearBumperMesh->SetVisibility(true); RearBumperMesh->SetRelativeRotation(FRotator::ZeroRotator); }
	if (LeftDoorMesh) { LeftDoorMesh->SetVisibility(true); LeftDoorMesh->SetRelativeRotation(FRotator::ZeroRotator); }
	if (RightDoorMesh) { RightDoorMesh->SetVisibility(true); RightDoorMesh->SetRelativeRotation(FRotator::ZeroRotator); }

	BaseChaseArmLength = FMath::Max(680.0f, ChassisDimensionsCm.X * 1.55f);
	BaseChaseOffset = FVector(0.0f, 0.0f, FMath::Max(190.0f, ChassisDimensionsCm.Z * 1.15f));
	ChaseSpringArm->TargetArmLength = BaseChaseArmLength;
	ChaseSpringArm->SocketOffset = BaseChaseOffset;
	FirstPersonCamera->SetRelativeLocation(FVector(ChassisDimensionsCm.X * 0.12f, -ChassisDimensionsCm.Y * 0.22f, BoxHalf.Z * 0.92f));
	ExteriorSpringArm->TargetArmLength = FMath::Max(440.0f, ChassisDimensionsCm.X * 1.15f);

	DesiredHeadingYawDeg = static_cast<float>(GetActorRotation().Yaw);
	LaneOriginWorld = GetActorLocation();

	if (LeftHeadlight && RightHeadlight)
	{
		const float LightX = BoxHalf.X + 8.0f;
		const float LightY = BoxHalf.Y * 0.68f;
		const float LightZ = -BoxHalf.Z * 0.15f;
		LeftHeadlight->SetRelativeLocationAndRotation(FVector(LightX, -LightY, LightZ), FRotator(-6.0f, 0.0f, 0.0f));
		RightHeadlight->SetRelativeLocationAndRotation(FVector(LightX,  LightY, LightZ), FRotator(-6.0f, 0.0f, 0.0f));
	}

	if (SoftBody)
	{
		SoftBody->FitVehicle();
	}

	RebuildBodyAndWheelMeshes();

	// After the body is built, so that the crush model matches its real size.
	if (DeformationComponent)
	{
		DeformationComponent->VehicleCategory = InCategory;
		DeformationComponent->BodyDimensionsCm = FVector(RestChassisHalfCm.X * 2.0f, RestChassisHalfCm.Y * 2.0f, RestChassisHalfCm.Z / 0.42f);
		DeformationComponent->ResetDeformation();
		if (!SoftBody)
		{
			DeformationComponent->AssignParts(RestChassisHalfCm.Y);
		}
	}

	if (SoftBody)
	{
		SoftBody->TakeOver();
	}
}

void AVDSDestructibleVehicle::GetStrikeBox(FTransform& OutTransform, FVector& OutHalfCm) const
{
	OutTransform = ChassisBox->GetComponentTransform();
	OutHalfCm = ChassisBox->GetScaledBoxExtent();
	if (SoftBody)
	{
		// From 18 cm above the road to the roof.
		OutHalfCm = FVector(RestChassisHalfCm.X, RestChassisHalfCm.Y, 75.0f);
		OutTransform.SetLocation(OutTransform.TransformPositionNoScale(FVector(4.0f, 0.0f, 31.0f)));
	}
}

void AVDSDestructibleVehicle::ApplyPersonImpact(const FVector& Point, const FVector& Impulse)
{
	if (SoftBody)
	{
		SoftBody->ApplyImpact(Point, Impulse, 45.0f); // the bodywork takes the momentum as well
		return;
	}
	ChassisBox->AddImpulse(Impulse);
	if (DeformationComponent)
	{
		DeformationComponent->ApplyWorldImpact(Point, Impulse, 0.45f);
	}
}

void AVDSDestructibleVehicle::ApplyBlastDamage(const FVector& Origin, float RadiusCm, const FVector& Impulse)
{
	if (SoftBody)
	{
		SoftBody->ApplyBlast(Origin, RadiusCm);
	}
	else if (DeformationComponent)
	{
		DeformationComponent->ApplyWorldImpact(Origin, Impulse, 1.8f);
	}
}

namespace
{
	struct FVDSCachedMeshSection
	{
		TArray<FVector> Verts;
		TArray<int32> Tris;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FProcMeshTangent> Tangents;
		int32 MaterialSlotIndex = 0;
	};

	struct FVDSCachedStaticMeshData
	{
		TArray<FVDSCachedMeshSection> Sections;
		int32 UsedLODIndex = INDEX_NONE;
		bool bValid = false;
	};

	static TMap<TWeakObjectPtr<UStaticMesh>, FVDSCachedStaticMeshData> GVDSStaticMeshExtractCache;

	/** A model's body, ready to be copied into a car at its first hit. Made by the first car of that model. */
	struct FVDSBodyPattern
	{
		struct FPart
		{
			FProcMeshSection Section;
			int32 MaterialSlot = 0;
			bool bGlass = false;
		};
		TArray<FPart> Parts;
		TArray<TSharedPtr<FVDSRestSection>> Rest;
		float UniformScale = 0.0f;
		float GroundRestZ = 0.0f;
	};

	static TMap<int32, FVDSBodyPattern> GVDSBodyPatterns;

	const FVDSCachedStaticMeshData* GetOrExtractStaticMeshData(UStaticMesh* SrcMesh)
	{
		if (!SrcMesh || !SrcMesh->bAllowCPUAccess)
		{
			return nullptr;
		}

		// Prune any GC'd entries and check cache first.
		for (auto It = GVDSStaticMeshExtractCache.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
		if (const FVDSCachedStaticMeshData* Existing = GVDSStaticMeshExtractCache.Find(SrcMesh))
		{
			return Existing->bValid ? Existing : nullptr;
		}

		FVDSCachedStaticMeshData& Cached = GVDSStaticMeshExtractCache.Add(SrcMesh);
		Cached.bValid = false;

		const FStaticMeshRenderData* RD = SrcMesh->GetRenderData();
		if (!RD || RD->LODResources.Num() == 0)
		{
			UE_LOG(LogTemp, Warning, TEXT("[VDSVehicle] %s has no RenderData/LODResources."), *SrcMesh->GetName());
			return nullptr;
		}

		// Multi-LOD meshes (e.g. SM_VDS_*_Glass with 5 LODs) may not have LOD0 streamed in at frame 0.
		if (RD->LODResources.Num() > 1 && RD->CurrentFirstLODIdx > 0)
		{
			SrcMesh->StreamIn(RD->LODResources.Num(), true);
			SrcMesh->WaitForStreaming();
		}

		auto IsLODCpuReadable = [&](int32 LodIdx) -> bool
		{
			if (!RD->LODResources.IsValidIndex(LodIdx)) return false;
			const FStaticMeshLODResources& Cand = RD->LODResources[LodIdx];
			if (Cand.Sections.Num() == 0) return false;
			const uint32 NumPos = Cand.VertexBuffers.PositionVertexBuffer.GetNumVertices();
			const void* PosPtr = Cand.VertexBuffers.PositionVertexBuffer.GetVertexData();
			if (NumPos == 0 || PosPtr == nullptr) return false;
			const int32 NumIdx = Cand.IndexBuffer.GetNumIndices();
			if (NumIdx < 3) return false;
			const FIndexArrayView IdxView = Cand.IndexBuffer.GetArrayView();
			return IdxView.Num() >= 3;
		};

		// Prefer LOD0 if resident; otherwise fall back cleanly to the highest-detail resident LOD.
		int32 BestLodIdx = INDEX_NONE;
		if (IsLODCpuReadable(0))
		{
			BestLodIdx = 0;
		}
		else
		{
			const int32 StartLod = FMath::Clamp<int32>(RD->CurrentFirstLODIdx, 0, RD->LODResources.Num() - 1);
			for (int32 LodIdx = StartLod; LodIdx < RD->LODResources.Num(); ++LodIdx)
			{
				if (IsLODCpuReadable(LodIdx))
				{
					BestLodIdx = LodIdx;
					break;
				}
			}
			if (BestLodIdx == INDEX_NONE)
			{
				for (int32 LodIdx = 1; LodIdx < StartLod; ++LodIdx)
				{
					if (IsLODCpuReadable(LodIdx))
					{
						BestLodIdx = LodIdx;
						break;
					}
				}
			}
		}

		if (BestLodIdx == INDEX_NONE)
		{
			UE_LOG(LogTemp, Warning, TEXT("[VDSVehicle] %s has no CPU-readable resident LOD (LODs=%d, FirstLOD=%d)."),
				*SrcMesh->GetName(), RD->LODResources.Num(), static_cast<int32>(RD->CurrentFirstLODIdx));
			return nullptr;
		}

		const FStaticMeshLODResources& LOD = RD->LODResources[BestLodIdx];
		const FPositionVertexBuffer& PosVB = LOD.VertexBuffers.PositionVertexBuffer;
		const FStaticMeshVertexBuffer& MeshVB = LOD.VertexBuffers.StaticMeshVertexBuffer;
		const uint32 NumPosVerts = PosVB.GetNumVertices();
		const FIndexArrayView Indices = LOD.IndexBuffer.GetArrayView();
		const uint32 NumIndices = static_cast<uint32>(Indices.Num());

		const bool bHasTangents = (MeshVB.GetNumVertices() >= NumPosVerts && MeshVB.GetTangentData() != nullptr);
		const bool bHasUVs = (MeshVB.GetNumVertices() >= NumPosVerts && MeshVB.GetNumTexCoords() > 0 && MeshVB.GetTexCoordData() != nullptr);

		int32 TotalVerts = 0;
		int32 TotalTris = 0;

		for (int32 SecIdx = 0; SecIdx < LOD.Sections.Num(); ++SecIdx)
		{
			const FStaticMeshSection& Section = LOD.Sections[SecIdx];
			if (Section.NumTriangles == 0)
			{
				continue;
			}
			const uint32 OnePastLast = Section.FirstIndex + Section.NumTriangles * 3;
			if (Section.FirstIndex >= NumIndices || OnePastLast > NumIndices)
			{
				continue;
			}

			FVDSCachedMeshSection OutSec;
			OutSec.MaterialSlotIndex = Section.MaterialIndex;
			TMap<uint32, int32> MeshToSecVert;
			MeshToSecVert.Reserve(FMath::Min<int32>(Section.NumTriangles * 2, static_cast<int32>(NumPosVerts)));
			OutSec.Tris.Reserve(Section.NumTriangles * 3);

			for (uint32 TriIdx = 0; TriIdx < Section.NumTriangles; ++TriIdx)
			{
				const uint32 BaseI = Section.FirstIndex + TriIdx * 3;
				const uint32 I0 = Indices[BaseI + 0];
				const uint32 I1 = Indices[BaseI + 1];
				const uint32 I2 = Indices[BaseI + 2];
				if (I0 >= NumPosVerts || I1 >= NumPosVerts || I2 >= NumPosVerts)
				{
					continue;
				}

				FVector FlatNormal(0.0f, 0.0f, 1.0f);
				if (!bHasTangents)
				{
					const FVector P0 = FVector(PosVB.VertexPosition(I0));
					const FVector P1 = FVector(PosVB.VertexPosition(I1));
					const FVector P2 = FVector(PosVB.VertexPosition(I2));
					FlatNormal = FVector::CrossProduct(P2 - P0, P1 - P0).GetSafeNormal();
					if (FlatNormal.IsNearlyZero())
					{
						FlatNormal = FVector::UpVector;
					}
				}

				const uint32 TriVerts[3] = { I0, I1, I2 };
				for (int32 k = 0; k < 3; ++k)
				{
					const uint32 SrcV = TriVerts[k];
					int32* Found = MeshToSecVert.Find(SrcV);
					int32 LocalV = 0;
					if (Found)
					{
						LocalV = *Found;
					}
					else
					{
						LocalV = OutSec.Verts.Add(FVector(PosVB.VertexPosition(SrcV)));
						if (bHasTangents)
						{
							const FVector4f TanZ = MeshVB.VertexTangentZ(SrcV);
							const FVector4f TanX = MeshVB.VertexTangentX(SrcV);
							OutSec.Normals.Add(FVector(TanZ.X, TanZ.Y, TanZ.Z).GetSafeNormal());
							OutSec.Tangents.Add(FProcMeshTangent(FVector(TanX.X, TanX.Y, TanX.Z), TanX.W < 0.0f));
						}
						else
						{
							OutSec.Normals.Add(FlatNormal);
							OutSec.Tangents.Add(FProcMeshTangent(1.0f, 0.0f, 0.0f));
						}
						if (bHasUVs)
						{
							const FVector2f UV0 = MeshVB.GetVertexUV(SrcV, 0);
							OutSec.UVs.Add(FVector2D(UV0.X, UV0.Y));
						}
						else
						{
							OutSec.UVs.Add(FVector2D::ZeroVector);
						}
						MeshToSecVert.Add(SrcV, LocalV);
					}
					OutSec.Tris.Add(LocalV);
				}
			}

			if (OutSec.Verts.Num() > 0 && OutSec.Tris.Num() >= 3)
			{
				TotalVerts += OutSec.Verts.Num();
				TotalTris += OutSec.Tris.Num() / 3;
				Cached.Sections.Add(MoveTemp(OutSec));
			}
		}

		Cached.UsedLODIndex = BestLodIdx;
		Cached.bValid = (Cached.Sections.Num() > 0);
		UE_LOG(LogTemp, Display, TEXT("[VDSVehicle] Cached %s: LOD=%d/%d Sections=%d Verts=%d Tris=%d Tangents=%d UVs=%d"),
			*SrcMesh->GetName(), BestLodIdx, RD->LODResources.Num(), Cached.Sections.Num(), TotalVerts, TotalTris,
			bHasTangents ? 1 : 0, bHasUVs ? 1 : 0);
		return Cached.bValid ? &Cached : nullptr;
	}
}

namespace
{
	struct FVDSMeshVariant
	{
		const TCHAR* Suffix;   // added to SM_VDS_<Category>; null is the owner's own SUV (/Game/HeroSUV)
		int32 TrafficWeight;
		float HeightCm;        // height to fit the mesh into instead of the category's (roof signs and light bars)
		bool bFixedLivery;     // keeps its own paint work
		FVector DriverSeat;    // zero keeps the category's seat
	};

	// Variant 0 is the base mesh. The names match tools/assets/wire_city_sample_vehicles.py.
	TConstArrayView<FVDSMeshVariant> GetMeshVariants(EVDSVehicleCategory Category)
	{
		static const FVDSMeshVariant Cars[] = {
			{ TEXT(""),   30, 0.0f,   false, FVector::ZeroVector },  // large saloon
			{ TEXT("_B"), 14, 0.0f,   false, FVector::ZeroVector },  // coupe
			{ TEXT("_C"), 46, 0.0f,   false, FVector::ZeroVector },  // saloon
			{ TEXT("_D"),  7, 185.0f, true,  FVector::ZeroVector },  // taxi
			{ TEXT("_E"),  3, 185.0f, true,  FVector::ZeroVector } };// police
		static const FVDSMeshVariant SUVs[] = {
			{ TEXT(""),   35, 0.0f, false, FVector::ZeroVector },    // people carrier
			{ TEXT("_B"), 40, 0.0f, false, FVector::ZeroVector },    // SUV
			{ TEXT("_C"), 17, 0.0f, false, FVector::ZeroVector },    // pick-up
			{ nullptr,     8, 0.0f, false, FVector::ZeroVector } };  // the owner's SUV
		static const FVDSMeshVariant Vans[] = {
			{ TEXT(""),   55, 0.0f, false, FVector::ZeroVector },    // box van
			{ TEXT("_B"), 45, 0.0f, false, FVector(20.0f, -40.0f, -127.0f) } }; // minivan
		static const FVDSMeshVariant Buses[] = {
			{ TEXT(""),    1, 0.0f, false, FVector::ZeroVector } };
		static const FVDSMeshVariant Lorries[] = {
			{ TEXT(""),   65, 0.0f, false, FVector::ZeroVector },    // tractor unit
			{ TEXT("_B"), 35, 0.0f, false, FVector(280.0f, -56.0f, -107.0f) } }; // refuse lorry
		switch (Category)
		{
		case EVDSVehicleCategory::SUV:   return SUVs;
		case EVDSVehicleCategory::Van:   return Vans;
		case EVDSVehicleCategory::Bus:   return Buses;
		case EVDSVehicleCategory::Lorry: return Lorries;
		default:                         return Cars;
		}
	}

	const TCHAR* GetCategoryAssetName(EVDSVehicleCategory Category)
	{
		static const TCHAR* Names[] = { TEXT("Car"), TEXT("SUV"), TEXT("Van"), TEXT("Bus"), TEXT("Lorry") };
		return Names[static_cast<uint8>(Category)];
	}

	bool IsHeroSUVVariant(EVDSVehicleCategory Category, int32 Variant)
	{
		return GetMeshVariants(Category)[Variant].Suffix == nullptr;
	}

	/** Path of one part ("", "_Glass", "_WheelFL" or "_WheelRL") of a resolved variant. */
	FString GetVehicleMeshPath(EVDSVehicleCategory Category, int32 Variant, const TCHAR* Part)
	{
		const TCHAR* Suffix = GetMeshVariants(Category)[Variant].Suffix;
		const FString Name = FString::Printf(TEXT("SM_VDS_%s%s%s"), GetCategoryAssetName(Category), Suffix ? Suffix : TEXT(""), Part);
		return FString::Printf(TEXT("%s/%s.%s"), Suffix ? TEXT("/Game/VDSVehicles") : TEXT("/Game/HeroSUV"), *Name, *Name);
	}

	bool IsMeshVariantInstalled(EVDSVehicleCategory Category, int32 Variant)
	{
		// Asked for every vehicle, often, so each answer is looked up once.
		static TMap<int32, bool> Installed;
		const int32 Key = static_cast<int32>(Category) * 16 + Variant;
		if (const bool* Known = Installed.Find(Key))
		{
			return *Known;
		}
		auto Exists = [&](const TCHAR* Part)
		{
			return FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(GetVehicleMeshPath(Category, Variant, Part)));
		};
		bool bInstalled;
		if (IsHeroSUVVariant(Category, Variant))
		{
			bInstalled = !FParse::Param(FCommandLine::Get(), TEXT("VDSNoHeroSUV")) && Exists(TEXT(""));
		}
		else
		{
			// An extra variant is only used complete, so that none drives about without windows or wheels.
			bInstalled = Exists(TEXT("")) && (Variant == 0 || (Exists(TEXT("_Glass")) && Exists(TEXT("_WheelFL")) && Exists(TEXT("_WheelRL"))));
		}
		return Installed.Add(Key, bInstalled);
	}

	/** Where M_VDS_CarPaint finds its colour on a shared mesh. High, because City Sample's own materials may use the first few. */
	constexpr int32 PaintPrimitiveDataIndex = 32;

	/** True for the body paint slot: City Sample's M_veh_carPaint instances, or the game's own M_VDS_CarPaint. */
	bool IsPaintMaterial(const UMaterialInterface* Material)
	{
		while (Material)
		{
			// The lorries' black trim (veh_paint) descends from CarPaintNoClear_Black and keeps its own material.
			if (Material->GetName().Contains(TEXT("CarPaintNoClear")))
			{
				return false;
			}
			if (Material->GetName().Contains(TEXT("CarPaint")))
			{
				return true;
			}
			const UMaterialInstance* Instance = Cast<UMaterialInstance>(Material);
			Material = Instance ? Instance->Parent.Get() : nullptr;
		}
		return false;
	}
}

int32 AVDSDestructibleVehicle::ResolveMeshVariant(EVDSVehicleCategory Category, int32 Variant)
{
	const TConstArrayView<FVDSMeshVariant> Variants = GetMeshVariants(Category);
	if (Variants.IsValidIndex(Variant) && Variant != 0 && IsMeshVariantInstalled(Category, Variant))
	{
		return Variant;
	}
	// Without the City Sample SUV, the owner's SUV stands in for the base mesh.
	const int32 Hero = GetPlayerMeshVariant(Category);
	return (Hero != 0 && !IsMeshVariantInstalled(Category, 0) && IsMeshVariantInstalled(Category, Hero)) ? Hero : 0;
}

int32 AVDSDestructibleVehicle::PickTrafficMeshVariant(EVDSVehicleCategory Category, const FRandomStream& Random)
{
	const TConstArrayView<FVDSMeshVariant> Variants = GetMeshVariants(Category);
	int32 Total = 0;
	for (int32 i = 0; i < Variants.Num(); ++i)
	{
		Total += IsMeshVariantInstalled(Category, i) ? Variants[i].TrafficWeight : 0;
	}
	int32 Roll = Random.RandRange(0, FMath::Max(0, Total - 1));
	for (int32 i = 0; i < Variants.Num(); ++i)
	{
		if (IsMeshVariantInstalled(Category, i))
		{
			Roll -= Variants[i].TrafficWeight;
			if (Roll < 0)
			{
				return i;
			}
		}
	}
	return ResolveMeshVariant(Category, 0);
}

int32 AVDSDestructibleVehicle::GetPlayerMeshVariant(EVDSVehicleCategory Category)
{
	const TConstArrayView<FVDSMeshVariant> Variants = GetMeshVariants(Category);
	for (int32 i = 0; i < Variants.Num(); ++i)
	{
		if (!Variants[i].Suffix) return i;
	}
	return 0;
}

bool AVDSDestructibleVehicle::HasFixedLivery(EVDSVehicleCategory Category, int32 Variant)
{
	return GetMeshVariants(Category)[ResolveMeshVariant(Category, Variant)].bFixedLivery;
}

void AVDSDestructibleVehicle::AdjustDriverSeat(FVector& InOutSeat) const
{
	if (SoftBody)
	{
		InOutSeat = FVector(-5.5f, 36.0f, -58.0f); // right-hand drive, from a lower chassis centre than the other vehicles
		return;
	}
	const FVector Seat = GetMeshVariants(VehicleCategory)[MeshVariant].DriverSeat;
	if (!Seat.IsZero())
	{
		InOutSeat = Seat;
	}
	if (IsHeroSUVVariant(VehicleCategory, MeshVariant))
	{
		InOutSeat.Y = -InOutSeat.Y; // the owner's SUV is right-hand drive
	}
}

FVector2D AVDSDestructibleVehicle::GetBodyHalfSizeCm(EVDSVehicleCategory Category, int32 Variant)
{
	const VDS::VehicleSpec Spec = VDS::GetVehicleSpec(static_cast<VDS::VehicleCategory>(static_cast<uint8>(Category)));
	const FVector2D SpecSize(Spec.DimensionsMeters.z * 100.0f, Spec.DimensionsMeters.x * 100.0f);
	Variant = ResolveMeshVariant(Category, Variant);
	// Measuring loads the whole body mesh, which garbage collection drops again, so each size is worked out once.
	static TMap<int32, FVector2D> Sizes;
	const int32 Key = static_cast<int32>(Category) * 16 + Variant;
	if (const FVector2D* Known = Sizes.Find(Key))
	{
		return *Known;
	}
	const UStaticMesh* Body = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(Category, Variant, TEXT("")));
	if (!Body || !Body->bAllowCPUAccess)
	{
		return Sizes.Add(Key, SpecSize * 0.5);
	}
	// Same scaling as TryBuildBodyFromStaticMesh.
	const FVector Size = Body->GetBoundingBox().GetSize();
	const bool bRotate = Size.Y > Size.X * 1.15;
	const double Length = bRotate ? Size.Y : Size.X;
	const double Width = IsHeroSUVVariant(Category, Variant) ? 194.0 : (bRotate ? Size.X : Size.Y);
	const float HeightCm = GetMeshVariants(Category)[Variant].HeightCm;
	const double Scale = FMath::Min3(SpecSize.X / Length, SpecSize.Y / Width, (HeightCm > 0.0f ? HeightCm : Spec.DimensionsMeters.y * 100.0) / Size.Z);
	return Sizes.Add(Key, FVector2D(Length, Width) * (0.5 * Scale));
}

void AVDSDestructibleVehicle::PlaceOnRoad()
{
	constexpr float StaticSagCm = 980.0f / (4.0f * 22.0f);
	FVector Loc = GetActorLocation();
	Loc.Z = -WheelLocalOffsets[0].Z + SuspensionRestLengthCm + WheelRadiusCm - StaticSagCm;
	SetActorLocation(Loc, false, nullptr, ETeleportType::TeleportPhysics);
}

bool AVDSDestructibleVehicle::TryBuildBodyFromStaticMesh()
{
	const FVDSMeshVariant& VariantInfo = GetMeshVariants(VehicleCategory)[MeshVariant];

	UStaticMesh* BodyAsset = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(VehicleCategory, MeshVariant, TEXT("")));
	const FVDSCachedStaticMeshData* BodyData = GetOrExtractStaticMeshData(BodyAsset);
	if (!BodyAsset || !BodyData)
	{
		return false;
	}

	// Optional City Sample companion glass (windscreen/windows/lenses) and wheel arch reference meshes.
	UStaticMesh* GlassAsset = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(VehicleCategory, MeshVariant, TEXT("_Glass")));
	GetOrExtractStaticMeshData(GlassAsset); // read now, so that the first crumple is quick; it can move the cache BodyData points into

	UStaticMesh* WheelFLAsset = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(VehicleCategory, MeshVariant, TEXT("_WheelFL")));
	UStaticMesh* WheelRLAsset = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(VehicleCategory, MeshVariant, TEXT("_WheelRL")));

	const FBox RawBounds = BodyAsset->GetBoundingBox();
	const FVector RawSize = RawBounds.GetSize();
	const FVector RawCenter = RawBounds.GetCenter();

	// Auto-detect if a custom imported vehicle faces +Y instead of +X and rotate -90 deg around Z.
	const bool bRotateYToX = (RawSize.Y > RawSize.X * 1.15f);
	const float RawLength = bRotateYToX ? RawSize.Y : RawSize.X;
	float RawWidth = bRotateYToX ? RawSize.X : RawSize.Y;
	const bool bHeroSUV = IsHeroSUVVariant(VehicleCategory, MeshVariant);
	if (bHeroSUV)
	{
		RawWidth = 194.0f; // body width without the door mirrors, so they neither shrink the car nor widen its collision box
	}

	// City Sample vehicles sit with their tyres resting on Z=0 (or WheelFL.Min.Z).
	const float RawGroundZ = WheelFLAsset ? static_cast<float>(WheelFLAsset->GetBoundingBox().Min.Z) : 0.0f;
	const float RawFullHeight = FMath::Max(static_cast<float>(RawBounds.Max.Z) - RawGroundZ, static_cast<float>(RawSize.Z));

	const float ScaleX = (RawLength > 1.0f) ? (ChassisDimensionsCm.X / RawLength) : 1.0f;
	const float ScaleY = (RawWidth > 1.0f) ? (ChassisDimensionsCm.Y / RawWidth) : 1.0f;
	const float FitHeightCm = VariantInfo.HeightCm > 0.0f ? VariantInfo.HeightCm : static_cast<float>(ChassisDimensionsCm.Z);
	const float ScaleZ = (RawFullHeight > 1.0f) ? (FitHeightCm / RawFullHeight) : 1.0f;
	const float UniformScale = FMath::Min3(ScaleX, ScaleY, ScaleZ);
	ImportedUniformScale = UniformScale;

	// Fit physics ChassisBox tightly to the scaled City Sample body hull so collisions match visuals.
	const FVector ScaledBoxHalf(
		FMath::Clamp(RawLength * UniformScale * 0.5f, 120.0f, 950.0f),
		FMath::Clamp(RawWidth * UniformScale * 0.5f, 60.0f, 200.0f),
		FMath::Clamp(RawFullHeight * UniformScale * 0.42f, 45.0f, 200.0f));
	RestChassisHalfCm = ScaledBoxHalf;
	ChassisBox->SetBoxExtent(ScaledBoxHalf, true);
	ChassisBox->SetCenterOfMass(FVector(0.0f, 0.0f, -ScaledBoxHalf.Z * 0.45f));

	// Align wheel suspension anchor points directly to the City Sample wheel arches.
	const float AnchorZ = -ScaledBoxHalf.Z * 0.65f;
	if (WheelFLAsset)
	{
		const FBox WFLBounds = WheelFLAsset->GetBoundingBox();
		const FVector WFLSize = WFLBounds.GetSize();
		const FVector WFLCenter = WFLBounds.GetCenter();
		const float WFLRelX = bRotateYToX ? static_cast<float>(WFLCenter.Y - RawCenter.Y) : static_cast<float>(WFLCenter.X - RawCenter.X);
		const float WFLRelY = bRotateYToX ? static_cast<float>(-(WFLCenter.X - RawCenter.X)) : static_cast<float>(WFLCenter.Y - RawCenter.Y);
		const float FrontX = WFLRelX * UniformScale;
		const float FrontTrackY = FMath::Clamp(FMath::Abs(WFLRelY) * UniformScale, ScaledBoxHalf.Y * 0.55f, ScaledBoxHalf.Y * 0.98f);

		float RearX = -FrontX;
		float RearTrackY = FrontTrackY;
		if (WheelRLAsset)
		{
			const FVector WRLCenter = WheelRLAsset->GetBoundingBox().GetCenter();
			const float WRLRelX = bRotateYToX ? static_cast<float>(WRLCenter.Y - RawCenter.Y) : static_cast<float>(WRLCenter.X - RawCenter.X);
			const float WRLRelY = bRotateYToX ? static_cast<float>(-(WRLCenter.X - RawCenter.X)) : static_cast<float>(WRLCenter.Y - RawCenter.Y);
			RearX = WRLRelX * UniformScale;
			RearTrackY = FMath::Clamp(FMath::Abs(WRLRelY) * UniformScale, ScaledBoxHalf.Y * 0.55f, ScaledBoxHalf.Y * 0.98f);
		}

		WheelRadiusCm = FMath::Clamp(static_cast<float>(WFLSize.Z) * 0.5f * UniformScale, 24.0f, 70.0f);
		const float RawWheelW = bRotateYToX ? static_cast<float>(WFLSize.X) : static_cast<float>(WFLSize.Y);
		WheelWidthCm = FMath::Clamp(RawWheelW * UniformScale, 16.0f, 56.0f);

		WheelLocalOffsets[0] = FVector(FrontX, -FrontTrackY, AnchorZ);
		WheelLocalOffsets[1] = FVector(FrontX,  FrontTrackY, AnchorZ);
		WheelLocalOffsets[2] = FVector(RearX,  -RearTrackY,  AnchorZ);
		WheelLocalOffsets[3] = FVector(RearX,   RearTrackY,  AnchorZ);
	}
	else
	{
		const float AxleX = ScaledBoxHalf.X * 0.64f;
		const float TrackY = ScaledBoxHalf.Y * 0.90f;
		WheelLocalOffsets[0] = FVector( AxleX, -TrackY, AnchorZ);
		WheelLocalOffsets[1] = FVector( AxleX,  TrackY, AnchorZ);
		WheelLocalOffsets[2] = FVector(-AxleX, -TrackY, AnchorZ);
		WheelLocalOffsets[3] = FVector(-AxleX,  TrackY, AnchorZ);
	}

	// Compute exact resting ground plane in ChassisBox local space (matches SpringK in UpdateSuspensionAndDrive).
	const float EqCompressionCm = 980.0f / 88.0f;
	const float WheelRestCenterZ = AnchorZ - (SuspensionRestLengthCm - EqCompressionCm);
	const float GroundRestZ = WheelRestCenterZ - WheelRadiusCm;

	BodyFit.RawCentre = RawCenter;
	BodyFit.RawGroundZ = RawGroundZ;
	BodyFit.GroundRestZ = GroundRestZ;
	BodyFit.bRotateYToX = bRotateYToX;

	BodyMesh->ClearAllMeshSections();
	GlassSectionIndices.Reset();
	bDeformableBodyBuilt = false;
	if (!UseOldCars() && CVarVDSIntactMeshes.GetValueOnGameThread() != 0)
	{
		ShowIntactBody();
	}
	// The player's car, and the first of each kind, get their copy now: finding the breakable parts of a new body is slow.
	static TSet<int32> KnownBodies;
	bool bKnown = false;
	KnownBodies.Add(GetBodyPatternKey(), &bKnown);
	if (bIntactBodyShown)
	{
		static TSet<int32> Prepared;
		bool bPrepared = false;
		Prepared.Add(GetBodyPatternKey(), &bPrepared);
		if (!bPrepared)
		{
			PreparePipelines({ BodyAsset, GlassAsset, WheelFLAsset, WheelRLAsset });
		}
	}
	if ((!bIntactBodyShown || !bKnown || !bAIControlled) && !BuildDeformableBody())
	{
		HideIntactMeshes();
		return false;
	}
	BodyMesh->SetVisibility(!bIntactBodyShown);

	// Re-align headlights and cockpit camera to the scaled City Sample body.
	if (LeftHeadlight && RightHeadlight)
	{
		const float LightX = ScaledBoxHalf.X + 6.0f;
		const float LightY = ScaledBoxHalf.Y * 0.68f;
		const float LightZ = GroundRestZ + RawFullHeight * UniformScale * 0.42f;
		LeftHeadlight->SetRelativeLocationAndRotation(FVector(LightX, -LightY, LightZ), FRotator(-6.0f, 0.0f, 0.0f));
		RightHeadlight->SetRelativeLocationAndRotation(FVector(LightX,  LightY, LightZ), FRotator(-6.0f, 0.0f, 0.0f));
	}
	if (FirstPersonCamera)
	{
		FirstPersonCamera->SetRelativeLocation(FVector(
			ScaledBoxHalf.X * 0.14f,
			ScaledBoxHalf.Y * (bHeroSUV ? 0.40f : -0.36f), // the hero SUV is right-hand drive
			GroundRestZ + RawFullHeight * UniformScale * 0.74f));
	}

	// Hide procedural overlay panels when using a full imported City Sample body mesh.
	if (BonnetMesh) BonnetMesh->SetVisibility(false);
	if (FrontBumperMesh) FrontBumperMesh->SetVisibility(false);
	if (RearBumperMesh) RearBumperMesh->SetVisibility(false);
	if (LeftDoorMesh) LeftDoorMesh->SetVisibility(false);
	if (RightDoorMesh) RightDoorMesh->SetVisibility(false);
	bUsingImportedStaticMesh = true;
	return true;
}

bool AVDSDestructibleVehicle::BuildDeformableBody()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(VDS_BuildDeformableBody);

	UStaticMesh* BodyAsset = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(VehicleCategory, MeshVariant, TEXT("")));
	UStaticMesh* GlassAsset = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(VehicleCategory, MeshVariant, TEXT("_Glass")));
	const bool bFixedLivery = GetMeshVariants(VehicleCategory)[MeshVariant].bFixedLivery;
	const float UniformScale = ImportedUniformScale;
	BodyMesh->ClearAllMeshSections();
	GlassSectionIndices.Reset();

	FVDSBodyPattern& Pattern = GVDSBodyPatterns.FindOrAdd(GetBodyPatternKey());
	if (Pattern.Parts.Num() == 0 || Pattern.UniformScale != UniformScale || Pattern.GroundRestZ != BodyFit.GroundRestZ)
	{
		Pattern = FVDSBodyPattern();
		Pattern.UniformScale = UniformScale;
		Pattern.GroundRestZ = BodyFit.GroundRestZ;

		auto TransformPos = [&](const FVector& RawV) -> FVector
		{
			const float Dx = static_cast<float>(RawV.X - BodyFit.RawCentre.X);
			const float Dy = static_cast<float>(RawV.Y - BodyFit.RawCentre.Y);
			const float Dz = static_cast<float>(RawV.Z - BodyFit.RawGroundZ);
			if (BodyFit.bRotateYToX)
			{
				return FVector(Dy * UniformScale, -Dx * UniformScale, Dz * UniformScale + BodyFit.GroundRestZ);
			}
			return FVector(Dx * UniformScale, Dy * UniformScale, Dz * UniformScale + BodyFit.GroundRestZ);
		};
		auto TransformDir = [&](const FVector& RawN) -> FVector
		{
			return BodyFit.bRotateYToX ? FVector(RawN.Y, -RawN.X, RawN.Z) : RawN;
		};
		auto AddParts = [&](UStaticMesh* SrcMesh, bool bGlass)
		{
			const FVDSCachedStaticMeshData* Data = GetOrExtractStaticMeshData(SrcMesh);
			if (!Data) return;
			for (const FVDSCachedMeshSection& SrcSec : Data->Sections)
			{
				TArray<FVector> Verts = SrcSec.Verts;
				TArray<FVector> Normals = SrcSec.Normals;
				TArray<FProcMeshTangent> Tangents = SrcSec.Tangents;
				for (FVector& Vert : Verts) { Vert = TransformPos(Vert); }
				for (FVector& Normal : Normals) { Normal = TransformDir(Normal); }
				for (FProcMeshTangent& Tangent : Tangents) { Tangent.TangentX = TransformDir(Tangent.TangentX); }

				const int32 Index = Pattern.Parts.Num();
				BodyMesh->CreateMeshSection_LinearColor(Index, Verts, SrcSec.Tris, Normals, SrcSec.UVs, TArray<FLinearColor>(), Tangents, false);
				FVDSBodyPattern::FPart& Part = Pattern.Parts.AddDefaulted_GetRef();
				Part.Section = *BodyMesh->GetProcMeshSection(Index);
				Part.MaterialSlot = SrcSec.MaterialSlotIndex;
				Part.bGlass = bGlass;
			}
		};
		AddParts(BodyAsset, false);
		AddParts(GlassAsset, true);
	}
	else
	{
		for (int32 i = 0; i < Pattern.Parts.Num(); ++i)
		{
			BodyMesh->SetProcMeshSection(i, Pattern.Parts[i].Section);
		}
	}

	const FColor Paint = BodyPaintColour.ToFColor(false);
	for (int32 i = 0; i < Pattern.Parts.Num(); ++i)
	{
		for (FProcMeshVertex& Vertex : BodyMesh->GetProcMeshSection(i)->ProcVertexBuffer)
		{
			Vertex.Color = Paint;
		}
		const bool bGlass = Pattern.Parts[i].bGlass;
		if (bGlass)
		{
			GlassSectionIndices.Add(i);
		}
		UMaterialInterface* Mat = (bGlass ? GlassAsset : BodyAsset)->GetMaterial(Pattern.Parts[i].MaterialSlot);
		if (!Mat)
		{
			continue;
		}
		// City Sample paint ignores vertex colours, so every car came out grey. The game's own paint shows the body colour.
		if (!bGlass && !bFixedLivery && IsPaintMaterial(Mat))
		{
			Mat = LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_CarPaint.M_VDS_CarPaint"));
		}
		else if (bGlass && bGlassCrackedMaterialApplied)
		{
			Mat = LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_CrackedGlass.M_VDS_CrackedGlass"));
		}
		BodyMesh->SetMaterial(i, Mat);
	}
	bDeformableBodyBuilt = Pattern.Parts.Num() > 0;
	return bDeformableBodyBuilt;
}

void AVDSDestructibleVehicle::PreparePipelines(std::initializer_list<const UStaticMesh*> Meshes)
{
	TArray<UMaterialInterface*> Materials;
	const bool bFixedLivery = GetMeshVariants(VehicleCategory)[MeshVariant].bFixedLivery;
	for (const UStaticMesh* Mesh : Meshes)
	{
		for (int32 Slot = 0; Mesh && Slot < Mesh->GetStaticMaterials().Num(); ++Slot)
		{
			UMaterialInterface* Material = Mesh->GetMaterial(Slot);
			if (!bFixedLivery && IsPaintMaterial(Material))
			{
				Material = LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_CarPaint.M_VDS_CarPaint"));
			}
			Materials.AddUnique(Material);
		}
	}
	Materials.AddUnique(LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_CrackedGlass.M_VDS_CrackedGlass")));
	CastChecked<UVDSCarMeshComponent>(BodyMesh)->PreparePipelines(Materials);
}

int32 AVDSDestructibleVehicle::GetBodyPatternKey() const
{
	return static_cast<int32>(VehicleCategory) * 16 + MeshVariant;
}

void AVDSDestructibleVehicle::BindBodyToDeformation()
{
	FVDSBodyPattern* Pattern = bDeformableBodyBuilt ? GVDSBodyPatterns.Find(GetBodyPatternKey()) : nullptr;
	if (Pattern)
	{
		DeformationComponent->BindSharedBody(BodyMesh, Pattern->Rest);
	}
	else
	{
		DeformationComponent->BindAllDeformableProceduralMeshSections(BodyMesh);
	}
}

void AVDSDestructibleVehicle::ShowIntactBody()
{
	UStaticMesh* BodyAsset = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(VehicleCategory, MeshVariant, TEXT("")));
	UStaticMesh* GlassAsset = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(VehicleCategory, MeshVariant, TEXT("_Glass")));
	const bool bFixedLivery = GetMeshVariants(VehicleCategory)[MeshVariant].bFixedLivery;

	// The same placing as in BuildDeformableBody, as one transform.
	const FQuat Turn = BodyFit.bRotateYToX ? FRotator(0.0f, -90.0f, 0.0f).Quaternion() : FQuat::Identity;
	const FVector Origin(BodyFit.RawCentre.X, BodyFit.RawCentre.Y, BodyFit.RawGroundZ);
	const FTransform Fit(Turn,
		FVector(0.0f, 0.0f, BodyFit.GroundRestZ) - Turn.RotateVector(Origin) * ImportedUniformScale,
		FVector(ImportedUniformScale));

	IntactBody->SetStaticMesh(BodyAsset);
	IntactBody->SetForcedLodModel(CVarVDSCarDistanceLevels.GetValueOnGameThread() != 0 ? 0 : 1); // 0 is by distance, 1 is LOD 0
	IntactBody->EmptyOverrideMaterials();
	if (!bFixedLivery)
	{
		for (int32 Slot = 0; Slot < IntactBody->GetNumMaterials(); ++Slot)
		{
			if (IsPaintMaterial(IntactBody->GetMaterial(Slot)))
			{
				IntactBody->SetMaterial(Slot, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_CarPaint.M_VDS_CarPaint")));
			}
		}
	}
	// M_VDS_CarPaint uses this colour in place of the vertex colour when the last value is 1.
	IntactBody->SetCustomPrimitiveDataVector4(PaintPrimitiveDataIndex,
		FVector4(BodyPaintColour.R, BodyPaintColour.G, BodyPaintColour.B, 1.0));
	IntactBody->SetRelativeTransform(Fit);
	IntactBody->SetVisibility(true);

	IntactGlass->SetStaticMesh(GlassAsset);
	IntactGlass->EmptyOverrideMaterials(); // no cracks left from an earlier crash
	IntactGlass->SetRelativeTransform(Fit);
	IntactGlass->SetVisibility(GlassAsset != nullptr);
	bIntactBodyShown = true;
}

void AVDSDestructibleVehicle::ShowDeformableBody()
{
	if (!bIntactBodyShown || VDSCrashSkip::Is(VDSCrashSkip::OwnBody))
	{
		return;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(VDS_ShowDeformableBody);
	if (!bDeformableBodyBuilt && !BuildAndBindDeformableBody())
	{
		return;
	}
	bIntactBodyShown = false;
	IntactBody->SetVisibility(false);
	IntactGlass->SetVisibility(false);
	BodyMesh->SetVisibility(true);
	for (int32 i = 0; i < BodyMesh->GetNumSections(); ++i) VDSCrashSkip::VerticesMade += BodyMesh->GetProcMeshSection(i)->ProcVertexBuffer.Num();
}

bool AVDSDestructibleVehicle::BuildAndBindDeformableBody()
{
	if (!BuildDeformableBody())
	{
		return false;
	}
	BindBodyToDeformation();
	DeformationComponent->AssignParts(RestChassisHalfCm.Y);
	return true;
}

void AVDSDestructibleVehicle::PrepareForCrash()
{
	static uint64 LastPreparedFrame = 0;
	const bool bCopyMissing = bIntactBodyShown && !bDeformableBodyBuilt;
	const bool bBodySettled = CastChecked<UVDSSettledMeshComponent>(BodyMesh)->IsSettled();
	if ((!bCopyMissing && !bBodySettled) || LastPreparedFrame == GFrameCounter || CVarVDSPrepareCars.GetValueOnGameThread() == 0)
	{
		return;
	}
	if (IsPlayerAboutToReach())
	{
		LastPreparedFrame = GFrameCounter;
		if (bCopyMissing)
		{
			BuildAndBindDeformableBody(); // stays hidden until the first hit
		}
		else
		{
			UVDSSettledMeshComponent::PrepareToChange(BodyMesh);
			BodyUnsettledSeconds = FPlatformTime::Seconds();
		}
	}
}

bool AVDSDestructibleVehicle::IsPlayerAboutToReach() const
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!Player)
	{
		return false;
	}
	constexpr float SecondsAhead = 1.5f;
	constexpr float MinClosingCmS = 500.0f;
	constexpr double MaxMissCm = 300.0; // lanes are 360 apart, and cars only driven past need no copy
	const FVector ToPlayer = Player->GetActorLocation() - GetActorLocation();
	const float DistanceCm = static_cast<float>(ToPlayer.Size());
	const FVector Relative = GetVelocity() - Player->GetVelocity();
	const float ClosingCmS = static_cast<float>(FVector::DotProduct(Relative, ToPlayer.GetSafeNormal()));
	const double MissCm = FVector::CrossProduct(ToPlayer, Relative.GetSafeNormal()).Size(); // as both go straight on
	return ClosingCmS > MinClosingCmS && DistanceCm < ClosingCmS * SecondsAhead && MissCm < MaxMissCm;
}

void AVDSDestructibleVehicle::SettleBody()
{
	// Making a body's buffers again takes a few milliseconds, so the cars of a pile-up take turns.
	constexpr double UnchangedSeconds = 2.0;
	constexpr double SecondsBetweenCars = 0.1;
	static double LastSettledSeconds = 0.0;
	UVDSSettledMeshComponent* Body = CastChecked<UVDSSettledMeshComponent>(BodyMesh);
	const double Now = FPlatformTime::Seconds();
	if (bIntactBodyShown || Body->IsSettled() || FMath::Abs(Now - LastSettledSeconds) < SecondsBetweenCars
		|| DeformationComponent->GetSecondsSinceMeshChange() < UnchangedSeconds || Now - BodyUnsettledSeconds < UnchangedSeconds
		|| IsPlayerAboutToReach())
	{
		return;
	}
	LastSettledSeconds = Now;
	Body->SetSettled(true);
}

bool AVDSDestructibleVehicle::ShowIntactWheel(int32 WheelIndex)
{
	if (!bIntactBodyShown)
	{
		return false;
	}
	const bool bRear = (WheelIndex >= 2);
	UStaticMesh* WheelAsset = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(VehicleCategory, MeshVariant, bRear ? TEXT("_WheelRL") : TEXT("_WheelFL")));
	if (!GetOrExtractStaticMeshData(WheelAsset)) // read now, so that losing the wheel later is quick
	{
		return false; // TryBuildWheelFromStaticMesh has a spare
	}
	// The same placing as in TryBuildWheelFromStaticMesh.
	const FQuat Turn = (WheelIndex % 2 == 1) ? FRotator(0.0f, 180.0f, 0.0f).Quaternion() : FQuat::Identity;
	UStaticMeshComponent* Wheel = IntactWheels[WheelIndex];
	Wheel->SetStaticMesh(WheelAsset);
	Wheel->SetForcedLodModel(CVarVDSCarDistanceLevels.GetValueOnGameThread() != 0 ? 0 : 1);
	Wheel->SetRelativeTransform(FTransform(Turn,
		Turn.RotateVector(WheelAsset->GetBoundingBox().GetCenter()) * -ImportedUniformScale,
		FVector(ImportedUniformScale)));
	Wheel->SetVisibility(true);
	WheelMeshes[WheelIndex]->ClearAllMeshSections();
	WheelMeshes[WheelIndex]->SetVisibility(false);
	WheelTyreSections[WheelIndex].Reset();
	bIntactWheelShown[WheelIndex] = true;
	return true;
}

void AVDSDestructibleVehicle::ShowDeformableWheel(int32 WheelIndex)
{
	if (!bIntactWheelShown[WheelIndex])
	{
		return;
	}
	bIntactWheelShown[WheelIndex] = false;
	IntactWheels[WheelIndex]->SetVisibility(false);
	TryBuildWheelFromStaticMesh(WheelIndex, WheelMeshes[WheelIndex]);
	WheelMeshes[WheelIndex]->SetVisibility(true);
}

void AVDSDestructibleVehicle::HideIntactMeshes()
{
	bIntactBodyShown = false;
	BodyMesh->SetVisibility(true);
	IntactBody->SetVisibility(false);
	IntactGlass->SetVisibility(false);
	for (int32 i = 0; i < 4; ++i)
	{
		bIntactWheelShown[i] = false;
		IntactWheels[i]->SetVisibility(false);
	}
}

namespace
{
	/** Attached parts are moved with the car every frame whether or not they are used, so unused ones are taken off it. */
	void SetInScene(USceneComponent* Part, USceneComponent* Parent, bool bInScene)
	{
		if (!Part || Part->IsRegistered() == bInScene)
		{
			return;
		}
		if (bInScene)
		{
			Part->AttachToComponent(Parent, FAttachmentTransformRules::KeepRelativeTransform);
			Part->RegisterComponent();
		}
		else
		{
			Part->UnregisterComponent();
			Part->DetachFromComponent(FDetachmentTransformRules::KeepRelativeTransform);
		}
	}
}

void AVDSDestructibleVehicle::SetPlayerPartsActive(bool bActive)
{
	for (USpringArmComponent* Arm : { ChaseSpringArm.Get(), ExteriorSpringArm.Get() })
	{
		SetInScene(Arm, ChassisBox, bActive);
	}
	SetInScene(FirstPersonCamera, ChassisBox, bActive);
	for (UCameraComponent* Camera : { ChaseCamera.Get(), ExteriorCamera.Get() }) // these stay on their arms
	{
		if (Camera && Camera->IsRegistered() != bActive)
		{
			bActive ? Camera->RegisterComponent() : Camera->UnregisterComponent();
		}
	}
	if (bActive) // registering a camera switches it on
	{
		ChaseCamera->SetActive(ActiveCameraMode == EVDSCameraMode::ThirdPerson);
		FirstPersonCamera->SetActive(ActiveCameraMode == EVDSCameraMode::FirstPerson);
		ExteriorCamera->SetActive(ActiveCameraMode == EVDSCameraMode::ExteriorOrbit);
	}
	TInlineComponentArray<UAudioComponent*> Sounds(this);
	for (UAudioComponent* Sound : Sounds)
	{
		SetInScene(Sound, ChassisBox, bActive);
	}
}

void AVDSDestructibleVehicle::SetOverlayPanelsActive(bool bActive)
{
	for (UProceduralMeshComponent* Panel : { BonnetMesh.Get(), FrontBumperMesh.Get(), RearBumperMesh.Get(), LeftDoorMesh.Get(), RightDoorMesh.Get() })
	{
		SetInScene(Panel, ChassisBox, bActive);
	}
}

bool AVDSDestructibleVehicle::TryBuildWheelFromStaticMesh(int32 WheelIndex, UProceduralMeshComponent* WheelComp)
{
	if (!WheelComp || !bUsingImportedStaticMesh || WheelIndex < 0 || WheelIndex >= 4)
	{
		return false;
	}

	const bool bRear = (WheelIndex >= 2);
	const bool bRightSide = (WheelIndex % 2 == 1);
	UStaticMesh* WheelAsset = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(VehicleCategory, MeshVariant, bRear ? TEXT("_WheelRL") : TEXT("_WheelFL")));
	const FVDSCachedStaticMeshData* WheelData = GetOrExtractStaticMeshData(WheelAsset);
	if (!WheelData && bRear)
	{
		WheelAsset = LoadObject<UStaticMesh>(nullptr, *GetVehicleMeshPath(VehicleCategory, MeshVariant, TEXT("_WheelFL")));
		WheelData = GetOrExtractStaticMeshData(WheelAsset);
	}
	if (!WheelAsset || !WheelData)
	{
		return false;
	}

	const FBox WBounds = WheelAsset->GetBoundingBox();
	const FVector WCenter = WBounds.GetCenter();
	const float Scale = ImportedUniformScale;

	WheelComp->ClearAllMeshSections();
	WheelTyreSections[WheelIndex].Reset();
	int32 NextSec = 0;

	for (const FVDSCachedMeshSection& SrcSec : WheelData->Sections)
	{
		TArray<FVector> Verts = SrcSec.Verts;
		TArray<FVector> Normals = SrcSec.Normals;
		TArray<FProcMeshTangent> Tangents = SrcSec.Tangents;
		for (FVector& V : Verts)
		{
			V = (V - WCenter) * Scale;
			if (bRightSide)
			{
				// Rotate 180 deg around Z so the outer alloy face points outward (+Y) while preserving triangle winding.
				V.X = -V.X;
				V.Y = -V.Y;
			}
		}
		if (bRightSide)
		{
			for (FVector& N : Normals) { N.X = -N.X; N.Y = -N.Y; }
			for (FProcMeshTangent& Tan : Tangents) { Tan.TangentX.X = -Tan.TangentX.X; Tan.TangentX.Y = -Tan.TangentX.Y; }
		}
		TArray<FLinearColor> Colors;
		Colors.Init(FLinearColor::White, Verts.Num());

		const int32 ProcSec = NextSec++;
		WheelComp->CreateMeshSection_LinearColor(ProcSec, Verts, SrcSec.Tris, Normals, SrcSec.UVs, Colors, Tangents, false);

		if (UMaterialInterface* Mat = WheelAsset->GetMaterial(SrcSec.MaterialSlotIndex))
		{
			WheelComp->SetMaterial(ProcSec, Mat);
			const FString MatName = Mat->GetName().ToLower();
			if (MatName.Contains(TEXT("tire")) || MatName.Contains(TEXT("tyre")) || MatName.Contains(TEXT("rubber")))
			{
				WheelTyreSections[WheelIndex].Add(ProcSec);
			}
		}
	}

	if (NextSec == 0)
	{
		return false;
	}
	if (WheelTyreSections[WheelIndex].Num() == 0)
	{
		WheelTyreSections[WheelIndex].Add(0);
	}
	return true;
}

void AVDSDestructibleVehicle::RebuildBodyAndWheelMeshes()
{
	if (SoftBody)
	{
		// The soft car brings its own meshes. The wheel components stay as empty holders of the wheels' places.
		bUsingImportedStaticMesh = true;
		GlassSectionIndices.Reset();
		HideIntactMeshes();
		SetOverlayPanelsActive(false);
		for (UProceduralMeshComponent* Mesh : { BodyMesh.Get(), BonnetMesh.Get(), FrontBumperMesh.Get(), RearBumperMesh.Get(), LeftDoorMesh.Get(), RightDoorMesh.Get() })
		{
			Mesh->ClearAllMeshSections();
		}
		bDeformableBodyBuilt = false;
		DeformationComponent->BindAllDeformableProceduralMeshSections(BodyMesh);
		for (int32 i = 0; i < 4; ++i)
		{
			WheelTyreSections[i].Reset();
			WheelMeshes[i]->ClearAllMeshSections();
			WheelMeshes[i]->SetRelativeLocation(WheelLocalOffsets[i] - FVector(0.0f, 0.0f, SuspensionRestLengthCm - 980.0f / 88.0f));
		}
		return;
	}

	HideIntactMeshes();
	bUsingImportedStaticMesh = TryBuildBodyFromStaticMesh();
	SetOverlayPanelsActive(!bUsingImportedStaticMesh);
	if (!bUsingImportedStaticMesh)
	{
		GlassSectionIndices.Reset();
		GlassSectionIndices.Add(1);
		BodyMesh->ClearAllMeshSections();
		bDeformableBodyBuilt = false;
		BuildSubdividedBoxSections(ChassisDimensionsCm);
		BuildHingedBonnetAndBumpers(ChassisDimensionsCm);
		ApplyBodyMaterial();
	}

	if (DeformationComponent)
	{
		BindBodyToDeformation();
	}

	for (int32 i = 0; i < 4; ++i)
	{
		if (WheelMeshes[i])
		{
			if (!ShowIntactWheel(i) && !TryBuildWheelFromStaticMesh(i, WheelMeshes[i]))
			{
				WheelTyreSections[i].Reset();
				WheelTyreSections[i].Add(0);
				BuildWheelCylinder(WheelMeshes[i], WheelRadiusCm, WheelWidthCm);
			}
			const float EqComp = 980.0f / 88.0f;
			WheelMeshes[i]->SetRelativeLocation(WheelLocalOffsets[i] - FVector(0.0f, 0.0f, SuspensionRestLengthCm - EqComp));
		}
	}
}

void AVDSDestructibleVehicle::BuildHingedBonnetAndBumpers(const FVector& Dim)
{
	const float HX = Dim.X * 0.5f;
	const float HY = Dim.Y * 0.5f;
	const float HZ = Dim.Z * 0.5f;

	auto AddSimpleBox = [](UProceduralMeshComponent* Comp, const FVector& Center, const FVector& Half, const FLinearColor& Col)
	{
		if (!Comp) return;
		TArray<FVector> V; TArray<int32> T; TArray<FVector> N;
		TArray<FVector2D> UV; TArray<FLinearColor> C; TArray<FProcMeshTangent> Tan;
		auto Q = [&](const FVector& A, const FVector& B, const FVector& Cc, const FVector& D, const FVector& Norm)
		{
			const int32 Base = V.Num();
			V.Add(Center + A); V.Add(Center + B); V.Add(Center + Cc); V.Add(Center + D);
			for (int32 k = 0; k < 4; ++k) { N.Add(Norm); C.Add(Col); UV.Add(FVector2D((k == 1 || k == 2) ? 1.0f : 0.0f, (k >= 2) ? 1.0f : 0.0f)); Tan.Add(FProcMeshTangent(1, 0, 0)); }
			T.Add(Base); T.Add(Base + 2); T.Add(Base + 1);
			T.Add(Base); T.Add(Base + 3); T.Add(Base + 2);
		};
		Q({ Half.X,-Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { 1,0,0 });
		Q({-Half.X, Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, {-1,0,0 });
		Q({-Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, { 0,1,0 });
		Q({ Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { 0,-1,0 });
		Q({-Half.X,-Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { Half.X, Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, { 0,0,1 });
		Q({-Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, { 0,0,-1 });
		Comp->ClearAllMeshSections();
		Comp->CreateMeshSection_LinearColor(0, V, T, N, UV, C, Tan, false);
	};

	const bool bHasHood = (VehicleCategory == EVDSVehicleCategory::Car || VehicleCategory == EVDSVehicleCategory::SUV || VehicleCategory == EVDSVehicleCategory::Van);
	if (BonnetMesh)
	{
		if (bHasHood)
		{
			const float HoodLen = (VehicleCategory == EVDSVehicleCategory::Van) ? Dim.X * 0.16f : Dim.X * 0.28f;
			const float HingeX = HX - HoodLen - 6.0f;
			const float HoodZ = (VehicleCategory == EVDSVehicleCategory::Car) ? HZ * 0.22f : HZ * 0.14f;
			BonnetMesh->SetRelativeLocationAndRotation(FVector(HingeX, 0.0f, HoodZ), FRotator::ZeroRotator);
			AddSimpleBox(BonnetMesh, FVector(HoodLen * 0.5f, 0.0f, 3.0f), FVector(HoodLen * 0.5f, HY * 0.84f, 4.5f), BodyPaintColour);
		}
		else
		{
			BonnetMesh->ClearAllMeshSections();
		}
	}

	const FLinearColor BumperCol(0.06f, 0.065f, 0.075f);
	if (FrontBumperMesh)
	{
		FrontBumperMesh->SetRelativeLocationAndRotation(FVector(HX + 4.0f, 0.0f, -HZ * 0.56f), FRotator::ZeroRotator);
		AddSimpleBox(FrontBumperMesh, FVector::ZeroVector, FVector(12.0f, HY * 0.96f, 16.0f), BumperCol);
	}
	if (RearBumperMesh)
	{
		RearBumperMesh->SetRelativeLocationAndRotation(FVector(-HX - 4.0f, 0.0f, -HZ * 0.56f), FRotator::ZeroRotator);
		AddSimpleBox(RearBumperMesh, FVector::ZeroVector, FVector(11.0f, HY * 0.96f, 16.0f), BumperCol);
	}

	// Hinged front doors (Car/SUV/Van) anchored at the A-pillar so they swing dynamically after side hits.
	const bool bHasDoors = (VehicleCategory == EVDSVehicleCategory::Car || VehicleCategory == EVDSVehicleCategory::SUV || VehicleCategory == EVDSVehicleCategory::Van);
	const float DoorLen = Dim.X * 0.24f;
	const float DoorH = Dim.Z * 0.22f;
	const float HingeX = HX * 0.24f;
	if (LeftDoorMesh)
	{
		if (bHasDoors)
		{
			LeftDoorMesh->SetRelativeLocationAndRotation(FVector(HingeX, -HY - 2.0f, 0.0f), FRotator::ZeroRotator);
			AddSimpleBox(LeftDoorMesh, FVector(-DoorLen * 0.5f, 0.0f, 0.0f), FVector(DoorLen * 0.5f, 3.5f, DoorH), BodyPaintColour);
		}
		else
		{
			LeftDoorMesh->ClearAllMeshSections();
		}
	}
	if (RightDoorMesh)
	{
		if (bHasDoors)
		{
			RightDoorMesh->SetRelativeLocationAndRotation(FVector(HingeX, HY + 2.0f, 0.0f), FRotator::ZeroRotator);
			AddSimpleBox(RightDoorMesh, FVector(-DoorLen * 0.5f, 0.0f, 0.0f), FVector(DoorLen * 0.5f, 3.5f, DoorH), BodyPaintColour);
		}
		else
		{
			RightDoorMesh->ClearAllMeshSections();
		}
	}
}

void AVDSDestructibleVehicle::BuildSubdividedBoxSections(const FVector& Dim)
{
	const float HX = Dim.X * 0.5f;
	const float HY = Dim.Y * 0.5f;
	const float HZ = Dim.Z * 0.5f;

	struct FBodySectionBuf
	{
		TArray<FVector> Verts;
		TArray<int32> Tris;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FLinearColor> Colors;
		TArray<FProcMeshTangent> Tangents;
	};
	// 0: Clear-coat car paint, 1: Tinted automotive glass, 2: Matte rubber trim/bumpers, 3: Emissive headlights/taillights.
	FBodySectionBuf Secs[4];

	// Sculpt silhouette by tapering height/width slightly for realistic Car/SUV/Van/Bus/Lorry profiles.
	auto SculptVertex = [&](const FVector& P) -> FVector
	{
		FVector Out = P;
		const float Ux = (P.X + HX) / FMath::Max(Dim.X, 1.0f); // 0=rear, 1=front
		const float Uz = (P.Z + HZ) / FMath::Max(Dim.Z, 1.0f); // 0=bottom, 1=roof

		if (VehicleCategory == EVDSVehicleCategory::Car || VehicleCategory == EVDSVehicleCategory::SUV)
		{
			const float BonnetStart = (VehicleCategory == EVDSVehicleCategory::Car) ? 0.66f : 0.72f;
			const float BootEnd = (VehicleCategory == EVDSVehicleCategory::Car) ? 0.22f : 0.08f;
			if (Uz > 0.52f)
			{
				const float UpperFactor = (Uz - 0.52f) / 0.48f;
				Out.Y *= FMath::Lerp(1.0f, 0.86f, UpperFactor);
				if (Ux > BonnetStart)
				{
					const float T = (Ux - BonnetStart) / (1.0f - BonnetStart);
					Out.Z -= HZ * (VehicleCategory == EVDSVehicleCategory::Car ? 0.68f : 0.48f) * UpperFactor * T;
				}
				else if (Ux < BootEnd)
				{
					const float T = (BootEnd - Ux) / FMath::Max(BootEnd, 0.01f);
					Out.Z -= HZ * (VehicleCategory == EVDSVehicleCategory::Car ? 0.55f : 0.25f) * UpperFactor * T;
				}
			}
		}
		else if (VehicleCategory == EVDSVehicleCategory::Van)
		{
			if (Ux > 0.80f && Uz > 0.48f)
			{
				const float T = (Ux - 0.80f) / 0.20f;
				Out.Z -= HZ * 0.42f * ((Uz - 0.48f) / 0.52f) * T;
			}
		}
		else if (VehicleCategory == EVDSVehicleCategory::Lorry)
		{
			// Slight recess separating cab and trailer visually.
			if (Ux > 0.68f && Ux < 0.76f && Uz > 0.22f)
			{
				Out.Y *= 0.86f;
				Out.Z *= 0.92f;
			}
		}

		// Sculpt silhouette by tapering height/width slightly for realistic Car/SUV/Van/Bus/Lorry profiles.
		const float AxleNormF = 0.82f;
		const float AxleNormR = 0.18f;
		if (FMath::Abs(P.Y) > HY * 0.72f && Uz < 0.38f)
		{
			// Recessed wheel-arch cutouts around front and rear axles so tyres sit inside wells.
			const float DistF = FMath::Abs(Ux - AxleNormF);
			const float DistR = FMath::Abs(Ux - AxleNormR);
			const float ArchW = (VehicleCategory == EVDSVehicleCategory::Car || VehicleCategory == EVDSVehicleCategory::SUV) ? 0.115f : 0.075f;
			const float ArchMin = FMath::Min(DistF, DistR);
			if (ArchMin < ArchW)
			{
				const float Lift = (1.0f - (ArchMin / ArchW));
				Out.Z += HZ * 0.28f * Lift;
				Out.Y *= (1.0f + 0.045f * Lift); // Subtle flared fender lip.
			}
		}

		// Shift body up slightly relative to ChassisBox so tyres sit visibly underneath.
		Out.Z += HZ * 0.10f;
		return Out;
	};

	auto ClassifyQuad = [&](const FVector& P, const FVector& Normal, FLinearColor& OutCol) -> int32
	{
		const float Ux = (P.X + HX) / FMath::Max(Dim.X, 1.0f);
		const float Uy = FMath::Abs(P.Y) / FMath::Max(HY, 1.0f);
		const float Uz = (P.Z + HZ) / FMath::Max(Dim.Z, 1.0f);

		// Section 3: Emissive headlights (front) & wide LED taillights (rear).
		if (Normal.X > 0.6f && Uz > 0.18f && Uz < 0.46f && Uy > 0.48f)
		{
			OutCol = FLinearColor(1.0f, 0.94f, 0.72f);
			return 3;
		}
		if (Normal.X < -0.6f && Uz > 0.20f && Uz < 0.48f && Uy > 0.44f)
		{
			OutCol = FLinearColor(1.0f, 0.06f, 0.04f);
			return 3;
		}

		// Section 2: Matte dark front radiator grille, lower trim, bumpers, underbody & pillar framing.
		const bool bGrille = (Normal.X > 0.6f && Uz > 0.16f && Uz < 0.44f && Uy <= 0.48f);
		if (Uz < 0.19f || Normal.Z < -0.5f || bGrille)
		{
			OutCol = FLinearColor(0.06f, 0.065f, 0.075f);
			return 2;
		}

		// Section 1: Dark glossy tinted windscreen & cabin glass band.
		const bool bGlassHeight = (Uz > 0.52f && Uz < 0.90f);
		const bool bWindscreen = (bGlassHeight && Ux > 0.55f && Ux < 0.86f && (Normal.X > 0.3f || Normal.Z > 0.5f));
		const bool bSideGlass = (bGlassHeight && FMath::Abs(Normal.Y) > 0.6f && Ux > 0.16f && Ux < 0.74f &&
			(VehicleCategory != EVDSVehicleCategory::Lorry || Ux > 0.74f));
		const bool bRearGlass = (bGlassHeight && Normal.X < -0.5f && VehicleCategory != EVDSVehicleCategory::Van && VehicleCategory != EVDSVehicleCategory::Lorry);
		if (bWindscreen || bSideGlass || bRearGlass)
		{
			OutCol = FLinearColor(0.04f, 0.08f, 0.12f);
			return 1;
		}

		// Section 0: Clear-coat paint (lorry trailer white/silver contrast).
		if (VehicleCategory == EVDSVehicleCategory::Lorry && Ux < 0.70f && Uz > 0.22f)
		{
			OutCol = FLinearColor(0.84f, 0.86f, 0.88f);
			return 0;
		}
		OutCol = BodyPaintColour;
		return 0;
	};

	const int32 SegX = 16;
	const int32 SegY = 8;
	const int32 SegZ = 6;

	auto AddFace = [&](const FVector& Origin, const FVector& UAxis, const FVector& VAxis, int32 Nu, int32 Nv, const FVector& FaceNormal)
	{
		const float UScaleM = static_cast<float>(UAxis.Size() * 0.01);
		const float VScaleM = static_cast<float>(VAxis.Size() * 0.01);
		const FProcMeshTangent Tang(UAxis.GetSafeNormal(), false);
		for (int32 Iv = 0; Iv < Nv; ++Iv)
		{
			const float Tv0 = static_cast<float>(Iv) / Nv;
			const float Tv1 = static_cast<float>(Iv + 1) / Nv;
			for (int32 Iu = 0; Iu < Nu; ++Iu)
			{
				const float Tu0 = static_cast<float>(Iu) / Nu;
				const float Tu1 = static_cast<float>(Iu + 1) / Nu;

				const FVector R00 = Origin + UAxis * Tu0 + VAxis * Tv0;
				const FVector R10 = Origin + UAxis * Tu1 + VAxis * Tv0;
				const FVector R01 = Origin + UAxis * Tu0 + VAxis * Tv1;
				const FVector R11 = Origin + UAxis * Tu1 + VAxis * Tv1;
				const FVector Center = (R00 + R11) * 0.5f;

				FLinearColor Col;
				const int32 SecIdx = ClassifyQuad(Center, FaceNormal, Col);
				FBodySectionBuf& S = Secs[SecIdx];
				const int32 Base = S.Verts.Num();
				S.Verts.Add(SculptVertex(R00));
				S.Verts.Add(SculptVertex(R10));
				S.Verts.Add(SculptVertex(R01));
				S.Verts.Add(SculptVertex(R11));
				S.UVs.Add(FVector2D(Tu0 * UScaleM, Tv0 * VScaleM));
				S.UVs.Add(FVector2D(Tu1 * UScaleM, Tv0 * VScaleM));
				S.UVs.Add(FVector2D(Tu0 * UScaleM, Tv1 * VScaleM));
				S.UVs.Add(FVector2D(Tu1 * UScaleM, Tv1 * VScaleM));
				for (int32 k = 0; k < 4; ++k)
				{
					S.Normals.Add(FaceNormal);
					S.Colors.Add(Col);
					S.Tangents.Add(Tang);
				}
				S.Tris.Add(Base + 0); S.Tris.Add(Base + 3); S.Tris.Add(Base + 1);
				S.Tris.Add(Base + 0); S.Tris.Add(Base + 2); S.Tris.Add(Base + 3);
			}
		}
	};

	AddFace({ HX, -HY, -HZ }, { 0, 2 * HY, 0 }, { 0, 0, 2 * HZ }, SegY, SegZ, { 1, 0, 0 });   // Front
	AddFace({-HX,  HY, -HZ }, { 0,-2 * HY, 0 }, { 0, 0, 2 * HZ }, SegY, SegZ, {-1, 0, 0 });   // Rear
	AddFace({-HX, -HY, -HZ }, { 2 * HX, 0, 0 }, { 0, 0, 2 * HZ }, SegX, SegZ, { 0,-1, 0 });   // Left
	AddFace({ HX,  HY, -HZ }, {-2 * HX, 0, 0 }, { 0, 0, 2 * HZ }, SegX, SegZ, { 0, 1, 0 });   // Right
	AddFace({-HX, -HY,  HZ }, { 2 * HX, 0, 0 }, { 0, 2 * HY, 0 }, SegX, SegY, { 0, 0, 1 });   // Roof
	AddFace({-HX,  HY, -HZ }, { 2 * HX, 0, 0 }, { 0,-2 * HY, 0 }, SegX, SegY, { 0, 0,-1 });   // Underbody

	for (int32 i = 0; i < 4; ++i)
	{
		BodyMesh->CreateMeshSection_LinearColor(
			i, Secs[i].Verts, Secs[i].Tris, Secs[i].Normals, Secs[i].UVs, Secs[i].Colors, Secs[i].Tangents, false);
	}
}

void AVDSDestructibleVehicle::BuildWheelCylinder(UProceduralMeshComponent* WheelComp, float RadiusCm, float WidthCm)
{
	// Section 0: Matte rubber tyre tread + outer sidewall ring. Section 1: Metallic alloy rim disc.
	TArray<FVector> TyreV, RimV;
	TArray<int32> TyreT, RimT;
	TArray<FVector> TyreN, RimN;
	TArray<FVector2D> TyreUV, RimUV;
	TArray<FLinearColor> TyreC, RimC;
	TArray<FProcMeshTangent> TyreTan, RimTan;

	const int32 Segs = 16;
	const float HalfW = WidthCm * 0.5f;
	const float RimR = RadiusCm * 0.62f;
	const FLinearColor TyreCol(0.05f, 0.05f, 0.06f);
	const FLinearColor RimCol(0.72f, 0.75f, 0.78f);

	for (int32 i = 0; i < Segs; ++i)
	{
		const float A0 = (2.0f * PI * i) / Segs;
		const float A1 = (2.0f * PI * (i + 1)) / Segs;
		const float C0 = FMath::Cos(A0), S0 = FMath::Sin(A0);
		const float C1 = FMath::Cos(A1), S1 = FMath::Sin(A1);

		const FVector P0L(C0 * RadiusCm, -HalfW, S0 * RadiusCm);
		const FVector P0R(C0 * RadiusCm,  HalfW, S0 * RadiusCm);
		const FVector P1R(C1 * RadiusCm,  HalfW, S1 * RadiusCm);
		const FVector P1L(C1 * RadiusCm, -HalfW, S1 * RadiusCm);

		const FVector R0L(C0 * RimR, -HalfW - 0.6f, S0 * RimR);
		const FVector R0R(C0 * RimR,  HalfW + 0.6f, S0 * RimR);
		const FVector R1R(C1 * RimR,  HalfW + 0.6f, S1 * RimR);
		const FVector R1L(C1 * RimR, -HalfW - 0.6f, S1 * RimR);
		const FVector OutN((C0 + C1) * 0.5f, 0.0f, (S0 + S1) * 0.5f);

		// Tread quad (tyre section 0).
		const int32 Base = TyreV.Num();
		TyreV.Add(P0L); TyreV.Add(P0R); TyreV.Add(P1R); TyreV.Add(P1L);
		for (int32 k = 0; k < 4; ++k) { TyreN.Add(OutN); TyreC.Add(TyreCol); TyreUV.Add(FVector2D::ZeroVector); TyreTan.Add(FProcMeshTangent(1, 0, 0)); }
		TyreT.Add(Base); TyreT.Add(Base + 2); TyreT.Add(Base + 1);
		TyreT.Add(Base); TyreT.Add(Base + 3); TyreT.Add(Base + 2);

		// Sidewall rubber rings (tyre section 0).
		const int32 SL = TyreV.Num();
		TyreV.Add(R0L); TyreV.Add(R1L); TyreV.Add(P1L); TyreV.Add(P0L);
		for (int32 k = 0; k < 4; ++k) { TyreN.Add(FVector(0, -1, 0)); TyreC.Add(TyreCol); TyreUV.Add(FVector2D::ZeroVector); TyreTan.Add(FProcMeshTangent(1, 0, 0)); }
		TyreT.Add(SL); TyreT.Add(SL + 1); TyreT.Add(SL + 2);
		TyreT.Add(SL); TyreT.Add(SL + 2); TyreT.Add(SL + 3);

		const int32 SR = TyreV.Num();
		TyreV.Add(R0R); TyreV.Add(P0R); TyreV.Add(P1R); TyreV.Add(R1R);
		for (int32 k = 0; k < 4; ++k) { TyreN.Add(FVector(0, 1, 0)); TyreC.Add(TyreCol); TyreUV.Add(FVector2D::ZeroVector); TyreTan.Add(FProcMeshTangent(1, 0, 0)); }
		TyreT.Add(SR); TyreT.Add(SR + 1); TyreT.Add(SR + 2);
		TyreT.Add(SR); TyreT.Add(SR + 2); TyreT.Add(SR + 3);

		// Metallic alloy rim caps (section 1).
		const int32 CapL = RimV.Num();
		RimV.Add(FVector(0, -HalfW - 0.6f, 0)); RimV.Add(R1L); RimV.Add(R0L);
		for (int32 k = 0; k < 3; ++k) { RimN.Add(FVector(0, -1, 0)); RimC.Add(RimCol); RimUV.Add(FVector2D::ZeroVector); RimTan.Add(FProcMeshTangent(1, 0, 0)); }
		RimT.Add(CapL); RimT.Add(CapL + 1); RimT.Add(CapL + 2);

		const int32 CapR = RimV.Num();
		RimV.Add(FVector(0, HalfW + 0.6f, 0)); RimV.Add(R0R); RimV.Add(R1R);
		for (int32 k = 0; k < 3; ++k) { RimN.Add(FVector(0, 1, 0)); RimC.Add(RimCol); RimUV.Add(FVector2D::ZeroVector); RimTan.Add(FProcMeshTangent(1, 0, 0)); }
		RimT.Add(CapR); RimT.Add(CapR + 1); RimT.Add(CapR + 2);
	}

	WheelComp->ClearAllMeshSections();
	WheelComp->CreateMeshSection_LinearColor(0, TyreV, TyreT, TyreN, TyreUV, TyreC, TyreTan, false);
	WheelComp->CreateMeshSection_LinearColor(1, RimV, RimT, RimN, RimUV, RimC, RimTan, false);
	ApplyWheelMaterial(WheelComp);
}

namespace
{
	/**
	 * Keeps one of the player's loops going at this volume and pitch, or lets it fade out.
	 * With a Ramp the loop comes up over 0.4 s, counted here frame by frame. The engine's own fade-in runs on
	 * the audio update's time, so one long frame can finish a short fade before any of it is heard.
	 */
	void DriveVDSLoop(UAudioComponent* Comp, bool bOn, float Volume, float Pitch, float* Ramp = nullptr, float RealSeconds = 0.0f)
	{
		if (!Comp || !Comp->Sound) return;
		const bool bFadingOut = Comp->GetPlayState() == EAudioComponentPlayState::FadingOut;
		if (bOn)
		{
			const bool bStarting = !Comp->IsPlaying() || bFadingOut;
			if (Ramp)
			{
				// A long frame counts as a short one.
				*Ramp = bStarting ? 0.0f : FMath::Min(1.0f, *Ramp + FMath::Min(RealSeconds, 1.0f / 30.0f) / 0.4f);
				Volume *= *Ramp;
			}
			// A silent loop keeps running, so that it is in step when it comes back.
			Comp->SetVolumeMultiplier(FMath::Max(Volume * VDSEffectsVolume(), 0.001f));
			Comp->SetPitchMultiplier(Pitch);
			if (bStarting)
			{
				if (Ramp)
				{
					Comp->Play();
				}
				else
				{
					Comp->FadeIn(0.1f);
				}
			}
		}
		else if (Comp->IsPlaying() && !bFadingOut)
		{
			Comp->FadeOut(0.15f, 0.0f);
		}
	}
}

void AVDSDestructibleVehicle::InitPlayerAudioComponents()
{
	if (bAIControlled || bAudioInitialised)
	{
		return;
	}
	UVDSCrashFXSubsystem* FX = GetWorld() ? GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
	if (!FX)
	{
		return;
	}
	bAudioInitialised = true;
	FX->PreloadAssets();

	// Made here and not in the constructor, so that only the player's car carries them. Once made, they are kept.
	for (TObjectPtr<UAudioComponent>* Slot : { &EngineAudioComp, &ScreechAudioComp, &ScrapeAudioComp, &FireAudioComp,
		&EngineIdleAudioComp, &EngineHighAudioComp, &RoadAudioComp, &WindAudioComp })
	{
		if (!*Slot)
		{
			UAudioComponent* Comp = NewObject<UAudioComponent>(this);
			Comp->bAutoActivate = false;
			Comp->bAutoDestroy = false;
			Comp->SetupAttachment(ChassisBox);
			Comp->RegisterComponent();
			*Slot = Comp;
		}
	}
	WindAudioComp->bAllowSpatialization = false;

	const bool bHeavy = VehicleCategory == EVDSVehicleCategory::Bus || VehicleCategory == EVDSVehicleCategory::Lorry;
	const bool bTruck = bHeavy && FX->GetSound(EVDSSound::TruckIdle) && FX->GetSound(EVDSSound::TruckHigh);
	// Without the whole set of engine loops, the one old loop is pitched by road speed as before.
	bEngineLayered = bTruck
		|| (FX->GetSound(EVDSSound::EngineIdle) && FX->GetSound(EVDSSound::EngineLow) && FX->GetSound(EVDSSound::EngineHigh));
	bHeavyEngine = bTruck;
	// The revs at which the loops were recorded. A lorry has two loops, not three.
	EngineSound = bTruck ? VDS::EngineModel(600.0f, 1900.0f, 1900.0f) : VDS::EngineModel(900.0f, 2600.0f, 5000.0f);

	auto BindLoop = [FX](UAudioComponent* Comp, USoundBase* Sound)
	{
		if (!Comp) return;
		Comp->Stop();
		Comp->SetSound(Sound);
		Comp->AttenuationSettings = FX->GetLoopAttenuation();
	};
	USoundBase* Idle = nullptr;
	USoundBase* Low = FX->GetEngineLoopSound();
	USoundBase* High = nullptr;
	if (bTruck)
	{
		Idle = FX->GetSound(EVDSSound::TruckIdle);
		Low = FX->GetSound(EVDSSound::TruckHigh);
	}
	else if (bEngineLayered)
	{
		Idle = FX->GetSound(EVDSSound::EngineIdle);
		High = FX->GetSound(EVDSSound::EngineHigh);
	}
	BindLoop(EngineIdleAudioComp, Idle);
	BindLoop(EngineAudioComp,     Low);
	BindLoop(EngineHighAudioComp, High);
	BindLoop(ScreechAudioComp,    FX->GetTyreScreechSound());
	BindLoop(ScrapeAudioComp,     FX->GetMetalScrapeSound());
	BindLoop(FireAudioComp,       FX->GetFireLoopSound());
	BindLoop(RoadAudioComp,       FX->GetSound(EVDSSound::RoadNoise));
	// The wind is all round the listener, so it has no attenuation and no direction.
	if (WindAudioComp)
	{
		WindAudioComp->Stop();
		WindAudioComp->SetSound(FX->GetSound(EVDSSound::WindLoop));
	}
}

void AVDSDestructibleVehicle::UpdateAudioLoops(float DeltaSeconds, float SpeedKmh, float MaxSlipRatio, bool bScraping)
{
	if (bStagingFrozen)
	{
		UpdateCameraEffects(DeltaSeconds); // Tick skips it while frozen, and a shake must still die away
	}

	const bool bLive = !bStagingFrozen;
	const bool bScreeching = bLive && MaxSlipRatio > 0.35f && SpeedKmh > 14.0f;
	const float ScreechVolume = FMath::Clamp((MaxSlipRatio - 0.35f) * 0.9f, 0.0f, 0.65f);
	const float ScreechPitch = FMath::Lerp(0.92f, 1.15f, FMath::Clamp(SpeedKmh / 140.0f, 0.0f, 1.0f));
	// A bouncing rim touches off and on: hold the loop through the gaps, or it keeps starting again.
	ScrapeHold = !bLive ? 0.0f : bScraping ? 0.2f : FMath::Max(ScrapeHold - DeltaSeconds, 0.0f);
	const bool bGrinding = ScrapeHold > 0.0f && SpeedKmh > 10.0f;
	const float ScrapeVolume = FMath::Clamp(SpeedKmh / 90.0f, 0.2f, 0.72f);
	const float ScrapePitch = FMath::Lerp(0.88f, 1.18f, FMath::Clamp(SpeedKmh / 120.0f, 0.0f, 1.0f));
	const bool bBurning = bLive && bEngineOnFire;
	UpdateAftermathSounds(DeltaSeconds, SpeedKmh);

	if (bAIControlled)
	{
		for (UAudioComponent* Comp : { EngineIdleAudioComp.Get(), EngineAudioComp.Get(), EngineHighAudioComp.Get(), RoadAudioComp.Get(),
			WindAudioComp.Get(), ScreechAudioComp.Get(), ScrapeAudioComp.Get(), FireAudioComp.Get() })
		{
			if (Comp && Comp->IsPlaying()) Comp->Stop();
		}

		// Traffic has no components of its own: the FX actor lends its voices to the loudest.
		UVDSCrashFXSubsystem* FX = GetWorld() ? GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
		if (!FX || !bLive)
		{
			return;
		}
		const FVector Where = GetActorLocation();
		if (bScreeching) FX->ReportLoop(this, EVDSSound::TyreScreech, Where, ScreechVolume, ScreechPitch);
		if (bGrinding) FX->ReportLoop(this, EVDSSound::MetalScrape, Where, ScrapeVolume, ScrapePitch);
		if (bBurning) FX->ReportLoop(this, EVDSSound::FireLoop, Where, 0.62f, 1.0f);
		if (EngineHealth > 0.12f && !bYieldedToPhysics && SpeedKmh > 3.0f)
		{
			const bool bHeavy = VehicleCategory == EVDSVehicleCategory::Bus || VehicleCategory == EVDSVehicleCategory::Lorry;
			const EVDSSound Engine = (bHeavy && FX->GetSound(EVDSSound::TruckHigh)) ? EVDSSound::TruckHigh : EVDSSound::EngineLow;
			FX->ReportLoop(this, Engine, Where, 0.22f, FMath::Lerp(0.7f, 1.5f, FMath::Clamp(SpeedKmh / 120.0f, 0.0f, 1.0f)));
		}
		// Tyre noise of a car passing near the camera.
		const float RoadVolume = VDS::TrafficRoadVolume(SpeedKmh);
		if (RoadVolume > 0.0f && !bYieldedToPhysics && FX->DistanceToListener(Where) < 4000.0f)
		{
			FX->ReportLoop(this, EVDSSound::RoadNoise, Where, RoadVolume, FMath::Lerp(0.85f, 1.2f, FMath::Clamp(SpeedKmh / 150.0f, 0.0f, 1.0f)));
		}
		return;
	}

	InitPlayerAudioComponents();

	DriveVDSLoop(FireAudioComp, bBurning, 0.62f, 1.0f);
	DriveVDSLoop(ScreechAudioComp, bScreeching, ScreechVolume, ScreechPitch);
	DriveVDSLoop(ScrapeAudioComp, bGrinding, ScrapeVolume, ScrapePitch);
	const float SpeedNorm = FMath::Clamp(SpeedKmh / 150.0f, 0.0f, 1.0f);
	// The engine and road step back so that a heavy crash stands out.
	// Counted in real time, which slow motion does not stretch. Paused, DeltaSeconds does not advance.
	const AWorldSettings* Settings = GetWorld() ? GetWorld()->GetWorldSettings() : nullptr;
	const float Dilation = Settings ? Settings->GetEffectiveTimeDilation() : 1.0f;
	LoopDipAge = FMath::Min(LoopDipAge + DeltaSeconds / FMath::Max(Dilation, 0.01f), 100.0f);
	// The music subsystem hushes them just before an impact.
	const UVDSMusicSubsystem* Music = GetWorld() ? GetWorld()->GetSubsystem<UVDSMusicSubsystem>() : nullptr;
	const float Dip = VDS::CrashDipGain(LoopDipAge) * (Music ? Music->GetLoopGain() : 1.0f);
	const float RealSeconds = DeltaSeconds / FMath::Max(Dilation, 0.01f);
	DriveVDSLoop(RoadAudioComp, bLive && SpeedKmh > 8.0f, 0.5f * SpeedNorm * Dip, FMath::Lerp(0.85f, 1.2f, SpeedNorm),
		&LoopRamps[3], RealSeconds);

	// 0.5 is the engine loops' peak volume, below.
	// Not from the free camera, which leaves the car, nor from any other view of it.
	const AController* Driver = GetController();
	const bool bRiding = Driver && Driver->IsPlayerController() && Driver->GetViewTarget() == this;
	DriveVDSLoop(WindAudioComp, bLive && bRiding && SpeedKmh > 60.0f, VDS::WindVolume(SpeedKmh, 0.5f) * Dip, VDS::WindPitch(SpeedKmh),
		&LoopRamps[4], RealSeconds);

	const bool bEngineRunning = bLive && EngineHealth > 0.12f;
	const float Throttle = FMath::Min(FMath::Abs(ThrottleInput), 1.0f);
	if (bEngineLayered)
	{
		EngineSound.Update(DeltaSeconds, SpeedKmh, Throttle, bBoost, bHeavyEngine);
		const float Master = FMath::Lerp(0.28f, 0.5f, Throttle);
		UAudioComponent* const Loops[3] = { EngineIdleAudioComp.Get(), EngineAudioComp.Get(), EngineHighAudioComp.Get() };
		for (int32 i = 0; i < 3; ++i)
		{
			const VDS::EngineLayer Layer = EngineSound.Layer(i);
			DriveVDSLoop(Loops[i], bEngineRunning, Layer.Gain * Master * Dip, Layer.Pitch, &LoopRamps[i], RealSeconds);
		}
	}
	else
	{
		const float Pitch = FMath::Lerp(0.72f, bBoost ? 2.25f : 1.90f, SpeedNorm) + (Throttle * 0.18f);
		const float Volume = FMath::Lerp(0.18f, 0.42f, FMath::Max(SpeedNorm, Throttle * 0.7f));
		DriveVDSLoop(EngineAudioComp, bEngineRunning, Volume * Dip, Pitch, &LoopRamps[1], RealSeconds);
	}
}

void AVDSDestructibleVehicle::ResetAftermathSounds()
{
	SteamAge = -1.0f;
	StuckHorn = VDS::HornBlast();
	HornAge = 0.0f;
	CoolingTicks.Reset();
	TickShotLeft = 0.0f;
}

void AVDSDestructibleVehicle::UpdateAftermathSounds(float DeltaSeconds, float SpeedKmh)
{
	if (bStagingFrozen)
	{
		ResetAftermathSounds();
		return;
	}
	UWorld* World = GetWorld();
	UVDSCrashFXSubsystem* FX = World ? World->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
	if (!FX || !ChassisBox)
	{
		return;
	}
	const FVector Where = GetActorLocation();

	// The pale steam of UpdateMechanicalAndFX, which the soft SUV gives off too. The dark smoke does not hiss.
	const bool bPaleSteam = EngineHealth < 0.65f && EngineHealth >= 0.35f;
	if (bPaleSteam && SteamAge < 0.0f)
	{
		SteamAge = 0.0f;
	}
	if (SteamAge >= 0.0f)
	{
		const float Hiss = VDS::SteamHissVolume(SteamAge);
		SteamAge += DeltaSeconds;
		if (bPaleSteam && Hiss > 0.0f)
		{
			const FVector Nose = ChassisBox->GetComponentTransform().TransformPosition(
				FVector(RestChassisHalfCm.X * 0.72f, 0.0f, RestChassisHalfCm.Z * 0.45f));
			FX->ReportLoop(this, EVDSSound::SteamHiss, Nose, Hiss, 1.0f, bAIControlled);
		}
	}

	// Cooling metal: the player's car and the two nearest others.
	if (CoolingTicks.IsArmed())
	{
		const bool bHeard = !bAIControlled || (SpeedKmh < 5.0f && FX->ClaimMetalTicks(this, Where));
		float TickVolume = 0.0f;
		if (CoolingTicks.Update(World->GetTimeSeconds(), SpeedKmh, FMath::FRand(), TickVolume) && bHeard)
		{
			++TickShot;
			TickShotLeft = 0.3f; // longer than any of the ticks
			TickShotVolume = TickVolume;
			TickShotPitch = FMath::FRandRange(0.92f, 1.08f);
		}
	}
	if (TickShotLeft > 0.0f)
	{
		TickShotLeft -= DeltaSeconds;
		FX->ReportLoop(this, EVDSSound::HotMetal, Where, TickShotVolume, TickShotPitch, bAIControlled, TickShot);
	}

	if (StuckHorn.Seconds > 0.0f)
	{
		HornAge += DeltaSeconds;
		if (HornAge < StuckHorn.Seconds)
		{
			FX->ReportLoop(this, EVDSSound::HornStuck, Where, 0.35f,
				VDS::HornPitch(HornAge, StuckHorn.Seconds, StuckHorn.SagSemitones), bAIControlled);
		}
		else
		{
			StuckHorn = VDS::HornBlast();
		}
	}
}

void AVDSDestructibleVehicle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bAIControlled)
	{
		SettleBody();
	}
	if (bStagingFrozen)
	{
		UpdateAudioLoops(DeltaSeconds, 0.0f, 0.0f, false);
		return;
	}

	if (SoftBody)
	{
		SoftBody->PreDrive(DeltaSeconds);
	}
	UpdateDriverCrash(DeltaSeconds);

	if (bAIControlled)
	{
		UpdateAICruise();
		PrepareForCrash();
	}
	HangLoosenedParts();
	ReleaseLooseParts();
	SwingHungParts(DeltaSeconds);
	UpdateSuspensionAndDrive(DeltaSeconds);
	if (SoftBody)
	{
		SoftBody->PostDrive();
	}
	UpdateMechanicalAndFX(DeltaSeconds);
	UpdateCameraEffects(DeltaSeconds);
	UpdateAudioLoops(DeltaSeconds, GetSpeedKmh(), CurrentMaxSlip, bCurrentlyScraping);
}

void AVDSDestructibleVehicle::SetStagingFrozen(bool bFrozen)
{
	bStagingFrozen = bFrozen;
	if (!ChassisBox) return;

	if (bFrozen)
	{
		ChassisBox->SetPhysicsLinearVelocity(FVector::ZeroVector);
		ChassisBox->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		ChassisBox->SetSimulatePhysics(false);
		ThrottleInput = 0.0f;
		SteerInput = 0.0f;
		bHandbrake = false;
		bBoost = false;
	}
	else
	{
		ChassisBox->SetSimulatePhysics(true);
		ChassisBox->WakeAllRigidBodies();
	}
	if (SoftBody)
	{
		SoftBody->SetFrozen(bFrozen);
	}
}

void AVDSDestructibleVehicle::SetDesiredHeading(float InYawDeg, const FVector& InLaneOrigin)
{
	DesiredHeadingYawDeg = InYawDeg;
	LaneOriginWorld = InLaneOrigin;
}

void AVDSDestructibleVehicle::SetHeadlightsEnabled(bool bEnabled, float Intensity)
{
	bLightsGloballyWanted = bEnabled;
	DesiredHeadlightIntensity = Intensity;
	if (LeftHeadlight)
	{
		LeftHeadlight->SetIntensity(HeadlightHealth[0] <= 0.15f ? 0.0f : Intensity);
		LeftHeadlight->SetVisibility(bEnabled && HeadlightHealth[0] > 0.15f);
	}
	if (RightHeadlight)
	{
		RightHeadlight->SetIntensity(HeadlightHealth[1] <= 0.15f ? 0.0f : Intensity);
		RightHeadlight->SetVisibility(bEnabled && HeadlightHealth[1] > 0.15f);
	}
}

void AVDSDestructibleVehicle::UpdateAICruise()
{
	if (bYieldedToPhysics || TargetCruiseSpeedMps <= 0.1f)
	{
		ThrottleInput = 0.0f;
		SteerInput = 0.0f;
		bHandbrake = (TargetCruiseSpeedMps <= 0.1f && !bYieldedToPhysics);
		bBoost = false;
		return;
	}

	const float ForwardSpeedMps = FVector::DotProduct(ChassisBox->GetPhysicsLinearVelocity(), GetActorForwardVector()) * 0.01f;
	const float SpeedError = TargetCruiseSpeedMps - ForwardSpeedMps;
	// Buses and lorries have weaker engines (820 against 1480), so every throttle band is scaled to match cars, up to full throttle.
	const bool bHeavy = VehicleCategory == EVDSVehicleCategory::Bus || VehicleCategory == EVDSVehicleCategory::Lorry;
	const float Power = bHeavy ? 1480.0f / 820.0f : 1.0f;
	ThrottleInput = (SpeedError > 0.4f) ? FMath::Clamp(SpeedError * 0.16f * Power, 0.0f, 1.0f) : ((SpeedError < -1.5f) ? -0.4f * Power : 0.22f * Power);

	const FRotator TargetRot(0.0f, DesiredHeadingYawDeg, 0.0f);
	const FVector TargetRight = TargetRot.RotateVector(FVector::RightVector);
	const float LateralErrCm = static_cast<float>(FVector::DotProduct(LaneOriginWorld - GetActorLocation(), TargetRight));
	const float YawErrDeg = FMath::FindDeltaAngleDegrees(static_cast<float>(GetActorRotation().Yaw), DesiredHeadingYawDeg);
	SteerInput = FMath::Clamp(LateralErrCm * 0.002f + YawErrDeg * 0.025f, -0.6f, 0.6f);
	bHandbrake = false;
	bBoost = false;
}

void AVDSDestructibleVehicle::UpdateSuspensionAndDrive(float DeltaSeconds)
{
	RimContactMask = 0; // before any return: a car at rest drags nothing
	UWorld* World = GetWorld();
	if (!World || !ChassisBox->IsSimulatingPhysics())
	{
		return;
	}

	// Suspension forces keep a car awake for ever, so let wrecks that have stopped go to sleep. Chaos only sleeps a whole
	// group of touching cars, so all resting cars try on the same frame, once a second.
	if (bAIControlled && (bYieldedToPhysics || TargetCruiseSpeedMps <= 0.1f))
	{
		if (!ChassisBox->IsAnyRigidBodyAwake())
		{
			CurrentMaxSlip = 0.0f;
			bCurrentlyScraping = false;
			return;
		}
		const bool bStill = ChassisBox->GetPhysicsLinearVelocity().SizeSquared() < 25.0f
			&& ChassisBox->GetPhysicsAngularVelocityInDegrees().SizeSquared() < 4.0f;
		RestTimer = bStill ? RestTimer + DeltaSeconds : FMath::Min(RestTimer, 0.0f);
		const double Now = World->GetTimeSeconds();
		if (RestTimer > 1.0f && FMath::FloorToInt32(Now) != FMath::FloorToInt32(Now - DeltaSeconds))
		{
			RestTimer = -2.0f; // if a moving neighbour wakes this car, wait before trying again
			CurrentMaxSlip = 0.0f;
			bCurrentlyScraping = false;
			ChassisBox->PutAllRigidBodiesToSleep();
			return;
		}
	}

	const FTransform T = ChassisBox->GetComponentTransform();
	const FVector Up = T.GetUnitAxis(EAxis::Z);
	const FVector Fwd = T.GetUnitAxis(EAxis::X);
	const FVector Right = T.GetUnitAxis(EAxis::Y);

	const float Mass = ChassisMassKg;
	// Per unit of the mass that one wheel carries. Damping is just above critical (2 * sqrt(88) = 18.8), so a car settles in one movement.
	constexpr float SpringK = 88.0f;
	constexpr float DamperC = 20.0f;
	constexpr float Gravity = 980.0f;
	// The force is held for the whole frame, so solve for the speed at the end of it. An explicit damper overshoots
	// at low frame rates and pumps the car up and down.
	const float SuspDt = FMath::Clamp(DeltaSeconds, 0.001f, 0.1f);
	const float SuspDenominator = 1.0f + SuspDt * DamperC + SuspDt * SuspDt * SpringK;
	const float MaxTraceLen = SuspensionRestLengthCm + WheelRadiusCm;
	const float DriveAccelBase = (VehicleCategory == EVDSVehicleCategory::Bus || VehicleCategory == EVDSVehicleCategory::Lorry) ? 820.0f : 1480.0f;
	float EffectiveAccel = bBoost ? DriveAccelBase * 2.15f : DriveAccelBase;
	if (EngineHealth <= 0.12f)
	{
		EffectiveAccel = 0.0f; // Engine stalled from severe front crush.
	}
	else if (EngineHealth < 0.35f)
	{
		const float Sputter = 0.45f + 0.55f * FMath::Abs(FMath::Sin(GetWorld()->GetTimeSeconds() * 14.0f));
		EffectiveAccel *= Sputter * 0.55f;
	}
	const float BaseLateralGrip = (bHandbrake ? 2.1f : 8.2f) * FMath::Clamp(RoadFrictionMultiplier, 0.25f, 1.25f);
	const float EffectiveSteer = FMath::Clamp(SteerInput + SteeringBias, -1.0f, 1.0f);

	const bool bWreck = bAIControlled && bYieldedToPhysics;

	// Traffic keeps the simple tyres: its lane keeping is tuned to them.
	const bool bNewHandling = !bAIControlled && CVarVDSHandling.GetValueOnGameThread() != 0;
	if (!bNewHandling) WheelSteerDeg = EffectiveSteer * 26.0f;
	VDS::CarWheel Tyres[4];

	int32 GroundedWheels = 0;
	const float ForwardSpeedCm = FVector::DotProduct(ChassisBox->GetPhysicsLinearVelocity(), Fwd);
	const float SpeedKmh = ChassisBox->GetPhysicsLinearVelocity().Size() * 0.036f;
	WheelSpinDegrees += (ForwardSpeedCm * DeltaSeconds / FMath::Max(WheelRadiusCm, 10.0f)) * (180.0f / PI);
	WheelWobblePhase += FMath::Abs(ForwardSpeedCm) * DeltaSeconds * 0.025f;

	CurrentMaxSlip = 0.0f;
	bCurrentlyScraping = false;
	UVDSCrashFXSubsystem* FX = World->GetSubsystem<UVDSCrashFXSubsystem>();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VDSSuspension), false, this);
	Params.bFindInitialOverlaps = false; // a wheel pushed inside another car must not be fired upwards
	float SmokingSlip = 0.0f; // of the traffic wheel sliding most, if any slides enough to smoke
	FVector SmokingPoint = FVector::ZeroVector;

	for (int32 i = 0; i < 4; ++i)
	{
		Tyres[i].bFront = i < 2;
		Tyres[i].bGrounded = false;
		if (!bWheelAttached[i])
		{
			bHadLastSkid[i] = false;
			continue;
		}

		const float EffectiveWheelR = bTyreBlown[i] ? (WheelRadiusCm * 0.82f) : WheelRadiusCm; // flat, with the rubber still on the rim
		const float CornerRestLen = SuspensionRestLengthCm * (1.0f - WheelDamage[i] * 0.35f);
		const FVector AnchorWorld = T.TransformPosition(WheelLocalOffsets[i]);
		const FVector TraceEnd = AnchorWorld - Up * (CornerRestLen + EffectiveWheelR);

		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, AnchorWorld, TraceEnd, ECC_Visibility, Params)
			&& FVector::DotProduct(Up, Hit.ImpactNormal) > 0.35) // the side of another car is not ground
		{
			++GroundedWheels;
			const float CurrentLen = Hit.Distance - EffectiveWheelR;
			const float Compression = FMath::Clamp(CornerRestLen - CurrentLen, 0.0f, CornerRestLen);

			const FVector PointVel = ChassisBox->GetPhysicsLinearVelocityAtPoint(AnchorWorld);
			// Damp movement relative to the surface. Damping against Up alone held the nose down on slopes and drove it into ramps.
			const float VelAlongUp = FVector::DotProduct(PointVel, Hit.ImpactNormal) / FVector::DotProduct(Up, Hit.ImpactNormal);
			const float NextVel = (VelAlongUp + SuspDt * (Compression * SpringK - Gravity)) / SuspDenominator;
			const float SpringForce = Mass * 0.25f * FMath::Max(0.0f, (NextVel - VelAlongUp) / SuspDt + Gravity);
			// A wreck leans on its crushed corners. Pushing along its own Up would then drive it along the road, so push along the road's.
			// Steeper than 20 degrees, the wheel is on something other than road, or the wreck is on its way over: leave those alone.
			const double Level = FVector::DotProduct(Up, Hit.ImpactNormal);
			const FVector Push = (bWreck && Level > 0.94) ? FVector(Hit.ImpactNormal * Level) : Up;
			ChassisBox->AddForceAtLocation(Push * SpringForce, AnchorWorld);

			// Hydroplaning on spreading oil/coolant puddles + blown-tyre bare-rim grip loss.
			const bool bOnPuddle = FX && FX->IsPointOnFluidPuddle(Hit.ImpactPoint);
			const float SurfaceGripScale = (bOnPuddle ? 0.40f : 1.0f) * (bTyreBlown[i] ? 0.45f : 1.0f);
			if (bTyreBlown[i] && SpeedKmh > 10.0f)
			{
				// The rim is on the ground: UpdateScrapeSparks throws its sparks.
				bCurrentlyScraping = true;
				RimContactMask |= static_cast<uint8>(1 << i);
				RimContacts[i] = Hit.ImpactPoint;
			}

			// Pacejka-style lateral slip curve: peaks cleanly then breaks away into slide + skid marks.
			const float LatVel = FVector::DotProduct(PointVel, Right);
			const float AbsLat = FMath::Abs(LatVel);
			// The new tyres' slip is last frame's: 5 degrees, a hard corner, is where they begin to squeal.
			const float SideSlip = bNewHandling ? FMath::Abs(TyreSlipDeg[i]) * 0.07f : AbsLat / 420.0f;
			const float SlipRatio = FMath::Clamp(SideSlip + (bHandbrake && i >= 2 ? 0.85f : 0.0f) + (bWheelLocked[i] ? 0.9f : 0.0f) + (bOnPuddle ? 0.45f : 0.0f), 0.0f, 1.5f);
			CurrentMaxSlip = FMath::Max(CurrentMaxSlip, SlipRatio);
			const float GripFalloff = (SlipRatio > 0.55f) ? FMath::Lerp(1.0f, 0.52f, FMath::Clamp((SlipRatio - 0.55f) / 0.85f, 0.0f, 1.0f)) : 1.0f;
			if (bNewHandling)
			{
				Tyres[i].bGrounded = true;
				Tyres[i].bJammed = bWheelLocked[i];
				Tyres[i].LoadShare = SpringForce / (Mass * Gravity);
				Tyres[i].SurfaceScale = SurfaceGripScale;
			}
			const float LatForce = bNewHandling ? 0.0f : -LatVel * (Mass * 0.25f) * BaseLateralGrip * GripFalloff * SurfaceGripScale;
			ChassisBox->AddForceAtLocation(Right * LatForce, AnchorWorld);

			// Drive/brake force along forward axis.
			if (bNewHandling)
			{
				// DriveOnTyres, below, once every wheel's load is known.
			}
			else if (bWheelLocked[i])
			{
				const float LockDrag = -ForwardSpeedCm * (Mass * 0.25f) * 2.8f;
				ChassisBox->AddForceAtLocation(Fwd * LockDrag, AnchorWorld);
			}
			else if (FMath::Abs(ThrottleInput) > 0.02f && EffectiveAccel > 0.0f)
			{
				const float DriveForce = ThrottleInput * EffectiveAccel * (Mass * 0.25f) * FMath::Clamp(RoadFrictionMultiplier, 0.35f, 1.2f) * SurfaceGripScale;
				ChassisBox->AddForceAtLocation(Fwd * DriveForce, AnchorWorld);
			}
			else if (bHandbrake)
			{
				const float BrakeForce = -ForwardSpeedCm * (Mass * 0.25f) * 3.5f;
				ChassisBox->AddForceAtLocation(Fwd * BrakeForce, AnchorWorld);
			}
			else if (bWreck)
			{
				// Nobody drives a wreck: it rolls to a stop like a real car, sooner on bent wheels, and then stays put.
				const float Grip = FMath::Abs(ForwardSpeedCm) < 50.0f ? 0.3f : 0.015f + 0.05f * WheelDamage[i];
				// Physics answers a step or more late, so stopping it within one short frame would rock the car for ever.
				const float Slowing = FMath::Clamp(-0.5f * ForwardSpeedCm / FMath::Max(SuspDt, 1.0f / 30.0f), -Grip * Gravity, Grip * Gravity);
				ChassisBox->AddForceAtLocation(Fwd * (Slowing * Mass * 0.25f), AnchorWorld);
			}

			// Emit dark asphalt skid marks + tyre smoke on high slip or locked wheels.
			if (FX && SlipRatio > 0.50f && SpeedKmh > 16.0f)
			{
				// Nothing is painted on a car or loose part, which would move away from under the mark.
				const bool bOnBody = Hit.GetComponent() && Hit.GetComponent()->IsSimulatingPhysics();
				if (bHadLastSkid[i] && !bOnBody)
				{
					FX->AddSkidSegment(LastSkidPos[i], Hit.ImpactPoint, WheelWidthCm * 1.05f, FMath::Clamp(SlipRatio * 0.72f, 0.25f, 0.88f));
				}
				// Wait until the wheel has gone far enough to draw, or a slow slide would never leave a mark.
				if (!bHadLastSkid[i] || FVector::DistSquared(LastSkidPos[i], Hit.ImpactPoint) >= 64.0)
				{
					LastSkidPos[i] = Hit.ImpactPoint;
				}
				bHadLastSkid[i] = !bOnBody;
				if (bAIControlled && SlipRatio > SmokingSlip)
				{
					SmokingSlip = SlipRatio;
					SmokingPoint = Hit.ImpactPoint;
				}
				if (!bAIControlled && TyreSmokeAccum >= 0.06f)
				{
					FX->SpawnSmokePuff(Hit.ImpactPoint + FVector(0.0f, 0.0f, 14.0f), FVector(0.0f, 0.0f, 65.0f), FLinearColor(0.84f, 0.84f, 0.86f, 0.42f), 26.0f, 115.0f, 0.95f);
				}
			}
			else
			{
				bHadLastSkid[i] = false;
			}

			if (WheelMeshes[i])
			{
				const float SteerYaw = ((i < 2) ? WheelSteerDeg : 0.0f) + WheelToeDeg[i];
				const float WobbleDeg = (WheelDamage[i] > 0.05f) ? FMath::Sin(WheelWobblePhase + i * 1.7f) * (WheelDamage[i] * 14.0f) : 0.0f;
				const float SpinOut = bWheelLocked[i] ? 0.0f : -WheelSpinDegrees;
				WheelMeshes[i]->SetRelativeLocationAndRotation(
					WheelLocalOffsets[i] - FVector(0.0f, 0.0f, FMath::Max(0.0f, Hit.Distance - WheelRadiusCm)),
					FRotator(SpinOut, SteerYaw + WobbleDeg, WheelCamberDeg[i]));
			}
		}
		else
		{
			bHadLastSkid[i] = false;
			if (WheelMeshes[i])
			{
				const float SteerYaw = ((i < 2) ? WheelSteerDeg : 0.0f) + WheelToeDeg[i];
				WheelMeshes[i]->SetRelativeLocationAndRotation(
					WheelLocalOffsets[i] - FVector(0.0f, 0.0f, CornerRestLen),
					FRotator(bWheelLocked[i] ? 0.0f : -WheelSpinDegrees, SteerYaw, WheelCamberDeg[i]));
			}
		}
	}

	if (TyreSmokeAccum >= 0.06f)
	{
		TyreSmokeAccum = 0.0f;
	}
	TyreSmokeAccum += DeltaSeconds;

	// Traffic near the camera smokes too, from one wheel and less often than the player's car.
	if (FX && SmokingSlip > 0.0f)
	{
		TrafficSmokeLeft -= DeltaSeconds;
		if (TrafficSmokeLeft <= 0.0f)
		{
			TrafficSmokeLeft = 0.12f;
			if (FX->DistanceToListener(SmokingPoint) <= 6000.0f)
			{
				FX->SpawnTrafficSmoke(SmokingPoint + FVector(0.0f, 0.0f, 14.0f));
			}
		}
	}

	if (GroundedWheels > 0 && bBoost && ThrottleInput > 0.2f && EngineHealth > 0.12f)
	{
		// Nitro Ram Overdrive helps hero SUVs/Lorries reach 150-190 km/h for massive pileups.
		ChassisBox->AddForce(Fwd * (Mass * 420.0f));
	}

	if (bNewHandling)
	{
		DriveOnTyres(Tyres, EffectiveAccel, DeltaSeconds);
	}
	else if (GroundedWheels > 0 && FMath::Abs(EffectiveSteer) > 0.01f && FMath::Abs(ForwardSpeedCm) > 40.0f)
	{
		const float DirSign = (ForwardSpeedCm >= 0.0f) ? 1.0f : -1.0f;
		const float SpeedScale = FMath::Clamp(FMath::Abs(ForwardSpeedCm) / 900.0f, 0.25f, 1.0f);
		const float TurnStrength = (VehicleCategory == EVDSVehicleCategory::Bus || VehicleCategory == EVDSVehicleCategory::Lorry) ? 1.7f : 2.9f;
		ChassisBox->AddTorqueInRadians(Up * (EffectiveSteer * DirSign * SpeedScale * TurnStrength * Mass * 180000.0f));
	}
}

void AVDSDestructibleVehicle::DriveOnTyres(VDS::CarWheel (&Tyres)[4], float DriveAccelCm, float DeltaSeconds)
{
	const FTransform T = ChassisBox->GetComponentTransform();
	const FVector Up = T.GetUnitAxis(EAxis::Z);
	const FVector Fwd = T.GetUnitAxis(EAxis::X);
	const FVector Right = T.GetUnitAxis(EAxis::Y);
	const FVector Centre = T.InverseTransformPositionNoScale(ChassisBox->GetCenterOfMass());

	VDS::CarHandlingSpec Spec;
	Spec.MassKg = ChassisMassKg;
	Spec.GripG = GetHandlingGripG();
	Spec.WheelBaseCm = GetWheelBaseCm();
	Spec.DriveAccelCm = DriveAccelCm;
	Spec.RoadFriction = RoadFrictionMultiplier;
	// The soft-body SUV sets its own inertia and changes it as it dents, so read what the body has now.
	if (const FBodyInstance* Body = ChassisBox->GetBodyInstance())
	{
		const FVector Axis = Body->GetMassSpaceToWorldSpace().InverseTransformVectorNoScale(Up);
		const float YawInertia = static_cast<float>(FVector::DotProduct(Axis * Axis, Body->GetBodyInertiaTensor()));
		if (YawInertia > 1.0f) Spec.YawInertia = YawInertia;
	}

	for (int32 i = 0; i < 4; ++i)
	{
		Tyres[i].X = static_cast<float>(WheelLocalOffsets[i].X - Centre.X);
		Tyres[i].Y = static_cast<float>(WheelLocalOffsets[i].Y - Centre.Y);
	}

	const FVector Velocity = ChassisBox->GetPhysicsLinearVelocity();
	VDS::CarMotion Motion;
	Motion.Forward = static_cast<float>(FVector::DotProduct(Velocity, Fwd));
	Motion.Right = static_cast<float>(FVector::DotProduct(Velocity, Right));
	Motion.YawRate = static_cast<float>(FVector::DotProduct(ChassisBox->GetPhysicsAngularVelocityInRadians(), Up));

	VDS::CarControls Controls;
	Controls.Throttle = ThrottleInput;
	Controls.Steer = SteerInput;
	Controls.SteerBias = SteeringBias;
	Controls.bHandbrake = bHandbrake;

	const VDS::CarForces Forces = VDS::StepCarHandling(Spec, Tyres, Motion, Controls, Handling, DeltaSeconds);
	for (int32 i = 0; i < 4; ++i)
	{
		TyreSlipDeg[i] = FMath::RadiansToDegrees(Forces.SlipRad[i]);
		if (!Tyres[i].bGrounded) continue;
		// A little below the centre of mass, so the car leans out of a corner gently and cannot be tripped over by its own tyres.
		const FVector Point(WheelLocalOffsets[i].X, WheelLocalOffsets[i].Y, Centre.Z - 10.0);
		ChassisBox->AddForceAtLocation(Fwd * Forces.Forward[i] + Right * Forces.Right[i], T.TransformPositionNoScale(Point));
	}
	ChassisBox->AddTorqueInRadians(Up * Forces.YawTorque);
	WheelSteerDeg = FMath::RadiansToDegrees(Handling.SteerRad);
}

float AVDSDestructibleVehicle::GetHandlingGripG() const
{
	return VDS::CarGripG(static_cast<int32>(VehicleCategory));
}

float AVDSDestructibleVehicle::GetWheelBaseCm() const
{
	return FMath::Max(100.0f, static_cast<float>(WheelLocalOffsets[0].X - WheelLocalOffsets[2].X));
}

void AVDSDestructibleVehicle::UpdateMechanicalAndFX(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || !ChassisBox) return;

	const FTransform T = ChassisBox->GetComponentTransform();
	const FVector Fwd = T.GetUnitAxis(EAxis::X);
	const float ForwardSpeedCm = FVector::DotProduct(ChassisBox->GetPhysicsLinearVelocity(), Fwd);
	const float DecelCmS = (LastForwardSpeedCm - ForwardSpeedCm) / FMath::Max(DeltaSeconds, 0.005f);
	LastForwardSpeedCm = ForwardSpeedCm;
	const float SpeedMps = ChassisBox->GetPhysicsLinearVelocity().Size() * 0.01f;

	// Hinged flopping bonnet physics driven by stress, speed wind lift & impact deceleration.
	if (!bUsingImportedStaticMesh && BonnetMesh && bBonnetAttached && DeformationComponent)
	{
		const float BonnetStress = DeformationComponent->GetBonnetStressRatio();
		if (BonnetStress >= VDS::BonnetLatchRatio)
		{
			const float TargetAngle = FMath::Clamp(14.0f + BonnetStress * 28.0f + FMath::Max(0.0f, SpeedMps * 1.15f), 12.0f, 72.0f);
			const float SpringForce = (TargetAngle - BonnetFlapAngleDeg) * 26.0f + DecelCmS * 0.008f;
			BonnetFlapVelDeg += SpringForce * DeltaSeconds;
			BonnetFlapVelDeg *= FMath::Clamp(1.0f - DeltaSeconds * 4.5f, 0.0f, 1.0f);
			BonnetFlapAngleDeg = FMath::Clamp(BonnetFlapAngleDeg + BonnetFlapVelDeg * DeltaSeconds, 4.0f, 78.0f);
			BonnetMesh->SetRelativeRotation(FRotator(BonnetFlapAngleDeg, 0.0f, 0.0f));
		}
	}

	// Bumper sag when stressed >= 0.45.
	if (!bUsingImportedStaticMesh && DeformationComponent)
	{
		if (FrontBumperMesh && bFrontBumperAttached)
		{
			const float FStress = DeformationComponent->GetPartStressRatioByName(TEXT("FrontBumper"));
			if (FStress >= 0.45f)
			{
				FrontBumperMesh->SetRelativeRotation(FRotator(-FStress * 10.0f, 0.0f, FStress * 14.0f));
			}
		}
		if (RearBumperMesh && bRearBumperAttached)
		{
			const float RStress = DeformationComponent->GetPartStressRatioByName(TEXT("RearBumper"));
			if (RStress >= 0.45f)
			{
				RearBumperMesh->SetRelativeRotation(FRotator(RStress * 10.0f, 0.0f, -RStress * 12.0f));
			}
		}
	}

	// Hinged swinging front doors driven by stress + vehicle yaw velocity.
	const float CurrentYaw = static_cast<float>(GetActorRotation().Yaw);
	const float YawRate = FMath::FindDeltaAngleDegrees(LastYawDeg, CurrentYaw) / FMath::Max(DeltaSeconds, 0.005f);
	LastYawDeg = CurrentYaw;
	if (!bUsingImportedStaticMesh && DeformationComponent)
	{
		if (LeftDoorMesh && bLeftDoorAttached)
		{
			const float DStress = DeformationComponent->GetPartStressRatioByName(TEXT("DoorFrontLeft"));
			if (DStress >= VDS::DoorLatchRatio)
			{
				const float TargetDeg = FMath::Clamp(12.0f + DStress * 30.0f - YawRate * 0.16f, 4.0f, 68.0f);
				LeftDoorSwingVel += (TargetDeg - LeftDoorSwingDeg) * 18.0f * DeltaSeconds;
				LeftDoorSwingVel *= FMath::Clamp(1.0f - DeltaSeconds * 4.2f, 0.0f, 1.0f);
				LeftDoorSwingDeg = FMath::Clamp(LeftDoorSwingDeg + LeftDoorSwingVel * DeltaSeconds, 2.0f, 75.0f);
				LeftDoorMesh->SetRelativeRotation(FRotator(0.0f, LeftDoorSwingDeg, 0.0f));
			}
		}
		if (RightDoorMesh && bRightDoorAttached)
		{
			const float DStress = DeformationComponent->GetPartStressRatioByName(TEXT("DoorFrontRight"));
			if (DStress >= VDS::DoorLatchRatio)
			{
				const float TargetDeg = FMath::Clamp(12.0f + DStress * 30.0f + YawRate * 0.16f, 4.0f, 68.0f);
				RightDoorSwingVel += (TargetDeg - RightDoorSwingDeg) * 18.0f * DeltaSeconds;
				RightDoorSwingVel *= FMath::Clamp(1.0f - DeltaSeconds * 4.2f, 0.0f, 1.0f);
				RightDoorSwingDeg = FMath::Clamp(RightDoorSwingDeg + RightDoorSwingVel * DeltaSeconds, 2.0f, 75.0f);
				RightDoorMesh->SetRelativeRotation(FRotator(0.0f, -RightDoorSwingDeg, 0.0f));
			}
		}
	}

	// Independent flickering / dead headlight electrical short-circuits.
	auto UpdateLightHealth = [&](USpotLightComponent* Light, float Health, int32 Seed)
	{
		if (!Light) return;
		if (!bLightsGloballyWanted || Health <= 0.15f)
		{
			Light->SetVisibility(false);
			return;
		}
		if (Health < 0.68f)
		{
			const float Phase = FMath::Sin(World->GetTimeSeconds() * (26.0f + Seed * 7.0f)) * FMath::Cos(World->GetTimeSeconds() * 11.3f + Seed);
			const bool bOn = (Phase > -0.25f) && (FMath::FRand() > 0.14f);
			Light->SetVisibility(bOn);
			Light->SetIntensity(bOn ? DesiredHeadlightIntensity * FMath::FRandRange(0.25f, 1.05f) : 0.0f);
		}
		else
		{
			Light->SetVisibility(true);
			Light->SetIntensity(DesiredHeadlightIntensity);
		}
	};
	UpdateLightHealth(LeftHeadlight, HeadlightHealth[0], 1);
	UpdateLightHealth(RightHeadlight, HeadlightHealth[1], 2);

	UVDSCrashFXSubsystem* FX = World->GetSubsystem<UVDSCrashFXSubsystem>();
	if (!FX) return;

	// Spreading reflective oil / coolant puddles underneath damaged engine bay.
	if (EngineHealth < 0.48f && PuddlesSpawned < 6 && !SoftBody) // the soft SUV is electric
	{
		bFluidLeaking = true;
		FluidLeakAccum += DeltaSeconds;
		if (FluidLeakAccum >= 1.1f)
		{
			FluidLeakAccum = 0.0f;
			++PuddlesSpawned;
			const FVector DripLoc = T.TransformPosition(FVector(RestChassisHalfCm.X * 0.58f, FMath::FRandRange(-25.0f, 25.0f), 0.0f));
			const FLinearColor FluidCol = (PuddlesSpawned % 2 == 0)
				? FLinearColor(0.015f, 0.015f, 0.02f, 0.88f)   // Glossy dark motor oil
				: FLinearColor(0.014f, 0.022f, 0.018f, 0.70f); // Coolant: a dark wet patch with a slight tint
			FX->SpawnFluidPuddle(DripLoc, FluidCol, FMath::FRandRange(100.0f, 160.0f));
		}
	}

	// Engine-bay fire tongues + black smoke plume when severely wrecked.
	if (bEngineOnFire)
	{
		FireAccum += DeltaSeconds;
		if (FireAccum >= 0.06f)
		{
			FireAccum = 0.0f;
			const FVector FireOrigin = T.TransformPosition(FVector(RestChassisHalfCm.X * 0.65f, FMath::FRandRange(-35.0f, 35.0f), RestChassisHalfCm.Z * 0.48f));
			FX->SpawnFirePuff(FireOrigin, ChassisBox->GetPhysicsLinearVelocity() * 0.12f + FVector(FMath::FRandRange(-30.0f, 30.0f), FMath::FRandRange(-30.0f, 30.0f), 60.0f), 34.0f, 92.0f, 0.52f);
			FX->SpawnSmokePuff(FireOrigin + FVector(0, 0, 55), ChassisBox->GetPhysicsLinearVelocity() * 0.10f + FVector(0, 0, 175), FLinearColor(0.08f, 0.08f, 0.09f, 0.82f), 42.0f, 210.0f, 1.9f);
		}
	}

	if (bEngineOnFire)
	{
		UpdateFireScorch(DeltaSeconds, *FX);
	}
	else
	{
		FireScorchId = 0;
		FireRestSeconds = 0.0f;
		FireScorchCount = 0;
		bFireScorchTried = false;
	}

	UpdateWreckSmoke(DeltaSeconds, *FX);
	UpdateScrapeSparks(DeltaSeconds, *FX);
}

void AVDSDestructibleVehicle::UpdateFireScorch(float DeltaSeconds, UVDSCrashFXSubsystem& FX)
{
	const bool bAtRest = ChassisBox->GetPhysicsLinearVelocity().Size() * 0.036 < 3.0;
	FireRestSeconds = bAtRest ? FireRestSeconds + DeltaSeconds : 0.0f;
	const FVector EngineBay = ChassisBox->GetComponentTransform().TransformPosition(FVector(RestChassisHalfCm.X * 0.65f, 0.0f, 0.0f));
	const double Moved = FVector::Dist2D(EngineBay, FireScorchAt);

	if (FireScorchId != 0)
	{
		// From 40 to 130 cm over 15 s, and no further once the engine bay is a metre from it.
		FireScorchAge += DeltaSeconds;
		const float HalfCm = 40.0f + 90.0f * FMath::Min(FireScorchAge / 15.0f, 1.0f);
		if (Moved > 100.0 || !FX.GrowScorch(FireScorchId, HalfCm) || FireScorchAge >= 15.0f)
		{
			FireScorchId = 0;
		}
		return;
	}

	// A mark after a second at rest, and one more if it comes to rest again well away. Each place is tried once.
	if (FireRestSeconds >= 1.0f && FireScorchCount < 2 && (!bFireScorchTried || Moved > 150.0))
	{
		bFireScorchTried = true;
		FireScorchAt = EngineBay;
		FireScorchAge = 0.0f;
		FireScorchId = FX.SpawnScorch(EngineBay, 40.0f);
		if (FireScorchId != 0)
		{
			++FireScorchCount;
		}
	}
}

void AVDSDestructibleVehicle::UpdateWreckSmoke(float DeltaSeconds, UVDSCrashFXSubsystem& FX)
{
	// Radiator steam / heavy dark engine smoke from crushed engine bay.
	SmokeAccum += DeltaSeconds;
	const int32 Stage = EngineHealth < 0.35f ? 2 : EngineHealth < 0.65f ? 1 : 0;
	if (Stage == 0)
	{
		return;
	}
	if (Stage > SmokeStage)
	{
		// It has started, or got worse: full again.
		SmokeStage = Stage;
		SmokeAge = 0.0f;
	}
	const VDS::WreckSmoke Calm = VDS::WreckSmokeAt(SmokeAge);
	SmokeAge += DeltaSeconds;
	if (SmokeAccum >= (Stage == 2 ? 0.12f : 0.22f) / Calm.Rate)
	{
		SmokeAccum = 0.0f;
		const FTransform T = ChassisBox->GetComponentTransform();
		const FVector NoseWorld = T.TransformPosition(FVector(RestChassisHalfCm.X * 0.72f, 0.0f, RestChassisHalfCm.Z * 0.45f));
		FLinearColor Tint = (Stage == 2)
			? FLinearColor(0.14f, 0.14f, 0.16f, 0.72f)
			: FLinearColor(0.86f, 0.88f, 0.90f, 0.50f);
		Tint.A *= Calm.Opacity;
		FX.SpawnSmokePuff(NoseWorld, ChassisBox->GetPhysicsLinearVelocity() * 0.18f + FVector(0, 0, 120), Tint,
			32.0f * Calm.Size, 165.0f * Calm.Size, 1.45f);
	}
}

void AVDSDestructibleVehicle::UpdateScrapeSparks(float DeltaSeconds, UVDSCrashFXSubsystem& FX)
{
	UWorld* World = GetWorld();
	const FTransform T = ChassisBox->GetComponentTransform();
	const float UpZ = static_cast<float>(T.GetUnitAxis(EAxis::Z).Z);
	const FVector Velocity = ChassisBox->GetPhysicsLinearVelocity();
	const float SpeedKmh = static_cast<float>(Velocity.Size()) * 0.036f;

	const bool bOverturned = UpZ < 0.55f && SpeedKmh > 14.4f;
	const bool bWheelGone = !bWheelAttached[0] || !bWheelAttached[1] || !bWheelAttached[2] || !bWheelAttached[3];
	const bool bBodyDragging = bOverturned || (bWheelGone && UpZ > 0.3f && SpeedKmh > 14.0f);
	if (!bBodyDragging)
	{
		bScrapeContact = false;
	}
	if (!bBodyDragging && RimContactMask == 0)
	{
		return;
	}

	ScrapeSparkAccum += DeltaSeconds;
	if (ScrapeSparkAccum >= 0.07f)
	{
		ScrapeSparkAccum = 0.0f;
		const int32 Count = VDS::ScrapeSparkCount(SpeedKmh);
		// The rims on the ground share half a throw, as alloy hardly sparks: it is the steel behind it that does.
		const int32 Rims = static_cast<int32>(FMath::CountBits(static_cast<uint32>(RimContactMask)));
		const int32 PerRim = FMath::Max(1, Count / (2 * FMath::Max(1, Rims)));
		for (int32 i = 0; i < 4; ++i)
		{
			if (RimContactMask & (1 << i))
			{
				FX.SpawnScrapeSparks(RimContacts[i], FVector::UpVector, Velocity, PerRim);
			}
		}

		// Where the body drags there must be ground close below. One short trace, and none so far off that
		// the sparks would be dropped.
		bScrapeContact = false;
		if (bBodyDragging && VDS::EffectShare(FX.DistanceToListener(GetActorLocation()), 0.0f) > 0.0f)
		{
			FVector Lowest = FVector::ZeroVector;
			FVector Second = FVector::ZeroVector;
			// How far down the ground may be: close to bodywork, or within a missing wheel's reach.
			double Reach = 25.0;
			if (bOverturned)
			{
				FTransform Box;
				FVector Half;
				GetStrikeBox(Box, Half);
				Lowest.Z = Second.Z = TNumericLimits<double>::Max();
				for (int32 Corner = 0; Corner < 8; ++Corner)
				{
					const FVector At = Box.TransformPosition(FVector(
						Corner & 1 ? Half.X : -Half.X, Corner & 2 ? Half.Y : -Half.Y, Corner & 4 ? Half.Z : -Half.Z));
					if (At.Z < Lowest.Z)
					{
						Second = Lowest;
						Lowest = At;
					}
					else if (At.Z < Second.Z)
					{
						Second = At;
					}
				}
			}
			else
			{
				// Under one missing wheel's corner at a time, in turn.
				for (int32 Step = 0; Step < 4; ++Step)
				{
					ScrapeCorner = (ScrapeCorner + 1) % 4;
					if (!bWheelAttached[ScrapeCorner])
					{
						break;
					}
				}
				const FVector& Wheel = WheelLocalOffsets[ScrapeCorner];
				Lowest = T.TransformPosition(Wheel);
				Reach = SuspensionRestLengthCm + WheelRadiusCm + 10.0f;
				Second = Lowest + FVector(0.0, 0.0, 1000.0); // no second
			}

			FHitResult Ground;
			// The soft car's box is its undamaged outline, which may reach well below the road once it is crushed.
			const double Lift = SoftBody && bOverturned ? 90.0 : 20.0;
			bScrapeContact = World && UVDSCrashFXSubsystem::TraceScenery(*World, Lowest + FVector(0.0, 0.0, Lift),
				Lowest - FVector(0.0, 0.0, Reach), Ground);
			if (bScrapeContact)
			{
				// Two corners as good as level make an edge: both spark.
				const bool bEdge = Second.Z - Lowest.Z < 12.0;
				const int32 Each = bEdge ? (Count + 1) / 2 : Count;
				FX.SpawnScrapeSparks(Ground.ImpactPoint, Ground.ImpactNormal, Velocity, Each);
				if (bEdge)
				{
					FX.SpawnScrapeSparks(FVector(Second.X, Second.Y, Ground.ImpactPoint.Z), Ground.ImpactNormal, Velocity, Each);
				}
			}
		}
	}
	// The scraping is heard while there is contact.
	bCurrentlyScraping |= bScrapeContact;
}

void AVDSDestructibleVehicle::UpdateCameraEffects(float DeltaSeconds)
{
	if (bAIControlled)
	{
		return;
	}
	CameraFovKick = FMath::FInterpTo(CameraFovKick, 0.0f, DeltaSeconds, 4.8f);

	Shake.Update(DeltaSeconds);
	const UWorld* World = GetWorld();
	const VDS::ShakeSample Sample = Shake.Sample(World ? World->GetTimeSeconds() : 0.0);
	const FVector Move(Sample.X, Sample.Y, Sample.Z);
	const FRotator Turn(Sample.Pitch, Sample.Yaw, Sample.Roll);
	for (UCameraComponent* Camera : { ChaseCamera.Get(), ExteriorCamera.Get() })
	{
		if (Camera) Camera->SetRelativeLocationAndRotation(Move * 26.0f, Turn * 2.2f);
	}
	// The first-person camera has a place of its own, to which it must return exactly.
	if (FirstPersonCamera)
	{
		if (Shake.GetTrauma() > 0.0f)
		{
			if (!bFirstPersonShaken)
			{
				bFirstPersonShaken = true;
				FirstPersonRestLocation = FirstPersonCamera->GetRelativeLocation();
				FirstPersonRestRotation = FirstPersonCamera->GetRelativeRotation();
			}
			FirstPersonCamera->SetRelativeLocationAndRotation(FirstPersonRestLocation + Move * 5.0f, FirstPersonRestRotation + Turn * 1.6f);
		}
		else if (bFirstPersonShaken)
		{
			bFirstPersonShaken = false;
			FirstPersonCamera->SetRelativeLocationAndRotation(FirstPersonRestLocation, FirstPersonRestRotation);
		}
	}

	// The view widens with speed, which adds to the sense of it.
	SpeedFov = FMath::FInterpTo(SpeedFov, VDS::SpeedFovDegrees(GetSpeedKmh()), DeltaSeconds, 1.7f);
	const float TargetFov = 90.0f + SpeedFov + CameraFovKick;
	if (ChaseCamera) ChaseCamera->SetFieldOfView(TargetFov);
	if (FirstPersonCamera) FirstPersonCamera->SetFieldOfView(TargetFov);
	if (ExteriorCamera) ExteriorCamera->SetFieldOfView(TargetFov);
}

void AVDSDestructibleVehicle::AddCameraShake(float DeltaVMps)
{
	if (bAIControlled || DeltaVMps <= 0.0f)
	{
		return;
	}
	Shake.Add(DeltaVMps);
	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		const float Strength = FMath::Clamp(DeltaVMps / 18.0f, 0.15f, 1.0f);
		const float Seconds = FMath::Clamp(0.12f + DeltaVMps * 0.018f, 0.12f, 0.45f);
		PC->PlayDynamicForceFeedback(Strength, Seconds, true, true, true, true);
	}
}

void AVDSDestructibleVehicle::HandleChassisHit(
	UPrimitiveComponent* /*HitComponent*/,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	FVector NormalImpulse,
	const FHitResult& Hit)
{
	if (bStagingFrozen || SoftBody) // the soft car's own damage comes from its cage
	{
		return;
	}

	// Vehicles no longer rebound, so contacts push 1.3 times less than with the engine's bouncy default (restitution 0.3).
	// The damage limits were set with that, and the energy now goes into crumpling.
	NormalImpulse *= 1.3;
	const float ImpulseNs = static_cast<float>(NormalImpulse.Size() * 0.01);
	const float DeltaVMps = ImpulseNs / FMath::Max(ChassisMassKg, 400.0f);

	// Sliding up the face of a ramp is not a crash. Hitting its back or side, or landing hard on it, still is.
	// The ramp never bounced, so its contacts only had restitution 0.15: 12.4 is the old limit of 11 x 1.3 / 1.15.
	const AVDSCrashProp* Prop = Cast<AVDSCrashProp>(OtherActor);
	if (Prop && !Prop->bIsBreakablePole && Prop->PropType == EVDSCrashPropType::LaunchRamp
		&& FMath::Abs(Hit.ImpactNormal.Z) > 0.7f && DeltaVMps < 12.4f)
	{
		return;
	}

	// Scale with mass: a resting lorry pushes more than 1300 Ns into anything it touches, every physics step.
	if (ImpulseNs > FMath::Max(1300.0f, ChassisMassKg * 0.45f))
	{
		bYieldedToPhysics = true;
		if (CrashWindowLeft <= 0.0f)
		{
			CrashWindowLeft = 0.15f;
			PreCrashVelocity = LastTickVelocity;
			PeakDeltaVCm = 0.0f;
		}
		if (DeformationComponent)
		{
			DeformationComponent->ApplyWorldImpact(Hit.ImpactPoint, NormalImpulse, 1.15f);
			EngineHealth = FMath::Clamp(1.0f - DeformationComponent->GetFrontDamageRatio() * 1.35f, 0.0f, 1.0f);

			// Real collider shrink so crumpled cars visibly pack closer together in pileups.
			const float TotalDmg = DeformationComponent->GetTotalDamageRatio();
			if (TotalDmg - LastColliderShrinkRatio > 0.08f)
			{
				LastColliderShrinkRatio = TotalDmg;
				FVector MinCm, MaxCm;
				DeformationComponent->GetDeformedBoundsCm(MinCm, MaxCm);
				const float NewHalfX = FMath::Clamp((MaxCm.X - MinCm.X) * 0.5f, RestChassisHalfCm.X * 0.70f, RestChassisHalfCm.X);
				ChassisBox->SetBoxExtent(FVector(NewHalfX, RestChassisHalfCm.Y, RestChassisHalfCm.Z), true);
			}
		}

		// Corner mechanical damage: bend camber/toe, lock severely hit wheels, add steering pull.
		const FTransform T = ChassisBox->GetComponentTransform();
		const FVector LocalHitCm = T.InverseTransformPosition(Hit.ImpactPoint);
		for (int32 i = 0; i < 4; ++i)
		{
			if (!bWheelAttached[i]) continue;
			const float DistM = FVector::Dist(LocalHitCm, WheelLocalOffsets[i]) * 0.01f;
			if (DistM < 1.85f)
			{
				const float Sev = FMath::Clamp((DeltaVMps * 0.055f) * (1.0f - DistM / 1.85f), 0.0f, 0.85f);
				if (Sev > 0.04f)
				{
					WheelDamage[i] = FMath::Clamp(WheelDamage[i] + Sev, 0.0f, 1.0f);
					const float SideSign = (i % 2 == 0) ? -1.0f : 1.0f;
					WheelCamberDeg[i] = FMath::Clamp(WheelCamberDeg[i] + SideSign * Sev * 22.0f, -24.0f, 24.0f);
					WheelToeDeg[i] = FMath::Clamp(WheelToeDeg[i] - SideSign * Sev * 18.0f, -22.0f, 22.0f);
					if (WheelDamage[i] >= 0.48f && !bTyreBlown[i])
					{
						bTyreBlown[i] = true;
						bHasBlownTyre = true;
						if (UWorld* W = GetWorld())
						{
							if (UVDSCrashFXSubsystem* FX = W->GetSubsystem<UVDSCrashFXSubsystem>())
							{
								const FVector WheelWorld = T.TransformPosition(WheelLocalOffsets[i]);
								FX->PlayTyreBlowoutSound(WheelWorld);
								FX->SpawnSmokePuff(WheelWorld, FVector(0, 0, 85), FLinearColor(0.18f, 0.18f, 0.20f, 0.65f), 28.0f, 115.0f, 0.9f);
							}
						}
					}
					if (WheelDamage[i] > 0.75f) bWheelLocked[i] = true;
					bHasBentAxle = true;
				}
			}
		}
		// Independent front headlight electrical damage.
		// A lamp breaks when the bodywork round it is pushed in, by about 10 cm on a car, however hard the hit was elsewhere.
		if (DeformationComponent)
		{
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FVector Lamp(RestChassisHalfCm.X * 0.97f, RestChassisHalfCm.Y * (Side == 0 ? -0.7f : 0.7f), 0.0f);
				HeadlightHealth[Side] = FMath::Clamp(1.0f - DeformationComponent->EvaluateLocalStrain(Lamp) * 2.8f, 0.0f, 1.0f);
			}
		}
		// Engine-bay fire ignition on catastrophic front smash.
		if (EngineHealth <= 0.12f && DeltaVMps > 9.0f)
		{
			bEngineOnFire = true;
		}
		SteeringBias = FMath::Clamp((WheelToeDeg[0] + WheelToeDeg[1]) * 0.016f, -0.35f, 0.35f);

		// The road, barriers and walls, as against another car or a loose part. A concrete blockade can be shoved
		// along, but still sounds like concrete; the other props do not.
		const bool bScenery = Prop
			? !Prop->bIsBreakablePole && Prop->PropType == EVDSCrashPropType::ConcreteBlockade
			: OtherComp && OtherComp->GetCollisionObjectType() == ECC_WorldStatic
				&& !Cast<AVDSDestructibleVehicle>(OtherActor) && !Cast<AVDSDebrisPiece>(OtherActor);
		PlayImpactEffects(Hit.ImpactPoint, Hit.ImpactNormal, DeltaVMps, OtherActor ? OtherActor->GetVelocity() : FVector::ZeroVector, bScenery);
		if (!bAIControlled && DeltaVMps > 15.0f)
		{
			OnHeavyImpact.Broadcast(DeltaVMps);
		}
	}

	TryNitroRam(OtherActor, Hit.ImpactPoint, NormalImpulse);
}

void AVDSDestructibleVehicle::PlayImpactEffects(const FVector& Point, const FVector& Normal, float DeltaVMps,
	const FVector& OtherVelocity, bool bScenery)
{
	UWorld* World = GetWorld();
	UVDSCrashFXSubsystem* FX = World ? World->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
	if (FX) FX->RaiseDrawnImpact(Point, DeltaVMps);
	// A crushing contact reports a hit every physics step: only new blows make a show.
	if (!World || !ImpactFXGate.Accept(World->GetTimeSeconds(), DeltaVMps))
	{
		return;
	}

	if (FX)
	{
		if (DeltaVMps > 2.2f)
		{
			const FVector Velocity = ChassisBox->GetPhysicsLinearVelocity();
			// How the two rub: cars side by side at the same speed hardly do.
			const FVector Slide = Velocity - OtherVelocity;
			const float AlongMps = static_cast<float>(FVector::VectorPlaneProject(Slide, Normal.GetSafeNormal()).Size()) * 0.01f;
			FX->SpawnRubSparks(Point, Normal, Slide, OtherVelocity, VDS::ImpactSparkCount(DeltaVMps, AlongMps));

			const int32 Puffs = FMath::Clamp(2 + static_cast<int32>((DeltaVMps - 2.2f) / 3.0f), 2, 6);
			for (int32 i = 0; i < Puffs; ++i)
			{
				const FVector Spread = FMath::VRand() * 35.0f;
				FX->SpawnSmokePuff(Point + Normal * 20.0f + Spread, Spread * 2.0f + FVector(0.0f, 0.0f, 80.0f),
					FLinearColor(0.72f, 0.70f, 0.68f, 0.45f), 35.0f, 150.0f, FMath::FRandRange(0.9f, 1.4f));
			}

			const int32 PaintBits = FMath::Clamp(static_cast<int32>(DeltaVMps * 2.5f), 5, 30);
			const int32 PlasticBits = FMath::Clamp(static_cast<int32>(DeltaVMps * 2.0f), 4, 24);
			// Against concrete, half of the paint and plastic gives way to grit and dust.
			const int32 Share = bScenery ? 2 : 1;
			FX->SpawnBits(Point + Normal * 10.0f, Velocity, Normal, PaintBits / Share, BodyPaintColour, 1.5f, 5.0f, 420.0f);
			FX->SpawnBits(Point + Normal * 10.0f, Velocity, Normal, PlasticBits / Share, FLinearColor(0.02f, 0.02f, 0.022f), 2.0f, 6.0f, 360.0f);
			if (bScenery)
			{
				const int32 GritBits = FMath::Clamp(static_cast<int32>(DeltaVMps * 2.0f), 5, 20);
				FX->SpawnBits(Point + Normal * 10.0f, Velocity, Normal, GritBits, FLinearColor(0.45f, 0.44f, 0.42f), 1.0f, 3.5f, 380.0f);
				FX->SpawnSmokePuff(Point + Normal * 25.0f, Normal * 60.0f + FVector(0.0f, 0.0f, 40.0f),
					FLinearColor(0.70f, 0.68f, 0.64f, 0.4f), 40.0f, 170.0f, 1.3f);
			}
		}
		FX->PlayCrashSound(Point, DeltaVMps, bScenery);

		if (DeltaVMps >= 10.0f)
		{
			CoolingTicks.Arm();
		}
		const bool bFront = ChassisBox->GetComponentTransform().InverseTransformPosition(Point).X > RestChassisHalfCm.X * 0.35f;
		VDS::HornBlast Stuck;
		if (FX->TryStartHorn(Point, DeltaVMps, bFront, Stuck))
		{
			StuckHorn = Stuck;
			HornAge = 0.0f;
		}
	}

	if (!bAIControlled)
	{
		if (VDS::TierOf(DeltaVMps) == VDS::CrashTier::Heavy)
		{
			LoopDipAge = 0.0f;
		}
		if (UVDSMusicSubsystem* Music = World->GetSubsystem<UVDSMusicSubsystem>())
		{
			Music->ReportPlayerHit(DeltaVMps);
		}
		if (DeltaVMps > 2.2f)
		{
			AddCameraShake(DeltaVMps);
		}
		CameraFovKick = FMath::Max(CameraFovKick, FMath::Clamp(DeltaVMps * 0.9f, 0.0f, 14.0f));
	}
}

void AVDSDestructibleVehicle::HandleSoftContact(AActor* OtherActor, const FVector& Point, const FVector& Push, const FVector& Impulse)
{
	const float ImpulseNs = static_cast<float>(Impulse.Size() * 0.01);
	if (ImpulseNs > FMath::Max(1300.0f, ChassisMassKg * 0.45f))
	{
		PlayImpactEffects(Point, -Push, ImpulseNs / FMath::Max(ChassisMassKg, 400.0f), OtherActor ? OtherActor->GetVelocity() : FVector::ZeroVector);
	}
	TryNitroRam(OtherActor, Point, Impulse);
}

void AVDSDestructibleVehicle::TryNitroRam(AActor* OtherActor, const FVector& Point, const FVector& Impulse)
{
	// Nitro Ram Overdrive punch-through creates bigger multi-car chain reactions.
	if (!bAIControlled && bBoost && GetSpeedKmh() > 65.0f)
	{
		if (AVDSDestructibleVehicle* OtherVeh = Cast<AVDSDestructibleVehicle>(OtherActor))
		{
			// Contacts are reported every physics step, so without a pause the shove would add up and throw both cars.
			const double Now = GetWorld()->GetTimeSeconds();
			if (OtherVeh->ChassisBox && OtherVeh->ChassisBox->IsSimulatingPhysics() && Now - OtherVeh->LastRammedSeconds > 0.4)
			{
				const float MassRatio = FMath::Clamp(ChassisMassKg / FMath::Max(OtherVeh->ChassisMassKg, 800.0f), 0.45f, 2.2f);
				const FVector RamDir = GetActorForwardVector().GetSafeNormal2D(); // along the road, not up
				const FVector RamVel = RamDir * (780.0f * MassRatio);
				OtherVeh->LastRammedSeconds = Now;
				OtherVeh->bYieldedToPhysics = true;
				OtherVeh->ChassisBox->AddImpulse(RamVel, NAME_None, true);
				if (OtherVeh->DeformationComponent)
				{
					OtherVeh->DeformationComponent->ApplyWorldImpact(Point, Impulse * 1.45f, 1.35f);
				}
				// Preserve slight forward punch so the player ploughs through the queue.
				ChassisBox->AddImpulse(RamDir * 190.0f, NAME_None, true);
			}
		}
	}
}

void AVDSDestructibleVehicle::HandlePanelDetached(FName PartName, FVector /*LocalReleasePos*/, FVector ImpulseVel)
{
	using EPart = VDS::DetachablePartId;
	uint8 Part = 0;
	while (Part < static_cast<uint8>(EPart::Count) && PartName != FName(VDS::DetachablePartName(static_cast<EPart>(Part))))
	{
		++Part;
	}
	switch (static_cast<EPart>(Part))
	{
	case EPart::Count:           return;
	case EPart::Bonnet:          bBonnetAttached = false; break;
	case EPart::FrontBumper:     bFrontBumperAttached = false; break;
	case EPart::RearBumper:      bRearBumperAttached = false; break;
	case EPart::DoorFrontLeft:   bLeftDoorAttached = false; break;
	case EPart::DoorFrontRight:  bRightDoorAttached = false; break;
	case EPart::WheelFrontLeft:  bWheelAttached[0] = false; break;
	case EPart::WheelFrontRight: bWheelAttached[1] = false; break;
	case EPart::WheelRearLeft:   bWheelAttached[2] = false; break;
	case EPart::WheelRearRight:  bWheelAttached[3] = false; break;
	default: break;
	}
	if (DropHungPart(Part, ImpulseVel))
	{
		return;
	}
	if (FLoosePart* Waiting = LooseParts.FindByPredicate([Part](const FLoosePart& Loose) { return Loose.Part == Part; }))
	{
		*Waiting = { Part, ImpulseVel, false }; // its hinge went before it could be hung
		return;
	}
	// A hard hit breaks off several parts at once, so Tick cuts them out together.
	LooseParts.Add({ Part, ImpulseVel, false });
}

namespace
{
	int32 GNumHungParts = 0;

	float GetPartMassKg(VDS::DetachablePartId Part)
	{
		switch (Part)
		{
		case VDS::DetachablePartId::FrontBumper:
		case VDS::DetachablePartId::RearBumper:     return 12.0f;
		case VDS::DetachablePartId::Bonnet:
		case VDS::DetachablePartId::BootLid:        return 18.0f;
		case VDS::DetachablePartId::WingFrontLeft:
		case VDS::DetachablePartId::WingFrontRight: return 7.0f;
		default:                                    return 26.0f; // doors
		}
	}
}

void AVDSDestructibleVehicle::HangLoosenedParts()
{
	if (!DeformationComponent || DeformationComponent->LoosenedParts.Num() == 0)
	{
		return;
	}
	for (const uint8 Part : DeformationComponent->LoosenedParts)
	{
		// The built-in box body swings its own panels.
		const bool bQueued = LooseParts.ContainsByPredicate([Part](const FLoosePart& Loose) { return Loose.Part == Part; });
		const bool bGone = DeformationComponent->IsPartDetached(Part);
		if (bUsingImportedStaticMesh && !bQueued && !bGone && GNumHungParts < CVarVDSHungParts.GetValueOnGameThread())
		{
			LooseParts.Add({ Part, FVector::ZeroVector, true });
		}
	}
	DeformationComponent->LoosenedParts.Reset();
}

void AVDSDestructibleVehicle::HangPart(uint8 Part, AVDSDebrisPiece* Piece, const FBox& Bounds)
{
	using EPart = VDS::DetachablePartId;
	const FVector Centre = Bounds.GetCenter();
	FVector Pivot = Centre;
	FHungPart Hung;
	Hung.Part = Part;
	Hung.Piece = Piece;
	FVector& Free = Hung.Free;
	FVector& Open = Hung.Open;
	switch (static_cast<EPart>(Part))
	{
	case EPart::Bonnet:
		// A flat bonnet lies in front of its hinge and lifts. A lorry's upright front panel hangs from its top edge and swings forward.
		Pivot = FVector(Bounds.Min.X, Centre.Y, Bounds.Max.Z);
		Free = (Centre - Pivot).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		Open = FVector(-Free.Z, 0.0, Free.X);
		Hung.MinDeg = 5.0f; // bent, so it no longer shuts flat
		Hung.MaxDeg = 55.0f;
		break;
	case EPart::BootLid:
		// A hatch or an upright tailgate hangs down from its top edge and swings back. A flat lid lies behind its hinge and lifts.
		Pivot = FVector(Bounds.Max.X, Centre.Y, Bounds.Max.Z);
		Free = (Centre - Pivot).GetSafeNormal(UE_SMALL_NUMBER, FVector::BackwardVector);
		Open = FVector(Free.Z, 0.0, -Free.X); // square to Free, up for a flat lid and back for an upright one
		Hung.MinDeg = 5.0f;
		Hung.MaxDeg = 70.0f;
		break;
	case EPart::FrontBumper:
	case EPart::RearBumper:
	{
		// The end that is dented more has let go.
		const double Right = DeformationComponent->EvaluateLocalStrain(FVector(Centre.X, Bounds.Max.Y, Centre.Z));
		const double Left = DeformationComponent->EvaluateLocalStrain(FVector(Centre.X, Bounds.Min.Y, Centre.Z));
		const bool bHeldRight = Left > Right;
		Pivot.Y = bHeldRight ? Bounds.Max.Y : Bounds.Min.Y;
		Free = bHeldRight ? FVector::LeftVector : FVector::RightVector;
		Open = FVector::DownVector;
		// The loose end comes to rest on the road.
		const double Gap = FMath::Max(Bounds.Min.Z - BodyFit.GroundRestZ, 0.0);
		const double Sine = FMath::Min(Gap / FMath::Max(Bounds.GetSize().Y, 1.0), 1.0);
		Hung.MaxDeg = FMath::Clamp(static_cast<float>(FMath::RadiansToDegrees(FMath::Asin(Sine))), 2.0f, 22.0f);
		Hung.MinDeg = FMath::Min(4.0f, Hung.MaxDeg);
		break;
	}
	default: // doors, hinged at the front
		Pivot.X = Bounds.Max.X;
		Free = FVector::BackwardVector;
		Open = Centre.Y > 0.0 ? FVector::RightVector : FVector::LeftVector;
		Hung.MinDeg = 3.0f;
		break;
	}

	const FTransform ToChassis = BodyMesh->GetComponentTransform().GetRelativeTransform(ChassisBox->GetComponentTransform());
	Hung.Pivot = ToChassis.TransformPosition(Pivot);
	Hung.Free = ToChassis.TransformVectorNoScale(Free);
	Hung.Open = ToChassis.TransformVectorNoScale(Open);
	Hung.ReachCm = static_cast<float>(FMath::Max(FVector::Dist(Pivot, Centre), 15.0));
	const FVector Size = Bounds.GetSize();
	const double FaceM2 = FMath::Max3(Size.X * Size.Y, Size.Y * Size.Z, Size.X * Size.Z) * 1.0e-4;
	Hung.SailM2PerKg = static_cast<float>(FaceM2) / FMath::Max(GetPartMassKg(static_cast<EPart>(Part)), 1.0f);
	Hung.LastPivotVelCm = ChassisBox->GetPhysicsLinearVelocityAtPoint(ChassisBox->GetComponentTransform().TransformPosition(Hung.Pivot));
	Hung.SpeedDeg = 120.0f; // the latch lets go with a jerk

	Piece->HoldOn(ChassisBox);
	Hung.Shut = Piece->GetActorTransform().GetRelativeTransform(ChassisBox->GetComponentTransform());
	HungParts.Add(Hung);
	++GNumHungParts;
}

void AVDSDestructibleVehicle::SwingHungParts(float DeltaSeconds)
{
	if (HungParts.Num() == 0 || DeltaSeconds <= 0.0f)
	{
		return;
	}
	if (bStagingFrozen)
	{
		for (FHungPart& Hung : HungParts)
		{
			Hung.bNewSpeed = true; // setting off again is not a jolt
		}
		return;
	}
	const FTransform Box = ChassisBox->GetComponentTransform();
	const float Dt = FMath::Min(DeltaSeconds, 0.05f);
	for (FHungPart& Hung : HungParts)
	{
		AVDSDebrisPiece* Piece = Hung.Piece.Get();
		if (!Piece)
		{
			continue;
		}
		const FVector Velocity = ChassisBox->GetPhysicsLinearVelocityAtPoint(Box.TransformPosition(Hung.Pivot));
		if (Hung.bNewSpeed)
		{
			Hung.LastPivotVelCm = Velocity;
			Hung.bNewSpeed = false;
		}
		// What the part feels from inside the car: its weight, and being left behind as the car brakes or turns.
		const FVector Felt = (FVector(0.0, 0.0, -980.0) - (Velocity - Hung.LastPivotVelCm) / DeltaSeconds).GetClampedToMaxSize(30000.0);
		Hung.LastPivotVelCm = Velocity;

		const double Angle = FMath::DegreesToRadians(static_cast<double>(Hung.AngleDeg));
		const FVector Across = Hung.Open * FMath::Cos(Angle) - Hung.Free * FMath::Sin(Angle); // square to the part, opening
		const double Wind = FVector::DotProduct(Across, Box.InverseTransformVectorNoScale(-Velocity)) * 0.01; // m/s
		// Air rushing over the nose sucks a flat bonnet up, from about 20 m/s. The body shelters what hangs behind it.
		const double Ahead = FMath::Max(Box.InverseTransformVectorNoScale(Velocity).X * 0.01, 0.0); // m/s
		const bool bFlatBonnet = Hung.Part == static_cast<uint8>(VDS::DetachablePartId::Bonnet) && Hung.Free.X > 0.7;
		const double Lift = bFlatBonnet ? 0.3 * Ahead * Ahead * FMath::Cos(Angle) : 0.0;
		const double Shelter = Hung.Part == static_cast<uint8>(VDS::DetachablePartId::BootLid) && Ahead > 0.0 ? 0.2 : 1.0;
		const double Push = FVector::DotProduct(Across, Box.InverseTransformVectorNoScale(Felt))
			+ (Shelter * Wind * FMath::Abs(Wind) + Lift) * Hung.SailM2PerKg * 100.0; // cm/s2

		// A flat plate on a hinge at its edge.
		Hung.SpeedDeg += static_cast<float>(FMath::RadiansToDegrees(0.75 * Push / Hung.ReachCm)) * Dt;
		Hung.SpeedDeg = FMath::Clamp(Hung.SpeedDeg * FMath::Exp(-2.0f * Dt), -700.0f, 700.0f);
		float NewAngle = Hung.AngleDeg + Hung.SpeedDeg * Dt;
		if (NewAngle > Hung.MaxDeg || (NewAngle < Hung.MinDeg && Hung.SpeedDeg < 0.0f))
		{
			NewAngle = FMath::Clamp(NewAngle, Hung.MinDeg, Hung.MaxDeg);
			Hung.SpeedDeg *= -0.25f;
		}
		if (FMath::Abs(NewAngle - Hung.AngleDeg) < 0.02f)
		{
			continue; // at rest: a parked wreck costs nothing to draw again
		}
		Hung.AngleDeg = NewAngle;
		const FQuat Turn(FVector::CrossProduct(Hung.Free, Hung.Open).GetSafeNormal(), FMath::DegreesToRadians(static_cast<double>(NewAngle)));
		Piece->SetActorRelativeTransform(FTransform(
			Turn * Hung.Shut.GetRotation(),
			Hung.Pivot + Turn.RotateVector(Hung.Shut.GetLocation() - Hung.Pivot),
			Hung.Shut.GetScale3D()));
	}
}

bool AVDSDestructibleVehicle::DropHungPart(uint8 Part, const FVector& LocalVelCm)
{
	const int32 Index = HungParts.IndexOfByPredicate([Part](const FHungPart& Hung) { return Hung.Part == Part; });
	if (Index == INDEX_NONE)
	{
		return false;
	}
	const FHungPart Hung = HungParts[Index];
	HungParts.RemoveAt(Index);
	--GNumHungParts;
	if (AVDSDebrisPiece* Piece = Hung.Piece.Get())
	{
		const FTransform Box = ChassisBox->GetComponentTransform();
		const FVector Axis = Box.TransformVectorNoScale(FVector::CrossProduct(Hung.Free, Hung.Open).GetSafeNormal());
		Piece->LetGo(
			ChassisBox->GetPhysicsLinearVelocityAtPoint(Piece->GetActorLocation()) + Box.TransformVectorNoScale(LocalVelCm),
			ChassisBox->GetPhysicsAngularVelocityInDegrees() + Axis * Hung.SpeedDeg);
		OnDebrisSpawned.Broadcast(Piece);
	}
	return true;
}

void AVDSDestructibleVehicle::ClearHungParts()
{
	for (const FHungPart& Hung : HungParts)
	{
		if (AVDSDebrisPiece* Piece = Hung.Piece.Get())
		{
			Piece->Destroy();
		}
		--GNumHungParts;
	}
	HungParts.Reset();
}

namespace
{
	/** Adds a copy of a separate mesh (a wheel, or a panel of the built-in body) to a loose part. */
	void AppendMeshSections(UProceduralMeshComponent* Mesh, const FTransform& ToPart, TArray<FVDSCutSection>& Out)
	{
		for (int32 SecIdx = 0; SecIdx < Mesh->GetNumSections(); ++SecIdx)
		{
			const FProcMeshSection* Src = Mesh->GetProcMeshSection(SecIdx);
			if (!Src || !Src->bSectionVisible || Src->ProcIndexBuffer.Num() == 0)
			{
				continue; // a blown tyre is a hidden section
			}
			FVDSCutSection& Cut = Out.AddDefaulted_GetRef();
			Cut.Material = Mesh->GetMaterial(SecIdx);
			for (const FProcMeshVertex& V : Src->ProcVertexBuffer)
			{
				Cut.Verts.Add(ToPart.TransformPosition(V.Position));
				Cut.Normals.Add(ToPart.TransformVectorNoScale(V.Normal));
				Cut.UVs.Add(V.UV0);
				Cut.Colors.Add(V.Color);
				Cut.Tangents.Add(FProcMeshTangent(ToPart.TransformVectorNoScale(V.Tangent.TangentX), V.Tangent.bFlipTangentY));
			}
			for (const uint32 Index : Src->ProcIndexBuffer)
			{
				Cut.Tris.Add(static_cast<int32>(Index));
			}
		}
	}

}

void AVDSDestructibleVehicle::ReleaseLooseParts()
{
	if (VDSCrashSkip::Is(VDSCrashSkip::LooseParts)) LooseParts.Reset();
	if (LooseParts.Num() == 0)
	{
		return;
	}
	// Each turn sends one body mesh to the GPU again and spawns a few actors, so other cars take turns, one a frame.
	static uint64 LastTurnFrame = 0;
	if (bAIControlled)
	{
		if (LastTurnFrame == GFrameCounter)
		{
			return;
		}
		LastTurnFrame = GFrameCounter;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(VDS_ReleaseLooseParts);

	// Checked again here, because many cars can be waiting to hang a part. Those over the limit stay shut.
	int32 Room = CVarVDSHungParts.GetValueOnGameThread() - GNumHungParts;
	LooseParts.RemoveAll([&Room](const FLoosePart& Loose) { return Loose.bHang && Room-- <= 0; });
	if (LooseParts.Num() == 0)
	{
		return;
	}

	using EPart = VDS::DetachablePartId;
	constexpr int32 MaxPartsPerTurn = 6;
	const int32 Num = FMath::Min(LooseParts.Num(), MaxPartsPerTurn);
	TArray<uint8> Ids;
	for (int32 i = 0; i < Num; ++i)
	{
		Ids.Add(LooseParts[i].Part);
	}
	TArray<TArray<FVDSCutSection>> Cuts;
	Cuts.SetNum(Num);
	if (DeformationComponent)
	{
		DeformationComponent->CutParts(Ids, Cuts);
	}

	for (int32 i = 0; i < Num; ++i)
	{
		const EPart Part = static_cast<EPart>(Ids[i]);
		const FVector LocalVel = LooseParts[i].LocalVelCm;
		if (Part >= EPart::WheelFrontLeft && Part <= EPart::WheelRearRight)
		{
			const int32 WheelIndex = Ids[i] - static_cast<uint8>(EPart::WheelFrontLeft);
			ShowDeformableWheel(WheelIndex);
			UProceduralMeshComponent* Wheel = WheelMeshes[WheelIndex];
			if (Wheel && Wheel->IsVisible())
			{
				TArray<FVDSCutSection> Sections;
				AppendMeshSections(Wheel, FTransform::Identity, Sections);
				Wheel->SetVisibility(false);
				if (AVDSDebrisPiece* Loose = SpawnLoosePart(Sections, Wheel->GetComponentTransform(), false, 22.0f, LocalVel))
				{
					OnDebrisSpawned.Broadcast(Loose);
				}
			}
			continue;
		}

		// The built-in body has some of its panels as separate meshes.
		UProceduralMeshComponent* Panel = nullptr;
		switch (Part)
		{
		case EPart::Bonnet:         Panel = BonnetMesh; break;
		case EPart::FrontBumper:    Panel = FrontBumperMesh; break;
		case EPart::RearBumper:     Panel = RearBumperMesh; break;
		case EPart::DoorFrontLeft:  Panel = LeftDoorMesh; break;
		case EPart::DoorFrontRight: Panel = RightDoorMesh; break;
		default: break;
		}
		if (Panel && !bUsingImportedStaticMesh)
		{
			AppendMeshSections(Panel, Panel->GetRelativeTransform(), Cuts[i]);
			Panel->SetVisibility(false);
		}
		FBox PartBounds(ForceInit);
		AVDSDebrisPiece* Piece = SpawnLoosePart(Cuts[i], BodyMesh->GetComponentTransform(), true, GetPartMassKg(Part), LocalVel, &PartBounds);
		if (Piece && LooseParts[i].bHang)
		{
			HangPart(Ids[i], Piece, PartBounds);
		}
		else if (Piece)
		{
			OnDebrisSpawned.Broadcast(Piece);
		}
	}
	LooseParts.RemoveAt(0, Num);
}

AVDSDebrisPiece* AVDSDestructibleVehicle::SpawnLoosePart(
	const TArray<FVDSCutSection>& Sections,
	const FTransform& MeshTransform,
	bool bSheetMetal,
	float MassKg,
	const FVector& LocalVelCm,
	FBox* OutBounds)
{
	FBox Bounds(ForceInit);
	for (const FVDSCutSection& Section : Sections)
	{
		VDSCrashSkip::VerticesMade += Section.Verts.Num();
		Bounds += FBox(Section.Verts);
	}
	if (!Bounds.IsValid || Bounds.GetExtent().GetMax() < 8.0)
	{
		return nullptr; // nothing there, or only scraps
	}
	if (OutBounds)
	{
		*OutBounds = Bounds;
	}

	const FVector Location = MeshTransform.TransformPosition(Bounds.GetCenter());
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AVDSDebrisPiece* Piece = GetWorld()->SpawnActor<AVDSDebrisPiece>(Location, MeshTransform.Rotator(), Params))
	{
		// The part leaves with the speed that its place on the car has, plus a little of its own.
		const FVector Velocity = ChassisBox->GetPhysicsLinearVelocityAtPoint(Location)
			+ ChassisBox->GetComponentTransform().TransformVectorNoScale(LocalVelCm);
		const FVector Spin = ChassisBox->GetPhysicsAngularVelocityInDegrees()
			+ FVector(FMath::FRandRange(-50.0f, 50.0f), FMath::FRandRange(-50.0f, 50.0f), FMath::FRandRange(-70.0f, 70.0f));
		Piece->InitialiseVehiclePart(Sections, Bounds, bSheetMetal, MassKg, Velocity, Spin);
		return Piece;
	}
	return nullptr;
}

void AVDSDestructibleVehicle::HandleGlassShattered(FName /*PaneName*/, FVector LocalCentre)
{
	UWorld* World = GetWorld();
	if (!World || VDSCrashSkip::Is(VDSCrashSkip::Glass)) return;

	if (!bGlassCrackedMaterialApplied && BodyMesh)
	{
		// A new material makes the whole body's buffers again.
		for (int32 i = 0; i < BodyMesh->GetNumSections(); ++i) VDSCrashSkip::VerticesMade += BodyMesh->GetProcMeshSection(i)->ProcVertexBuffer.Num();
		bGlassCrackedMaterialApplied = true;
		UMaterialInterface* CrackedMat = nullptr;
		if (UVDSCrashFXSubsystem* FX = World->GetSubsystem<UVDSCrashFXSubsystem>())
		{
			CrackedMat = FX->GetCrackedGlassMaterial();
		}
		if (!CrackedMat)
		{
			CrackedMat = LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_CrackedGlass.M_VDS_CrackedGlass"));
		}
		for (int32 GlassSec : GlassSectionIndices)
		{
			BodyMesh->SetMaterial(GlassSec, CrackedMat);
		}
		if (bIntactBodyShown)
		{
			for (int32 Slot = 0; Slot < IntactGlass->GetNumMaterials(); ++Slot)
			{
				IntactGlass->SetMaterial(Slot, CrackedMat);
			}
		}
	}

	const FTransform T = ChassisBox->GetComponentTransform();
	const FVector BaseLoc = T.TransformPosition(LocalCentre);
	const FVector BaseVel = ChassisBox->GetPhysicsLinearVelocity();

	if (UVDSCrashFXSubsystem* FX = World->GetSubsystem<UVDSCrashFXSubsystem>())
	{
		FX->PlayGlassShatterSound(BaseLoc);
		// From the driver's seat this puff would fill the view.
		if (!(IsPlayerControlled() && ActiveCameraMode == EVDSCameraMode::FirstPerson))
		{
			FX->SpawnSmokePuff(BaseLoc, FVector(0, 0, 95), FLinearColor(0.88f, 0.92f, 0.96f, 0.52f), 32.0f, 130.0f, 1.0f);
		}
	}

	// Most of a broken pane is small fragments, which cost next to nothing.
	if (UVDSCrashFXSubsystem* FX = World->GetSubsystem<UVDSCrashFXSubsystem>())
	{
		FX->SpawnGlassBurst(BaseLoc, BaseVel, 45);
	}

	// Each shard is a physics actor, so limit how many a multi-car hit can spawn in one frame.
	static uint64 ShardFrame = 0;
	static int32 ShardsThisFrame = 0;
	if (ShardFrame != GFrameCounter)
	{
		ShardFrame = GFrameCounter;
		ShardsThisFrame = 0;
	}
	for (int32 s = 0; s < 4 && ShardsThisFrame < 16; ++s, ++ShardsThisFrame)
	{
		const FVector Jitter(FMath::FRandRange(-28.0f, 28.0f), FMath::FRandRange(-38.0f, 38.0f), FMath::FRandRange(10.0f, 38.0f));
		const FVector Vel = BaseVel + FVector(FMath::FRandRange(-240.0f, 240.0f), FMath::FRandRange(-240.0f, 240.0f), FMath::FRandRange(20.0f, 160.0f));
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AVDSDebrisPiece* Shard = World->SpawnActor<AVDSDebrisPiece>(BaseLoc + Jitter, FRotator(FMath::FRandRange(0.0f, 180.0f), FMath::FRandRange(0.0f, 180.0f), 0.0f), Params))
		{
			Shard->InitialiseShard(FMath::FRandRange(3.0f, 8.0f), FLinearColor(0.55f, 0.78f, 0.92f), 0.5f, Vel, FVector(320, 410, -260));
			Shard->PassThroughVehicles();
			Shard->CollisionBox->SetCollisionResponseToChannel(ECC_VDSPerson, ECR_Ignore);
			if (UVDSInjurySubsystem* Injury = World->GetSubsystem<UVDSInjurySubsystem>())
			{
				Injury->UnregisterMover(Shard->CollisionBox);
			}
			Shard->VisualMesh->SetCastShadow(false);
			Shard->ApplyMaterialOverride(TEXT("/Game/Materials/M_VDS_CrackedGlass.M_VDS_CrackedGlass"));
			OnDebrisSpawned.Broadcast(Shard);
		}
	}
}

void AVDSDestructibleVehicle::ResetVehicle(
	const FTransform& ResetTransform,
	float InitialSpeedMps,
	EVDSVehicleCategory InCategory,
	bool bInAIControlled)
{
	SetActorTransform(ResetTransform, false, nullptr, ETeleportType::TeleportPhysics);
	ConfigureVehicle(InCategory, BodyPaintColour, bInAIControlled, InitialSpeedMps, static_cast<float>(ResetTransform.GetLocation().Y),
		InCategory == VehicleCategory ? MeshVariant : 0);
	SetDesiredHeading(static_cast<float>(ResetTransform.Rotator().Yaw), ResetTransform.GetLocation());
	if (!bStagingFrozen)
	{
		ChassisBox->SetPhysicsLinearVelocity(ResetTransform.GetRotation().GetForwardVector() * (InitialSpeedMps * 100.0f));
		ChassisBox->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		LastTickVelocity = ResetTransform.GetRotation().GetForwardVector() * (InitialSpeedMps * 100.0f);
	}
	if (SoftBody)
	{
		SoftBody->ForgetMotion();
	}
	ThrottleInput = 0.0f;
	SteerInput = 0.0f;
	bHandbrake = false;
	bBoost = false;
	bYieldedToPhysics = false;
}

void AVDSDestructibleVehicle::SetCameraMode(EVDSCameraMode NewMode)
{
	ActiveCameraMode = NewMode;
	ChaseCamera->SetActive(NewMode == EVDSCameraMode::ThirdPerson);
	FirstPersonCamera->SetActive(NewMode == EVDSCameraMode::FirstPerson);
	ExteriorCamera->SetActive(NewMode == EVDSCameraMode::ExteriorOrbit);
	if (UVDSDriverMeshComponent* DriverComp = FindComponentByClass<UVDSDriverMeshComponent>())
	{
		DriverComp->SetFirstPersonHidden(NewMode == EVDSCameraMode::FirstPerson);
	}
}

void AVDSDestructibleVehicle::CycleCameraMode()
{
	const uint8 Next = (static_cast<uint8>(ActiveCameraMode) + 1) % 3;
	SetCameraMode(static_cast<EVDSCameraMode>(Next));
}

void AVDSDestructibleVehicle::AddCameraOrbitInput(float YawDelta, float PitchDelta)
{
	USpringArmComponent* ActiveArm = (ActiveCameraMode == EVDSCameraMode::ExteriorOrbit) ? ExteriorSpringArm.Get() : ChaseSpringArm.Get();
	if (ActiveArm)
	{
		FRotator Rot = ActiveArm->GetRelativeRotation();
		Rot.Yaw += YawDelta * 2.2f;
		Rot.Pitch = FMath::Clamp(Rot.Pitch - PitchDelta * 1.8f, -60.0f, 15.0f);
		ActiveArm->SetRelativeRotation(Rot);
	}
}

float AVDSDestructibleVehicle::GetSpeedKmh() const
{
	return ChassisBox ? (ChassisBox->GetPhysicsLinearVelocity().Size() * 0.036f) : 0.0f;
}

float AVDSDestructibleVehicle::GetDamagePercent() const
{
	if (SoftBody)
	{
		return SoftBody->GetDamageRatio() * 100.0f;
	}
	return DeformationComponent ? (DeformationComponent->GetTotalDamageRatio() * 100.0f) : 0.0f;
}
