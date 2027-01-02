#include "VDSVolume.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<float> CVarVDSVolumeMaster(TEXT("vds.VolumeMaster"), 1.0f, TEXT("Volume of everything, 0 to 1."), ECVF_Default);
	TAutoConsoleVariable<float> CVarVDSVolumeEffects(TEXT("vds.VolumeEffects"), 1.0f, TEXT("Volume of the sounds of the game, 0 to 1."), ECVF_Default);
	TAutoConsoleVariable<float> CVarVDSVolumeMusic(TEXT("vds.VolumeMusic"), 0.6f, TEXT("Volume of the music, 0 to 1."), ECVF_Default);
	TAutoConsoleVariable<float> CVarVDSVolumeInterface(TEXT("vds.VolumeInterface"), 0.8f, TEXT("Volume of the interface sounds, 0 to 1."), ECVF_Default);

	float VDSHeardGain(const TAutoConsoleVariable<float>& Setting)
	{
		const float Gain = FMath::Clamp(Setting.GetValueOnGameThread(), 0.0f, 1.0f)
			* FMath::Clamp(CVarVDSVolumeMaster.GetValueOnGameThread(), 0.0f, 1.0f);
		return Gain * Gain;
	}
}

float VDSEffectsVolume() { return VDSHeardGain(CVarVDSVolumeEffects); }
float VDSMusicVolume() { return VDSHeardGain(CVarVDSVolumeMusic); }
float VDSInterfaceVolume() { return VDSHeardGain(CVarVDSVolumeInterface); }
