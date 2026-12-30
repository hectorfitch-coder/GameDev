#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VDSTypes.h"
#include "VDSHighwayArena.generated.h"

class ADirectionalLight;
class AExponentialHeightFog;
class ASkyLight;
class AVDSDebrisPiece;
class AVDSDestructibleVehicle;
class UBoxComponent;
class UProceduralMeshComponent;

/**
 * Procedurally constructs Pileup Lab's fictional 4-lane closed-course highway testbed
 * (600 m road deck, dashed lane markings, concrete Jersey barriers, overhead gantries,
 * destructible water barrels, and weather lighting), owns spawned vehicles and pooled debris,
 * and supports instant reset, runtime scenario editing, and JSON save/load.
 */
UCLASS()
class VDSSCENARIOEDITOR_API AVDSHighwayArena : public AActor
{
	GENERATED_BODY()

public:
	AVDSHighwayArena();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UProceduralMeshComponent> RoadVisualMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UBoxComponent> RoadCollision;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UBoxComponent> LeftBarrierCollision;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UBoxComponent> RightBarrierCollision;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Scenario")
	int32 ActiveVehicleCount = 10;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Environment")
	EVDSWeatherCondition ActiveWeather = EVDSWeatherCondition::Clear;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Environment")
	float ActiveRoadFriction = 0.92f;

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	AVDSDestructibleVehicle* BuildScenario(int32 VehicleCount = 10);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	void ResetAllVehiclesAndDebris();

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	AVDSDestructibleVehicle* SpawnEditorVehicleAt(const FVector& WorldLoc, float YawDeg, EVDSVehicleCategory Category);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	bool RemoveNearestVehicle(const FVector& WorldLoc, float MaxDistanceCm = 600.0f);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	void CycleWeather();

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	void ApplyWeather(EVDSWeatherCondition Weather);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	bool SaveQuickScenario();

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	bool LoadQuickScenario();

	UFUNCTION(BlueprintPure, Category = "PileupLab|Scenario")
	AVDSDestructibleVehicle* GetPlayerVehicle() const { return PlayerVehicle.Get(); }

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION()
	void HandleDebrisSpawned(AVDSDebrisPiece* Piece);

	void BuildHighwayGeometry();
	void BuildRoadsideBarrels();
	void EnsureLightingActors();
	void ClearVehicles();
	void ClearDebris();
	void SpawnFleetFromSubsystem();

	static FLinearColor PaintColourForIndex(int32 Index, EVDSVehicleCategory Category);

	static constexpr float RoadLengthCm = 60000.0f; // 600 m fictional closed-course highway
	static constexpr float RoadWidthCm = 1600.0f;   // 4 lanes x 3.6 m + shoulders
	static constexpr int32 MaxPooledDebris = 220;

	UPROPERTY()
	TArray<TObjectPtr<AVDSDestructibleVehicle>> SpawnedVehicles;

	UPROPERTY()
	TArray<TObjectPtr<AVDSDebrisPiece>> ActiveDebris;

	UPROPERTY()
	TWeakObjectPtr<AVDSDestructibleVehicle> PlayerVehicle;

	UPROPERTY()
	TWeakObjectPtr<ADirectionalLight> SunLight;

	UPROPERTY()
	TWeakObjectPtr<ASkyLight> SkyLight;

	UPROPERTY()
	TWeakObjectPtr<AExponentialHeightFog> HeightFog;
};
