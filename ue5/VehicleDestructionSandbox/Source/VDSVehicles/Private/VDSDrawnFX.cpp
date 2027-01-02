// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSDrawnFX.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"

static TAutoConsoleVariable<int32> CVarVDSCrashStyle(
	TEXT("vds.CrashStyle"), 0,
	TEXT("How crash effects are drawn. 0: realistic. 1: marker. 2: spray paint. 3: chalk and tape. Changes at once."));

namespace
{
	constexpr float OutlineEverySeconds = 0.25f;
	constexpr float OutlineStillSeconds = 0.4f;
	/** Wrecks creep for seconds before they stop. Marked below the first speed, and rubbed out above the second. */
	constexpr float OutlineStillCmS = 60.0f;
	constexpr float OutlineMovedCmS = 120.0f;
	/** One still faster than this is given time to stop, so that its outline is drawn once. */
	constexpr float OutlineRestCmS = 15.0f;
	constexpr float OutlineCreepSeconds = 2.0f;
	/** A wreck that has crept this far is marked afresh. */
	constexpr double OutlineFollowCm = 50.0;
	constexpr float OutlineFollowDegrees = 8.0f;
	constexpr float OutlineStepCm = 25.0f;
	constexpr double OutlineRangeCm = 12000.0;
	constexpr double OutlineRoomCm = 35.0;
	/** Each takes four traces, so a pile-up that comes to rest at once is marked over several checks. */
	constexpr int32 OutlinesPerCheck = 2;
	constexpr int32 SmallestMeshQuads = 256;

	VDS::Vec3 VDSDrawnToCore(const FVector& Place)
	{
		return { static_cast<float>(Place.X), static_cast<float>(Place.Y), static_cast<float>(Place.Z) };
	}

	FVector VDSDrawnFromCore(const VDS::Vec3& Place)
	{
		return FVector(Place.x, Place.y, Place.z);
	}
}

UVDSDrawnFX::UVDSDrawnFX(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCastShadow(false);
	bVisibleInRayTracing = false;
	bUseAsyncCooking = false;
	TranslucencySortPriority = 3; // over the smoke, fire and explosions
}

void UVDSDrawnFX::LoadMaterial()
{
	if (DrawnMaterial) return;
	DrawnMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_Drawn.M_VDS_Drawn"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	static bool bWarned = false;
	if (!DrawnMaterial && !bWarned)
	{
		bWarned = true;
		UE_LOG(LogTemp, Warning, TEXT("VDS FX: M_VDS_Drawn is missing, so crash effects stay realistic."));
	}
}

VDS::CrashStyle UVDSDrawnFX::GetStyle() const
{
	const int32 Choice = CVarVDSCrashStyle.GetValueOnGameThread();
	if (!DrawnMaterial || Choice <= 0 || Choice >= static_cast<int32>(VDS::CrashStyle::Count)) return VDS::CrashStyle::Realistic;
	return static_cast<VDS::CrashStyle>(Choice);
}

void UVDSDrawnFX::AddImpact(const FVector& Place, float DeltaVMps)
{
	if (GetStyle() != VDS::CrashStyle::Realistic) Effects.AddImpact(VDSDrawnToCore(Place), DeltaVMps);
}

void UVDSDrawnFX::RaiseImpact(const FVector& Place, float DeltaVMps)
{
	if (GetStyle() != VDS::CrashStyle::Realistic) Effects.RaiseImpact(VDSDrawnToCore(Place), DeltaVMps);
}

void UVDSDrawnFX::AddExplosion(const FVector& Place, float RadiusCm)
{
	if (GetStyle() != VDS::CrashStyle::Realistic) Effects.AddExplosion(VDSDrawnToCore(Place), RadiusCm);
}

void UVDSDrawnFX::Clear()
{
	Effects.Clear();
	Wrecks.Reset();
	Puffs.clear();
	Sparks.clear();
	Quads.clear();
	Capacity = 0;
	ClearAllMeshSections();
}

