// 3-tier Physics & Deformation LOD traffic simulator for benchmarking 10/25/50/100 vehicles.
// Models broad-phase AABB collisions, impulse exchange, plastic crumple lattice updates,
// panel/glass detachment, pooled debris counts, and chain-reaction property-damage scoring.
#pragma once

#include "ChainReactionScorer.h"
#include "DeformationLattice.h"
#include "ScenarioModel.h"
#include <cstdint>
#include <vector>

namespace VDS
{
	enum class VehicleLODTier : uint8_t
	{
		Tier0_ActiveDeform = 0, // Hero/colliding: full lattice + vertex buffer eval
		Tier1_MidField = 1,     // Near active zone: simplified kinematics + throttled updates
		Tier2_MassCruise = 2    // Distant cruising traffic (Mass Entity analog)
	};

	struct SimVehicleState
	{
		uint32_t Id = 0;
		Vec3 Position;
		Vec3 Velocity;
		float YawRadians = 0.0f;
		float MassKg = 1450.0f;
		bool bPlayerControlled = false;
		bool bYieldedToPhysics = false;
		VehicleLODTier LODTier = VehicleLODTier::Tier2_MassCruise;
		float TimeSinceLastImpact = 999.0f;
		DeformationLattice Lattice;
		AABB WorldBounds;

		explicit SimVehicleState(VehicleCategory Category = VehicleCategory::Car)
			: Lattice(Category)
		{
			MassKg = Lattice.GetSpec().MassKg;
		}
	};

	struct StepMetrics
	{
		double TotalStepMs = 0.0;
		double DeformationMs = 0.0;
		double VertexEvalMs = 0.0;
		uint32_t ActiveImpacts = 0;
		uint32_t Tier0Count = 0;
		uint32_t Tier1Count = 0;
		uint32_t Tier2Count = 0;
		uint32_t MeshVertexEvaluations = 0;
	};

	class TrafficLODSimulator
	{
	public:
		explicit TrafficLODSimulator(uint32_t InVerticesPerActiveMesh = 2500);

		void LoadScenario(const ScenarioData& Scenario);
		void Reset();

		StepMetrics Step(float DeltaSeconds);

		const std::vector<SimVehicleState>& GetVehicles() const { return Vehicles; }
		const DamageSummary& GetDamageSummary() const { return Scorer.GetSummary(); }
		float GetSimTimeSeconds() const { return SimTimeSeconds; }
		uint32_t GetPooledDebrisCount() const { return PooledDebrisCount; }
		uint32_t GetPeakTier0Count() const { return PeakTier0Count; }
		size_t EstimateTotalMemoryBytes() const;

	private:
		void UpdateWorldBounds(SimVehicleState& V) const;
		void UpdateLODTiers();
		void ResolveCollisions(float DeltaSeconds, double& OutDeformMs, uint32_t& OutImpacts);

		ScenarioData InitialScenario;
		std::vector<SimVehicleState> Vehicles;
		std::vector<Vec3> SharedSampleVertices;
		std::vector<Vec3> ScratchDisplacements;
		ChainReactionScorer Scorer;
		float SimTimeSeconds = 0.0f;
		uint32_t VerticesPerActiveMesh = 2500;
		uint32_t PooledDebrisCount = 0;
		uint32_t PeakTier0Count = 0;
	};
}
