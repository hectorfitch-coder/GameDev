#include "VDSVehiclePawn.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "VDSDeformationComponent.h"

AVDSVehiclePawn::AVDSVehiclePawn()
{
	ChaseSpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("ChaseSpringArm"));
	ChaseSpringArm->SetupAttachment(GetRootComponent());
	ChaseSpringArm->TargetArmLength = 720.0f;
	ChaseSpringArm->SocketOffset = FVector(0.0f, 0.0f, 180.0f);
	ChaseSpringArm->bEnableCameraLag = true;
	ChaseSpringArm->CameraLagSpeed = 6.5f;
	ChaseSpringArm->bUsePawnControlRotation = true;

	ChaseCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ChaseCamera"));
	ChaseCamera->SetupAttachment(ChaseSpringArm, USpringArmComponent::SocketName);

	FirstPersonCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FirstPersonCamera"));
	FirstPersonCamera->SetupAttachment(GetRootComponent());
	FirstPersonCamera->SetRelativeLocation(FVector(35.0f, -35.0f, 125.0f));
	FirstPersonCamera->SetActive(false);

	ExteriorCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ExteriorCamera"));
	ExteriorCamera->SetupAttachment(GetRootComponent());
	ExteriorCamera->SetRelativeLocation(FVector(-120.0f, 220.0f, 130.0f));
	ExteriorCamera->SetRelativeRotation(FRotator(-8.0f, -60.0f, 0.0f));
	ExteriorCamera->SetActive(false);

	DeformationComponent = CreateDefaultSubobject<UVDSDeformationComponent>(TEXT("DeformationComponent"));
}

void AVDSVehiclePawn::SetCameraMode(EVDSCameraMode NewMode)
{
	ActiveCameraMode = NewMode;
	ChaseCamera->SetActive(NewMode == EVDSCameraMode::ThirdPerson);
	FirstPersonCamera->SetActive(NewMode == EVDSCameraMode::FirstPerson);
	ExteriorCamera->SetActive(NewMode == EVDSCameraMode::ExteriorOrbit);
}

void AVDSVehiclePawn::CycleCameraMode()
{
	const uint8 Next = (static_cast<uint8>(ActiveCameraMode) + 1) % 3;
	SetCameraMode(static_cast<EVDSCameraMode>(Next));
}

void AVDSVehiclePawn::ResetVehicleState(const FTransform& ResetTransform)
{
	SetActorTransform(ResetTransform, false, nullptr, ETeleportType::TeleportPhysics);
	if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(GetRootComponent()))
	{
		Prim->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Prim->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	}
	if (DeformationComponent)
	{
		DeformationComponent->ResetDeformation();
	}
}
