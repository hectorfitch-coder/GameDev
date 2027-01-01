#include "VDSSoftBody.h"
#include "VDSDestructibleVehicle.h"

#if VDS_WITH_SUV_DAMAGE

#include "VDSCrashFXSubsystem.h"
#include "VDSCrashProp.h"
#include "VDSDebrisPiece.h"
#include "VDSInjurySubsystem.h"
#include "VDSScoringSubsystem.h"
#include "Core/DeformationLattice.h"
#include "SUVDamageComponent.h"
#include "SUVDebris.h"
#include "SUVDestructibleCar.h"
#include "SUVCurtain.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "GenericPlatform/GenericPlatformMisc.h"
#include "PBDRigidsSolver.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsEngine/PhysicsSettings.h"
#include "ProceduralMeshComponent.h"

namespace VDSSoftBody
{
	const TCHAR* const BlueprintPackage = TEXT("/Game/SUV/BP_SUV_Destructible");
	const TCHAR* const BlueprintClass = TEXT("/Game/SUV/BP_SUV_Destructible.BP_SUV_Destructible_C");

	/** The chassis box is only the core of the cabin, as in the plugin's own car. A larger one would stop the car before it crushes. */
	const FVector CoreHalfCm(95.0, 52.0, 28.0);
	constexpr double CoreHeightCm = ASUVDestructibleCar::CoreHeight;

	/** Length and width of the whole car, and 0.42 of its height as for the other vehicles. */
	const FVector BodyHalfCm(234.0, 96.0, 70.5);

	/** A cage crash is spread over many frames. Its pushes are added up for this long, because the damage limits are set for whole hits. */
	static int32 CrashLog = 0;
	static FAutoConsoleVariableRef CVarCrashLog(TEXT("vds.CrashLog"), CrashLog, TEXT("1 logs SUV contacts and lost parts"));
	constexpr float ContactWindowSeconds = 0.06f;

	/** A cage crash lasts 0.1 to 0.15 s, longer than one between rigid boxes. */
	constexpr float CrashWindowSeconds = 0.25f;

	/** Blast of a drum cluster at 1 m, Pa s. An estimate: glass breaks at 90 and a tyre bursts at 900. */
	constexpr float DrumBlastPaS = 1500.0f;

	USUVDamageComponent* Get(UActorComponent* Component)
	{
		return Cast<USUVDamageComponent>(Component);
	}

	/** The boxes and the glass cubes that the plugin adds to the vehicle. */
	TArray<UPrimitiveComponent*> FindPluginParts(const AActor& Owner, bool bHullOnly)
	{
		static const FName HullNames[] = { TEXT("HullFront"), TEXT("HullRear"), TEXT("HullMid"), TEXT("HullCabin") };
		TArray<UPrimitiveComponent*> Found;
		TInlineComponentArray<UPrimitiveComponent*> All(&Owner);
		for (UPrimitiveComponent* Component : All)
		{
			const FName Name = Component->GetFName();
			if (MakeArrayView(HullNames).Contains(Name) || (!bHullOnly && Name == TEXT("GlassDice")))
			{
				Found.Add(Component);
			}
		}
		return Found;
	}
}

UVDSSoftBodyComponent::UVDSSoftBodyComponent()
{
	PrimaryComponentTick.bCanEverTick = false; // the vehicle calls it in the right order
}

bool UVDSSoftBodyComponent::IsAvailable()
{
	static const bool bAvailable = []()
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("VDSNoSoftSUV")) || !FPackageName::DoesPackageExist(VDSSoftBody::BlueprintPackage))
		{
			return false;
		}
		// The plugin would fall back to a made-up cage that does not fit these meshes.
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("SUVDamage"));
		return Plugin.IsValid() && Plugin->IsEnabled() && FPaths::FileExists(Plugin->GetBaseDir() / TEXT("Resources/cage.json"));
	}();
	return bAvailable;
}

UVDSSoftBodyComponent* UVDSSoftBodyComponent::TryCreate(AVDSDestructibleVehicle& InVehicle)
{
	if (!IsAvailable())
	{
		return nullptr;
	}
	UClass* Source = LoadClass<ASUVDestructibleCar>(nullptr, VDSSoftBody::BlueprintClass);
	const ASUVDestructibleCar* Defaults = Source ? Source->GetDefaultObject<ASUVDestructibleCar>() : nullptr;
	if (!Defaults || Defaults->Meshes.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[VDSSoftBody] %s has no meshes. Run Import-Destructible-SUV.ps1 again. Using the ordinary SUV."), VDSSoftBody::BlueprintPackage);
		return nullptr;
	}

	USUVDamageComponent* Damage = NewObject<USUVDamageComponent>(&InVehicle);
	Damage->GlassDiceMesh = Defaults->Damage ? Defaults->Damage->GlassDiceMesh.Get() : nullptr;
	int32 Found[4] = { INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE };
	if (Damage->LoadCage())
	{
		static const FName WheelNames[4] = { TEXT("FL"), TEXT("FR"), TEXT("RL"), TEXT("RR") };
		for (int32 i = 0; i < 4; ++i)
		{
			Found[i] = Damage->GetCage().Wheels.IndexOfByPredicate([&](const FSUVCageWheel& W) { return W.Name == WheelNames[i]; });
		}
	}
	if (MakeArrayView(Found).Contains(INDEX_NONE))
	{
		UE_LOG(LogTemp, Warning, TEXT("[VDSSoftBody] The cage file is missing or has no wheels. Using the ordinary SUV."));
		Damage->DestroyComponent();
		return nullptr;
	}

	UVDSSoftBodyComponent* SoftBody = NewObject<UVDSSoftBodyComponent>(&InVehicle);
	SoftBody->Vehicle = &InVehicle;
	SoftBody->DamageComponent = Damage;
	SoftBody->SourceClass = Source;
	for (int32 i = 0; i < 4; ++i)
	{
		SoftBody->CageWheel[i] = Found[i];
	}
	SoftBody->RegisterComponent();
	return SoftBody;
}

