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

UENUM(BlueprintType)
enum class EVDSCrashPropType : uint8
{
	LaunchRamp        UMETA(DisplayName = "Launch Ramp"),
	ConcreteBlockade  UMETA(DisplayName = "Concrete Blockade"),
	HazardDrumCluster UMETA(DisplayName = "Hazard Drum Cluster")
};

UENUM(BlueprintType)
enum class EVDSStagingBrush : uint8
{
	Car               UMETA(DisplayName = "Car"),
	SUV               UMETA(DisplayName = "SUV"),
	Van               UMETA(DisplayName = "Van"),
	Bus               UMETA(DisplayName = "Bus"),
	Lorry             UMETA(DisplayName = "Lorry"),
	LaunchRamp        UMETA(DisplayName = "Launch Ramp"),
	ConcreteBlockade  UMETA(DisplayName = "Concrete Blockade"),
	HazardDrumCluster UMETA(DisplayName = "Hazard Drum Cluster")
};

UENUM(BlueprintType)
enum class EVDSCrashPreset : uint8
{
	HighwayPileup15   UMETA(DisplayName = "Highway Pileup (15)"),
	RushHourGridlock30 UMETA(DisplayName = "Rush-Hour Gridlock (30)"),
	OncomingHeadOn40  UMETA(DisplayName = "Oncoming Head-On (40)"),
	MegaConvoyRamps55 UMETA(DisplayName = "Mega Convoy & Ramps (55)"),
	StressPileup100   UMETA(DisplayName = "Stress Pileup (100)"),
	JunctionTBone     UMETA(DisplayName = "Junction T-Bone"),
	SlipRoadMerge     UMETA(DisplayName = "Slip-Road Merge")
};

UENUM(BlueprintType)
enum class EVDSTimeOfDay : uint8
{
	Noon       UMETA(DisplayName = "Noon"),
	GoldenHour UMETA(DisplayName = "Golden Hour"),
	Dusk       UMETA(DisplayName = "Dusk"),
	Midnight   UMETA(DisplayName = "Midnight")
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
