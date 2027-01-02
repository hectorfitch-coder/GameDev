// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#pragma once

#include "CoreMinimal.h"
#include "Core/TrafficLayout.h"
#include "GenericPlatform/GenericWindow.h"
#include "Scalability.h"
#include "UObject/Object.h"
#include "VDSPlayerSettings.generated.h"

/**
 * The player's choices from the menus, kept in GameUserSettings.ini beside the engine's own.
 * The engine saves the live sg.* values on exit, including ones a launch script set, so its copy
 * cannot tell us what the player picked. This one is only written from the menu.
 */
UCLASS(config=GameUserSettings)
class UVDSPlayerSettings : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(config) bool bGraphicsChosen = false;
	UPROPERTY(config) bool bWindowChosen = false;
	UPROPERTY(config) bool bGameplayChosen = false;

	/** One level per scalability group, in the order of VDSGraphics::Groups(). */
	UPROPERTY(config) TArray<int32> QualityLevels;
	UPROPERTY(config) float ScreenPercentage = 0.0f;
	UPROPERTY(config) bool bVSync = false;
	UPROPERTY(config) float FrameLimit = 0.0f;
	UPROPERTY(config) bool bRayTracing = true;
	UPROPERTY(config) int32 ResolutionX = 0;
	UPROPERTY(config) int32 ResolutionY = 0;
	UPROPERTY(config) int32 WindowMode = 0;
	UPROPERTY(config) bool bShowFps = false;

	UPROPERTY(config) bool bLookChosen = false;
	UPROPERTY(config) float MotionBlur = 0.35f;
	UPROPERTY(config) float ColourGrade = 1.0f;
	UPROPERTY(config) bool bPhotographedSky = true;
	UPROPERTY(config) bool bVibrantColours = true;
	/** Crash effects: 0 realistic, 1 marker, 2 spray paint, 3 chalk and tape. */
	UPROPERTY(config) int32 CrashStyle = 0;
	/** The M1 beside the road, or the city. */
	UPROPERTY(config) bool bMotorwayRoad = true;
	/** The puddles' mirror: 0 off, 1 to 3 low to high. */
	UPROPERTY(config) int32 PuddleMirror = 0;

	/** The old on/off choice, read once to fill GoreLevel. */
	UPROPERTY(config) bool bGore = true;
	/** 0 off, 1 low, 2 full; -1 until one is chosen or the old choice read. */
	UPROPERTY(config) int32 GoreLevel = -1;
	/** FirstStart is shown until it has been answered. */
	UPROPERTY(config) bool bGoreAsked = false;
	UPROPERTY(config) int32 RoadPeople = 1;
	UPROPERTY(config) bool bAutoSlowMo = true;
	UPROPERTY(config) int32 CameraMode = 1;
	UPROPERTY(config) bool bSlowAlways = false;

	// The last setup driven, as the menus offer it again.
	UPROPERTY(config) int32 HeroChoice = 1;
	UPROPERTY(config) int32 Weather = 0;
	UPROPERTY(config) int32 TimeOfDay = 1;
	UPROPERTY(config) int32 FreeLayout = 0;

	UPROPERTY(config) bool bCalmMenus = false;

	/** 0 to 1; below zero for not chosen. */
	UPROPERTY(config) float VolumeMaster = -1.0f;
	UPROPERTY(config) float VolumeEffects = -1.0f;
	UPROPERTY(config) float VolumeMusic = -1.0f;
	UPROPERTY(config) float VolumeInterface = -1.0f;

	/** The volumes in the order above. Each has a console variable, which may not be there yet. */
	static constexpr int32 VolumeCount = 4;
	static const TCHAR* GetVolumeCVar(int32 Index);
	float& VolumeSetting(int32 Index);

	/** One "mode:layout=score" entry each. Strings with their key, as the ini can drop repeated values. */
	UPROPERTY(config) TArray<FString> BestScores;

	/** One "mode:layout=mask" entry for each job with an aim met, bit 0 for the first. */
	UPROPERTY(config) TArray<FString> JobAims;

	/** One "layout=speed,vehicles" entry for each layout not at its standard settings. */
	UPROPERTY(config) TArray<FString> LayoutChoices;

	/** Replaces InOut with the saved choice for a layout, if there is one. */
	void GetLayoutChoice(int32 Layout, VDS::LayoutSettings& InOut) const;
	void SetLayoutChoice(int32 Layout, const VDS::LayoutSettings& Choice);

	static UVDSPlayerSettings* Get();

	/**
	 * Scores, aims and the gore answer are kept a second time in the user's own folder, because these builds save inside the
	 * game's folder and each download is a new one. Takes the better of the two. Neither does anything in unattended runs.
	 */
	void LoadKept();
	void SaveKept() const;
	/** Set when the player picks gore or menu movement, which an older copy of the game must not put back. */
	bool bKeepChoices = false;

	/** Sets the volumes, vds.Gore, vds.RoadPeople, vds.MotionBlur, vds.ColourGrade, vds.HDRISky, vds.Style, vds.CrashStyle, vds.UKMotorway and vds.PlanarReflections from the saved choices. A later console or -ExecCmds value still wins. */
	void ApplyGameplayCvars() const;
};

namespace VDSGraphics
{
	/** A scalability group the player can set. Label is null for groups that only follow the preset. */
	struct FGroup
	{
		int32 Scalability::FQualityLevels::* Level;
		const TCHAR* Name;
		const TCHAR* Label;
		const TCHAR* Hint;
	};
	TConstArrayView<FGroup> Groups();

	struct FState
	{
		Scalability::FQualityLevels Levels;
		float ScreenPercentage = 0.0f; // 0: the engine chooses
		bool bVSync = false;
		float FrameLimit = 0.0f;       // 0: no limit
		bool bRayTracing = false;
		FIntPoint Resolution = FIntPoint::ZeroValue;
		EWindowMode::Type WindowMode = EWindowMode::Windowed;
	};

	bool CanChangeWindow();
	bool SupportsRayTracing();
	/** The values in force now. */
	FState Read();
	bool SameSettings(const FState& A, const FState& B);

	/** Without ray tracing, draws lightly until StartUp: the first frame at the engine's default, Epic, hung a laptop's graphics driver. */
	void BeforeFirstFrame();

	/** Call once, after -ExecCmds has run: notes the launch values, then applies the player's saved choice. */
	void StartUp(bool bShowcase);

	/** Returns true if the window changed and needs KeepDisplay() or RevertDisplay(). */
	bool Apply(const FState& Draft);
	/** Goes back to the launch values (returned in OutTarget) and forgets the saved choice. Returns as Apply does. */
	bool ResetToDefaults(FState& OutTarget);
	void KeepDisplay();
	/** Does nothing unless a window change is waiting to be confirmed. */
	void RevertDisplay();

	/** Writes both GameUserSettings and the player's choices. */
	void Save();
}