void UVDSSoftBodyComponent::FitVehicle()
{
	using namespace VDSSoftBody;
	const FSUVCage& Cage = Get(DamageComponent)->GetCage();
	UBoxComponent* Chassis = Vehicle->ChassisBox;

	Chassis->SetCollisionObjectType(ECC_Vehicle); // what the plugin's parts look for when they pass through their own car
	Chassis->SetUseCCD(true);
	Chassis->SetBoxExtent(CoreHalfCm, true);
	Chassis->SetCenterOfMass(FVector::ZeroVector); // the plugin works it out from the cage

	Vehicle->RestChassisHalfCm = BodyHalfCm;
	Vehicle->ChassisMassKg = static_cast<float>(Cage.TotalMass);
	Vehicle->WheelRadiusCm = static_cast<float>(Cage.Wheels[CageWheel[0]].Radius * 100.0);
	Vehicle->WheelWidthCm = 24.0f;

	// The spring anchor stands this far above the hub, so that the car rests at its design height.
	const double AnchorAboveHub = Vehicle->SuspensionRestLengthCm - 980.0 / 88.0;
	for (int32 i = 0; i < 4; ++i)
	{
		const FVector Hub = USUVDamageComponent::ToUE(Cage.Wheels[CageWheel[i]].P);
		WheelAnchors[i] = Hub + FVector(0.0, 0.0, AnchorAboveHub - CoreHeightCm);
		Vehicle->WheelLocalOffsets[i] = WheelAnchors[i];
	}

	// The chassis centre is lower than the ordinary SUV's, so the outside cameras are raised by the difference.
	const FVector CameraLift(0.0, 0.0, AVDSDestructibleVehicle::GetRideHeightCm(EVDSVehicleCategory::SUV) - CoreHeightCm);
	Vehicle->ChaseSpringArm->SetRelativeLocation(CameraLift);
	Vehicle->ExteriorSpringArm->SetRelativeLocation(CameraLift);
	Vehicle->FirstPersonCamera->SetRelativeLocation(FVector(0.0, 38.5, 58.0)); // behind the wheel of a right-hand-drive car
	Vehicle->LeftHeadlight->SetRelativeLocation(FVector(232.0, -70.0, 8.0));
	Vehicle->RightHeadlight->SetRelativeLocation(FVector(232.0, 70.0, 8.0));
}

void UVDSSoftBodyComponent::TakeOver()
{
	using namespace VDSSoftBody;
	USUVDamageComponent* Damage = Get(DamageComponent);
	const ASUVDestructibleCar* Defaults = SourceClass->GetDefaultObject<ASUVDestructibleCar>();
	UBoxComponent* Chassis = Vehicle->ChassisBox;

	SetSynchronousPhysics(true);
	Damage->RegisterComponent();

	auto AddPivot = [this](USceneComponent* Parent)
	{
		USceneComponent* Pivot = NewObject<USceneComponent>(Vehicle.Get());
		Pivot->SetupAttachment(Parent);
		Pivot->RegisterComponent();
		BuiltComponents.Add(Pivot);
		return Pivot;
	};
	for (int32 i = 0; i < 4; ++i)
	{
		WheelPivots.Add(AddPivot(Chassis));
		WheelSpinners.Add(AddPivot(WheelPivots[i]));
	}
	PostDrive(); // puts the pivots at the wheels

	// As ASUVDestructibleCar::BuildMeshes.
	TArray<TPair<FName, USceneComponent*>> Meshes;
	for (const auto& Entry : Defaults->Meshes)
	{
		UObject* Asset = Entry.Value;
		UMeshComponent* Mesh = nullptr;
		FVector Centre = FVector::ZeroVector;
		if (USkeletalMesh* Skinned = Cast<USkeletalMesh>(Asset))
		{
			UPoseableMeshComponent* Poseable = NewObject<UPoseableMeshComponent>(Vehicle.Get());
			Poseable->SetSkinnedAssetAndUpdate(Skinned);
			Poseable->SetBoundsScale(1.6f); // crushed and swinging parts leave their rest bounds
			Centre = Skinned->GetBounds().Origin;
			Mesh = Poseable;
		}
		else if (UStaticMesh* Rigid = Cast<UStaticMesh>(Asset))
		{
			UStaticMeshComponent* Static = NewObject<UStaticMeshComponent>(Vehicle.Get());
			Static->SetStaticMesh(Rigid);
			Centre = Rigid->GetBounds().Origin;
			Mesh = Static;
		}
		if (!Mesh)
		{
			continue;
		}

		USceneComponent* Parent = Chassis;
		FVector Offset(0.0, 0.0, -CoreHeightCm);
		const FString Name = Entry.Key.ToString();
		const bool bWheel = Name.StartsWith(TEXT("SM_Wheel_"));
		if (bWheel || Name.StartsWith(TEXT("SM_Caliper_")))
		{
			for (int32 i = 0; i < 4; ++i)
			{
				const FSUVCageWheel& Wheel = Damage->GetCage().Wheels[CageWheel[i]];
				if (Name.EndsWith(Wheel.Name.ToString()))
				{
					// Meshes exported in car space sit at the wheel position; meshes with their own pivot sit at the origin.
					const FVector Hub = USUVDamageComponent::ToUE(Wheel.P);
					Parent = bWheel ? WheelSpinners[i] : WheelPivots[i];
					Offset = FVector::Dist(Centre, Hub) < Centre.Length() ? -Hub : FVector::ZeroVector;
				}
			}
		}
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); // the hull boxes and the cage collide
		Mesh->SetupAttachment(Parent);
		Mesh->SetRelativeLocation(Offset);
		Mesh->RegisterComponent();
		Mesh->ComponentTags.Add(Entry.Key);	// so the driver-view switch can find a part
		BuiltComponents.Add(Mesh);
		Meshes.Emplace(Entry.Key, Mesh);
	}

	Damage->SetBody(Chassis, FVector(0.0, 0.0, -CoreHeightCm));
	for (const TPair<FName, USceneComponent*>& Mesh : Meshes)
	{
		Damage->RegisterMesh(Mesh.Key, Mesh.Value);
	}
	for (UPrimitiveComponent* Hull : FindPluginParts(*Vehicle, true))
	{
		Hull->SetPhysMaterialOverride(AVDSDebrisPiece::GetCrashMaterial(AVDSDebrisPiece::ESurface::Vehicle));
		Hull->OnComponentHit.AddUniqueDynamic(this, &UVDSSoftBodyComponent::HandleHullHit);
	}
	Damage->OnPartDetached.AddUniqueDynamic(this, &UVDSSoftBodyComponent::HandlePartDetached);
	// It sets the body back by one step and lets physics carry it forward, so nothing may read the car's place in between.
	Damage->AddTickPrerequisiteActor(Vehicle);
	PaneWasBroken.Init(false, Damage->Panes.Num());
	Damage->ForgetMotion();
}

