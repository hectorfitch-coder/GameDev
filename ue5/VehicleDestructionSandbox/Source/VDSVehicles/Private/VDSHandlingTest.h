#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VDSTypes.h"
#include "VDSHandlingTest.generated.h"

class AVDSDestructibleVehicle;

/**
 * -VDSHandlingTest: puts the player's vehicles through road tests on an empty plate 10 km from the road, writes each
 * result to the log as [VDSHandling], and closes the game. Needs no graphics: add -nullrhi to run it fast.
 * -VDSHandlingLanes runs only the lane changes, for the car and the destructible SUV.
 * The same tests, without Unreal, are in tools/native-bench/test_car_handling.cpp.
 */
UCLASS()
class UVDSHandlingTestSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	enum class ETest : uint8 { Launch, Turn, LaneChange, LaneChangeLeft, Brake, Handbrake, Count };

	struct FRun
	{
		ETest Test = ETest::Turn;
		EVDSVehicleCategory Category = EVDSVehicleCategory::Car;
		bool bSoft = false;
		bool bNew = true;
		float Road = 0.92f;
		float Fps = 60.0f;
	};

	void PlanRuns();
	void Begin(const FRun& Run);
	/** Sets the keys for the next frame and takes the readings. True when the test is over. */
	bool Drive(const FRun& Run, float DeltaTime);
	void Report(const FRun& Run);

	UPROPERTY()
	TObjectPtr<AVDSDestructibleVehicle> Car;

	TArray<FRun> Runs;
	int32 Current = -1;
	int32 Failures = 0;
	float Waited = 0.0f;

	// Readings of the run under way.
	float Elapsed = 0.0f;
	int32 Frames = 0;
	float PeakDrift = 0.0f;
	float PeakLean = 0.0f;
	float StartYaw = 0.0f;
	float LastCourse = 0.0f;
	float CourseSum = 0.0f;
	float SpeedSum = 0.0f;
	float SumSeconds = 0.0f;
	float Settled = 0.0f;
	bool bMoving = false; // given its speed
	bool bBegun = false;
	FVector StartAt = FVector::ZeroVector;
};
