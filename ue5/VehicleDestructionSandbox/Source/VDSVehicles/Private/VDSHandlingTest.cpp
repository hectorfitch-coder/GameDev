#include "VDSHandlingTest.h"
#include "VDSDestructibleVehicle.h"
#include "VDSSoftBody.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	const FVector PlateCentre(0.0, 1000000.0, 0.0);
	constexpr float SettleSeconds = 0.4f; // for the springs, before the test begins
	constexpr float RollSeconds = 0.7f;   // at speed, for the same reason
	constexpr float KeyHold = 0.6f;

	const TCHAR* TestNames[] = { TEXT("0-100"), TEXT("turn at 80"), TEXT("lane change at 100"), TEXT("lane change to the left at 100"), TEXT("stop from 100"), TEXT("handbrake turn at 80") };

	void SetConsole(const TCHAR* Name, float Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name)) Var->Set(Value, ECVF_SetByConsole);
	}
}

bool UVDSHandlingTestSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return FParse::Param(FCommandLine::Get(), TEXT("VDSHandlingTest")) && Super::ShouldCreateSubsystem(Outer);
}

bool UVDSHandlingTestSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game;
}

TStatId UVDSHandlingTestSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVDSHandlingTestSubsystem, STATGROUP_Tickables);
}

void UVDSHandlingTestSubsystem::PlanRuns()
{
	const auto AddAll = [this](FRun Run)
	{
		for (uint8 Test = 0; Test < static_cast<uint8>(ETest::Count); ++Test)
		{
			Run.Test = static_cast<ETest>(Test);
			Runs.Add(Run);
		}
	};
	const bool bSoft = UVDSSoftBodyComponent::IsAvailable();
	FRun Run;
	for (const float Fps : { 60.0f, 30.0f, 120.0f })
	{
		Run.Fps = Fps;
		Run.Category = EVDSVehicleCategory::Car;
		Run.bSoft = false;
		AddAll(Run);
		if (bSoft)
		{
			Run.Category = EVDSVehicleCategory::SUV;
			Run.bSoft = true;
			AddAll(Run);
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("VDSHandlingLanes")))
	{
		Runs.RemoveAll([](const FRun& Each) { return Each.Fps != 60.0f || (Each.Test != ETest::LaneChange && Each.Test != ETest::LaneChangeLeft); });
		return;
	}
	Run = FRun();
	for (const EVDSVehicleCategory Category : { EVDSVehicleCategory::SUV, EVDSVehicleCategory::Van, EVDSVehicleCategory::Bus, EVDSVehicleCategory::Lorry })
	{
		Run.Category = Category;
		AddAll(Run);
	}
	Run = FRun();
	Run.Road = 0.56f; // rain
	AddAll(Run);
	// The old handling, to compare.
	Run = FRun();
	Run.bNew = false;
	AddAll(Run);
	if (bSoft)
	{
		Run.Category = EVDSVehicleCategory::SUV;
		Run.bSoft = true;
		AddAll(Run);
	}
}

void UVDSHandlingTestSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* World = GetWorld();
	if (!World || !World->HasBegunPlay()) return;

	if (Current < 0)
	{
		// Let the level finish loading first.
		Waited += DeltaTime;
		if (Waited < 3.0f) return;
		AStaticMeshActor* Plate = World->SpawnActor<AStaticMeshActor>(PlateCentre - FVector(0.0, 0.0, 50.0), FRotator::ZeroRotator);
		Plate->SetMobility(EComponentMobility::Movable);
		Plate->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Plate->SetActorScale3D(FVector(2000.0, 2000.0, 1.0));
		Plate->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
		PlanRuns();
		Current = 0;
		Begin(Runs[0]);
		return;
	}
	if (!Runs.IsValidIndex(Current)) return;

	if (!Car || !Drive(Runs[Current], DeltaTime)) return;
	Report(Runs[Current]);
	Car->Destroy();
	Car = nullptr;
	if (++Current < Runs.Num())
	{
		Begin(Runs[Current]);
		return;
	}
	UE_LOG(LogTemp, Display, TEXT("[VDSHandling] Finished: %d runs, %d failed"), Runs.Num(), Failures);
	FPlatformMisc::RequestExit(false);
}

