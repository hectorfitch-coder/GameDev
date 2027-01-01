#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "VDSSandboxHUD.generated.h"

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
 * Zero-dependency Canvas HUD for Pileup Lab displaying live phase, speed,
 * camera/weather/slow-mo state, fictional property-damage scoring, and keybind hints.
 */
UCLASS()
class VDSSCENARIOEDITOR_API AVDSSandboxHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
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
	FVDSHudRows ResultRows;
	FVDSHudRows BarRows;
	FVDSHudRows FpsRows;
	FLinearColor BannerBack = FLinearColor::Black;
	double RowsBuiltAt = 0.0;
	uint32 RowsPhase = 0;
	FVector2f RowsScreen = FVector2f::ZeroVector;
	FString RowsToast;

	// The label under the marked vehicle's pointer.
	FString MarkerLabel;
	FVector2f MarkerSize = FVector2f::ZeroVector;
	int32 MarkerMetres = -1;
};
