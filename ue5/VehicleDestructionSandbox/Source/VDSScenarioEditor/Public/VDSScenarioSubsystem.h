#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VDSTypes.h"
#include "Core/ScenarioModel.h"
#include "VDSScenarioSubsystem.generated.h"

/**
 * Runtime scenario setup, JSON save/load, and instant reset subsystem.
 * Wraps the pure C++17 VDS::ScenarioState for deterministic editor/runtime state snapshots.
 */
UCLASS()
class VDSSCENARIOEDITOR_API UVDSScenarioSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "VDS|Scenario")
	void LoadDefaultHighwayScenario(int32 VehicleCount = 10);

	UFUNCTION(BlueprintCallable, Category = "VDS|Scenario")
	bool SaveScenarioToFile(const FString& SlotName);

	UFUNCTION(BlueprintCallable, Category = "VDS|Scenario")
	bool LoadScenarioFromFile(const FString& SlotName);

	/** Writes a staged scene to the slot, in the scenario format. */
	bool SaveSceneToFile(const FString& SlotName, const VDS::SavedScene& Scene, FString& OutError);
	/** Reads and checks a slot. False, with OutError saying why, if it is missing or damaged. */
	bool ReadSceneFile(const FString& SlotName, VDS::ScenarioData& OutData, FString& OutError) const;

	UFUNCTION(BlueprintCallable, Category = "VDS|Scenario")
	void CaptureResetSnapshot();

	UFUNCTION(BlueprintCallable, Category = "VDS|Scenario")
	void ResetScenario();

	UFUNCTION(BlueprintCallable, Category = "VDS|Scenario")
	void SetEnvironment(EVDSWeatherCondition Weather, float TimeOfDayHours, float RoadFriction);

	UFUNCTION(BlueprintPure, Category = "VDS|Scenario")
	FString ExportCurrentScenarioJson() const;

private:
	static FString ResolveScenarioPath(const FString& SlotName);

	VDS::ScenarioState State;
};
