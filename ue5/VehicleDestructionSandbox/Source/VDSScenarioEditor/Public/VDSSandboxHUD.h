#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "VDSSandboxHUD.generated.h"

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
};
