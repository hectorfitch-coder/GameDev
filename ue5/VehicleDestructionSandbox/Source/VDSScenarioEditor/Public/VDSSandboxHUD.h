#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "VDSSandboxHUD.generated.h"

class AVDSSandboxPlayerController;
class SVDSDriveHud;
class UFont;

/** A line of HUD text with its measured size. */
struct FVDSHudRow
{
	FString Text;
	FLinearColor Color;
	UFont* Font; // one of the HUD's own two; rows are rebuilt when those are
	float W;
	float H;
};
using FVDSHudRows = TArray<FVDSHudRow, TInlineAllocator<16>>;

/**
 * What is on screen outside the menus. While driving that is SVDSDriveHud, and the marked vehicle's pointer drawn on the
 * Canvas; staging is drawn on the Canvas.
 */
UCLASS()
class VDSSCENARIOEDITOR_API AVDSSandboxHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** The staging panels, laid out at 1280x720 and scaled by S. */
	void DrawStaging(const AVDSSandboxPlayerController& PC, float S);

	TSharedPtr<SVDSDriveHud> DriveHud;

	UPROPERTY(Transient)
	TObjectPtr<UFont> BodyFont;

	UPROPERTY(Transient)
	TObjectPtr<UFont> TitleFont;

	float FpsSampleSec = 0.0f;
	int32 FpsSampleFrames = 0;
	float ShownFps = 0.0f;

	// The text of each panel, kept between rebuilds.
	FVDSHudRows StatusRows;
	FVDSHudRows DamageRows;
	FVDSHudRows InjuryRows;
	FVDSHudRows BannerRows;
	FVDSHudRows BarRows;
	FVDSHudRows FpsRows;
	double RowsBuiltAt = 0.0;
	uint32 RowsPhase = 0;
	FVector2f RowsScreen = FVector2f::ZeroVector;
	FString RowsToast;

	// The label under the marked vehicle's pointer.
	FString MarkerLabel;
	FVector2f MarkerSize = FVector2f::ZeroVector;
	int32 MarkerMetres = -1;
};