void UVDSSoftBodyComponent::GiveBack()
{
	UBoxComponent* Chassis = Vehicle->ChassisBox;
	if (DamageComponent)
	{
		Chassis->OnComponentHit.RemoveAll(DamageComponent);
		DamageComponent->DestroyComponent(); // takes the loose parts with it
		DamageComponent = nullptr;
	}
	for (UPrimitiveComponent* Part : VDSSoftBody::FindPluginParts(*Vehicle, false))
	{
		// The plugin uses fixed names, and the next car must not find the old ones.
		Part->Rename(*MakeUniqueObjectName(Vehicle, Part->GetClass()).ToString(), nullptr, REN_DontCreateRedirectors | REN_NonTransactional);
		Part->DestroyComponent();
	}
	for (USceneComponent* Component : BuiltComponents)
	{
		if (Component) Component->DestroyComponent();
	}
	BuiltComponents.Reset();
	WheelPivots.Reset();
	WheelSpinners.Reset();
	Airbags.Reset();

	Chassis->SetCollisionObjectType(ECC_PhysicsBody);
	Chassis->SetUseCCD(false);
	Chassis->SetMaxDepenetrationVelocity(NAME_None, AVDSDebrisPiece::MaxDepenetrationCmPerSec);
	Vehicle->ChaseSpringArm->SetRelativeLocation(FVector::ZeroVector);
	Vehicle->ExteriorSpringArm->SetRelativeLocation(FVector::ZeroVector);
	SetSynchronousPhysics(false);
}

void UVDSSoftBodyComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	SetSynchronousPhysics(false);
	Super::EndPlay(EndPlayReason);
}

void UVDSSoftBodyComponent::SetSynchronousPhysics(bool bSynchronous)
{
	const UPhysicsSettings* Settings = UPhysicsSettings::Get();
	FPhysScene* Scene = GetWorld() ? GetWorld()->GetPhysicsScene() : nullptr;
	Chaos::FPhysicsSolver* Solver = Scene ? Scene->GetSolver() : nullptr;
	if (bSynchronous == bSynchronousPhysics || !Settings->bTickPhysicsAsync || !Solver)
	{
		return;
	}
	bSynchronousPhysics = bSynchronous;
	Solver->WaitOnPendingTasks_External();
	if (bSynchronous)
	{
		Solver->DisableAsyncMode();
	}
	else
	{
		Solver->EnableAsyncMode(Settings->AsyncFixedTimeStepSize);
	}
}

void UVDSSoftBodyComponent::SetFrozen(bool bFrozen)
{
	USUVDamageComponent* Damage = VDSSoftBody::Get(DamageComponent);
	if (!bFrozen)
	{
		// Switching physics on again works mass and inertia out afresh, from the small core box.
		Damage->SetBody(Vehicle->ChassisBox, FVector(0.0, 0.0, -VDSSoftBody::CoreHeightCm));
		Damage->ForgetMotion();
	}
	Damage->SetComponentTickEnabled(!bFrozen);
}

void UVDSSoftBodyComponent::ForgetMotion()
{
	VDSSoftBody::Get(DamageComponent)->ForgetMotion();
}

void UVDSSoftBodyComponent::ApplyImpact(const FVector& Point, const FVector& Impulse, float RadiusCm)
{
	if (!Vehicle->bStagingFrozen)
	{
		VDSSoftBody::Get(DamageComponent)->ApplyImpact(Point, Impulse, RadiusCm);
	}
}

void UVDSSoftBodyComponent::ApplyBlast(const FVector& Origin, float RadiusCm)
{
	if (!Vehicle->bStagingFrozen)
	{
		VDSSoftBody::Get(DamageComponent)->ApplyExplosion(Origin, RadiusCm, VDSSoftBody::DrumBlastPaS);
	}
}

float UVDSSoftBodyComponent::GetCrushNearM(const FVector& LocalPoint, float RadiusCm) const
{
	const FSUVCage& Cage = VDSSoftBody::Get(DamageComponent)->GetCage();
	const FVector3d Centre = USUVDamageComponent::FromUE(LocalPoint + FVector(0.0, 0.0, VDSSoftBody::CoreHeightCm));
	const double RadiusM = RadiusCm * 0.01;
	double Largest = 0.0;
	for (int32 i = 0; i < Cage.Nodes.Num(); ++i)
	{
		if (Cage.Active[i] && (Cage.Nodes[i].P0 - Centre).SquaredLength() < RadiusM * RadiusM)
		{
			Largest = FMath::Max(Largest, (Cage.X[i] - Cage.Nodes[i].P0).Length());
		}
	}
	return static_cast<float>(Largest);
}

