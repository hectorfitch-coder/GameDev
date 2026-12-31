#include "VDSDestructibleVehicle.h"
#include "VDSDebrisPiece.h"
#include "VDSDeformationComponent.h"
#include "Core/DeformationLattice.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

AVDSDestructibleVehicle::AVDSDestructibleVehicle()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessAI = EAutoPossessAI::Disabled;

	ChassisBox = CreateDefaultSubobject<UBoxComponent>(TEXT("ChassisBox"));
	ChassisBox->InitBoxExtent(FVector(225.0f, 92.5f, 52.0f));
	ChassisBox->SetCollisionProfileName(TEXT("PhysicsActor"));
	ChassisBox->SetSimulatePhysics(true);
	ChassisBox->SetEnableGravity(true);
	ChassisBox->SetNotifyRigidBodyCollision(true);
	ChassisBox->SetLinearDamping(0.08f);
	ChassisBox->SetAngularDamping(0.55f);
	SetRootComponent(ChassisBox);

	BodyMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(ChassisBox);
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyMesh->bUseAsyncCooking = false;

	WheelMeshes.SetNum(4);
	for (int32 i = 0; i < 4; ++i)
	{
		const FName WheelName(*FString::Printf(TEXT("WheelMesh_%d"), i));
		WheelMeshes[i] = CreateDefaultSubobject<UProceduralMeshComponent>(WheelName);
		WheelMeshes[i]->SetupAttachment(ChassisBox);
		WheelMeshes[i]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		WheelMeshes[i]->bUseAsyncCooking = false;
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

	ChassisBox->OnComponentHit.AddDynamic(this, &AVDSDestructibleVehicle::HandleChassisHit);
	if (DeformationComponent)
	{
		DeformationComponent->OnPanelDetached.AddDynamic(this, &AVDSDestructibleVehicle::HandlePanelDetached);
		DeformationComponent->OnGlassShattered.AddDynamic(this, &AVDSDestructibleVehicle::HandleGlassShattered);
	}

	ConfigureVehicle(VehicleCategory, BodyPaintColour, bAIControlled, TargetCruiseSpeedMps, LaneCenterYCm);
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
		BodyMesh->SetMaterial(1, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_CarGlass.M_VDS_CarGlass")));
		BodyMesh->SetMaterial(2, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_Rubber.M_VDS_Rubber")));
		BodyMesh->SetMaterial(3, LoadVDSMaterial(TEXT("/Game/Materials/M_VDS_Emissive.M_VDS_Emissive")));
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

void AVDSDestructibleVehicle::ConfigureVehicle(
	EVDSVehicleCategory InCategory,
	const FLinearColor& InPaintColour,
	bool bInAIControlled,
	float InCruiseSpeedMps,
	float InLaneYCm)
{
	VehicleCategory = InCategory;
	BodyPaintColour = InPaintColour;
	bAIControlled = bInAIControlled;
	TargetCruiseSpeedMps = InCruiseSpeedMps;
	LaneCenterYCm = InLaneYCm;
	bYieldedToPhysics = false;

	const VDS::VehicleSpec Spec = VDS::GetVehicleSpec(static_cast<VDS::VehicleCategory>(static_cast<uint8>(InCategory)));
	// Core spec uses (X=Width, Y=Height, Z=Length) in metres; UE uses (X=Length, Y=Width, Z=Height) in cm.
	ChassisDimensionsCm = FVector(Spec.DimensionsMeters.z * 100.0f, Spec.DimensionsMeters.x * 100.0f, Spec.DimensionsMeters.y * 100.0f);
	ChassisMassKg = Spec.MassKg;

	switch (InCategory)
	{
	case EVDSVehicleCategory::Car:   WheelRadiusCm = 34.0f; WheelWidthCm = 22.0f; SuspensionRestLengthCm = 44.0f; break;
	case EVDSVehicleCategory::SUV:   WheelRadiusCm = 40.0f; WheelWidthCm = 26.0f; SuspensionRestLengthCm = 52.0f; break;
	case EVDSVehicleCategory::Van:   WheelRadiusCm = 38.0f; WheelWidthCm = 25.0f; SuspensionRestLengthCm = 50.0f; break;
	case EVDSVehicleCategory::Bus:   WheelRadiusCm = 52.0f; WheelWidthCm = 32.0f; SuspensionRestLengthCm = 58.0f; break;
	case EVDSVehicleCategory::Lorry: WheelRadiusCm = 56.0f; WheelWidthCm = 34.0f; SuspensionRestLengthCm = 62.0f; break;
	}

	const FVector BoxHalf(ChassisDimensionsCm.X * 0.5f, ChassisDimensionsCm.Y * 0.5f, ChassisDimensionsCm.Z * 0.42f);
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
		if (WheelMeshes[i])
		{
			WheelMeshes[i]->SetVisibility(true);
		}
	}

	ChaseSpringArm->TargetArmLength = FMath::Max(680.0f, ChassisDimensionsCm.X * 1.55f);
	ChaseSpringArm->SocketOffset = FVector(0.0f, 0.0f, FMath::Max(190.0f, ChassisDimensionsCm.Z * 1.15f));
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

	if (DeformationComponent)
	{
		DeformationComponent->VehicleCategory = InCategory;
		DeformationComponent->ResetDeformation();
	}

	RebuildBodyAndWheelMeshes();
}

void AVDSDestructibleVehicle::RebuildBodyAndWheelMeshes()
{
	BodyMesh->ClearAllMeshSections();
	BuildSubdividedBoxSections(ChassisDimensionsCm);
	ApplyBodyMaterial();

	if (DeformationComponent)
	{
		DeformationComponent->BindAllDeformableProceduralMeshSections(BodyMesh);
	}

	for (int32 i = 0; i < 4; ++i)
	{
		if (WheelMeshes[i])
		{
			BuildWheelCylinder(WheelMeshes[i], WheelRadiusCm, WheelWidthCm);
			WheelMeshes[i]->SetRelativeLocation(WheelLocalOffsets[i] - FVector(0, 0, WheelRadiusCm * 0.35f));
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

		// Shift body up slightly relative to ChassisBox so tyres sit visibly underneath.
		Out.Z += HZ * 0.10f;
		return Out;
	};

	auto ClassifyQuad = [&](const FVector& P, const FVector& Normal, FLinearColor& OutCol) -> int32
	{
		const float Ux = (P.X + HX) / FMath::Max(Dim.X, 1.0f);
		const float Uy = FMath::Abs(P.Y) / FMath::Max(HY, 1.0f);
		const float Uz = (P.Z + HZ) / FMath::Max(Dim.Z, 1.0f);

		// Section 3: Emissive headlights (front) & taillights (rear).
		if (Normal.X > 0.6f && Uz > 0.18f && Uz < 0.46f && Uy > 0.52f)
		{
			OutCol = FLinearColor(1.0f, 0.94f, 0.72f);
			return 3;
		}
		if (Normal.X < -0.6f && Uz > 0.20f && Uz < 0.48f && Uy > 0.52f)
		{
			OutCol = FLinearColor(1.0f, 0.06f, 0.04f);
			return 3;
		}

		// Section 2: Matte rubber lower trim / bumpers / underbody.
		if (Uz < 0.19f || Normal.Z < -0.5f)
		{
			OutCol = FLinearColor(0.08f, 0.08f, 0.09f);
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

void AVDSDestructibleVehicle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bStagingFrozen)
	{
		return;
	}

	if (bAIControlled)
	{
		UpdateAICruise();
	}
	UpdateSuspensionAndDrive(DeltaSeconds);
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
}

void AVDSDestructibleVehicle::SetDesiredHeading(float InYawDeg, const FVector& InLaneOrigin)
{
	DesiredHeadingYawDeg = InYawDeg;
	LaneOriginWorld = InLaneOrigin;
}

void AVDSDestructibleVehicle::SetHeadlightsEnabled(bool bEnabled, float Intensity)
{
	if (LeftHeadlight)
	{
		LeftHeadlight->SetIntensity(Intensity);
		LeftHeadlight->SetVisibility(bEnabled);
	}
	if (RightHeadlight)
	{
		RightHeadlight->SetIntensity(Intensity);
		RightHeadlight->SetVisibility(bEnabled);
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
	ThrottleInput = (SpeedError > 0.4f) ? FMath::Clamp(SpeedError * 0.16f, 0.0f, 1.0f) : ((SpeedError < -1.5f) ? -0.4f : 0.22f);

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
	UWorld* World = GetWorld();
	if (!World || !ChassisBox->IsSimulatingPhysics())
	{
		return;
	}

	const FTransform T = ChassisBox->GetComponentTransform();
	const FVector Up = T.GetUnitAxis(EAxis::Z);
	const FVector Fwd = T.GetUnitAxis(EAxis::X);
	const FVector Right = T.GetUnitAxis(EAxis::Y);

	const float Mass = ChassisMassKg;
	const float SpringK = Mass * 22.0f;
	const float DamperC = Mass * 4.2f;
	const float MaxTraceLen = SuspensionRestLengthCm + WheelRadiusCm;
	const float DriveAccelBase = (VehicleCategory == EVDSVehicleCategory::Bus || VehicleCategory == EVDSVehicleCategory::Lorry) ? 820.0f : 1480.0f;
	const float EffectiveAccel = bBoost ? DriveAccelBase * 2.15f : DriveAccelBase;
	const float LateralGrip = (bHandbrake ? 1.8f : 7.8f) * FMath::Clamp(RoadFrictionMultiplier, 0.25f, 1.25f);

	int32 GroundedWheels = 0;
	const float ForwardSpeedCm = FVector::DotProduct(ChassisBox->GetPhysicsLinearVelocity(), Fwd);
	WheelSpinDegrees += (ForwardSpeedCm * DeltaSeconds / FMath::Max(WheelRadiusCm, 10.0f)) * (180.0f / PI);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(VDSSuspension), false, this);

	for (int32 i = 0; i < 4; ++i)
	{
		if (!bWheelAttached[i])
		{
			continue;
		}

		const FVector AnchorWorld = T.TransformPosition(WheelLocalOffsets[i]);
		const FVector TraceEnd = AnchorWorld - Up * MaxTraceLen;

		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, AnchorWorld, TraceEnd, ECC_Visibility, Params))
		{
			++GroundedWheels;
			const float CurrentLen = Hit.Distance - WheelRadiusCm;
			const float Compression = FMath::Clamp(SuspensionRestLengthCm - CurrentLen, 0.0f, SuspensionRestLengthCm);

			const FVector PointVel = ChassisBox->GetPhysicsLinearVelocityAtPoint(AnchorWorld);
			const float VelAlongUp = FVector::DotProduct(PointVel, Up);
			const float SpringForce = FMath::Max(0.0f, Compression * SpringK - VelAlongUp * DamperC);
			ChassisBox->AddForceAtLocation(Up * SpringForce, AnchorWorld);

			// Lateral tyre friction prevents sliding sideways.
			const float LatVel = FVector::DotProduct(PointVel, Right);
			const float LatForce = -LatVel * (Mass * 0.25f) * LateralGrip;
			ChassisBox->AddForceAtLocation(Right * LatForce, AnchorWorld);

			// Drive/brake force along forward axis.
			if (FMath::Abs(ThrottleInput) > 0.02f)
			{
				const float DriveForce = ThrottleInput * EffectiveAccel * (Mass * 0.25f) * FMath::Clamp(RoadFrictionMultiplier, 0.35f, 1.2f);
				ChassisBox->AddForceAtLocation(Fwd * DriveForce, AnchorWorld);
			}
			else if (bHandbrake)
			{
				const float BrakeForce = -ForwardSpeedCm * (Mass * 0.25f) * 3.5f;
				ChassisBox->AddForceAtLocation(Fwd * BrakeForce, AnchorWorld);
			}

			if (WheelMeshes[i])
			{
				WheelMeshes[i]->SetRelativeLocation(WheelLocalOffsets[i] - FVector(0.0f, 0.0f, FMath::Max(0.0f, Hit.Distance - WheelRadiusCm)));
				const float SteerYaw = (i < 2) ? (SteerInput * 26.0f) : 0.0f;
				WheelMeshes[i]->SetRelativeRotation(FRotator(-WheelSpinDegrees, SteerYaw, 0.0f));
			}
		}
		else if (WheelMeshes[i])
		{
			WheelMeshes[i]->SetRelativeLocation(WheelLocalOffsets[i] - FVector(0.0f, 0.0f, SuspensionRestLengthCm));
			const float SteerYaw = (i < 2) ? (SteerInput * 26.0f) : 0.0f;
			WheelMeshes[i]->SetRelativeRotation(FRotator(-WheelSpinDegrees, SteerYaw, 0.0f));
		}
	}

	if (GroundedWheels > 0 && bBoost && ThrottleInput > 0.2f)
	{
		// Nitro Ram Overdrive helps hero SUVs/Lorries reach 150-190 km/h for massive pileups.
		ChassisBox->AddForce(Fwd * (Mass * 420.0f));
	}

	if (GroundedWheels > 0 && FMath::Abs(SteerInput) > 0.01f && FMath::Abs(ForwardSpeedCm) > 40.0f)
	{
		const float DirSign = (ForwardSpeedCm >= 0.0f) ? 1.0f : -1.0f;
		const float SpeedScale = FMath::Clamp(FMath::Abs(ForwardSpeedCm) / 900.0f, 0.25f, 1.0f);
		const float TurnStrength = (VehicleCategory == EVDSVehicleCategory::Bus || VehicleCategory == EVDSVehicleCategory::Lorry) ? 1.7f : 2.9f;
		ChassisBox->AddTorqueInRadians(Up * (SteerInput * DirSign * SpeedScale * TurnStrength * Mass * 180000.0f));
	}
}

void AVDSDestructibleVehicle::HandleChassisHit(
	UPrimitiveComponent* /*HitComponent*/,
	AActor* OtherActor,
	UPrimitiveComponent* /*OtherComp*/,
	FVector NormalImpulse,
	const FHitResult& Hit)
{
	if (bStagingFrozen)
	{
		return;
	}

	if (NormalImpulse.Size() * 0.01f > 1300.0f)
	{
		bYieldedToPhysics = true;
		if (DeformationComponent)
		{
			DeformationComponent->ApplyWorldImpact(Hit.ImpactPoint, NormalImpulse, 1.15f);
		}
	}

	// Nitro Ram Overdrive punch-through creates bigger multi-car chain reactions.
	if (!bAIControlled && bBoost && GetSpeedKmh() > 65.0f)
	{
		if (AVDSDestructibleVehicle* OtherVeh = Cast<AVDSDestructibleVehicle>(OtherActor))
		{
			if (OtherVeh->ChassisBox && OtherVeh->ChassisBox->IsSimulatingPhysics())
			{
				const float MassRatio = FMath::Clamp(ChassisMassKg / FMath::Max(OtherVeh->ChassisMassKg, 800.0f), 0.45f, 2.2f);
				const FVector RamVel = GetActorForwardVector() * (780.0f * MassRatio) + FVector(0.0f, 0.0f, 260.0f * MassRatio);
				OtherVeh->bYieldedToPhysics = true;
				OtherVeh->ChassisBox->AddImpulse(RamVel, NAME_None, true);
				if (OtherVeh->DeformationComponent)
				{
					OtherVeh->DeformationComponent->ApplyWorldImpact(Hit.ImpactPoint, NormalImpulse * 1.45f, 1.35f);
				}
				// Preserve slight forward punch so the player ploughs through the queue.
				ChassisBox->AddImpulse(GetActorForwardVector() * 190.0f, NAME_None, true);
			}
		}
	}
}

void AVDSDestructibleVehicle::HandlePanelDetached(FName PartName, FVector LocalReleasePos, FVector ImpulseVel)
{
	UWorld* World = GetWorld();
	if (!World) return;

	const FTransform T = ChassisBox->GetComponentTransform();
	const FVector SpawnLoc = T.TransformPosition(LocalReleasePos) + FVector(0, 0, 28.0f);
	const FVector WorldVel = ChassisBox->GetPhysicsLinearVelocity() + T.TransformVectorNoScale(ImpulseVel);

	const FString NameStr = PartName.ToString();
	const bool bIsWheel = NameStr.Contains(TEXT("Wheel"));
	if (bIsWheel)
	{
		int32 WheelIdx = -1;
		if (NameStr.Contains(TEXT("FrontLeft"))) WheelIdx = 0;
		else if (NameStr.Contains(TEXT("FrontRight"))) WheelIdx = 1;
		else if (NameStr.Contains(TEXT("RearLeft"))) WheelIdx = 2;
		else if (NameStr.Contains(TEXT("RearRight"))) WheelIdx = 3;
		if (WheelIdx >= 0 && WheelIdx < 4)
		{
			bWheelAttached[WheelIdx] = false;
			if (WheelMeshes[WheelIdx]) WheelMeshes[WheelIdx]->SetVisibility(false);
		}
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AVDSDebrisPiece* Piece = World->SpawnActor<AVDSDebrisPiece>(SpawnLoc, T.Rotator(), Params))
	{
		if (bIsWheel)
		{
			Piece->InitialiseCylinderDebris(WheelRadiusCm, WheelWidthCm, FLinearColor(0.08f, 0.08f, 0.09f), 22.0f, WorldVel, FVector(220, 480, 140));
		}
		else
		{
			const FVector HalfSize = NameStr.Contains(TEXT("Bumper"))
				? FVector(16.0f, ChassisDimensionsCm.Y * 0.44f, 14.0f)
				: (NameStr.Contains(TEXT("Bonnet")) ? FVector(52.0f, 64.0f, 6.0f) : FVector(46.0f, 8.0f, 34.0f));
			Piece->InitialiseDebris(HalfSize, BodyPaintColour * 0.85f, 16.0f, WorldVel, FVector(180, -240, 190));
		}
		OnDebrisSpawned.Broadcast(Piece);
	}
}

void AVDSDestructibleVehicle::HandleGlassShattered(FName /*PaneName*/, FVector LocalCentre)
{
	UWorld* World = GetWorld();
	if (!World) return;

	const FTransform T = ChassisBox->GetComponentTransform();
	const FVector BaseLoc = T.TransformPosition(LocalCentre);
	const FVector BaseVel = ChassisBox->GetPhysicsLinearVelocity();

	for (int32 s = 0; s < 7; ++s)
	{
		const FVector Jitter(FMath::FRandRange(-25.0f, 25.0f), FMath::FRandRange(-35.0f, 35.0f), FMath::FRandRange(10.0f, 35.0f));
		const FVector Vel = BaseVel + FVector(FMath::FRandRange(-280.0f, 280.0f), FMath::FRandRange(-280.0f, 280.0f), FMath::FRandRange(120.0f, 380.0f));
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AVDSDebrisPiece* Shard = World->SpawnActor<AVDSDebrisPiece>(BaseLoc + Jitter, FRotator(FMath::FRandRange(0.0f, 180.0f), FMath::FRandRange(0.0f, 180.0f), 0.0f), Params))
		{
			Shard->InitialiseDebris(FVector(12.0f, 9.0f, 2.0f), FLinearColor(0.55f, 0.78f, 0.92f), 1.5f, Vel, FVector(320, 410, -260));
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
	ConfigureVehicle(InCategory, BodyPaintColour, bInAIControlled, InitialSpeedMps, static_cast<float>(ResetTransform.GetLocation().Y));
	SetDesiredHeading(static_cast<float>(ResetTransform.Rotator().Yaw), ResetTransform.GetLocation());
	if (!bStagingFrozen)
	{
		ChassisBox->SetPhysicsLinearVelocity(ResetTransform.GetRotation().GetForwardVector() * (InitialSpeedMps * 100.0f));
		ChassisBox->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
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
	return DeformationComponent ? (DeformationComponent->GetTotalDamageRatio() * 100.0f) : 0.0f;
}
