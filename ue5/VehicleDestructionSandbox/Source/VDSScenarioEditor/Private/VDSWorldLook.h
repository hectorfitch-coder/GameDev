// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "VDSTypes.h"
#include "VDSWorldLook.generated.h"

class AVDSDestructibleVehicle;
class AVolumetricCloud;
class UDirectionalLightComponent;
class UMaterialInstanceDynamic;
class UProceduralMeshComponent;
class USceneCaptureComponent2D;
class USkyLightComponent;
class USpotLightComponent;
class UStaticMeshComponent;
class UTextureRenderTarget2D;
struct FPostProcessSettings;

/** What the arena tells the look of the world each time the weather, the time of day or a setting changes. */
struct FVDSLookInput
{
	EVDSTimeOfDay Time = EVDSTimeOfDay::GoldenHour;
	EVDSWeatherCondition Weather = EVDSWeatherCondition::Clear;
	float Wetness = 0.0f;
	UDirectionalLightComponent* Sun = nullptr;
	USkyLightComponent* SkyLight = nullptr; // with its strength and colour already set
	AVolumetricCloud* Clouds = nullptr;
	TConstArrayView<TObjectPtr<USpotLightComponent>> RoadLamps;
	TArray<UMaterialInstanceDynamic*> Roads;
};

/**
 * The photographed sky, soft shadows, light shafts, colour grade, motion blur, rain, tyre spray and the puddles' mirror.
 * The materials come from tools/assets/look/build_look_assets.py. Without them each part is left out.
 */
UCLASS()
class UVDSWorldLook : public UActorComponent
{
	GENERATED_BODY()

public:
	UVDSWorldLook();

	void Apply(const FVDSLookInput& Input);

	/** True once after a setting that Apply reads has changed. */
	bool SettingsChanged() const;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void ApplySky(const FVDSLookInput& Input);
	void ApplyLights(const FVDSLookInput& Input);
	void ApplyGroundLight(const FVDSLookInput& Input) const;
	void ApplyPicture(FPostProcessSettings& Settings) const;
	void ApplyRain();
	void BuildRain();
	void UpdateMirror(const FVector& Eye, const FRotator& Turn);
	void UpdateRain(const FVector& Eye);
	void SpawnTyreSpray(float DeltaTime, const FVector& Eye);
	void SetMirrorActive(bool bActive);

	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> SkyDome;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> SkyMaterial;
	UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> Rain;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> DropMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> SplashMaterial;
	UPROPERTY(Transient) TObjectPtr<USceneCaptureComponent2D> Mirror;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> MirrorPicture;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Roads;

	EVDSTimeOfDay Time = EVDSTimeOfDay::GoldenHour;
	EVDSWeatherCondition Weather = EVDSWeatherCondition::Clear;
	float Wetness = 0.0f;
	double RainClock = 0.0;
	float SprayWait = 0.0f;
	bool bMirrorActive = false;
	uint32 SettingsApplied = 0;
};
