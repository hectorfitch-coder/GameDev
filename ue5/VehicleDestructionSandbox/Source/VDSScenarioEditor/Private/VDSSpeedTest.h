// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VDSSpeedTest.generated.h"

class ACameraActor;
class AVDSDestructibleVehicle;
class AVDSSandboxPlayerController;
class UStreamableRenderAsset;

/**
 * -VDSSpeedTest: measures the game on this PC with nobody at the controls, writes Saved/SpeedTest/*.txt and exits.
 * First the parked 30 car layout, once for each graphics change on its own, so that the cost of each is known.
 * Then the player's car is sent into that traffic, to measure a crash.
 * -VDSSpeedTestRows=1,2,9 runs only those rows of the table.
 * -VDSSpeedTestShot also saves a picture of each row and of the crash.
 * -VDSSpeedTestTextures logs every texture and mesh that loads or drops detail during the crash. It slows the frames a little.
 * -VDSSpeedTestCrashes=0,1,63 has one crash for each number, with vds.CrashSkip set to it, and lists the longest frames
 * near each first hit. With -VDSSpeedTestRows=99 there are only crashes. The first one in a run is also the first ever.
 * -VDSSpeedTestDistances=8,25,60 also takes a picture of the nearest parked car from each of these distances in metres, for every row.
 * -VDSSpeedTestFilm takes pictures throughout the first hit of each crash, which slows those frames.
 * -VDSSpeedTestRehit drives into the first wreck again once it has come to rest, and reports its damage before and after.
 * The last three need -VDSSpeedTestShot for their pictures.
 * -VDSSpeedTestKeepSettings starts every row from the launcher's settings, for PCs too slow for Maximum.
 */
UCLASS()
class UVDSSpeedTestSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static bool IsRequested();

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableWhenPaused() const override { return true; } // a pause must not leave the test waiting for ever

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FSample
	{
		float FrameMs = 0.0f;
		float GameMs = 0.0f;
		float RenderMs = 0.0f;
		float RhiMs = 0.0f;
		float GpuMs = 0.0f;
		int32 DrawCalls = 0;
		int32 VerticesMade = 0;
		int32 VerticesSent = 0;
	};

	enum class EStep : uint8 { Load, Settle, Measure, CrashSettle, Crash, Rehit, Exit, Done };
	enum class ERehit : uint8 { Rest, Place, Drive, Saved };

	void BeginRow(AVDSSandboxPlayerController& Player);
	void EndRow();
	void BeginCrash(AVDSSandboxPlayerController& Player);
	/** Goes on to the next crash, or finishes. */
	void EndCrash(AVDSSandboxPlayerController& Player);
	/** Sends the player's car into the first wreck a second time. */
	void TickRehit(AVDSSandboxPlayerController& Player, double Elapsed);
	/** The longest frames from just before the first hit until three seconds after it. */
	void AddLongestFrames();
	bool TakeShot(const FString& Name);
	/** With -VDSSpeedTestCsv: a file for each row and crash with the time of every part of the game and render threads.
	 *  Writing it takes time too, so compare such a run only with others like it. */
	void StartCsv(const FString& Name);
	/** True while the file is still being closed. */
	bool StopCsv();
	AVDSDestructibleVehicle* FindNearestTraffic(const FVector& From) const;
	/** The player's usual view. */
	void SetUsualView(AVDSSandboxPlayerController& Player);
	/** Looks at the nearest parked car from this far away, or at its driver from close by when it is 0. */
	void SetCarView(AVDSSandboxPlayerController& Player, float DistanceCm);
	void BuildScene(AVDSSandboxPlayerController& Player);
	void SetCVars(const TCHAR* Commands);
	void RestoreCVars();
	/** For the crash, which runs with the launcher's settings whatever the rows did. */
	void KeepLaunchedValues();
	void LogStreaming(double Elapsed, float FrameMs);
	bool IsRowWanted(int32 Row) const;
	void AddResult(const TCHAR* Name);
	/** Written again after every row, so that a crash on the way loses nothing. Only the last one opens the folder. */
	void WriteReport(bool bFinished);
	/** Names the step on screen and in the unfinished report, for when the game crashes in it. */
	void Announce(const TCHAR* StepName);

	EStep Step = EStep::Load;
	int32 Row = -1;
	int32 LastRow = -1; // the one that ran before
	double TestStarted = 0.0;
	double StepStarted = 0.0;
	int32 StepFrames = 0;
	double LastFrame = 0.0;
	bool bSceneIsCurrent = false;
	bool bFirstRow = true;
	int32 ShotsTaken = 0;
	TWeakObjectPtr<ACameraActor> CloseCamera;
	TArray<float> ShotDistancesCm;
	TWeakObjectPtr<AVDSDestructibleVehicle> HitCar; // the first one the player ran into
	FTransform CrashStart = FTransform::Identity;
	ERehit RehitPhase = ERehit::Rest;
	FString RehitBefore;
	double RehitNearestCm = 0.0; // the closest the two cars came
	TArray<FSample> Samples;
	TArray<int32> WantedRows;
	int32 ShadersAtStart = 0;
	double ShadersReadySince = 0.0;
	TArray<int32> CrashSkips; // empty: one crash with nothing left out
	int32 CrashIndex = 0;
	bool bCsvOn = false;
	bool bCsvStopping = false;
	int32 HitSample = INDEX_NONE;
	TArray<FString> Lines;
	TMap<TWeakObjectPtr<UStreamableRenderAsset>, FIntPoint> StreamingSeen; // levels of detail in memory, and asked for
	FString CurrentStep;
	TMap<FString, FString> LaunchedValues;
	TArray<TPair<FString, FString>> Changed; // cvar and the value to put back
};
