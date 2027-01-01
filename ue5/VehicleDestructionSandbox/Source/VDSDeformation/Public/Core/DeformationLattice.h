// Hybrid 3D plastic crumple lattice for real-time vehicle deformation.
// Pure C++17 (no Unreal Engine headers).
#pragma once

#include "DeformationMath.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace VDS
{
	enum class VehicleCategory : uint8_t
	{
		Car = 0,
		SUV = 1,
		Van = 2,
		Bus = 3,
		Lorry = 4
	};

	VDS_CORE_API const char* VehicleCategoryName(VehicleCategory Category);
	VDS_CORE_API VehicleCategory ParseVehicleCategory(const char* Name, bool* bOk = nullptr);

	struct VehicleSpec
	{
		VehicleCategory Category = VehicleCategory::Car;
		Vec3 DimensionsMeters = { 1.85f, 1.45f, 4.50f }; // X=Width, Y=Height, Z=Length
		float MassKg = 1450.0f;
		double BasePropertyValue = 28000.0; // Fictional property valuation (credits/GBP)
		float FrontCrumpleStiffness = 0.55f;
		float RearCrumpleStiffness = 0.60f;
		float SafetyCellStiffness = 1.85f;
		float ChassisRailStiffness = 2.40f;
		float MaxCrushFraction = 0.34f; // Max local crush relative to length/width axis
		float DetachImpulseScale = 1.0f;
	};

	VDS_CORE_API VehicleSpec GetVehicleSpec(VehicleCategory Category);

	enum class DetachablePartId : uint8_t
	{
		FrontBumper = 0,
		RearBumper,
		Bonnet,
		DoorFrontLeft,
		DoorFrontRight,
		DoorRearLeft,
		DoorRearRight,
		WheelFrontLeft,
		WheelFrontRight,
		WheelRearLeft,
		WheelRearRight,
		BootLid,
		WingFrontLeft,
		WingFrontRight,
		Count
	};

	enum class GlassPaneId : uint8_t
	{
		Windscreen = 0,
		RearWindow,
		SideLeft,
		SideRight,
		Count
	};

	VDS_CORE_API const char* DetachablePartName(DetachablePartId Part);
	VDS_CORE_API const char* GlassPaneName(GlassPaneId Pane);

	struct ImpactEvent
	{
		Vec3 LocalPoint;          // Impact point in vehicle local space (metres, origin at geometric centre)
		Vec3 LocalDirection;      // Direction impact pushes metal into vehicle (unit vector preferred)
		float ImpulseNs = 0.0f;   // Impulse magnitude in Newton-seconds
		float ContactRadius = 0.85f;
		float TimeSeconds = 0.0f;
	};

	struct DetachedPartEvent
	{
		DetachablePartId Part = DetachablePartId::FrontBumper;
		Vec3 LocalReleasePos;
		Vec3 ImpulseVelocity;
		float TimeSeconds = 0.0f;
	};

	struct GlassShatterEvent
	{
		GlassPaneId Pane = GlassPaneId::Windscreen;
		Vec3 LocalCentre;
		float TimeSeconds = 0.0f;
	};

	struct DebrisSpawnEvent
	{
		Vec3 LocalOrigin;
		Vec3 LocalVelocity;
		uint32_t PieceCount = 0;
		float EnergyJoules = 0.0f;
	};

	struct ImpactResult
	{
		float AddedDamageRatio = 0.0f;
		float TotalDamageRatio = 0.0f;
		float PeakDisplacementMeters = 0.0f;
		uint32_t AffectedNodes = 0;
		std::vector<DetachedPartEvent> DetachedParts;
		std::vector<DetachablePartId> LoosenedParts; // the latch has given, but the part still hangs on
		std::vector<GlassShatterEvent> ShatteredGlass;
		std::vector<DebrisSpawnEvent> DebrisSpawns;
	};

	struct LatticeNode
	{
		Vec3 RestLocalPos;
		Vec3 Displacement;
		float Stiffness = 1.0f;
		float PlasticStrain = 0.0f; // 0..1 accumulated hardening factor
		float CrashSpeed = 0.0f;    // m/s this node has taken so far in the current crash
		float PastSpeedSq = 0.0f;   // the same, squared and added up over earlier crashes
	};

	// A latch gives before the hinges do, so a panel swings open before it comes off. As a share of the limit at which it comes
	// off: above what the real crash tests reach, because their doors and bonnets stayed shut.
	inline constexpr float DoorLatchRatio = 0.75f;
	inline constexpr float BonnetLatchRatio = 0.90f; // also boot lids and the first side of a bumper

	/** 0 for a part that has nothing to hang from and simply comes off. */
	VDS_CORE_API float GetLatchRatio(DetachablePartId Part);

	class VDS_CORE_API DeformationLattice
	{
	public:
		static constexpr int DefaultNx = 4; // Width
		static constexpr int DefaultNy = 3; // Height
		static constexpr int DefaultNz = 6; // Length

		DeformationLattice(const VehicleSpec& InSpec, int InNx, int InNy, int InNz);
		explicit DeformationLattice(VehicleCategory Category = VehicleCategory::Car,
		                            int InNx = DefaultNx,
		                            int InNy = DefaultNy,
		                            int InNz = DefaultNz);

		const VehicleSpec& GetSpec() const { return Spec; }
		int GetNx() const { return Nx; }
		int GetNy() const { return Ny; }
		int GetNz() const { return Nz; }
		size_t GetNodeCount() const { return Nodes.size(); }
		const std::vector<LatticeNode>& GetNodes() const { return Nodes; }

		bool IsDirty() const { return bDirty; }
		void ClearDirty() { bDirty = false; }

		float GetTotalDamageRatio() const { return TotalDamageRatio; }
		float GetMaxDisplacementMeters() const { return MaxDisplacementMeters; }
		bool IsPartDetached(DetachablePartId Part) const;
		bool IsGlassShattered(GlassPaneId Pane) const;
		size_t GetDetachedPartCount() const;
		size_t GetShatteredGlassCount() const;
		float GetPartStressRatio(DetachablePartId Part) const;
		float GetFrontDamageRatio() const;
		void ComputeDeformedBoundsMeters(Vec3& OutMin, Vec3& OutMax) const;

		// Applies an impulse impact permanently deforming the lattice, checking detach/glass thresholds.
		ImpactResult ApplyImpact(const ImpactEvent& Event);

		// Trilinearly evaluates the deformed displacement offset for an arbitrary rest local-space vertex.
		Vec3 EvaluateVertexDisplacement(const Vec3& RestLocalPos) const;

		// Trilinearly evaluates accumulated plastic strain (0..1) for paint scraping / bare-metal reveal.
		float EvaluateVertexStrain(const Vec3& RestLocalPos) const;

		// Batch-evaluates vertex displacements for a mesh section (e.g. feeding RealtimeMeshComponent).
		void EvaluateMeshDisplacements(const std::vector<Vec3>& RestPositions,
		                               std::vector<Vec3>& OutDisplacements) const;

		// Restores lattice displacements, strain, attachments, glass, and damage to exact factory state.
		void Reset();

		// Returns approximate heap + inline memory footprint in bytes.
		size_t EstimateMemoryBytes() const;

	private:
		struct PartSlot
		{
			Vec3 LocalAnchor;
			float AccumulatedStress = 0.0f; // N s: this crash's load plus the weakening earlier hard crashes left
			float CrashLoad = 0.0f;         // N s in the current crash
			float Weakening = 0.0f;         // N s, kept for good
			float BreakThreshold = 1.0f;
			bool bLoose = false;
			bool bDetached = false;
		};

		struct GlassSlot
		{
			Vec3 LocalCentre;
			float AccumulatedStress = 0.0f;
			float ShatterThreshold = 1.0f;
			bool bShattered = false;
		};

		void BuildLattice();
		void FadeCrash(float Keep);
		void BuildPartAndGlassSlots();
		size_t NodeIndex(int Ix, int Iy, int Iz) const;

		VehicleSpec Spec;
		int Nx = DefaultNx;
		int Ny = DefaultNy;
		int Nz = DefaultNz;
		std::vector<LatticeNode> Nodes;
		std::array<PartSlot, static_cast<size_t>(DetachablePartId::Count)> Parts{};
		std::array<GlassSlot, static_cast<size_t>(GlassPaneId::Count)> Glass{};
		float TotalDamageRatio = 0.0f;
		float MaxDisplacementMeters = 0.0f;
		// A crash reaches the lattice as many contacts, as few or as many as the frame rate allows. They count as one.
		float LastContactSeconds = 0.0f;
		float CrashDeltaV = 0.0f;
		bool bDirty = false;
	};
}
