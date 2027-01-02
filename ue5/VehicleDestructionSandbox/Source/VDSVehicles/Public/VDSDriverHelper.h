#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Core/InjuryModel.h"
#include "VDSTypes.h"
#include "VDSDriverHelper.generated.h"

class USkeletalMeshComponent;
class UStaticMeshComponent;

/**
 * Lightweight seated driver visual component that mounts inside any vehicle cabin.
 * Uses CitySampleCrowd clothed upper-body skeletal meshes + Helmet_LOD5 static hair
 * + lightweight skin-toned head (zero 87 MB Groom heads, 100% DX11 SM5 & DX12 SM6 safe),
 * with automatic AnimStarterPack SK_Mannequin fallback.
 * Automatically hidden in FirstPerson camera mode via SetFirstPersonHidden(true).
 */
UCLASS(ClassGroup = (VDS), meta = (BlueprintSpawnableComponent))
class VDSVEHICLES_API UVDSDriverMeshComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UVDSDriverMeshComponent();

	UFUNCTION(BlueprintCallable, Category = "VDS|Driver")
	void ConfigureForVehicleCategory(EVDSVehicleCategory Category, int32 VariantSeed = 0);

	UFUNCTION(BlueprintCallable, Category = "VDS|Driver")
	void SetFirstPersonHidden(bool bHidden);

	/** Convenience factory that attaches and registers a seated driver onto any vehicle's chassis root. */
	UFUNCTION(BlueprintCallable, Category = "VDS|Driver")
	static UVDSDriverMeshComponent* AttachDriverToVehicle(
		AActor* VehicleActor,
		USceneComponent* InParentComponent,
		EVDSVehicleCategory Category,
		int32 VariantSeed = 0);

	/** Computes clean cabin driver-seat local offset (cm) for each vehicle category. */
	static FVector GetCabinSeatOffsetForCategory(EVDSVehicleCategory Category);

	/** A belted driver's injuries from the car's own change of speed and the crush at the seat. */
	void ApplyCrash(float DeltaVMps, float CabinCrushM);
	const VDS::InjuryModel& GetInjuries() const { return Injuries; }
	/** Null until the visuals are built. */
	USkeletalMeshComponent* GetBody() const { return BodyMeshComp; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	void BuildDriverVisuals(int32 VariantSeed);

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> BodyMeshComp;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> TopClothingComp;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> FaceMeshComp;

	/** A plain head, used only without the faces. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> HeadMeshComp;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> HairHelmetComp;

	UPROPERTY(Transient)
	bool bVisualsBuilt = false;

	VDS::InjuryModel Injuries;
	FVector SeatedLocation = FVector::ZeroVector;
	FRotator SeatedRotation = FRotator::ZeroRotator;
	float SlumpAlpha = 0.0f;
};
