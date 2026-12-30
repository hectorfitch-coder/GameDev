#pragma once

#include "CoreMinimal.h"
#include "VDSTypes.generated.h"

UENUM(BlueprintType)
enum class EVDSVehicleCategory : uint8
{
	Car     UMETA(DisplayName = "Car"),
	SUV     UMETA(DisplayName = "SUV"),
	Van     UMETA(DisplayName = "Van"),
	Bus     UMETA(DisplayName = "Bus"),
	Lorry   UMETA(DisplayName = "Lorry")
};

UENUM(BlueprintType)
enum class EVDSWeatherCondition : uint8
{
	Clear    UMETA(DisplayName = "Clear"),
	Overcast UMETA(DisplayName = "Overcast"),
	Rain     UMETA(DisplayName = "Rain"),
	Fog      UMETA(DisplayName = "Fog")
};

UENUM(BlueprintType)
enum class EVDSGamePhase : uint8
{
	ScenarioSetup     UMETA(DisplayName = "Scenario Setup"),
	Driving           UMETA(DisplayName = "Driving"),
	PhysicsSimulation UMETA(DisplayName = "Physics Simulation"),
	ResultsAndReplay  UMETA(DisplayName = "Results & Replay")
};

UENUM(BlueprintType)
enum class EVDSCameraMode : uint8
{
	FirstPerson   UMETA(DisplayName = "First Person"),
	ThirdPerson   UMETA(DisplayName = "Third Person"),
	ExteriorOrbit UMETA(DisplayName = "Exterior Orbit"),
	FreeSpectator UMETA(DisplayName = "Free Spectator")
};

// Fictional property-damage telemetry (explicitly no human injury or fatality metrics).
USTRUCT(BlueprintType)
struct VDSCORE_API FVDSDamageTelemetry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Scoring")
	double TotalPropertyDamage = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Scoring")
	double ChainBonusScore = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Scoring")
	int32 VehiclesDamaged = 0;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Scoring")
	int32 DetachedParts = 0;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Scoring")
	int32 ShatteredGlassPanes = 0;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Scoring")
	int32 CurrentCombo = 0;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Scoring")
	int32 PeakCombo = 0;
};

// Transport-agnostic JSON command envelope shared between native UI, Pixel Streaming, and future Wasm/WebGPU.
USTRUCT(BlueprintType)
struct VDSCORE_API FVDSCommandEnvelope
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "VDS|Protocol")
	FString Command;

	UPROPERTY(BlueprintReadWrite, Category = "VDS|Protocol")
	FString PayloadJson;
};
