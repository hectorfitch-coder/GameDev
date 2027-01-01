// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#pragma once

#include "CoreMinimal.h"
#include "VDSPlayerSettings.h"
#include "Widgets/SCompoundWidget.h"

class AVDSSandboxPlayerController;
class SScrollBox;
struct FSlateDynamicImageBrush;
enum class EVDSMenuExit : uint8;

/**
 * Pause menu: Main, Game setup, Graphics, Controls and Credits pages, plus confirmations.
 * Plain Slate so it needs no editor-made assets. It takes keyboard focus and handles every key,
 * pad button and click itself, so nothing reaches the game while it is open. Slate keeps ticking
 * while the game is paused. It exists only while open.
 */
class SVDSPauseMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVDSPauseMenu) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AVDSSandboxPlayerController>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& Event) override;
	virtual FReply OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& Event) override { return FReply::Handled(); }
	virtual FReply OnAnalogValueChanged(const FGeometry& MyGeometry, const FAnalogInputEvent& Event) override { return FReply::Handled(); }
	virtual FNavigationReply OnNavigation(const FGeometry& MyGeometry, const FNavigationEvent& Event) override { return FNavigationReply::Stop(); }
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& Event) override { return FReply::Handled(); }

private:
	enum class EPage : uint8 { Main, GameSetup, Graphics, Controls, Credits };
	enum class EModal : uint8 { None, Quit, Unapplied, Countdown };
	enum class EAfter : uint8 { Stay, Back, Close };
	enum class EKind : uint8 { Action, Selector, Info, Header };
	enum class EPart : uint8 { Body, Left, Right };

	struct FRow
	{
		EKind Kind = EKind::Action;
		FString Label;
		FString Hint;
		TFunction<FString()> Value;
		TFunction<void(int32)> Step;
		TFunction<void()> Activate;
		TFunction<bool()> Enabled;
		TSharedPtr<SWidget> Widget;
		TSharedPtr<SWidget> LeftArrow;
		TSharedPtr<SWidget> RightArrow;
	};

	FRow& AddAction(const FString& Label, const FString& Hint, TFunction<void()> Activate);
	FRow& AddSelector(const FString& Label, const FString& Hint, TFunction<FString()> Value, TFunction<void(int32)> Step);
	void AddText(EKind Kind, const FString& Label, const FString& Value = FString());
	void AddInfo(const FString& Label, TFunction<FString()> Value);

	/** Rebuilds the rows for the current page or confirmation and selects SelectRow if it can be. */
	void ShowPage(int32 SelectRow = INDEX_NONE);
	void BuildMainRows();
	void BuildSetupRows();
	void BuildGraphicsRows();
	void BuildControlsRows();
	void BuildModalRows();
	void BuildCreditsRows();
	/** NVIDIA's logo above the credits: DLSS build only. */
	void AddCreditsLogo();
	/** Place for upscaler (DLSS) rows, between resolution scale and V-Sync. */
	void AddUpscalerRows();
	TSharedRef<SWidget> MakeRowWidget(int32 Index);

	bool IsSelectable(int32 Index) const;
	void Move(int32 Direction);
	void StepSelected(int32 Direction);
	void ActivateSelected();
	bool HitRow(const FPointerEvent& Event, int32& OutRow, EPart& OutPart) const;

	void OpenPage(EPage NewPage);
	void Back();
	void RequestClose();
	void Close(EVDSMenuExit Action);
	void Ask(EModal NewModal, EAfter NewAfter);
	void Finish(EAfter Next);

	bool IsGraphicsDirty() const { return !VDSGraphics::SameSettings(Draft, Applied); }
	/** Follows a window resized outside the menu, keeping any window change not yet applied. */
	void SyncWindow();
	void ApplyGraphics(EAfter Next);
	void ResetGraphics();
	void StartCountdown(EAfter Next);
	void EndCountdown(bool bKeep);

	TArray<FIntPoint> Resolutions() const;
	void StepPreset(int32 Direction);
	void StepWindowMode(int32 Direction);
	int32 ShownRoadPeople() const;

	TWeakObjectPtr<AVDSSandboxPlayerController> Owner;
	TSharedPtr<SScrollBox> Scroll;
	TSharedPtr<FSlateDynamicImageBrush> LogoBrush;
	TArray<FRow> Rows;
	int32 Selected = 0;
	int32 PressedRow = INDEX_NONE;
	EPart PressedPart = EPart::Body;

	EPage Page = EPage::Main;
	EModal Modal = EModal::None;
	EAfter After = EAfter::Stay;
	double CountdownEnd = 0.0;

	VDSGraphics::FState Draft;
	VDSGraphics::FState Applied;
	/** The window to show again if a display change is reverted. */
	FIntPoint RevertResolution = FIntPoint::ZeroValue;
	EWindowMode::Type RevertWindowMode = EWindowMode::Windowed;
};
