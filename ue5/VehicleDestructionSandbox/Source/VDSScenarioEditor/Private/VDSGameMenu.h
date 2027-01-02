// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).
// The menu screens. See docs/menus.md.

#pragma once

#include "CoreMinimal.h"
#include "Core/MenuFlow.h"
#include "Widgets/SCompoundWidget.h"

class AVDSSandboxPlayerController;
class SBorder;
class SConstraintCanvas;
struct FSlateBrush;

namespace VDSMenuAudio
{
	/** "move", "select", "back", "tick", "medal" or "aim". */
	void PlayMenuSound(const AActor* Context, const TCHAR* Name);
	/** Asks for the music of a screen, once for each change. */
	void SetMusicState(const AActor* Context, VDS::MusicState State);
}

/**
 * One widget for every screen. It is laid out on a page of 1280 by 720, scaled to fit, and takes all input while up:
 * each screen is a list of tiles, worked alike by mouse, keys and pad. It exists only while a screen is up.
 */
class SVDSGameMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVDSGameMenu) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AVDSSandboxPlayerController>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	/** Builds the screen the owner's flow is on. */
	void ShowScreen();

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& Event) override;
	virtual FReply OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& Event) override;
	virtual FReply OnKeyChar(const FGeometry& MyGeometry, const FCharacterEvent& Event) override;
	virtual FReply OnAnalogValueChanged(const FGeometry& MyGeometry, const FAnalogInputEvent& Event) override;
	virtual FNavigationReply OnNavigation(const FGeometry& MyGeometry, const FNavigationEvent& Event) override { return FNavigationReply::Stop(); }
	virtual void OnFocusLost(const FFocusEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& Event) override;

private:
	/** Something that can be focused, at its place on the page. */
	struct FTile
	{
		VDS::MenuTile Area;
		FString Key;  // to find it again after a rebuild
		FString Hint;
		TFunction<void()> Act;
		TFunction<void(int32)> Step; // for a value changed left and right
		int32 Piece = INDEX_NONE;    // Build: the brush it picks
	};
	/** What slides in together. */
	enum class ELayer : uint8 { Still, FromLeft, FromRight, FromBelow, Front };

	void Rebuild();
	void BuildFirstStart();
	void BuildTitle();
	void BuildJobs();
	void BuildSetup();
	void BuildTray();
	void BuildResults();
	void BuildPause();
	void BuildOptions();
	void BuildEnterCode();
	void BuildFooter();

	// On the page, in the layer chosen by Into.
	void Put(float X, float Y, float W, float H, const TSharedRef<SWidget>& Widget);
	void Fill(float X, float Y, float W, float H, const FLinearColor& Colour);
	void Write(float X, float Y, float W, float H, const FString& Text, float Pixels, const FLinearColor& Colour, int32 Justify = 0, bool bBold = true);
	void WriteLive(float X, float Y, float W, float H, TFunction<FString()> Text, float Pixels, const FLinearColor& Colour, int32 Justify = 0);
	void Title(float X, float Y, float W, const FString& Text, float Pixels, const FLinearColor& Colour);
	void Picture(float X, float Y, float W, float H, const FString& Name, const FLinearColor& Tint);
	void Frame(float X, float Y, float W, float H, float Thick, const FLinearColor& Colour);
	/** A frame shown while the tile has the focus. */
	void FocusFrame(int32 Index, float X, float Y, float W, float H, float Thick, const FLinearColor& Colour);
	void Stripes(float X, float Y, float W, float H);
	void TopBand();
	int32 AddTile(float X, float Y, float W, float H, const FString& Key, const FString& Hint, TFunction<void()> Act, bool bEnabled = true);
	/** A square choice with a picture, or large lettering, and a name. */
	int32 Tile(float X, float Y, float W, float H, const FString& Key, const FString& Hint, const FString& Icon, const FString& Big,
		const FString& Name, bool bChosen, TFunction<void()> Act, bool bEnabled = true);
	/** A slanted button. */
	int32 Button(float X, float Y, float W, float H, const FString& Key, const FString& Hint, const FString& Caption,
		const FLinearColor& Face, const FLinearColor& Ink, float Pixels, TFunction<void()> Act, bool bEnabled = true);
	/** An entry of the title and pause lists. */
	int32 ListItem(float Y, float H, const FString& Key, const FString& Caption, TFunction<FString()> Line, TFunction<void()> Act);
	/** A blue road sign. */
	void Sign(float X, float Y, float W, float H);
	/** The name of a setting beside its tiles. */
	void Label(float X, float Y, const FString& Text);
	/** Rank, points and the bar to the next rank. */
	void RankBar(float X, float Y, float W, int32 Points, const FLinearColor& Ink);

	void SetFocus(int32 Index);
	void Navigate(VDS::MenuDirection Direction);
	void Press(int32 Index);
	void Back();
	int32 HitTile(const FVector2f& At) const;
	/** Where on the page a place in the widget is. */
	FVector2f ToPage(const FGeometry& Geometry, const FPointerEvent& Event) const;
	/** The line of sight through the Build pointer; false over the tray. */
	bool PointerRay(FVector& Origin, FVector& Direction) const;
	void PlaceAtPointer();
	void RemoveAtPointer();
	void TypeCode(TCHAR Character);
	void EraseCode(bool bAll);

	TWeakObjectPtr<AVDSSandboxPlayerController> Owner;
	TSharedPtr<SBorder> Backdrop;
	TSharedPtr<SConstraintCanvas> Layers[5];
	TSharedPtr<SWidget> Pointer;
	TArray<FTile> Tiles;
	ELayer Into = ELayer::Still;
	int32 NextZ = 0;
	int32 Focus = INDEX_NONE;
	int32 Pressed = INDEX_NONE;
	bool bPressedRoad = false;
	FString DefaultKey;
	TOptional<VDS::MenuScreen> Shown;
	float SlideAge = 1.0f;
	float ScreenAge = 0.0f; // since this screen came up
	bool bPad = false;
	bool bHeld[4] = {}; // Build: W, S, A, D
	FVector2f LeftStick = FVector2f::ZeroVector;
	FVector2f RightStick = FVector2f::ZeroVector;
	FVector2f DragLook = FVector2f::ZeroVector;
	FVector2f PointerAt = FVector2f(640.0f, 300.0f);
	FString Code;
	bool bQuitArmed = false;

	// Results: the total counts up, then the medal and aims are sounded.
	double ResultTotal = 0.0;
	float CountAge = 0.0f;
	float NextTickAge = 0.0f;
	int32 MedalToSound = 0;
	int32 AimsToSound = 0;
	bool bSounded = false;
	bool bCounted = false;
};
