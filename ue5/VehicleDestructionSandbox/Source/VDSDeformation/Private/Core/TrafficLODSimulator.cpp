#include "Core/TrafficLODSimulator.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace VDS
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		double ElapsedMs(Clock::time_point Start, Clock::time_point End)
		{
			return std::chrono::duration<double, std::milli>(End - Start).count();
		}
	}

	TrafficLODSimulator::TrafficLODSimulator(uint32_t InVerticesPerActiveMesh)
		: VerticesPerActiveMesh(InVerticesPerActiveMesh)
	{
		// Deterministic sample vertex shell representing a vehicle body mesh for RMC eval benchmarking.
		SharedSampleVertices.resize(VerticesPerActiveMesh);
		for (uint32_t i = 0; i < VerticesPerActiveMesh; ++i)
		{
			const float T = static_cast<float>(i) / static_cast<float>(std::max<uint32_t>(VerticesPerActiveMesh, 1));
			SharedSampleVertices[i] = {
				std::sin(T * 37.1f) * 0.92f,
				(std::cos(T * 19.3f) * 0.5f) * 1.45f,
				(T - 0.5f) * 4.50f
			};
		}
		ScratchDisplacements.resize(VerticesPerActiveMesh);
	}

	void TrafficLODSimulator::LoadScenario(const ScenarioData& Scenario)
	{
		InitialScenario = Scenario;
		Reset();
	}

	void TrafficLODSimulator::Reset()
	{
		Vehicles.clear();
		Vehicles.reserve(InitialScenario.Vehicles.size());

		for (const PlacedVehicle& Pv : InitialScenario.Vehicles)
		{
			SimVehicleState State(Pv.Category);
			State.Id = Pv.Id;
			State.Position = Pv.PositionMeters;
			State.YawRadians = Pv.YawDegrees * (3.14159265f / 180.0f);
			State.Velocity = {
				std::sin(State.YawRadians) * Pv.InitialSpeedMps,
				0.0f,
				std::cos(State.YawRadians) * Pv.InitialSpeedMps
			};
			State.bPlayerControlled = Pv.bPlayerControlled;
			State.bYieldedToPhysics = Pv.bPlayerControlled;
			State.LODTier = Pv.bPlayerControlled ? VehicleLODTier::Tier0_ActiveDeform : VehicleLODTier::Tier2_MassCruise;
			State.TimeSinceLastImpact = Pv.bPlayerControlled ? 0.0f : 999.0f;
			UpdateWorldBounds(State);
			Vehicles.push_back(std::move(State));
		}

		Scorer.Reset();
		SimTimeSeconds = 0.0f;
		PooledDebrisCount = 0;
		PeakTier0Count = 0;
	}

	void TrafficLODSimulator::UpdateWorldBounds(SimVehicleState& V) const
	{
		const Vec3 Half = V.Lattice.GetSpec().DimensionsMeters * 0.5f;
		// Account for yaw orientation conservatively using XZ half-extents.
		const float C = std::abs(std::cos(V.YawRadians));
		const float S = std::abs(std::sin(V.YawRadians));
		const float Ex = Half.x * C + Half.z * S;
		const float Ez = Half.x * S + Half.z * C;
		V.WorldBounds.Min = { V.Position.x - Ex, V.Position.y - Half.y, V.Position.z - Ez };
		V.WorldBounds.Max = { V.Position.x + Ex, V.Position.y + Half.y, V.Position.z + Ez };
	}

	void TrafficLODSimulator::UpdateLODTiers()
	{
		Vec3 FocusPos{};
		for (const auto& V : Vehicles)
		{
			if (V.bPlayerControlled)
			{
				FocusPos = V.Position;
				break;
			}
		}

		for (auto& V : Vehicles)
		{
			const float DistSq = LengthSq(V.Position - FocusPos);
			if (V.bPlayerControlled || V.TimeSinceLastImpact < 2.0f || DistSq < 25.0f * 25.0f)
			{
				V.LODTier = VehicleLODTier::Tier0_ActiveDeform;
			}
			else if (V.bYieldedToPhysics || DistSq < 65.0f * 65.0f)
			{
				V.LODTier = VehicleLODTier::Tier1_MidField;
			}
			else
			{
				V.LODTier = VehicleLODTier::Tier2_MassCruise;
			}
		}
	}

	void TrafficLODSimulator::ResolveCollisions(float /*DeltaSeconds*/, double& OutDeformMs, uint32_t& OutImpacts)
	{
		const float Restitution = 0.22f;
		const float HighwayHalfWidth = 7.4f;

		for (size_t i = 0; i < Vehicles.size(); ++i)
		{
			SimVehicleState& A = Vehicles[i];

			// Roadside barrier containment / glancing impact (keeps pile-ups on the closed highway course).
			const float HalfW = A.Lattice.GetSpec().DimensionsMeters.x * 0.5f;
			if (std::abs(A.Position.x) + HalfW > HighwayHalfWidth)
			{
				const float Sign = (A.Position.x > 0.0f) ? 1.0f : -1.0f;
				A.Position.x = Sign * (HighwayHalfWidth - HalfW);
				const float RelSpeed = std::abs(A.Velocity.x);
				if (RelSpeed > 1.2f)
				{
					A.Velocity.x = -A.Velocity.x * 0.35f;
					A.bYieldedToPhysics = true;
					A.TimeSinceLastImpact = 0.0f;

					ImpactEvent Ev;
					Ev.LocalPoint = { Sign * HalfW, -0.2f, 0.0f };
					Ev.LocalDirection = { -Sign, 0.0f, 0.0f };
					Ev.ImpulseNs = A.MassKg * RelSpeed * 1.15f;
					Ev.ContactRadius = 1.2f;
					Ev.TimeSeconds = SimTimeSeconds;

					const auto T0 = Clock::now();
					const ImpactResult Res = A.Lattice.ApplyImpact(Ev);
					OutDeformMs += ElapsedMs(T0, Clock::now());
					++OutImpacts;

					uint32_t Debris = 0;
					for (const auto& D : Res.DebrisSpawns) Debris += D.PieceCount;
					PooledDebrisCount += Debris;

					Scorer.RecordEvent({
						A.Id,
						A.Lattice.GetSpec().BasePropertyValue,
						Res.AddedDamageRatio,
						static_cast<uint32_t>(Res.DetachedParts.size()),
						static_cast<uint32_t>(Res.ShatteredGlass.size()),
						Debris,
						SimTimeSeconds
					});
				}
			}

			for (size_t j = i + 1; j < Vehicles.size(); ++j)
			{
				SimVehicleState& B = Vehicles[j];
				if (!A.WorldBounds.Overlaps(B.WorldBounds)) continue;

				// Compute separation along shallowest horizontal overlap axis (X or Z).
				const float OverlapX = std::min(A.WorldBounds.Max.x, B.WorldBounds.Max.x) -
				                       std::max(A.WorldBounds.Min.x, B.WorldBounds.Min.x);
				const float OverlapZ = std::min(A.WorldBounds.Max.z, B.WorldBounds.Max.z) -
				                       std::max(A.WorldBounds.Min.z, B.WorldBounds.Min.z);

				Vec3 Normal;
				float Penetration = 0.0f;
				if (OverlapZ <= OverlapX)
				{
					Normal = (B.Position.z >= A.Position.z) ? Vec3(0, 0, 1) : Vec3(0, 0, -1);
					Penetration = OverlapZ;
				}
				else
				{
					Normal = (B.Position.x >= A.Position.x) ? Vec3(1, 0, 0) : Vec3(-1, 0, 0);
					Penetration = OverlapX;
				}

				const float InvMassA = 1.0f / std::max(A.MassKg, 200.0f);
				const float InvMassB = 1.0f / std::max(B.MassKg, 200.0f);
				const float InvMassSum = InvMassA + InvMassB;

				// Positional separation.
				A.Position -= Normal * (Penetration * (InvMassA / InvMassSum));
				B.Position += Normal * (Penetration * (InvMassB / InvMassSum));

				const Vec3 RelVel = B.Velocity - A.Velocity;
				const float VelAlongNormal = Dot(RelVel, Normal);
				if (VelAlongNormal > 0.0f) continue;

				const float ImpulseMag = -(1.0f + Restitution) * VelAlongNormal / InvMassSum;
				const Vec3 Impulse = Normal * ImpulseMag;
				A.Velocity -= Impulse * InvMassA;
				B.Velocity += Impulse * InvMassB;

				// Mild lateral scatter during severe rear-end hits to seed realistic highway cascades.
				if (ImpulseMag > 9000.0f)
				{
					const float SideKick = ((A.Id + B.Id) % 2 == 0 ? 1.0f : -1.0f) * Clamp(ImpulseMag / 22000.0f, 0.4f, 3.2f);
					A.Velocity.x -= SideKick * 0.45f;
					B.Velocity.x += SideKick * 0.75f;
				}

				A.bYieldedToPhysics = true;
				B.bYieldedToPhysics = true;
				A.TimeSinceLastImpact = 0.0f;
				B.TimeSinceLastImpact = 0.0f;
				A.LODTier = VehicleLODTier::Tier0_ActiveDeform;
				B.LODTier = VehicleLODTier::Tier0_ActiveDeform;

				const Vec3 ContactWorld = (A.Position + B.Position) * 0.5f;

				auto ApplyDeform = [&](SimVehicleState& V, const Vec3& InwardDir)
				{
					ImpactEvent Ev;
					Ev.LocalPoint = ContactWorld - V.Position;
					Ev.LocalDirection = InwardDir;
					Ev.ImpulseNs = ImpulseMag;
					Ev.ContactRadius = 1.15f;
					Ev.TimeSeconds = SimTimeSeconds;

					const auto T0 = Clock::now();
					const ImpactResult Res = V.Lattice.ApplyImpact(Ev);
					OutDeformMs += ElapsedMs(T0, Clock::now());
					++OutImpacts;

					uint32_t Debris = 0;
					for (const auto& D : Res.DebrisSpawns) Debris += D.PieceCount;
					PooledDebrisCount += Debris;

					Scorer.RecordEvent({
						V.Id,
						V.Lattice.GetSpec().BasePropertyValue,
						Res.AddedDamageRatio,
						static_cast<uint32_t>(Res.DetachedParts.size()),
						static_cast<uint32_t>(Res.ShatteredGlass.size()),
						Debris,
						SimTimeSeconds
					});
				};

				ApplyDeform(A, Normal * -1.0f);
				ApplyDeform(B, Normal);

				UpdateWorldBounds(A);
				UpdateWorldBounds(B);
			}
		}
	}

	StepMetrics TrafficLODSimulator::Step(float DeltaSeconds)
	{
		const auto StepStart = Clock::now();
		StepMetrics Metrics;

		const float FrictionDecel = std::max(0.25f, InitialScenario.Environment.RoadFriction * 4.8f);

		for (auto& V : Vehicles)
		{
			V.TimeSinceLastImpact += DeltaSeconds;
			if (V.bYieldedToPhysics)
			{
				// Simple tyre/braking drag after collision so wreckage settles naturally.
				const float Speed = Length(V.Velocity);
				if (Speed > 0.05f)
				{
					const float Decel = V.bPlayerControlled ? 1.1f : FrictionDecel * 0.65f;
					const float NewSpeed = std::max(0.0f, Speed - Decel * DeltaSeconds);
					V.Velocity *= (NewSpeed / Speed);
				}
			}
			V.Position += V.Velocity * DeltaSeconds;
			UpdateWorldBounds(V);
		}

		ResolveCollisions(DeltaSeconds, Metrics.DeformationMs, Metrics.ActiveImpacts);
		UpdateLODTiers();

		const auto EvalStart = Clock::now();
		for (auto& V : Vehicles)
		{
			switch (V.LODTier)
			{
			case VehicleLODTier::Tier0_ActiveDeform: ++Metrics.Tier0Count; break;
			case VehicleLODTier::Tier1_MidField: ++Metrics.Tier1Count; break;
			case VehicleLODTier::Tier2_MassCruise: ++Metrics.Tier2Count; break;
			}

			if (V.LODTier == VehicleLODTier::Tier0_ActiveDeform && V.Lattice.IsDirty())
			{
				V.Lattice.EvaluateMeshDisplacements(SharedSampleVertices, ScratchDisplacements);
				V.Lattice.ClearDirty();
				Metrics.MeshVertexEvaluations += static_cast<uint32_t>(SharedSampleVertices.size());
			}
		}
		Metrics.VertexEvalMs = ElapsedMs(EvalStart, Clock::now());
		PeakTier0Count = std::max(PeakTier0Count, Metrics.Tier0Count);

		SimTimeSeconds += DeltaSeconds;
		Metrics.TotalStepMs = ElapsedMs(StepStart, Clock::now());
		return Metrics;
	}

	size_t TrafficLODSimulator::EstimateTotalMemoryBytes() const
	{
		size_t Total = sizeof(*this) + Vehicles.capacity() * sizeof(SimVehicleState) +
		               (SharedSampleVertices.capacity() + ScratchDisplacements.capacity()) * sizeof(Vec3);
		for (const auto& V : Vehicles)
		{
			Total += V.Lattice.EstimateMemoryBytes();
		}
		return Total;
	}
}