void UVDSSoftBodyComponent::PreDrive(float DeltaSeconds)
{
	// Test only, -VDSSideHit=<km/h> with -VDSAutoShowcase: one second after driving starts, throw the SUV sideways into a
	// fixed unseen block (positive: driver's side, negative: passenger's), photograph the view at 0.2, 2, 6 and 9 s, quit.
	static const float SideHitKmh = []() { float V = 0; FParse::Value(FCommandLine::Get(), TEXT("VDSSideHit="), V); return V; }();
	if (SideHitKmh != 0 && !Vehicle->bStagingFrozen)
	{
		static double From = -1, HitAt = -1;
		static int32 Shot = 0;
		UWorld* World = GetWorld();
		const double Now = World->GetTimeSeconds();
		if (From < 0) From = Now;
		if (HitAt < 0 && Now - From >= 1.0)
		{
			const double Side = FMath::Sign(SideHitKmh);
			const FVector Right = Vehicle->GetActorRightVector() * Side, Half(100.0, 50.0, 80.0);
			// As the plugin's side50 picture test: 40 cm clear of the body's 91 cm half-width, standing on the ground.
			// (The game car's chassis box is only the cabin core, narrower than its body.)
			FVector At = Vehicle->GetActorLocation() + Right * (91.0 + 40.0 + Half.Y);
			At.Z += Half.Z - VDSSoftBody::CoreHeightCm;
			FActorSpawnParameters Named;
			Named.Name = TEXT("VDSSideHitWall");
			AActor* Wall = World->SpawnActor<AActor>(Named);
			UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
			Box->SetBoxExtent(Half);
			Box->SetCollisionObjectType(ECC_WorldStatic);
			Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Box->SetCollisionResponseToAllChannels(ECR_Block);
			Wall->SetRootComponent(Box);
			Box->SetWorldLocationAndRotation(At, FRotator(0.0, Vehicle->GetActorRotation().Yaw, 0.0));
			Box->RegisterComponent();
			Vehicle->ChassisBox->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
			Vehicle->ChassisBox->SetPhysicsLinearVelocity(Right * FMath::Abs(SideHitKmh) / 3.6 * 100.0);
			ForgetMotion(); // the launch itself is not a crash
			HitAt = Now;
			UE_LOG(LogTemp, Log, TEXT("[VDSSideHit] t=%.3f launched sideways at %.0f km/h"), Now, SideHitKmh);
		}
		static const double ShotAt[] = { 0.2, 2.0, 6.0, 9.0 };
		if (HitAt >= 0 && Shot < 4 && Now - HitAt >= ShotAt[Shot])
		{
			FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("VDS_SideHit_%d.png"), Shot), true, false);
			UE_LOG(LogTemp, Log, TEXT("[VDSSideHit] t=%.3f picture %d, SUV damage %.1f%%"), Now, Shot, Vehicle->GetDamagePercent());
			++Shot;
		}
		if (Shot == 4 && Now - HitAt >= 9.8) FPlatformMisc::RequestExit(false);
	}
	PassOnContacts(DeltaSeconds);
	ReadDamage(DeltaSeconds);
	ReportScore(DeltaSeconds);
}

void UVDSSoftBodyComponent::StartCrashWindow(const FVector& VelocityBefore)
{
	if (Vehicle->CrashWindowLeft <= 0.0f)
	{
		Vehicle->CrashWindowLeft = VDSSoftBody::CrashWindowSeconds;
		Vehicle->PreCrashVelocity = VelocityBefore;
		Vehicle->PeakDeltaVCm = 0.0f;
		Vehicle->bHeavyImpactSent = false;
	}
}

