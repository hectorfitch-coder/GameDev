#pragma once

#include "CoreMinimal.h"
#include "Core/CrashFeedback.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/SoftObjectPath.h"
#include "VDSMusicSubsystem.generated.h"

class AVDSDestructibleVehicle;
class UAudioComponent;
struct FStreamableHandle;

UENUM()
enum class EVDSMusicScreen : uint8
{
	Menu,
	Driving,
	Results,
};

/**
 * Plays the music, /Game/Audio/Music/MUS_<List>_<NN>, and hushes it and the player's car just before an impact:
 * see VDS::MusicDirector. Nothing plays or loads until SetScreen is first called.
 */
UCLASS()
class VDSVEHICLES_API UVDSMusicSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	void SetScreen(EVDSMusicScreen InScreen);
	/** A blow to the player's car, or by it. Only noted here: hit callbacks call this. */
	void ReportPlayerHit(float SpeedMps);
	/** For the player's engine, road and wind. */
	float GetLoopGain() const { return LoopGain; }

	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableWhenPaused() const override { return true; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FTrackList
	{
		TArray<FSoftObjectPath> Paths;
		/** Keeps the tracks loaded. */
		TSharedPtr<FStreamableHandle> Handle;
		int32 Track = INDEX_NONE;
		int32 LastTrack = INDEX_NONE;
		/** Seconds of the present track so far, every time through. */
		float Played = 0.0f;
		bool bAsked = false;
	};

	/** What the car and it would strike first, both going on as they are, and in how many real seconds. */
	bool FindImpactAhead(const AVDSDestructibleVehicle& Car, float& OutSeconds, float& OutClosingMps) const;
	void LoadList(int32 Index);
	void UpdateTrack(const VDS::MusicOutput& Out, float Dt);
	void StopTracks();

	VDS::MusicDirector Director;
	FTrackList Lists[3];

	/** The track playing and the track leaving. */
	UPROPERTY()
	TObjectPtr<UAudioComponent> Comps[2];

	int32 ActiveComp = 0;
	int32 PlayingList = INDEX_NONE;
	double LastRealSeconds = 0.0;
	float CheckLeft = 0.0f;
	float GapLeft = 0.0f;
	float LoopGain = 1.0f;
	float HitSpeedMps = 0.0f;
	EVDSMusicScreen Screen = EVDSMusicScreen::Menu;
	bool bScreenSet = false;
	bool bHit = false;
	bool bTrackStarted = false;
	/** The track wanted was not loaded yet, so it fades in when it does play. */
	bool bTrackLate = false;
	bool bLoggedMissing = false;
};
