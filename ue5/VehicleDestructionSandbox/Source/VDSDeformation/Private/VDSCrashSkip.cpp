// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSCrashSkip.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarVDSCrashSkip(
	TEXT("vds.CrashSkip"), 0,
	TEXT("For tests: leaves parts of a crash out. Add up: 1 crumpling, 2 loose parts, 4 glass, 8 the light at a hit, 16 effects, 32 other cars' own bodies, 64 hurt drivers, 128 textures loading finer detail (speed test only)."),
	ECVF_Cheat);

int32 VDSCrashSkip::VerticesMade = 0;
int32 VDSCrashSkip::VerticesSent = 0;

bool VDSCrashSkip::Is(EPart Part)
{
	return (CVarVDSCrashSkip.GetValueOnGameThread() & Part) != 0;
}