void UVDSSoftBodyComponent::PassOnContacts(float DeltaSeconds)
{
	USUVDamageComponent* Damage = VDSSoftBody::Get(DamageComponent);
	for (const FSUVContactReport& Report : Damage->Contacts)
	{
		if (!Report.Component.IsValid())
		{
			continue;
		}
		FPendingContact* Pending = PendingContacts.FindByPredicate([&](const FPendingContact& P) { return P.Component == Report.Component; });
		if (!Pending)
		{
			Pending = &PendingContacts.AddDefaulted_GetRef();
			Pending->Component = Report.Component;
			// The vehicle notes its next speed after this, so the last one is from before the contact.
			Pending->OwnVelocity = Vehicle->LastTickVelocity;
			if (const AVDSDestructibleVehicle* StruckVehicle = Cast<AVDSDestructibleVehicle>(Report.Component->GetOwner()))
			{
				Pending->StruckVelocity = StruckVehicle->LastTickVelocity;
			}
			// Crash log (UNTESTED), off unless vds.CrashLog is 1. boost=1 above 65 km/h does not prove a nitro ram: the ram
			// also needs a human driver and uses the speed when the contact ends.
			UE_CLOG(VDSSoftBody::CrashLog != 0, LogTemp, Log, TEXT("[SUVCrash] t=%.3f frame=%.3f hit=%s speed=%.0f km/h boost=%d crush=%.3f m"),
				GetWorld()->GetTimeSeconds(), DeltaSeconds, *GetNameSafe(Report.Component->GetOwner()),
				Pending->OwnVelocity.Size() * 0.036, Vehicle->bBoost ? 1 : 0, GetCrushNearM(FVector::ZeroVector, 1000.0f));
		}
		const double Size = Report.Impulse.Size();
		Pending->Impulse += Report.Impulse;
		Pending->WeightedPoint += Report.Point * Size;
		Pending->Weight += Size;
		Pending->bTouched = true;
	}
	Damage->Contacts.Reset();

	for (int32 i = PendingContacts.Num() - 1; i >= 0; --i)
	{
		FPendingContact& Pending = PendingContacts[i];
		Pending.Age += DeltaSeconds;
		const bool bDone = !Pending.bTouched || Pending.Age >= VDSSoftBody::ContactWindowSeconds;
		Pending.bTouched = false;
		const FPendingContact Contact = Pending; // a drum that goes off here destroys actors
		if (bDone)
		{
			UE_CLOG(VDSSoftBody::CrashLog != 0, LogTemp, Log, TEXT("[SUVCrash] t=%.3f contact ended with %s: impulse %.0f N s over %.3f s, speed now %.0f km/h, boost=%d, crush=%.3f m"),
				GetWorld()->GetTimeSeconds(), *GetNameSafe(Contact.Component.IsValid() ? Contact.Component->GetOwner() : nullptr),
				Contact.Impulse.Size() * 0.01, Contact.Age, Vehicle->GetSpeedKmh(), Vehicle->bBoost ? 1 : 0, GetCrushNearM(FVector::ZeroVector, 1000.0f));
		}
		if (bDone)
		{
			PendingContacts.RemoveAtSwap(i, EAllowShrinking::No);
		}

		// The running total, so that frame rate and slow motion make no difference. A wreck's own weight on the road is not a crash.
		const double WeightNs = Vehicle->ChassisMassKg * 9.81 * Contact.Age;
		if (Contact.Impulse.Size() * 0.01 > FMath::Max(1300.0f, Vehicle->ChassisMassKg * 0.45f) + WeightNs)
		{
			StartCrashWindow(Contact.OwnVelocity);
		}

		UPrimitiveComponent* Struck = Contact.Component.Get();
		if (!Struck || Contact.Weight <= 0.0)
		{
			continue;
		}
		AActor* StruckActor = Struck->GetOwner();
		// Posts and drums react once, at a limit, so they get the running total each frame. A post should snap before it stops the car.
		if (bDone || Cast<AVDSCrashProp>(StruckActor))
		{
			const FVector Push = Contact.Impulse.GetSafeNormal();
			FHitResult Hit;
			Hit.bBlockingHit = true;
			Hit.Location = Hit.ImpactPoint = Contact.WeightedPoint / Contact.Weight;
			Hit.Normal = Hit.ImpactNormal = -Push;
			Hit.Component = Vehicle->ChassisBox.Get();
			if (bDone)
			{
				Vehicle->HandleSoftContact(StruckActor, Hit.ImpactPoint, Push, Contact.Impulse);
			}
			// The cage's pushes raise no hit events, so tell what was hit as Chaos would.
			if (Contact.Component.IsValid())
			{
				// By now a struck vehicle has gained part of its speed. Judge its driver from before the contact, at HandleChassisHit's own limit.
				AVDSDestructibleVehicle* StruckVehicle = Cast<AVDSDestructibleVehicle>(StruckActor);
				if (StruckVehicle && StruckVehicle->CrashWindowLeft <= 0.0f
					&& Contact.Impulse.Size() * 0.013 > FMath::Max(1300.0f, StruckVehicle->ChassisMassKg * 0.45f))
				{
					StruckVehicle->CrashWindowLeft = 0.15f;
					StruckVehicle->PreCrashVelocity = Contact.StruckVelocity;
					StruckVehicle->PeakDeltaVCm = 0.0f;
				}
				Struck->OnComponentHit.Broadcast(Struck, Vehicle, Vehicle->ChassisBox, Contact.Impulse, Hit);
			}
		}
	}
}

