// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).
// The display while driving. See docs/menus.md.

#pragma once

#include "CoreMinimal.h"
#include "Core/DriveFeed.h"
#include "Widgets/SCompoundWidget.h"

class AVDSDestructibleVehicle;
class AVDSHighwayArena;
class AVDSSandboxPlayerController;
class STextBlock;
class UVDSChallengeSubsystem;

/**
 * Everything on screen while driving but the marked vehicle's pointer, laid out on the menus' page. Told of the game
 * once a frame; text is changed only when what it says does.
 */
class SVDSDriveHud : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVDSDriveHud) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	/** PC may be null, as in a replay. With bShow false everything is hidden and nothing moves on. */
	void Update(const AVDSSandboxPlayerController* PC, UWorld* World, bool bShow, float DeltaSeconds);

private:
	static constexpr int32 BarCount = 4;
	static constexpr int32 RowCount = VDS::DriveFeed::MaxLines;

	/** One line of the feed. */
	struct FRow
	{
		TSharedPtr<SWidget> Panel;
		TSharedPtr<STextBlock> Label;
		TSharedPtr<STextBlock> Money;
		uint32 Serial = 0;
		float Opacity = -1.0f;
		float Slide = -1.0f;
	};

	TSharedRef<SWidget> MakeGantry();
	TSharedRef<SWidget> MakeBanner();
	TSharedRef<SWidget> MakeChain();
	TSharedRef<SWidget> MakeFeed();
	TSharedRef<SWidget> MakePrompt();
	TSharedRef<SWidget> MakeCar();

	void UpdateRun(const UVDSChallengeSubsystem* Challenge, const AVDSHighwayArena* Arena, float DeltaSeconds);
	void UpdateBanner();
	void UpdateFeed();
	void UpdatePrompt(const AVDSSandboxPlayerController* PC, const UVDSChallengeSubsystem* Challenge);
	void UpdateCar(AVDSDestructibleVehicle* Car);
	void UpdateExtras(const AVDSSandboxPlayerController* PC, UWorld* World, const AVDSHighwayArena* Arena, bool bFreeDrive, float DeltaSeconds);
	FString GetDetails(const AVDSSandboxPlayerController* PC, UWorld* World, const AVDSHighwayArena* Arena) const;

	TSharedPtr<SWidget> Page;

	TSharedPtr<SWidget> Gantry;
	TSharedPtr<SWidget> Bars;
	TSharedPtr<SWidget> BarFills[BarCount];
	TSharedPtr<STextBlock> JobText;
	TSharedPtr<STextBlock> WaitText;
	TSharedPtr<STextBlock> ScoreText;
	TSharedPtr<STextBlock> NoMedalText;
	TSharedPtr<SWidget> GoalPanel;
	TSharedPtr<STextBlock> GoalText;
	TSharedPtr<SWidget> BeatPanel;
	TSharedPtr<STextBlock> BeatText;

	TSharedPtr<SWidget> BannerPanel;
	TSharedPtr<STextBlock> BannerText;
	TSharedPtr<SWidget> ChainPanel;
	TSharedPtr<SWidget> ChainBar;
	TSharedPtr<STextBlock> ChainText;
	FRow Rows[RowCount];

	TSharedPtr<SWidget> PromptPanel;
	TSharedPtr<STextBlock> KeyText;
	TSharedPtr<STextBlock> PromptText;

	TSharedPtr<SWidget> CarPanel;
	TSharedPtr<STextBlock> SpeedText;
	TSharedPtr<STextBlock> DamageText;
	TSharedPtr<STextBlock> EngineText;
	TSharedPtr<SWidget> PropertyPanel;
	TSharedPtr<STextBlock> PropertyText;

	TSharedPtr<SWidget> ToastPanel;
	TSharedPtr<STextBlock> ToastText;
	TSharedPtr<SWidget> HintPanel;
	TSharedPtr<STextBlock> HintText;
	TSharedPtr<SWidget> FpsPanel;
	TSharedPtr<STextBlock> FpsText;
	TSharedPtr<SWidget> DetailPanel;
	TSharedPtr<STextBlock> DetailText;

	VDS::DriveFeed Feed;
	double ShownScore = 0.0;

	// What each piece of text was last made from.
	int64 JobKey = -1;
	int64 GoalKey = -1;
	int64 WaitKey = -1;
	int64 ScoreKey = -1;
	int64 BeatKey = 0;
	int64 BannerKey = 0;
	int64 ChainKey = -1;
	int64 DeviceKey = -1;
	int64 PromptKey = -1;
	int64 HintKey = -1;
	int64 SpeedKey = -1;
	int64 DamageKey = -1;
	int64 EngineKey = -1;
	int64 PropertyKey = -1;
	int64 FpsKey = -1;
	FString ShownToast;
	FString ShownDetails;
	float BarShown[BarCount] = { -1.0f, -1.0f, -1.0f, -1.0f };
	float ChainShown = -1.0f;

	float TippedFor = 0.0f; // how long the car has lain on its side or roof
	int32 Device = 0; // last used: 0 not known, 1 keyboard, 2 gamepad
	float SlowWait = 0.0f;
	float FpsSeconds = 0.0f;
	int32 FpsFrames = 0;
};
