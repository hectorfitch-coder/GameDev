#include "VDSLayoutCheck.h"
#include "VDSChallengeSubsystem.h"
#include "VDSCrashProp.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "VDSSandboxPlayerController.h"
#include "Engine/Engine.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	constexpr int32 CheckNumbersPerLayout = 3;

	VDS::LayoutBox VehicleStrikeBox(const AVDSDestructibleVehicle& Vehicle)
	{
		FTransform Transform;
		FVector Half;
		Vehicle.GetStrikeBox(Transform, Half);
		const FVector Centre = Transform.GetLocation();
		return { static_cast<float>(Centre.X), static_cast<float>(Centre.Y), static_cast<float>(Transform.Rotator().Yaw),
			{ static_cast<float>(Half.X), static_cast<float>(Half.Y) } };
	}

	VDS::LayoutBox PropBox(const AVDSCrashProp& Prop)
	{
		const FVector Centre = Prop.GetActorLocation();
		return { static_cast<float>(Centre.X), static_cast<float>(Centre.Y), static_cast<float>(Prop.GetActorRotation().Yaw),
			VDS::GetPropHalfSize(static_cast<VDS::LayoutPropType>(Prop.PropType)) };
	}

	bool FacesAsItsLane(const AActor& Actor, int32 Layout)
	{
		const FVector Location = Actor.GetActorLocation();
		const float Heading = VDS::TrafficHeadingDeg(Layout, static_cast<float>(Location.X), static_cast<float>(Location.Y));
		return FMath::Abs(FMath::FindDeltaAngleDegrees(static_cast<float>(Actor.GetActorRotation().Yaw), Heading)) <= 1.0f;
	}

	FString CheckRamp(const AVDSCrashProp& Ramp, int32 Layout)
	{
		const FRotator Rotation = Ramp.GetActorRotation();
		const FVector Location = Ramp.GetActorLocation();
		if (FMath::Abs(Location.Z) > 1.0) return FString::Printf(TEXT("ramp at X %.0f is %.1f cm off the road"), Location.X, Location.Z);
		if (FMath::Abs(Rotation.Pitch) > 1.0 || FMath::Abs(Rotation.Roll) > 1.0) return FString::Printf(TEXT("ramp at X %.0f is tilted"), Location.X);
		if (!FacesAsItsLane(Ramp, Layout)) return FString::Printf(TEXT("ramp at X %.0f faces the wrong way"), Location.X);
		return FString();
	}

	FString CheckSpawned(const AVDSHighwayArena& Arena, int32 Layout, int32 Vehicles)
	{
		TArray<VDS::LayoutBox> Boxes;
		int32 Traffic = 0;
		for (const AVDSDestructibleVehicle* Vehicle : Arena.GetVehicles())
		{
			if (!IsValid(Vehicle)) continue;
			Boxes.Add(VehicleStrikeBox(*Vehicle));
			if (!Vehicle->bAIControlled) continue;
			++Traffic;
			if (Vehicle->TargetCruiseSpeedMps > 0.1f && !FacesAsItsLane(*Vehicle, Layout))
			{
				return FString::Printf(TEXT("vehicle at X %.0f, Y %.0f faces against its lane"), Vehicle->GetActorLocation().X, Vehicle->GetActorLocation().Y);
			}
		}
		if (Traffic != Vehicles) return FString::Printf(TEXT("%d vehicles spawned instead of %d"), Traffic, Vehicles);

		for (const AVDSCrashProp* Prop : Arena.GetProps())
		{
			if (!IsValid(Prop) || Prop->bIsBreakablePole) continue;
			Boxes.Add(PropBox(*Prop));
			if (Prop->PropType == EVDSCrashPropType::LaunchRamp)
			{
				const FString Error = CheckRamp(*Prop, Layout);
				if (!Error.IsEmpty()) return Error;
			}
		}
		for (int32 i = 0; i < Boxes.Num(); ++i)
		{
			for (int32 j = 0; j < i; ++j)
			{
				if (VDS::BoxesTouch(Boxes[i], Boxes[j], 0.0f))
				{
					return FString::Printf(TEXT("overlap at X %.0f, Y %.0f"), Boxes[i].X, Boxes[i].Y);
				}
			}
		}
		const FString Tower = Arena.FindTowerOnRoad();
		if (!Tower.IsEmpty()) return TEXT("on the road: ") + Tower;
		return Arena.ValidateStagedLayout();
	}

	/** Places a ramp through the player's own code, checks it and takes it away again. False if it was refused. */
	bool TryRamp(AVDSHighwayArena& Arena, int32 Layout, const FVector& ViewLocation, const FVector& Target, FString& OutError)
	{
		FString Message;
		if (!Arena.PlaceStagedObject(EVDSStagingBrush::LaunchRamp, ViewLocation, (Target - ViewLocation).GetSafeNormal(), 0.0f, Message)) return false;

		const AVDSCrashProp* Ramp = Arena.GetProps().Last();
		OutError = CheckRamp(*Ramp, Layout);
		for (const AVDSDestructibleVehicle* Vehicle : Arena.GetVehicles())
		{
			if (IsValid(Vehicle) && VDS::BoxesTouch(PropBox(*Ramp), VehicleStrikeBox(*Vehicle), 0.0f))
			{
				OutError = TEXT("a placed ramp overlaps a vehicle");
			}
		}
		Arena.RemoveNearestStagedActor(Ramp->GetActorLocation(), 100.0f, true);
		return true;
	}

	/** One ramp in each lane, on open road and aimed at a car. */
	FString CheckPlacing(AVDSHighwayArena& Arena, int32 Layout)
	{
		FString Error;
		// The four lanes of each carriageway.
		for (int32 Lane = 0; Lane < 8; ++Lane)
		{
			const float LaneY = (Lane < 4 ? 0.0f : VDS::Road::FarCentreY) + VDS::Road::LaneY[Lane % 4];
			// Back along the lane from the far end of the old road until there is room.
			bool bPlaced = false;
			for (float X = 45000.0f; X > -8000.0f && !bPlaced; X -= 500.0f)
			{
				bPlaced = TryRamp(Arena, Layout, FVector(X - 1000.0f, LaneY, 800.0f), FVector(X, LaneY, 0.0f), Error);
			}
			if (!bPlaced) return FString::Printf(TEXT("no room for a ramp in the lane at Y %.0f"), LaneY);
			if (!Error.IsEmpty()) return Error;

			for (const AVDSDestructibleVehicle* Vehicle : Arena.GetVehicles())
			{
				if (!IsValid(Vehicle) || !Vehicle->bAIControlled || FMath::Abs(Vehicle->GetActorLocation().Y - LaneY) > 50.0) continue;
				// Refused is right; so is a clear place on the road beyond the car.
				const FVector Roof = Vehicle->GetActorLocation() + FVector(0.0f, 0.0f, 50.0f);
				TryRamp(Arena, Layout, FVector(Roof.X - 1500.0, Roof.Y, 800.0), Roof, Error);
				if (!Error.IsEmpty()) return Error;
				break;
			}
		}
		return Error;
	}
}