bool UVDSDrawnFX::FindCorners(const AVDSDestructibleVehicle& Car, VDS::Vec3 (&Out)[4]) const
{
	const FTransform Place = Car.GetActorTransform();
	const FVector Half = Car.GetRestHalfSizeCm();
	// The car's shadow from straight above, lined up with its length, or with its width if it stands on end.
	FVector Along = Place.GetUnitAxis(EAxis::X);
	if (FMath::Abs(Along.Z) > 0.8) Along = Place.GetUnitAxis(EAxis::Y);
	Along = FVector(Along.X, Along.Y, 0.0).GetSafeNormal();
	if (Along.IsNearlyZero()) return false;
	const FVector Across(-Along.Y, Along.X, 0.0);
	double HalfAlong = OutlineRoomCm;
	double HalfAcross = OutlineRoomCm;
	const EAxis::Type Axes[3] = { EAxis::X, EAxis::Y, EAxis::Z };
	for (int32 i = 0; i < 3; ++i)
	{
		HalfAlong += FMath::Abs(Place.GetUnitAxis(Axes[i]) | Along) * Half[i];
		HalfAcross += FMath::Abs(Place.GetUnitAxis(Axes[i]) | Across) * Half[i];
	}
	const FVector Middle = Place.GetLocation();
	const FVector Corners[4] = { Middle + Along * HalfAlong + Across * HalfAcross, Middle - Along * HalfAlong + Across * HalfAcross,
		Middle - Along * HalfAlong - Across * HalfAcross, Middle + Along * HalfAlong - Across * HalfAcross };
	for (int32 i = 0; i < 4; ++i)
	{
		FHitResult Ground;
		// None where a corner hangs over an edge, or the chalk would cross the air.
		if (!UVDSCrashFXSubsystem::TraceScenery(*GetWorld(), Corners[i] + FVector(0.0, 0.0, 60.0), Corners[i] - FVector(0.0, 0.0, 350.0), Ground)) return false;
		Out[i] = VDSDrawnToCore(Ground.ImpactPoint + FVector(0.0, 0.0, 2.0));
	}
	// A kerb or a slope is followed, but not a barrier or a bin that a corner happens to be over.
	const float Lowest = FMath::Min(FMath::Min(Out[0].z, Out[1].z), FMath::Min(Out[2].z, Out[3].z));
	for (VDS::Vec3& Corner : Out)
	{
		if (Corner.z > Lowest + OutlineStepCm) Corner.z = Lowest;
	}
	return true;
}

void UVDSDrawnFX::UpdateOutlines(float DeltaSeconds, const FVector& Eye)
{
	// Every frame, as a struck car is metres away a quarter of a second later.
	for (TActorIterator<AVDSDestructibleVehicle> It(GetWorld()); It; ++It)
	{
		if (!It->bYieldedToPhysics || !It->bAIControlled || Wrecks.Contains(*It)) continue;
		FWreck& Struck = Wrecks.Add(*It);
		Struck.StruckAt = It->GetActorLocation();
		Struck.Id = It->GetUniqueID();
	}

	OutlineWait += DeltaSeconds;
	if (OutlineWait < OutlineEverySeconds) return;
	const float Waited = OutlineWait;
	OutlineWait = 0.0f;

	for (auto It = Wrecks.CreateIterator(); It; ++It)
	{
		const AVDSDestructibleVehicle* Car = It.Key().Get();
		// The player's own car is marked as struck after a light touch, and then drives on.
		if (Car && Car->bAIControlled) continue;
		Effects.RemoveOutline(It.Value().Id);
		It.RemoveCurrent();
	}
	int32 Traced = 0;
	for (TActorIterator<AVDSDestructibleVehicle> It(GetWorld()); It; ++It)
	{
		// The ones that were hit and no longer drive.
		if (!It->bYieldedToPhysics || !It->bAIControlled) continue;
		const FVector Place = It->GetActorLocation();
		FWreck* Wreck = Wrecks.Find(*It);
		if (!Wreck) continue;
		const float Yaw = static_cast<float>(It->GetActorRotation().Yaw);
		if (It->GetVelocity().SizeSquared() > FMath::Square(Wreck->bMarked ? OutlineMovedCmS : OutlineStillCmS))
		{
			Wreck->StillSeconds = 0.0f;
			if (Wreck->bMarked)
			{
				Wreck->bMarked = false;
				Effects.RemoveOutline(It->GetUniqueID());
			}
			continue;
		}
		Wreck->StillSeconds += Waited;
		const bool bWhereMarked = Wreck->bMarked && FVector::DistSquared(Place, Wreck->MarkedAt) < FMath::Square(OutlineFollowCm)
			&& FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, Wreck->MarkedYaw)) < OutlineFollowDegrees;
		const bool bAtRest = It->GetVelocity().SizeSquared() < FMath::Square(OutlineRestCmS);
		if (bWhereMarked || Wreck->StillSeconds < (bAtRest ? OutlineStillSeconds : OutlineCreepSeconds) || FVector::DistSquared(Place, Eye) > FMath::Square(OutlineRangeCm)) continue;
		if (Traced >= OutlinesPerCheck) continue;
		++Traced;
		// Also once its outline is rubbed out.
		[[maybe_unused]] const bool bMarkedBefore = !Wreck->MarkedAt.IsZero();
		[[maybe_unused]] const double Moved = bMarkedBefore ? FVector::Dist(Place, Wreck->MarkedAt) : 0.0;
		[[maybe_unused]] const float Turned = bMarkedBefore ? FMath::FindDeltaAngleDegrees(Wreck->MarkedYaw, Yaw) : 0.0f;
		// Marked even without ground, so that it isn't traced again and again.
		Wreck->bMarked = true;
		Wreck->MarkedAt = Place;
		Wreck->MarkedYaw = Yaw;
		VDS::Vec3 Corners[4];
		const bool bGround = FindCorners(**It, Corners);
		UE_LOG(LogTemp, Log, TEXT("[VDSDrawnFX] %s outlined %.2f s after it stopped, heights %.0f %.0f %.0f %.0f, car at %.0f, %.0f cm/s, moved %.0f cm and turned %.0f degrees since the last one"), *It->GetName(), Wreck->StillSeconds,
			Corners[0].z, Corners[1].z, Corners[2].z, Corners[3].z, Place.Z,
			It->GetVelocity().Size(), Moved, Turned);
		if (bGround)
		{
			Effects.OutlineWreck(It->GetUniqueID(), Corners, static_cast<float>(FVector::Dist2D(Place, Wreck->StruckAt) * 0.01));
		}
		else
		{
			Effects.RemoveOutline(Wreck->Id);
		}
	}
}

