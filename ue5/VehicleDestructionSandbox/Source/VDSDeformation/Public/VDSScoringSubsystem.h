#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VDSTypes.h"
#include "Core/ChainReactionScorer.h"
#include "VDSScoringSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnVDSTelemetryUpdated, const FVDSDamageTelemetry&, Telemetry);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnVDSScoreEvent, const VDS::CollisionScoreEvent&);

/**
 * World subsystem wrapping the pure C++17 VDS::ChainReactionScorer.
 * Tracks fictional property damage, detached parts, glass shatter, debris, and cascade combos.
 * Explicitly models NO human injury or fatality metrics.
 */
UCLASS()
class VDSDEFORMATION_API UVDSScoringSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "VDS|Scoring")
	FOnVDSTelemetryUpdated OnTelemetryUpdated;

	/** Each damage event as it is recorded. */
	FOnVDSScoreEvent OnScoreEvent;

	UFUNCTION(BlueprintCallable, Category = "VDS|Scoring")
	void RecordCollisionDamage(
		int32 VehicleId,
		double BasePropertyValue,
		float AddedDamageRatio,
		int32 DetachedPartsCount,
		int32 ShatteredGlassCount,
		int32 DebrisPiecesCount,
		float TimeSeconds);

	UFUNCTION(BlueprintCallable, Category = "VDS|Scoring")
	void ResetScoring();

	/** A new vehicle has come that may have the id of one taken away. */
	void ForgetVehicle(uint32 VehicleId) { Scorer.ForgetVehicle(VehicleId); }

	UFUNCTION(BlueprintPure, Category = "VDS|Scoring")
	FVDSDamageTelemetry GetDamageTelemetry() const;

private:
	VDS::ChainReactionScorer Scorer{ 2.5f };
};