void UVDSHandlingTestSubsystem::Begin(const FRun& Run)
{
	SetConsole(TEXT("vds.Handling"), Run.bNew ? 1.0f : 0.0f);
	SetConsole(TEXT("t.MaxFPS"), Run.Fps);
	SetConsole(TEXT("r.VSync"), 0.0f);

	const FTransform At(FRotator::ZeroRotator, PlateCentre + FVector(-60000.0, 0.0, AVDSDestructibleVehicle::GetRideHeightCm(Run.Category)));
	Car = GetWorld()->SpawnActorDeferred<AVDSDestructibleVehicle>(AVDSDestructibleVehicle::StaticClass(), At, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	Car->VehicleCategory = Run.Category;
	Car->MeshVariant = AVDSDestructibleVehicle::GetPlayerMeshVariant(Run.Category);
	Car->bDestructibleSUV = Run.bSoft;
	Car->bAIControlled = false;
	Car->RoadFrictionMultiplier = Run.Road;
	UGameplayStatics::FinishSpawningActor(Car, At);
	Car->PlaceOnRoad();

	Elapsed = -SettleSeconds;
	Frames = 0;
	PeakDrift = PeakLean = CourseSum = SpeedSum = SumSeconds = Settled = 0.0f;
	bMoving = bBegun = false;
}

bool UVDSHandlingTestSubsystem::Drive(const FRun& Run, float DeltaTime)
{
	Elapsed += DeltaTime;
	if (Elapsed < 0.0f)
	{
		if (bMoving) Car->ThrottleInput = FMath::Clamp((100.0f - Car->GetSpeedKmh()) * 0.1f, 0.0f, 1.0f);
		return false;
	}

	UBoxComponent* Box = Car->ChassisBox;
	if (!bMoving)
	{
		bMoving = true;
		Elapsed = Run.Test == ETest::LaneChange || Run.Test == ETest::LaneChangeLeft ? -RollSeconds : 0.0f;
		const float Kmh = Run.Test == ETest::Launch ? 0.0f : (Run.Test == ETest::Turn || Run.Test == ETest::Handbrake ? 80.0f : 100.0f);
		// ResetVehicle tells the destructible SUV about the sudden speed, or it would take it for a crash.
		const float Road = Car->RoadFrictionMultiplier;
		Car->ResetVehicle(Car->GetActorTransform(), Kmh / 3.6f, Run.Category, false);
		Car->RoadFrictionMultiplier = Road;
		return false;
	}
	if (!bBegun)
	{
		bBegun = true;
		Elapsed = 0.0f;
		StartAt = Car->GetActorLocation();
		StartYaw = static_cast<float>(Car->GetActorRotation().Yaw);
		LastCourse = StartYaw;
		return false;
	}
	++Frames;

	const FVector Velocity = Box->GetPhysicsLinearVelocity();
	const float Speed = static_cast<float>(Velocity.Size2D());
	const float Course = static_cast<float>(Velocity.ToOrientationRotator().Yaw);
	const float Drift = Speed > 300.0f ? FMath::Abs(FMath::FindDeltaAngleDegrees(static_cast<float>(Car->GetActorRotation().Yaw), Course)) : 0.0f;
	PeakDrift = FMath::Max(PeakDrift, Drift);
	PeakLean = FMath::Max(PeakLean, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(Car->GetActorUpVector().Z), -1.0f, 1.0f))));

	Car->ThrottleInput = 0.0f;
	Car->SteerInput = 0.0f;
	Car->bHandbrake = false;
	switch (Run.Test)
	{
	case ETest::Launch:
		Car->ThrottleInput = 1.0f;
		return Speed >= 100.0f / 0.036f || Elapsed > 20.0f;

	case ETest::Turn:
		Car->SteerInput = 1.0f;
		Car->ThrottleInput = FMath::Clamp((80.0f / 0.036f - Speed) * 0.004f, 0.0f, 1.0f);
		if (Elapsed > 2.0f)
		{
			CourseSum += FMath::FindDeltaAngleDegrees(LastCourse, Course);
			SpeedSum += Speed * DeltaTime;
			SumSeconds += DeltaTime;
		}
		LastCourse = Course;
		return Elapsed >= 4.0f;

	case ETest::LaneChange:
	case ETest::LaneChangeLeft:
		Car->ThrottleInput = 0.2f;
		Car->SteerInput = (Run.Test == ETest::LaneChange ? 1.0f : -1.0f) * (Elapsed < KeyHold ? 1.0f : (Elapsed < 2.0f * KeyHold ? -1.0f : 0.0f));
		return Elapsed >= 2.0f * KeyHold + 2.0f;

	case ETest::Brake:
		Car->ThrottleInput = -1.0f;
		return Speed < 100.0f || Elapsed > 15.0f;

	default:
		Car->bHandbrake = Elapsed < 0.8f;
		Car->SteerInput = Elapsed < 0.8f ? 1.0f : 0.0f;
		Car->ThrottleInput = Elapsed < 0.8f ? 0.0f : 0.5f;
		if (Elapsed > 0.8f && Drift > 3.0f) Settled = Elapsed - 0.8f;
		return Elapsed >= 4.0f;
	}
}