void UVDSDrawnFX::Draw(float DeltaSeconds, const FVector& Eye, const FRotator& Turn, float FovDegrees)
{
	const VDS::CrashStyle Style = GetStyle();
	if (Style == VDS::CrashStyle::Realistic)
	{
		if (Capacity > 0 || Wrecks.Num() > 0) Clear();
		return;
	}
	Effects.Update(DeltaSeconds);
	// Followed in every drawn style, so that changing to chalk shows the wrecks that are there.
	UpdateOutlines(DeltaSeconds, Eye);

	const FRotationMatrix Axes(Turn);
	VDS::DrawnView View;
	View.Place = VDSDrawnToCore(Eye);
	View.Forward = VDSDrawnToCore(Axes.GetUnitAxis(EAxis::X));
	View.Right = VDSDrawnToCore(Axes.GetUnitAxis(EAxis::Y));
	View.Up = VDSDrawnToCore(Axes.GetUnitAxis(EAxis::Z));
	View.PixelPerCm = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(FovDegrees, 10.0f, 170.0f) * 0.5f)) / 960.0f;
	Quads.clear();
	Effects.Build(Style, View, Puffs, Sparks, Quads);
	Submit();
}

void UVDSDrawnFX::Submit()
{
	const int32 Used = static_cast<int32>(Quads.size());
	if (Used == 0)
	{
		if (Capacity > 0) ClearAllMeshSections();
		Capacity = 0;
		return;
	}
	// The mesh keeps its size while the number of shapes changes, as making a section anew is the slow part.
	const int32 NewCapacity = FMath::Max3(Capacity, SmallestMeshQuads, FMath::DivideAndRoundUp(Used, 128) * 128);
	Places.Reset(); Normals.Reset(); UV0.Reset(); UV1.Reset(); UV2.Reset(); UV3.Reset(); Colours.Reset(); Tangents.Reset();
	const float Look = static_cast<float>(static_cast<int32>(GetStyle()));
	const FVector Spare = VDSDrawnFromCore(Quads[0].Corner[0]);
	for (int32 i = 0; i < NewCapacity; ++i)
	{
		const VDS::DrawnQuad* Quad = i < Used ? &Quads[i] : nullptr;
		// The grain of paint and chalk is sized in cm.
		const double HalfWidth = Quad ? FVector::Dist(VDSDrawnFromCore(Quad->Corner[0]), VDSDrawnFromCore(Quad->Corner[1])) * 0.5 : 0.0;
		const double Height = Quad ? FVector::Dist(VDSDrawnFromCore(Quad->Corner[1]), VDSDrawnFromCore(Quad->Corner[2]))
			* (Quad->Shape == VDS::DrawnShape::Stroke ? 1.0 : 0.5) : 0.0;
		for (int32 k = 0; k < 4; ++k)
		{
			Places.Add(Quad ? VDSDrawnFromCore(Quad->Corner[k]) : Spare);
			Normals.Add(FVector::UpVector);
			UV0.Add(Quad ? FVector2D(Quad->U[k], Quad->V[k]) : FVector2D::ZeroVector);
			UV1.Add(Quad ? FVector2D(static_cast<int32>(Quad->Shape), Quad->Seed) : FVector2D::ZeroVector);
			UV2.Add(FVector2D(Look, 0.0));
			UV3.Add(Quad ? FVector2D(Quad->U[k] * HalfWidth, Quad->V[k] * Height) : FVector2D::ZeroVector);
			Colours.Add(Quad ? FLinearColor(Quad->R, Quad->G, Quad->B, Quad->A) : FLinearColor::Transparent);
			Tangents.Add(FProcMeshTangent(1, 0, 0));
		}
	}
	if (NewCapacity == Capacity)
	{
		UpdateMeshSection_LinearColor(0, Places, Normals, UV0, UV1, UV2, UV3, Colours, Tangents, false);
		return;
	}
	TArray<int32> Triangles;
	Triangles.Reserve(NewCapacity * 6);
	for (int32 i = 0; i < NewCapacity; ++i)
	{
		const int32 Base = i * 4;
		Triangles.Append({ Base, Base + 2, Base + 1, Base, Base + 3, Base + 2 });
	}
	CreateMeshSection_LinearColor(0, Places, Triangles, Normals, UV0, UV1, UV2, UV3, Colours, Tangents, false, false);
	SetMaterial(0, DrawnMaterial);
	Capacity = NewCapacity;
}
