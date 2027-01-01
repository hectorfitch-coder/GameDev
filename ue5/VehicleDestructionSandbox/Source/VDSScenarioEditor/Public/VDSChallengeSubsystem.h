#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "VDSTypes.h"
#include "Core/ChallengeRules.h"
#include "VDSChallengeSubsystem.generated.h"

class AVDSDestructibleVehicle;
class AVDSHighwayArena;
namespace VDS { struct CollisionScoreEvent; }

/**
 * Runs the current game mode: feeds VDS::ChallengeRun with damage and facts about the arena's vehicles,
 * fires blasts and keeps best scores. Does nothing in free play.
 */
UCLASS()
class VDSSCENARIOEDITOR_API UVDSChallengeSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	static const TCHAR* GetModeName(VDS::ChallengeMode InMode);
	/** What the player is there to do, in one line. Empty in free play. */
	static FString GetModeGoal(const VDS::ChallengeSpec& Spec);
	/** In whole pounds, with commas between the thousands. */
	static FString GetMoneyText(double Pounds);
	/** Medal as VDS::MedalForScore gives it. */
	static const TCHAR* GetMedalName(int32 Medal);
	/** The saved best score, 0 if there is none. */
	static double GetBestScore(VDS::ChallengeMode InMode, int32 Layout);
	/** The saved aims of a job, bit 0 for the first; 0 if there are none. */
	static int32 GetSavedAims(VDS::ChallengeMode InMode, int32 Layout);
	/** The points of all the jobs, from the saved best scores and aims. */
	static int32 GetAllPoints();
	static int32 GetLayoutIndex(EVDSCrashPreset Preset);
	/** Preset if the mode supports it, else the first layout that does. */
	static EVDSCrashPreset GetSupportedPreset(VDS::ChallengeMode InMode, EVDSCrashPreset Preset);

	VDS::ChallengeMode GetMode() const { return Mode; }
	void SetMode(VDS::ChallengeMode InMode);
	bool IsModeActive() const { return Mode != VDS::ChallengeMode::FreePlay; }
	const VDS::ChallengeRun& GetRun() const { return Run; }
	/** A new vehicle has come that may have the id of one taken away. */
	void ForgetVehicle(uint32 VehicleId) { Run.ForgetVehicle(VehicleId); }
	void NoteFreshCar() { Run.NoteFreshCar(); }
	/** The vehicle worth a bonus to wreck, if this run has one. */
	const AVDSDestructibleVehicle* GetMarkedVehicle() const;
	/** For the test bot: which vehicle the next runs mark, in place of this session's count, so that they can be repeated. */
	void SetAttempt(int32 Attempt) { FixedAttempt = Attempt; }

	/** The arena calls these: driving has started, or the cars have been rebuilt or frozen. */
	void BeginRun(AVDSHighwayArena* InArena);
	void ClearRun();

	bool TryBlast();

	double GetBestScore() const { return GetBestScore(Mode, Run.GetSpec().Layout); }
	bool IsNewBest() const { return bNewBest; }
	/** The aims the finished run met, as VDS::GetAimsMet gives them. Saved only if the run could win them. */
	int32 GetAimsMet() const { return AimsMet; }
	/** From a code: another player's total in whole pounds, and the job it is for, as VDS::GetJob numbers them. -1 for none. */
	void SetTotalToBeat(int32 InJob, double Total);
	/** Zero unless there is one for this mode and layout. */
	double GetTotalToBeat(VDS::ChallengeMode InMode, int32 Layout) const;
	/** False once the run is at any but the standard speed and number: no medal or best score. */
	bool IsStandardSettings() const { return bStandardSettings; }
	bool IsLayoutAsShipped() const { return bLayoutAsShipped; }

	/** Off for the test bot, which must not write anything. */
	bool bSaveBestScores = true;

private:
	using FArenaVehicles = TArray<VDS::ChallengeVehicle, TInlineAllocator<128>>;

	void HandleScoreEvent(const VDS::CollisionScoreEvent& Event);
	void HandleDrumsSetOff(const UWorld* World, const AActor* HitBy);
	void CheckContact(const AVDSHighwayArena& InArena);
	/** Tells the run that the player's car is against this one, and how each was moving before. */
	void NoteContact(const VDS::OrientedBox& PlayerBox, const AVDSDestructibleVehicle& Player, const AVDSDestructibleVehicle& Vehicle);
	/** The arena's vehicles as the rules see them. */
	FArenaVehicles GetRuleVehicles(const AVDSHighwayArena& InArena) const;
	void UpdateFacts(const AVDSHighwayArena& InArena);
	void UpdateRoadblockLine(const AVDSHighwayArena& InArena);
	void FireBlast();
	void RecordResult();
	/** Sounds for what has changed in the run since the last frame. */
	void PlayCues();
	void MarkVehicle(const AVDSHighwayArena& InArena);

	VDS::ChallengeMode Mode = VDS::ChallengeMode::FreePlay;
	VDS::ChallengeRun Run;
	VDS::ChallengeFacts Facts;
	TWeakObjectPtr<AVDSHighwayArena> Arena;
	TWeakObjectPtr<AVDSDestructibleVehicle> Marked;
	/** Runs begun on each layout this session, so that each restart marks another vehicle. */
	int32 Attempts[VDS::ChallengeLayoutCount] = {};
	int32 MarkAttempt = 0;
	TOptional<int32> FixedAttempt;
	int32 CuedBlasts = 0;
	int32 CuedSecond = 0;
	int32 AimsMet = 0;
	int32 BeatJob = -1;
	double BeatTotal = 0.0;
	bool bDrumsSetOff = false; // in this run
	TMap<uint32, FVector> LastVelocities; // at the end of the last frame, so before any hit in this one
	bool bCuedTarget = false;
	float RunStartYawDeg = 0.0f;
	float FactsWait = 0.0f;
	bool bStandardSettings = true;
	bool bLayoutAsShipped = true;
	bool bNewBest = false;
	bool bResultRecorded = false;
};
