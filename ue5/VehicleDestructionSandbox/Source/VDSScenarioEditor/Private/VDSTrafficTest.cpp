#include "VDSTrafficTest.h"
#include "VDSChallengeSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "VDSSandboxPlayerController.h"
#include "Core/TrafficLayout.h"
#include "Components/BoxComponent.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	constexpr float TrafficTestSettleSec = 3.0f; // left out of the frame times
	constexpr float TrafficTestShotSec = 15.0f;
	constexpr float TrafficTestCruiseMps = 100.0f / 3.6f;
}

bool FVDSTrafficTest::Parse(const FString& Args, TArray<FRun>& OutRuns)
{
	TArray<FString> Specs;
	Args.ParseIntoArray(Specs, TEXT(";"), true);
	for (const FString& Spec : Specs)
	{
		TArray<FString> Parts;
		Spec.ParseIntoArray(Parts, TEXT(","), false);
		if (Parts.Num() != 3) return false;
		FRun Each;
		Each.Name = Parts[0] + TEXT("-") + Parts[1];
		if (Parts[0].Equals(TEXT("pileup"), ESearchCase::IgnoreCase)) Each.Layout = VDS::Layouts::Pileup;
		else if (Parts[0].Equals(TEXT("gridlock"), ESearchCase::IgnoreCase)) Each.Layout = VDS::Layouts::Gridlock;
		else return false;
		if (Parts[1].Equals(TEXT("stop"), ESearchCase::IgnoreCase)) Each.Driver = EDriver::Stop;
		else if (Parts[1].Equals(TEXT("cruise"), ESearchCase::IgnoreCase)) Each.Driver = EDriver::Cruise;
		else if (Parts[1].Equals(TEXT("crash"), ESearchCase::IgnoreCase)) Each.Driver = EDriver::Crash;
		else return false;
		Each.Seconds = FCString::Atof(*Parts[2]);
		if (Each.Seconds <= TrafficTestSettleSec) return false;
		// Every other pair the other way round, as the PC slows down when it gets warm.
		Each.bFlow = OutRuns.Num() % 4 != 0;
		OutRuns.Add(Each);
		Each.bFlow = !Each.bFlow;
		OutRuns.Add(Each);
	}
	return OutRuns.Num() > 0;
}

void FVDSTrafficTest::Report() const
{
	TArray<float> Sorted = FrameMs;
	Sorted.Sort();
	double Sum = 0.0;
	for (const float Ms : Sorted) Sum += Ms;
	const int32 Num = Sorted.Num();
	const FRun& Now = Runs[Run];
	UE_LOG(LogTemp, Display, TEXT("[VDSTrafficTest] %s, traffic %s: %.1f ms a frame, 95%% under %.1f, worst %.1f, %d frames, at most %d vehicles"),
		*Now.Name, Now.bFlow ? TEXT("on") : TEXT("off"), Num ? Sum / Num : 0.0, Num ? Sorted[FMath::Min(Num - 1, Num * 95 / 100)] : 0.0f,
		Num ? Sorted.Last() : 0.0f, Num, MostVehicles);
}

void AVDSSandboxPlayerController::TickTrafficTest(float DeltaTime)
{
	FVDSTrafficTest& Test = *TrafficTest;
	AVDSHighwayArena* Arena = GetArena();
	if (StartupTicks < 2 || !Arena || Test.bDone) return;

	if (Test.Run < 0 || Test.Elapsed >= Test.Runs[Test.Run].Seconds)
	{
		if (Test.Run >= 0) Test.Report();
		if (++Test.Run >= Test.Runs.Num())
		{
			Test.bDone = true;
			UE_LOG(LogTemp, Display, TEXT("[VDSTrafficTest] Done."));
			FPlatformMisc::RequestExit(false);
			return;
		}
		const FVDSTrafficTest::FRun& Next = Test.Runs[Test.Run];
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.HighwayTraffic")))
		{
			Variable->Set(Next.bFlow ? 2 : 0, ECVF_SetByConsole);
		}
		ApplyMode(VDS::ChallengeMode::FreePlay, PresetOrder()[Next.Layout]);
		if (bInStagingMode) LaunchDrivingMode();
		Test.Elapsed = 0.0f;
		Test.LastFrame = 0.0;
		Test.Shots = 0;
		Test.bCrashed = false;
		Test.bLookingBack = false;
		Test.MostVehicles = 0;
		Test.FrameMs.Reset();
		if (const APawn* Car = GetPawn()) Test.LaneY = static_cast<float>(Car->GetActorLocation().Y);
		return;
	}

	AVDSDestructibleVehicle* Vehicle = Cast<AVDSDestructibleVehicle>(GetPawn());
	if (!Vehicle || !Vehicle->ChassisBox)
	{
		UE_LOG(LogTemp, Error, TEXT("[VDSTrafficTest] No car to drive."));
		Test.bDone = true;
		FPlatformMisc::RequestExitWithStatus(false, 1);
		return;
	}
	const FVDSTrafficTest::FRun& Now = Test.Runs[Test.Run];
	Test.Elapsed += DeltaTime;
	const double Seconds = FPlatformTime::Seconds();
	if (Test.LastFrame > 0.0 && Test.Elapsed > TrafficTestSettleSec) Test.FrameMs.Add(static_cast<float>((Seconds - Test.LastFrame) * 1000.0));
	Test.LastFrame = Seconds;
	Test.MostVehicles = FMath::Max(Test.MostVehicles, Arena->GetVehicles().Num());

	const float SpeedMps = static_cast<float>(FVector::DotProduct(Vehicle->ChassisBox->GetPhysicsLinearVelocity(), Vehicle->GetActorForwardVector())) * 0.01f;
	Test.bCrashed |= Vehicle->GetDamagePercent() > 0.0f;
	float Throttle = 0.0f;
	bool bHandbrake = false;
	if (Now.Driver == FVDSTrafficTest::EDriver::Stop || (Now.Driver == FVDSTrafficTest::EDriver::Crash && Test.bCrashed)) bHandbrake = true;
	else if (Now.Driver == FVDSTrafficTest::EDriver::Crash) Throttle = 1.0f;
	else Throttle = FMath::Clamp((TrafficTestCruiseMps - SpeedMps) * 0.16f + 0.22f, 0.0f, 1.0f);
	const float Steer = FMath::Clamp((Test.LaneY - static_cast<float>(Vehicle->GetActorLocation().Y)) * 0.002f
		- static_cast<float>(FRotator::NormalizeAxis(Vehicle->GetActorRotation().Yaw)) * 0.025f, -0.6f, 0.6f);
	Vehicle->ThrottleInput = Throttle;
	Vehicle->SteerInput = bHandbrake ? 0.0f : Steer;
	Vehicle->bHandbrake = bHandbrake;
	Vehicle->bBoost = false;

	// Once stopped, look back at what comes up behind, as the pictures are for that.
	if (bHandbrake && !Test.bLookingBack)
	{
		Test.bLookingBack = true;
		Vehicle->AddCameraOrbitInput(70.0f, 0.0f);
	}

	static const bool bShot = FParse::Param(FCommandLine::Get(), TEXT("VDSTrafficTestShot"));
	if (bShot && Test.Elapsed >= TrafficTestShotSec * static_cast<float>(Test.Shots + 1))
	{
		++Test.Shots;
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("TrafficTest")
			/ FString::Printf(TEXT("%s-%s-%d.png"), *Now.Name, Now.bFlow ? TEXT("on") : TEXT("off"), Test.Shots), false, false);
	}
}
