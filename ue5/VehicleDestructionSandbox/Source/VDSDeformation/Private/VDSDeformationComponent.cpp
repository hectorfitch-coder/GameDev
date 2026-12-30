#include "VDSDeformationComponent.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Actor.h"

UVDSDeformationComponent::UVDSDeformationComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

VDS::VehicleCategory UVDSDeformationComponent::ToCoreCategory(EVDSVehicleCategory InCategory)
{
	return static_cast<VDS::VehicleCategory>(static_cast<uint8>(InCategory));
}

void UVDSDeformationComponent::BeginPlay()
{
	Super::BeginPlay();

	Lattice = MakeUnique<VDS::DeformationLattice>(
		ToCoreCategory(VehicleCategory), LatticeWidth, LatticeHeight, LatticeLength);

	if (AActor* Owner = GetOwner())
	{
		if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Owner->GetRootComponent()))
		{
			Prim->OnComponentHit.AddDynamic(this, &UVDSDeformationComponent::HandleOwnerHit);
		}
	}
}

void UVDSDeformationComponent::ResetDeformation()
{
	if (Lattice.IsValid())
	{
		Lattice->Reset();
		OnDamageUpdated.Broadcast(0.0f, 0.0f);
	}
}

void UVDSDeformationComponent::HandleOwnerHit(UPrimitiveComponent* /*HitComponent*/, AActor* /*OtherActor*/, UPrimitiveComponent* /*OtherComp*/, FVector NormalImpulse, const FHitResult& Hit)
{
	ApplyWorldImpact(Hit.ImpactPoint, NormalImpulse, 0.85f);
}

void UVDSDeformationComponent::ApplyWorldImpact(const FVector& WorldPoint, const FVector& WorldNormalImpulse, float ContactRadiusMeters)
{
	if (!Lattice.IsValid() || !GetOwner())
	{
		return;
	}

	const FTransform OwnerTransform = GetOwner()->GetActorTransform();
	// UE uses centimetres; core lattice uses metres.
	const FVector LocalPointM = OwnerTransform.InverseTransformPosition(WorldPoint) * 0.01f;
	const FVector LocalImpulseDir = OwnerTransform.InverseTransformVectorNoScale(WorldNormalImpulse.GetSafeNormal());
	const float ImpulseNs = static_cast<float>(WorldNormalImpulse.Size() * 0.01); // kg*cm/s -> N*s

	VDS::ImpactEvent Event;
	Event.LocalPoint = { static_cast<float>(LocalPointM.Y), static_cast<float>(LocalPointM.Z), static_cast<float>(LocalPointM.X) };
	Event.LocalDirection = { static_cast<float>(LocalImpulseDir.Y), static_cast<float>(LocalImpulseDir.Z), static_cast<float>(LocalImpulseDir.X) };
	Event.ImpulseNs = ImpulseNs;
	Event.ContactRadius = ContactRadiusMeters;
	Event.TimeSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;

	const VDS::ImpactResult Result = Lattice->ApplyImpact(Event);

	for (const VDS::DetachedPartEvent& Part : Result.DetachedParts)
	{
		OnPanelDetached.Broadcast(
			FName(VDS::DetachablePartName(Part.Part)),
			FVector(Part.LocalReleasePos.z * 100.0f, Part.LocalReleasePos.x * 100.0f, Part.LocalReleasePos.y * 100.0f),
			FVector(Part.ImpulseVelocity.z * 100.0f, Part.ImpulseVelocity.x * 100.0f, Part.ImpulseVelocity.y * 100.0f));
	}

	for (const VDS::GlassShatterEvent& Pane : Result.ShatteredGlass)
	{
		OnGlassShattered.Broadcast(
			FName(VDS::GlassPaneName(Pane.Pane)),
			FVector(Pane.LocalCentre.z * 100.0f, Pane.LocalCentre.x * 100.0f, Pane.LocalCentre.y * 100.0f));
	}

	if (Result.AddedDamageRatio > 0.0f)
	{
		OnDamageUpdated.Broadcast(Result.TotalDamageRatio, Result.PeakDisplacementMeters);
	}
}

float UVDSDeformationComponent::GetTotalDamageRatio() const
{
	return Lattice.IsValid() ? Lattice->GetTotalDamageRatio() : 0.0f;
}

FVector UVDSDeformationComponent::EvaluateLocalDisplacementCm(const FVector& RestLocalPosCm) const
{
	if (!Lattice.IsValid())
	{
		return FVector::ZeroVector;
	}
	const VDS::Vec3 CorePos = {
		static_cast<float>(RestLocalPosCm.Y * 0.01),
		static_cast<float>(RestLocalPosCm.Z * 0.01),
		static_cast<float>(RestLocalPosCm.X * 0.01)
	};
	const VDS::Vec3 DispM = Lattice->EvaluateVertexDisplacement(CorePos);
	return FVector(DispM.z * 100.0f, DispM.x * 100.0f, DispM.y * 100.0f);
}