void UVDSSoftBodyComponent::ReadDamage(float /*DeltaSeconds*/)
{
	USUVDamageComponent* Damage = VDSSoftBody::Get(DamageComponent);
	const FSUVCage& Cage = Damage->GetCage();
	UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>();

	for (int32 i = 0; i < 4; ++i)
	{
		const FSUVTyre& Tyre = Damage->Tyres[CageWheel[i]];
		Vehicle->bWheelAttached[i] = !Tyre.bWheelLost;
		Vehicle->WheelToeDeg[i] = Tyre.ToeDeg;
		Vehicle->WheelCamberDeg[i] = -Tyre.CamberDeg;
		Vehicle->WheelLocalOffsets[i] = WheelAnchors[i] + Tyre.HubOffset;
		Vehicle->bHasBentAxle |= FMath::Abs(Tyre.ToeDeg) > 2.0f || FMath::Abs(Tyre.CamberDeg) > 2.0f;
		if (Tyre.bBurst && !Vehicle->bTyreBlown[i])
		{
			Vehicle->bTyreBlown[i] = true;
			Vehicle->bHasBlownTyre = true;
			if (FX)
			{
				const FVector WheelWorld = Vehicle->WheelMeshes[i]->GetComponentLocation();
				FX->PlayTyreBlowoutSound(WheelWorld);
				FX->SpawnSmokePuff(WheelWorld, FVector(0, 0, 85), FLinearColor(0.18f, 0.18f, 0.20f, 0.65f), 28.0f, 115.0f, 0.9f);
			}
		}
	}
	Vehicle->SteeringBias = FMath::Clamp((Vehicle->WheelToeDeg[0] + Vehicle->WheelToeDeg[1]) * 0.016f, -0.35f, 0.35f);

	for (const FSUVLamp& Lamp : Damage->Lamps)
	{
		if (Lamp.bBroken && Lamp.Name == TEXT("Head_L")) Vehicle->HeadlightHealth[0] = 0.0f;
		if (Lamp.bBroken && Lamp.Name == TEXT("Head_R")) Vehicle->HeadlightHealth[1] = 0.0f;
	}

	for (int32 PaneIndex = 0; PaneIndex < Damage->Panes.Num(); ++PaneIndex)
	{
		if (Damage->Panes[PaneIndex].State < ESUVGlassState::Broken || PaneWasBroken[PaneIndex])
		{
			continue;
		}
		PaneWasBroken[PaneIndex] = true;
		++NewPanes;
		if (FX && Cage.Glass[PaneIndex].Nodes.Num() > 0)
		{
			FX->PlayGlassShatterSound(Damage->ToWorld(Cage.X[Cage.Glass[PaneIndex].Nodes[0]]));
		}
	}

	Vehicle->bEngineOnFire = Damage->FireStage == ESUVFireStage::Runaway || Damage->FireStage == ESUVFireStage::Burning;

	// The sums over the cage are only worth doing while something changes, and once more afterwards.
	const bool bChanging = Damage->IsAwake() || Damage->FireStage != ESUVFireStage::None;
	if (bChanging || bDamageChanging)
	{
		bDamageChanging = bChanging;
		DamageRatio = Damage->GetOverallDamage();
		Vehicle->ChassisMassKg = static_cast<float>(Cage.GetActiveMass());

		// Airbags cut the power in the real car. Here that would end every run at the first bump, so only a crushed nose or battery does.
		double NoseM = 0.0;
		int32 NoseNodes = 0;
		for (int32 i = 0; i < Cage.Nodes.Num(); ++i)
		{
			if (Cage.Active[i] && Cage.Nodes[i].P0.X > 1.6 && Cage.Nodes[i].Part == TEXT("SM_Body"))
			{
				NoseM += FMath::Max(0.0, Cage.Nodes[i].P0.X - Cage.X[i].X);
				++NoseNodes;
			}
		}
		const float NoseCrush = static_cast<float>(NoseM / FMath::Max(1, NoseNodes) / 0.8);
		Vehicle->EngineHealth = FMath::Min(Vehicle->EngineHealth, FMath::Clamp(1.0f - FMath::Max(NoseCrush, Damage->BatteryDamage), 0.0f, 1.0f));
	}
}

void UVDSSoftBodyComponent::ReportScore(float DeltaSeconds)
{
	ScoreWait += DeltaSeconds;
	const float Added = DamageRatio - ScoredRatio;
	if (ScoreWait < 0.25f || (Added < 0.002f && NewParts == 0 && NewPanes == 0))
	{
		return;
	}
	ScoreWait = 0.0f;
	if (UVDSScoringSubsystem* Scoring = GetWorld()->GetSubsystem<UVDSScoringSubsystem>())
	{
		Scoring->RecordCollisionDamage(
			static_cast<int32>(Vehicle->GetUniqueID()),
			VDS::GetVehicleSpec(VDS::VehicleCategory::SUV).BasePropertyValue,
			FMath::Max(0.0f, Added),
			NewParts,
			NewPanes,
			NewParts,
			GetWorld()->GetTimeSeconds());
	}
	ScoredRatio = FMath::Max(ScoredRatio, DamageRatio);
	NewParts = 0;
	NewPanes = 0;
}

void UVDSSoftBodyComponent::PostDrive()
{
	const float Steer = FMath::Clamp(Vehicle->SteerInput + Vehicle->SteeringBias, -1.0f, 1.0f) * 26.0f;
	for (int32 i = 0; i < WheelPivots.Num(); ++i)
	{
		WheelPivots[i]->SetRelativeLocationAndRotation(
			Vehicle->WheelMeshes[i]->GetRelativeLocation(),
			FRotator(0.0f, (i < 2 ? Steer : 0.0f) + Vehicle->WheelToeDeg[i], Vehicle->WheelCamberDeg[i]));
		if (WheelSpinners.IsValidIndex(i))
		{
			WheelSpinners[i]->SetRelativeRotation(FRotator(-Vehicle->WheelSpinDegrees, 0.0f, 0.0f));
		}
	}
	UpdateAirbags();

	// -SUVSeeOverBonnet=1: a game choice, off by default. A folded bonnet stands above the driver's eye and hides the road
	// (real ones do fold up too); with the switch on it is not drawn while the camera is in the driver's seat.
	static const bool bSeeOver = []() { int32 On = 0; FParse::Value(FCommandLine::Get(), TEXT("SUVSeeOverBonnet="), On); return On != 0; }();
	if (bSeeOver)
	{
		const USUVDamageComponent* Damage = VDSSoftBody::Get(DamageComponent);
		const FSUVCage& Cage = Damage->GetCage();
		const int32 Part = Cage.FindPart(TEXT("SM_Bonnet"));
		bool bHide = false;
		if (Part != INDEX_NONE && Vehicle->FirstPersonCamera->IsActive() && Damage->GetPartState(TEXT("SM_Bonnet")) != ESUVPartState::Detached)
		{
			// at rest the bonnet's highest point is 1.12 m
			for (int32 N : Cage.Parts[Part].Nodes) bHide |= Cage.Active[N] && Cage.X[N].Z > 1.25;
		}
		for (const TObjectPtr<USceneComponent>& Built : BuiltComponents)
		{
			if (Built && Built->ComponentHasTag(TEXT("SM_Bonnet"))) Built->SetHiddenInGame(bHide);
		}
	}
}