FVDSLayoutCheck::~FVDSLayoutCheck()
{
	FCoreUObjectDelegates::GetPostGarbageCollect().Remove(CollectedHandle);
}

bool FVDSLayoutCheck::Tick(AVDSHighwayArena& Arena)
{
	if (bCollecting) return false;
	if (!CollectedHandle.IsValid())
	{
		CollectedHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddLambda([this]() { bCollecting = false; });
	}
	const TConstArrayView<EVDSCrashPreset> Presets = AVDSSandboxPlayerController::PresetOrder();
	const int32 Layout = Step / CheckNumbersPerLayout;
	if (Layout >= Presets.Num())
	{
		UE_LOG(LogTemp, Display, TEXT("[VDSLayoutCheck] Done: %d of %d builds failed."), Failures, Step);
		return true;
	}

	const EVDSCrashPreset Preset = Presets[Layout];
	VDS::LayoutSettings Settings = VDS::GetStandardSettings(Layout);
	const int32 Numbers[CheckNumbersPerLayout] = { VDS::MinTrafficVehicles, Settings.Vehicles, VDS::MaxTrafficVehicles };
	const int32 Which = Step % CheckNumbersPerLayout;
	Settings.Vehicles = Numbers[Which];
	++Step;

	Arena.SetLayoutSettings(Preset, Settings);
	Arena.BuildPreset(Preset, true);
	FString Error = CheckSpawned(Arena, Layout, Settings.Vehicles);
	if (Error.IsEmpty() && Which == 1)
	{
		Error = CheckPlacing(Arena, Layout);
	}

	const FString Name = StaticEnum<EVDSCrashPreset>()->GetDisplayNameTextByValue(static_cast<int64>(Preset)).ToString();
	if (Error.IsEmpty())
	{
		UE_LOG(LogTemp, Display, TEXT("[VDSLayoutCheck] PASS %s, %d vehicles"), *Name, Settings.Vehicles);
	}
	else
	{
		++Failures;
		UE_LOG(LogTemp, Display, TEXT("[VDSLayoutCheck] FAIL %s, %d vehicles: %s"), *Name, Settings.Vehicles, *Error);
	}
	bCollecting = true;
	GEngine->ForceGarbageCollection(true);
	return false;
}