void UVDSHandlingTestSubsystem::Report(const FRun& Run)
{
	const FVector Moved = Car->GetActorLocation() - StartAt;
	const float Turned = FMath::FindDeltaAngleDegrees(StartYaw, static_cast<float>(Car->GetActorRotation().Yaw));
	const bool bHeavy = Run.Category == EVDSVehicleCategory::Bus || Run.Category == EVDSVehicleCategory::Lorry;
	FString Result;
	bool bOk = PeakLean < 12.0f;
	switch (Run.Test)
	{
	case ETest::Launch:
		Result = FString::Printf(TEXT("%.2f s"), Elapsed);
		bOk &= Elapsed < 20.0f && PeakDrift < 3.0f;
		break;
	case ETest::Turn:
	{
		const float MeanSpeed = SpeedSum / FMath::Max(SumSeconds, 0.001f);
		const float Rate = FMath::DegreesToRadians(CourseSum / FMath::Max(SumSeconds, 0.001f));
		const float SideG = MeanSpeed * Rate / 980.0f;
		const float Want = Car->GetHandlingGripG() * Run.Road;
		Result = FString::Printf(TEXT("%.2f g, radius %.1f m, drift %.1f deg, %.0f km/h"), SideG, MeanSpeed / FMath::Max(FMath::Abs(Rate), 0.01f) * 0.01f, PeakDrift, MeanSpeed * 0.036f);
		bOk &= PeakDrift < 9.0f && SideG > Want * 0.8f && SideG < Want * 1.25f;
		break;
	}
	case ETest::LaneChange:
	case ETest::LaneChangeLeft:
		Result = FString::Printf(TEXT("moved %.1f m, drift %.1f deg, ends %.1f deg off"), Moved.Y * 0.01, PeakDrift, Turned);
		bOk &= PeakDrift < 9.0f && FMath::Abs(Turned) < 6.0f && (bHeavy || (Run.Test == ETest::LaneChange ? Moved.Y : -Moved.Y) > 200.0);
		break;
	case ETest::Brake:
		Result = FString::Printf(TEXT("%.1f m, drift %.1f deg"), Moved.Size2D() * 0.01, PeakDrift);
		bOk &= Elapsed < 15.0f && PeakDrift < 4.0f;
		break;
	default:
		Result = FString::Printf(TEXT("drift %.0f deg, turned %.0f deg, straight after %.1f s"), PeakDrift, Turned, Settled);
		bOk &= bHeavy || (PeakDrift > 12.0f && PeakDrift < 75.0f && Settled < 2.5f);
		break;
	}
	if (Run.bNew && !bOk) ++Failures;
	UE_LOG(LogTemp, Display, TEXT("[VDSHandling] %s %s%s, %s, asked %.0f fps got %.0f, %s: %s, lean %.1f deg%s"),
		Run.bNew ? TEXT("new") : TEXT("old"), *UEnum::GetDisplayValueAsText(Run.Category).ToString(), Run.bSoft ? TEXT(" (destructible)") : TEXT(""),
		Run.Road < 0.8f ? TEXT("rain") : TEXT("dry"), Run.Fps, Frames / FMath::Max(Elapsed, 0.001f), TestNames[static_cast<int32>(Run.Test)], *Result, PeakLean,
		Run.bNew ? (bOk ? TEXT(" PASS") : TEXT(" FAIL")) : TEXT(""));
}