void UVDSSoftBodyComponent::UpdateAirbags()
{
	const USUVDamageComponent* Damage = VDSSoftBody::Get(DamageComponent);
	if (!Damage->bAirbagsDeployed && Damage->CurtainTime[0] < 0 && Damage->CurtainTime[1] < 0)
	{
		return;
	}
	// As ASUVDestructibleCar, but with the driver's bag on the right, where this car's wheel is. Car space, cm.
	auto RestPlace = [](int32 Bag)
	{
		if (Bag == 0) return FVector(38.0, 37.0, 98.0);
		if (Bag == 1) return FVector(52.0, -37.0, 98.0);
		const int32 Curtain = Bag - 2; // five cushions along each side
		return FVector(48.0 - 34.0 * (Curtain % 5), Curtain < 5 ? -66.0 : 66.0, 122.0);
	};
	if (Airbags.Num() == 0)
	{
		UStaticMesh* Ball = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		UMaterialInterface* Fabric = SourceClass->GetDefaultObject<ASUVDestructibleCar>()->AirbagMaterial;
		for (int32 Bag = 0; Bag < 12; ++Bag)
		{
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Vehicle.Get());
			Mesh->SetStaticMesh(Ball);
			if (Fabric) Mesh->SetMaterial(0, Fabric);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetupAttachment(Vehicle->ChassisBox);
			Mesh->RegisterComponent();
			Airbags.Add(Mesh);
			BuiltComponents.Add(Mesh);
		}
	}

	// As ASUVDestructibleCar: quick to fill; the front bags vent at once to a limp shape and are then hidden.
	const float T = Damage->AirbagTime;
	const float Fill = FMath::Clamp(T / SUVAirbag::Get().FillTime, 0.02f, 1.0f);
	const float FrontSoft = FMath::Clamp((T - SUVAirbag::Get().FrontVentStart) / SUVAirbag::Get().FrontVentTime, 0.0f, 1.0f);
	const FSUVCage& Cage = Damage->GetCage();
	for (int32 Bag = 0; Bag < Airbags.Num(); ++Bag)
	{
		const bool bFront = Bag < 2;
		const float Since = bFront ? T : Damage->CurtainTime[(Bag - 2) / 5];
		const double Soft = bFront ? FrontSoft : Damage->bOldCurtain ? FMath::Clamp((Since - 0.12f) / 1.5f, 0.0f, 1.0f) : FMath::Clamp((Since - SUVCurtain::HoldTime) / SUVCurtain::SagTime, 0.0f, 1.0f);
		const FVector Size = FMath::Lerp(bFront ? SUVAirbag::Get().FrontFull : SUVAirbag::Get().CurtainFull, bFront ? SUVAirbag::Get().FrontLimp : Damage->bOldCurtain ? FVector(0.42, 0.03, 0.32) : SUVAirbag::Get().CurtainLimp, Soft) * (bFront ? Fill : FMath::Clamp(Since / SUVAirbag::Get().FillTime, 0.02f, 1.0f));
		Airbags[Bag]->SetVisibility(bFront ? Damage->bAirbagsDeployed && T < SUVAirbag::Get().FrontHideAfter : Since >= 0);
		Airbags[Bag]->SetRelativeScale3D(Size);

		// Bags give way when the door beside them is pushed in.
		FVector Place = RestPlace(Bag);
		const double Side = FMath::Sign(Place.Y);
		const double Edge = bFront ? 70.0 : FMath::Abs(Place.Y);
		double Room = Edge;
		for (int32 i = 0; i < Cage.Nodes.Num(); ++i)
		{
			const FVector Rest = USUVDamageComponent::ToUE(Cage.Nodes[i].P0);
			if (Rest.Y * Side < 55.0 || FMath::Abs(Rest.X - Place.X) > 32.0 || Rest.Z < 80.0 || Rest.Z > 150.0)
			{
				continue;
			}
			Room = FMath::Min(Room, Edge - (Rest.Y - USUVDamageComponent::ToUE(Cage.X[i]).Y) * Side);
		}
		const double Inner = FMath::Max(bFront ? 5.0 : 20.0, Room - 50.0 * Size.Y - 2.0);
		Place.Y = Side * (bFront ? FMath::Min(FMath::Abs(Place.Y), Inner) : Inner);
		if (!bFront && !Damage->bOldCurtain)
		{
			double Rail = 0;
			for (int32 i = 0; i < Cage.Nodes.Num(); ++i)
			{
				const FVector Rest = USUVDamageComponent::ToUE(Cage.Nodes[i].P0);
				if (!Cage.Active[i] || Cage.Nodes[i].Part != FName("SM_Body") || Rest.Y * Side < SUVCurtain::RailYMin || Rest.Z < SUVCurtain::RailZMin || Rest.Z > SUVCurtain::RailZMax || FMath::Abs(Rest.X - Place.X) > 32.0) continue;
				Rail = FMath::Max(Rail, (Rest.Y - USUVDamageComponent::ToUE(Cage.X[i]).Y) * Side);
			}
			Place.Y = Side * SUVCurtain::CentreY(Rail);
		}
		if (bFront) Place.Z -= SUVAirbag::Get().FrontDrop * FrontSoft;
		else if (!Damage->bOldCurtain) Place.Z += 16.0 * Soft;
		Airbags[Bag]->SetRelativeLocation(Place - FVector(0.0, 0.0, VDSSoftBody::CoreHeightCm));
		if (!bFront && Since >= 0 && VDSSoftBody::CrashLog != 0)
		{
			static double Least[2] = { 1e9, 1e9 };
			const int32 Which = Place.Y > 0 ? 1 : 0;
			const double Face = FMath::Abs(Place.Y) - 50.0 * Size.Y; // the cushion's edge nearest the middle of the car
			if (Face < Least[Which] - 0.05)
			{
				Least[Which] = Face;
				UE_LOG(LogTemp, Log, TEXT("[SUVCurtain] t=%.3f %s curtain comes to %.1f cm from the centreline"), GetWorld()->GetTimeSeconds(), Which ? TEXT("driver-side") : TEXT("passenger-side"), Face);
			}
		}
	}
}

