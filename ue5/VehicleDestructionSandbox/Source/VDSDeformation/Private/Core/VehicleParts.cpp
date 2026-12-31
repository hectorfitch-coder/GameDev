#include "Core/VehicleParts.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace VDS
{
	namespace
	{
		// All in fractions of the body: U = length (-1 rear, 1 front), V = distance from the centre line (1 = side), W = height (0 to 1).
		struct PartRegion
		{
			DetachablePartId Part;
			int Side; // -1 left, 1 right, 0 across the centre line
			// A separate piece centred in this box, and not sticking far out of it, belongs to the part.
			float U0, U1, V0, V1, W0, W1;
			// The smaller box to cut out of a welded shell. Empty (U0 > U1) means never cut.
			float CutU0, CutU1, CutV0, CutW0, CutW1;
		};

		using EPart = DetachablePartId;

		const std::vector<PartRegion>& GetRegions(VehicleCategory Category)
		{
			static const std::vector<PartRegion> Car = {
				{ EPart::FrontBumper,    0,  0.76f,  1.10f, 0.00f, 1.20f, -0.10f, 0.36f,  0.80f,  1.10f, 0.00f, -0.10f, 0.36f },
				{ EPart::RearBumper,     0, -1.10f, -0.80f, 0.00f, 1.20f, -0.10f, 0.36f, -1.10f, -0.84f, 0.00f, -0.10f, 0.36f },
				{ EPart::Bonnet,         0,  0.38f,  0.98f, 0.00f, 0.80f,  0.45f, 0.80f,  0.40f,  0.96f, 0.00f,  0.45f, 0.74f },
				{ EPart::BootLid,        0, -1.10f, -0.50f, 0.00f, 0.82f,  0.36f, 0.82f, -1.10f, -0.58f, 0.00f,  0.42f, 0.80f },
				{ EPart::DoorFrontLeft, -1, -0.06f,  0.37f, 0.55f, 1.30f,  0.08f, 0.95f, -0.03f,  0.35f, 0.68f,  0.12f, 0.62f },
				{ EPart::DoorFrontRight, 1, -0.06f,  0.37f, 0.55f, 1.30f,  0.08f, 0.95f, -0.03f,  0.35f, 0.68f,  0.12f, 0.62f },
				{ EPart::DoorRearLeft,  -1, -0.50f, -0.06f, 0.55f, 1.30f,  0.08f, 0.95f, -0.42f, -0.03f, 0.68f,  0.12f, 0.62f },
				{ EPart::DoorRearRight,  1, -0.50f, -0.06f, 0.55f, 1.30f,  0.08f, 0.95f, -0.42f, -0.03f, 0.68f,  0.12f, 0.62f },
				{ EPart::WingFrontLeft, -1,  0.37f,  0.88f, 0.70f, 1.20f,  0.30f, 0.72f,  0.37f,  0.86f, 0.70f,  0.30f, 0.72f },
				{ EPart::WingFrontRight, 1,  0.37f,  0.88f, 0.70f, 1.20f,  0.30f, 0.72f,  0.37f,  0.86f, 0.70f,  0.30f, 0.72f },
			};
			static const std::vector<PartRegion> SUV = [] {
				std::vector<PartRegion> R = Car;
				R[3] = { EPart::BootLid, 0, -1.10f, -0.80f, 0.00f, 0.82f, 0.36f, 0.98f, -1.10f, -0.82f, 0.00f, 0.38f, 0.96f }; // upright tailgate
				return R;
			}();
			static const std::vector<PartRegion> Van = {
				{ EPart::FrontBumper,    0,  0.80f,  1.10f, 0.00f, 1.20f, -0.10f, 0.28f,  0.88f,  1.10f, 0.00f, -0.10f, 0.24f },
				{ EPart::RearBumper,     0, -1.10f, -0.84f, 0.00f, 1.20f, -0.10f, 0.28f, -1.10f, -0.92f, 0.00f, -0.10f, 0.22f },
				{ EPart::Bonnet,         0,  0.55f,  1.00f, 0.00f, 0.85f,  0.28f, 0.64f,  0.76f,  0.97f, 0.00f,  0.30f, 0.54f },
				{ EPart::BootLid,        0, -1.10f, -0.84f, 0.00f, 0.95f,  0.22f, 1.00f, -1.10f, -0.94f, 0.00f,  0.26f, 0.92f }, // back doors
				{ EPart::DoorFrontLeft, -1,  0.05f,  0.72f, 0.55f, 1.30f,  0.06f, 0.95f,  0.24f,  0.60f, 0.62f,  0.12f, 0.88f },
				{ EPart::DoorFrontRight, 1,  0.05f,  0.72f, 0.55f, 1.30f,  0.06f, 0.95f,  0.24f,  0.60f, 0.62f,  0.12f, 0.88f },
				{ EPart::DoorRearLeft,  -1, -0.50f,  0.05f, 0.55f, 1.30f,  0.06f, 0.95f,  1.00f, -1.00f, 0.00f,  0.00f, 0.00f },
				{ EPart::DoorRearRight,  1, -0.50f,  0.05f, 0.55f, 1.30f,  0.06f, 0.95f,  1.00f, -1.00f, 0.00f,  0.00f, 0.00f },
			};
			static const std::vector<PartRegion> Bus = {
				{ EPart::FrontBumper,    0,  0.90f,  1.10f, 0.00f, 1.20f, -0.10f, 0.22f,  0.93f,  1.10f, 0.00f, -0.10f, 0.20f },
				{ EPart::RearBumper,     0, -1.10f, -0.90f, 0.00f, 1.20f, -0.10f, 0.22f, -1.10f, -0.95f, 0.00f, -0.10f, 0.20f },
				{ EPart::DoorFrontLeft, -1,  0.60f,  0.94f, 0.55f, 1.30f,  0.04f, 0.88f,  0.72f,  0.88f, 0.60f,  0.08f, 0.76f },
				{ EPart::DoorFrontRight, 1,  0.60f,  0.94f, 0.55f, 1.30f,  0.04f, 0.88f,  0.72f,  0.88f, 0.60f,  0.08f, 0.76f },
				{ EPart::DoorRearLeft,  -1, -0.30f,  0.25f, 0.55f, 1.30f,  0.04f, 0.88f,  1.00f, -1.00f, 0.00f,  0.00f, 0.00f },
				{ EPart::DoorRearRight,  1, -0.30f,  0.25f, 0.55f, 1.30f,  0.04f, 0.88f,  1.00f, -1.00f, 0.00f,  0.00f, 0.00f },
			};
			static const std::vector<PartRegion> Lorry = {
				{ EPart::FrontBumper,    0,  0.80f,  1.10f, 0.00f, 1.20f, -0.10f, 0.22f,  0.88f,  1.10f, 0.00f, -0.10f, 0.20f },
				{ EPart::RearBumper,     0, -1.10f, -0.88f, 0.00f, 1.20f, -0.10f, 0.26f, -1.10f, -0.95f, 0.00f, -0.10f, 0.22f },
				{ EPart::Bonnet,         0,  0.76f,  1.10f, 0.00f, 0.80f,  0.20f, 0.52f,  0.86f,  1.10f, 0.00f,  0.24f, 0.46f }, // front panel
				{ EPart::DoorFrontLeft, -1,  0.22f,  0.95f, 0.50f, 1.30f,  0.14f, 0.85f,  0.32f,  0.62f, 0.58f,  0.20f, 0.72f },
				{ EPart::DoorFrontRight, 1,  0.22f,  0.95f, 0.50f, 1.30f,  0.14f, 0.85f,  0.32f,  0.62f, 0.58f,  0.20f, 0.72f },
			};
			switch (Category)
			{
			case VehicleCategory::SUV:   return SUV;
			case VehicleCategory::Van:   return Van;
			case VehicleCategory::Bus:   return Bus;
			case VehicleCategory::Lorry: return Lorry;
			default:                     return Car;
			}
		}

		struct PieceBounds
		{
			Vec3 Min{ 1e9f, 1e9f, 1e9f };
			Vec3 Max{ -1e9f, -1e9f, -1e9f };
			void Add(const Vec3& P)
			{
				Min = { std::min(Min.x, P.x), std::min(Min.y, P.y), std::min(Min.z, P.z) };
				Max = { std::max(Max.x, P.x), std::max(Max.y, P.y), std::max(Max.z, P.z) };
			}
		};

		uint64_t WeldKey(const Vec3& P)
		{
			// 0.1 mm grid, 21 bits an axis (+/- 104 m).
			auto Q = [](float V) { return static_cast<uint64_t>(static_cast<int64_t>(std::lround(V * 10000.0f)) + 1048576) & 0x1FFFFF; };
			return Q(P.x) | (Q(P.y) << 21) | (Q(P.z) << 42);
		}

		uint32_t FindRoot(std::vector<uint32_t>& Parent, uint32_t A)
		{
			while (Parent[A] != A)
			{
				Parent[A] = Parent[Parent[A]];
				A = Parent[A];
			}
			return A;
		}
	}

	std::vector<uint8_t> ClassifyVehicleParts(
		VehicleCategory Category,
		const std::vector<Vec3>& Positions,
		const std::vector<uint32_t>& Indices,
		float HalfWidth)
	{
		const size_t NumTris = Indices.size() / 3;
		std::vector<uint8_t> Result(NumTris, NoPart);
		if (NumTris == 0 || Positions.empty())
		{
			return Result;
		}

		PieceBounds Body;
		for (const Vec3& Pos : Positions)
		{
			Body.Add(Pos);
		}
		const float MidZ = (Body.Min.z + Body.Max.z) * 0.5f;
		const float InvU = 2.0f / std::max(Body.Max.z - Body.Min.z, 0.1f);
		const float InvV = 1.0f / std::max(HalfWidth, 0.1f);
		const float InvW = 1.0f / std::max(Body.Max.y - Body.Min.y, 0.1f);
		// x = signed V, y = W, z = U
		auto ToBody = [&](const Vec3& Pos) -> Vec3
		{
			return { Pos.x * InvV, (Pos.y - Body.Min.y) * InvW, (Pos.z - MidZ) * InvU };
		};

		// Group the triangles into separately modelled pieces: triangles that share a corner position.
		std::vector<uint32_t> Weld(Positions.size());
		std::vector<uint32_t> Parent;
		{
			std::unordered_map<uint64_t, uint32_t> Seen;
			Seen.reserve(Positions.size());
			for (size_t i = 0; i < Positions.size(); ++i)
			{
				const auto Added = Seen.emplace(WeldKey(Positions[i]), static_cast<uint32_t>(Parent.size()));
				if (Added.second)
				{
					Parent.push_back(static_cast<uint32_t>(Parent.size()));
				}
				Weld[i] = Added.first->second;
			}
		}
		for (size_t t = 0; t < NumTris; ++t)
		{
			const uint32_t A = FindRoot(Parent, Weld[Indices[t * 3]]);
			Parent[FindRoot(Parent, Weld[Indices[t * 3 + 1]])] = A;
			Parent[FindRoot(Parent, Weld[Indices[t * 3 + 2]])] = A;
		}
		std::vector<PieceBounds> Pieces(Parent.size());
		for (size_t t = 0; t < NumTris; ++t)
		{
			PieceBounds& Piece = Pieces[FindRoot(Parent, Weld[Indices[t * 3]])];
			for (int k = 0; k < 3; ++k)
			{
				Piece.Add(ToBody(Positions[Indices[t * 3 + k]]));
			}
		}

		const std::vector<PartRegion>& Regions = GetRegions(Category);
		constexpr float MarginU = 0.10f;
		constexpr float MarginV = 0.12f;
		constexpr float MarginW = 0.12f;
		constexpr uint8_t Shell = 0xFE;
		std::vector<bool> HasOwnPanel(Regions.size(), false);
		std::vector<uint8_t> PiecePart(Parent.size(), NoPart);
		for (size_t p = 0; p < Pieces.size(); ++p)
		{
			const PieceBounds& B = Pieces[p];
			if (B.Min.x > B.Max.x)
			{
				continue; // not a root
			}
			const int Side = (B.Max.x < 0.05f) ? -1 : ((B.Min.x > -0.05f) ? 1 : 0);
			const float VFar = std::max(std::fabs(B.Min.x), std::fabs(B.Max.x));
			const float VNear = (Side == 0) ? 0.0f : std::min(std::fabs(B.Min.x), std::fabs(B.Max.x));
			const float U = (B.Min.z + B.Max.z) * 0.5f;
			const float V = (VNear + VFar) * 0.5f;
			const float W = (B.Min.y + B.Max.y) * 0.5f;
			for (size_t r = 0; r < Regions.size(); ++r)
			{
				const PartRegion& R = Regions[r];
				if ((R.Side == 0 || R.Side == Side)
					&& U >= R.U0 && U <= R.U1 && V >= R.V0 && V <= R.V1 && W >= R.W0 && W <= R.W1
					&& B.Min.z >= R.U0 - MarginU && B.Max.z <= R.U1 + MarginU
					&& VNear >= R.V0 - MarginV && VFar <= R.V1 + MarginV
					&& B.Min.y >= R.W0 - MarginW && B.Max.y <= R.W1 + MarginW)
				{
					PiecePart[p] = static_cast<uint8_t>(R.Part);
					const float Extent = (R.Side == 0) ? (B.Max.x - B.Min.x) : (B.Max.z - B.Min.z);
					const float Full = (R.Side == 0) ? 2.0f * R.V1 : (R.U1 - R.U0);
					if (Extent > Full * 0.5f)
					{
						HasOwnPanel[r] = true;
					}
					break;
				}
			}
			// Only the body shell is cut, so that seats and other fittings are never sliced.
			if (PiecePart[p] == NoPart && (B.Max.z - B.Min.z > 0.7f || B.Max.x - B.Min.x > 1.4f))
			{
				PiecePart[p] = Shell;
			}
		}

		for (size_t t = 0; t < NumTris; ++t)
		{
			const uint8_t Part = PiecePart[FindRoot(Parent, Weld[Indices[t * 3]])];
			if (Part != Shell)
			{
				Result[t] = Part;
				continue;
			}
			const Vec3 C = ToBody((Positions[Indices[t * 3]] + Positions[Indices[t * 3 + 1]] + Positions[Indices[t * 3 + 2]]) / 3.0f);
			for (size_t r = 0; r < Regions.size(); ++r)
			{
				const PartRegion& R = Regions[r];
				if (!HasOwnPanel[r] && (R.Side == 0 || C.x * static_cast<float>(R.Side) > 0.0f)
					&& C.z >= R.CutU0 && C.z <= R.CutU1
					&& std::fabs(C.x) >= R.CutV0 && std::fabs(C.x) <= R.V1
					&& C.y >= R.CutW0 && C.y <= R.CutW1)
				{
					Result[t] = static_cast<uint8_t>(R.Part);
					break;
				}
			}
		}
		return Result;
	}
}