void UVDSSoftBodyComponent::HandlePartDetached(FName PartName, AActor* DetachedActor)
{
	++NewParts;
	if (VDSSoftBody::CrashLog != 0)
	{
		// What the car touches now: contacts still running, and this frame's, which the plugin has not passed on yet.
		TArray<FString> Touching;
		for (const FPendingContact& Contact : PendingContacts)
		{
			if (Contact.Component.IsValid()) Touching.AddUnique(GetNameSafe(Contact.Component->GetOwner()));
		}
		if (const USUVDamageComponent* Damage = VDSSoftBody::Get(DamageComponent))
		{
			for (const FSUVContactReport& Report : Damage->Contacts)
			{
				if (Report.Component.IsValid()) Touching.AddUnique(GetNameSafe(Report.Component->GetOwner()));
			}
		}
		UE_LOG(LogTemp, Log, TEXT("[SUVCrash] t=%.3f part off: %s from %s at %.0f km/h, touching %s"),
			GetWorld()->GetTimeSeconds(), *PartName.ToString(), *GetNameSafe(Vehicle.Get()), Vehicle->GetSpeedKmh(),
			Touching.Num() ? *FString::Join(Touching, TEXT("+")) : TEXT("nothing"));
		// mass, speed and push of what is touching
		for (const FPendingContact& C : PendingContacts)
		{
			const UPrimitiveComponent* Other = C.Component.Get();
			if (!Other) continue;
			const AVDSDestructibleVehicle* OV = Cast<AVDSDestructibleVehicle>(Other->GetOwner());
			UE_LOG(LogTemp, Log, TEXT("[SUVDetach]   %s touching %s: mass %.0f kg, speed %.0f km/h, push so far %.0f N s"), *PartName.ToString(),
				*GetNameSafe(Other->GetOwner()), Other->IsSimulatingPhysics() ? Other->GetMass() : 0.0f,
				(OV ? OV->LastTickVelocity : Other->GetComponentVelocity()).Size() * 0.036, C.Impulse.Size() * 0.01);
		}
	}
	const ASUVDebris* Part = Cast<ASUVDebris>(DetachedActor);
	// Wheels are cylinders, which the injury system cannot follow.
	if (UBoxComponent* Box = Part ? Cast<UBoxComponent>(Part->GetBody()) : nullptr)
	{
		if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
		{
			Injury->RegisterMover(Box, nullptr);
		}
	}
}

void UVDSSoftBodyComponent::HandleHullHit(UPrimitiveComponent* /*HitComponent*/, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	const USUVDamageComponent* Damage = VDSSoftBody::Get(DamageComponent);
	if (!Damage || Damage->IsAwake() || Vehicle->bStagingFrozen || NormalImpulse.Size() * 0.01 < Vehicle->ChassisMassKg * Damage->WakeSpeed)
	{
		return;
	}
	// Sliding up the face of a ramp is not a crash.
	const AVDSCrashProp* Prop = Cast<AVDSCrashProp>(OtherActor);
	if (Prop && !Prop->bIsBreakablePole && Prop->PropType == EVDSCrashPropType::LaunchRamp && FMath::Abs(Hit.ImpactNormal.Z) > 0.7f)
	{
		return;
	}
	// The event's sign depends on which body Chaos lists first. The dent always goes inwards.
	StartCrashWindow(Vehicle->LastTickVelocity);
	const FVector Inwards = Vehicle->GetActorLocation() - Hit.ImpactPoint;
	const FVector OnCar = FVector::DotProduct(NormalImpulse, Inwards) < 0.0 ? -NormalImpulse : NormalImpulse;
	Vehicle->HandleSoftContact(OtherActor, Hit.ImpactPoint, -OnCar.GetSafeNormal(), -OnCar);
	// The plugin only listens to the chassis box.
	Vehicle->ChassisBox->OnComponentHit.Broadcast(Vehicle->ChassisBox, OtherActor, OtherComp, OnCar, Hit);
}

#else // The plugin is absent: IsAvailable() is false, so none of these is ever called.

UVDSSoftBodyComponent::UVDSSoftBodyComponent() { PrimaryComponentTick.bCanEverTick = false; }
bool UVDSSoftBodyComponent::IsAvailable() { return false; }
UVDSSoftBodyComponent* UVDSSoftBodyComponent::TryCreate(AVDSDestructibleVehicle&) { return nullptr; }
void UVDSSoftBodyComponent::FitVehicle() {}
void UVDSSoftBodyComponent::TakeOver() {}
void UVDSSoftBodyComponent::GiveBack() {}
void UVDSSoftBodyComponent::SetFrozen(bool) {}
void UVDSSoftBodyComponent::ForgetMotion() {}
void UVDSSoftBodyComponent::PreDrive(float) {}
void UVDSSoftBodyComponent::PostDrive() {}
void UVDSSoftBodyComponent::ApplyImpact(const FVector&, const FVector&, float) {}
void UVDSSoftBodyComponent::ApplyBlast(const FVector&, float) {}
float UVDSSoftBodyComponent::GetCrushNearM(const FVector&, float) const { return 0.0f; }
void UVDSSoftBodyComponent::EndPlay(const EEndPlayReason::Type EndPlayReason) { Super::EndPlay(EndPlayReason); }
void UVDSSoftBodyComponent::HandlePartDetached(FName, AActor*) {}
void UVDSSoftBodyComponent::HandleHullHit(UPrimitiveComponent*, AActor*, UPrimitiveComponent*, FVector, const FHitResult&) {}

#endif
