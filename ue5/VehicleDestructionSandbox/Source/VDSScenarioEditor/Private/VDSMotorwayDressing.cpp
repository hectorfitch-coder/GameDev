// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSMotorwayDressing.h"
#include "VDSRoadMeshBuilder.h"
#include "Core/Scenery.h"
#include "Core/UKMotorway.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"

static TAutoConsoleVariable<int32> CVarVDSUKMotorway(
	TEXT("vds.UKMotorway"), 1,
	TEXT("1: the road is dressed as the M1 past Redbourn. 0: as it was before, with a city beside it. Applies on the next restart of the layout."));

static TAutoConsoleVariable<float> CVarVDSVergePlants(
	TEXT("vds.VergePlants"), 1.0f,
	TEXT("Multiplies how many plants grow beside the M1, on top of the Foliage setting. 0: none. Applies when the road is next built."));

namespace
{
	const FLinearColor ConcreteCol(0.40f, 0.40f, 0.38f);
	const FLinearColor SteelCol(0.42f, 0.44f, 0.46f);
	const FLinearColor TimberCol(0.16f, 0.13f, 0.10f);
	const FLinearColor MotorwayBlue(0.0f, 0.10f, 0.45f);
	const FLinearColor SignalBlack(0.012f, 0.012f, 0.013f);
	const FLinearColor DeckCol(0.20f, 0.20f, 0.19f);

	constexpr float NearFace = -VDS::Road::HalfW;
	constexpr float FarFace = VDS::Road::FarMaxY;
	constexpr float GantryTop = 1060.0f;
	constexpr float GantryBeamZ = 860.0f;
	constexpr float SignalZ = 700.0f;
	constexpr float BoardZ = 960.0f;
	constexpr float BoardHalfY = 240.0f;
	constexpr float BoardHalfZ = 130.0f;
	constexpr float BarrierPostSpacing = 320.0f;
	constexpr float FenceY = VDS::EmbankmentTopMaxY - 100.0f;
	constexpr float FenceSpacing = 300.0f;

	/** One flat face along the road between two points across it, facing away from Inside. */
	void AddStrip(FRoadMeshBuilder& Mesh, int32 Section, float X0, float X1, const FVector2D& From, const FVector2D& To,
		const FVector2D& Inside, const FLinearColor& Colour)
	{
		FVector A(X0 - CentreStretchX, From.X, From.Y);
		FVector B(X1 - CentreStretchX, From.X, From.Y);
		FVector C(X1 - CentreStretchX, To.X, To.Y);
		FVector D(X0 - CentreStretchX, To.X, To.Y);
		FVector Normal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		const FVector2D Outwards = (From + To) * 0.5 - Inside;
		if (Normal.Y * Outwards.X + Normal.Z * Outwards.Y < 0.0)
		{
			Swap(A, B); // keeps the first edge along the road, as the texture is
			Swap(C, D);
			Normal = -Normal;
		}
		Mesh.AddFace(Section, A, B, C, D, Normal, Colour, 0.006f);
	}

	/** A wavy steel beam on the near or the outer side, its front on the face of the solid barrier. */
	void AddSteelBeam(FRoadMeshBuilder& Mesh, float X0, float X1, bool bNear)
	{
		if (X1 - X0 < 1.0f) return;
		// How far back from the front, and the height.
		const FVector2D Wave[] = { { 2.0, 45.0 }, { 0.0, 48.0 }, { 0.0, 54.0 }, { 8.0, 59.0 }, { 8.0, 63.0 }, { 0.0, 68.0 }, { 0.0, 74.0 }, { 2.0, 77.0 } };
		const float Face = bNear ? NearFace : FarFace;
		const float Back = bNear ? -1.0f : 1.0f;
		for (int32 i = 0; i + 1 < UE_ARRAY_COUNT(Wave); ++i)
		{
			const FVector2D From(Face + Back * Wave[i].X, Wave[i].Y);
			const FVector2D To(Face + Back * Wave[i + 1].X, Wave[i + 1].Y);
			const FVector2D Behind((From.X + To.X) * 0.5 + Back * 50.0, (From.Y + To.Y) * 0.5);
			AddStrip(Mesh, 4, X0, X1, From, To, Behind, SteelCol); // the steel material shows its back too
		}
	}

	/** Calls Each for the parts of X0 to X1 that no joining road takes. */
	void OutsideGap(float X0, float X1, float InnerY, float OuterY, VDSUKMotorway::FNearGap NearGap, TFunctionRef<void(float, float)> Each)
	{
		float GapMin = 0.0f, GapMax = 0.0f;
		if (!NearGap(InnerY, OuterY, GapMin, GapMax))
		{
			Each(X0, X1);
			return;
		}
		if (GapMin > X0) Each(X0, FMath::Min(GapMin, X1));
		if (GapMax < X1) Each(FMath::Max(GapMax, X0), X1);
	}

	/** Every X at the spacing from the road's start that falls from X0 up to X1. */
	void ForEachAlong(float X0, float X1, float Spacing, TFunctionRef<void(float)> Each)
	{
		for (int32 i = FMath::CeilToInt32((X0 - VDS::Road::MinX) / Spacing); VDS::Road::MinX + i * Spacing < X1; ++i)
		{
			Each(VDS::Road::MinX + i * Spacing);
		}
	}

	struct FGantrySpan
	{
		float VergeY;    // the leg beside the hard shoulder
		float CentreY;   // of its carriageway
		float Face;      // which way along X its signs look: towards the traffic
	};
	FGantrySpan SpanOf(const VDS::UK::Gantry& Gantry)
	{
		return Gantry.bNear ? FGantrySpan{ NearFace - 120.0f, 0.0f, -1.0f } : FGantrySpan{ FarFace + 120.0f, VDS::Road::FarCentreY, 1.0f };
	}

	/** The middle of a blue board: the exit's over the left-hand lanes, the way ahead over the others. */
	FVector BoardPlace(const VDS::UK::Gantry& Gantry, bool bExit)
	{
		const FGantrySpan Span = SpanOf(Gantry);
		return FVector(Gantry.X + Span.Face * 62.0f, Span.CentreY + Span.Face * (bExit ? 1.0f : -1.0f) * 270.0f, BoardZ);
	}

	void AddBridge(FRoadMeshBuilder& Mesh, float X)
	{
		const float HalfX = VDS::UK::BridgeHalfWidth;
		const float HalfY = VDS::EmbankmentTopMaxY;
		// Piers beside both hard shoulders and in the central reserve, inside the solid barrier there.
		for (const float Y : { NearFace - 175.0f, FarFace + 175.0f })
		{
			for (const float Along : { -300.0f, 0.0f, 300.0f })
			{
				Mesh.AddBox(3, FVector(X + Along, Y, 340.0f), FVector(45.0f, 45.0f, 340.0f), ConcreteCol, 0.003f);
			}
			Mesh.AddBox(3, FVector(X, Y, 655.0f), FVector(HalfX - 40.0f, 60.0f, 29.0f), ConcreteCol, 0.003f);
		}
		for (const float Along : { -300.0f, 0.0f, 300.0f })
		{
			Mesh.AddBox(3, FVector(X + Along, VDS::Road::CentralBarrierY, 342.0f), FVector(45.0f, 40.0f, 342.0f), ConcreteCol, 0.003f);
		}
		// The deck runs from bank to bank, with walls under its ends.
		Mesh.AddBox(6, FVector(X, 0.0f, 702.0f), FVector(HalfX, HalfY, 18.0f), DeckCol, 0.003f);
		for (const float Side : { -1.0f, 1.0f })
		{
			Mesh.AddBox(3, FVector(X, Side * (VDS::EmbankmentTopMinY + HalfY) * 0.5f, 342.0f),
				FVector(HalfX, (HalfY - VDS::EmbankmentTopMinY) * 0.5f, 342.0f), ConcreteCol, 0.003f);
		}
		for (const float Edge : { -HalfX + 14.0f, HalfX - 14.0f })
		{
			Mesh.AddBox(3, FVector(X + Edge, 0.0f, 756.0f), FVector(14.0f, HalfY, 36.0f), ConcreteCol, 0.004f);
			Mesh.AddBox(4, FVector(X + Edge, 0.0f, 822.0f), FVector(5.0f, HalfY, 4.0f), SteelCol, 0.006f);
			Mesh.AddBox(4, FVector(X + Edge, 0.0f, 806.0f), FVector(3.0f, HalfY, 2.5f), SteelCol, 0.006f);
		}
	}

	void AddGantry(FRoadMeshBuilder& Mesh, const VDS::UK::Gantry& Gantry)
	{
		const FGantrySpan Span = SpanOf(Gantry);
		const float HalfSpan = FMath::Abs(VDS::Road::CentralBarrierY - Span.VergeY) * 0.5f;
		const float MidY = (VDS::Road::CentralBarrierY + Span.VergeY) * 0.5f;
		for (const float Along : { -32.0f, 32.0f })
		{
			for (const float Y : { Span.VergeY, VDS::Road::CentralBarrierY })
			{
				Mesh.AddBox(4, FVector(Gantry.X + Along, Y, GantryTop * 0.5f), FVector(10.0f, 14.0f, GantryTop * 0.5f), SteelCol, 0.004f);
			}
			for (const float Z : { GantryBeamZ - 65.0f, GantryBeamZ + 65.0f })
			{
				Mesh.AddBox(4, FVector(Gantry.X + Along, MidY, Z), FVector(7.0f, HalfSpan, 7.0f), SteelCol, 0.004f);
			}
		}
		// A signal over each lane.
		for (const float LaneY : VDS::Road::LaneY)
		{
			const FVector Place(Gantry.X + Span.Face * 48.0f, Span.CentreY + LaneY, SignalZ);
			Mesh.AddBox(5, Place, FVector(14.0f, 84.0f, 78.0f), SteelCol);
			Mesh.AddBox(5, Place + FVector(Span.Face * 2.0f, 0.0f, 0.0f), FVector(14.0f, 76.0f, 70.0f), SignalBlack);
		}
		if (Gantry.Sign.Junction == 0) return;
		for (const bool bExit : { true, false })
		{
			const FVector Place = BoardPlace(Gantry, bExit);
			Mesh.AddBox(5, Place - FVector(Span.Face * 5.0f, 0.0f, 0.0f), FVector(5.0f, BoardHalfY, BoardHalfZ), VDSUKMotorway::PaintWhite);
			Mesh.AddBox(5, Place - FVector(Span.Face * 4.0f, 0.0f, 0.0f), FVector(5.0f, BoardHalfY - 8.0f, BoardHalfZ - 8.0f), MotorwayBlue);
		}
	}

	struct FPlantMesh
	{
		const TCHAR* Names[6];
		int32 CullCm;
	};
	// By VDS::UK::PlantKind. Whichever of these have been imported are used.
	const FPlantMesh PlantMeshes[VDS::UK::PlantKinds] = {
		{ { TEXT("SM_UK_Grass_A"), TEXT("SM_UK_Grass_B"), TEXT("SM_UK_Grass_C"),
			TEXT("SM_UK_WildGrass_A"), TEXT("SM_UK_WildGrass_B"), TEXT("SM_UK_WildGrass_C") }, 9000 },
		{ { TEXT("SM_UK_Weed_A"), TEXT("SM_UK_Weed_B"), TEXT("SM_UK_Weed_C") }, 6000 },
		{ { TEXT("SM_UK_Nettle_A"), TEXT("SM_UK_Nettle_B"), TEXT("SM_UK_Nettle_C") }, 7000 },
		{ { TEXT("SM_UK_Shrub_A"), TEXT("SM_UK_Shrub_B"), TEXT("SM_UK_Shrub_C") }, 30000 },
	};
	const TCHAR* const AssetFolder = TEXT("/Game/UKMotorway");

	template <typename T>
	T* FindOwnAsset(const TCHAR* Name)
	{
		const FString Package = FString::Printf(TEXT("%s/%s"), AssetFolder, Name);
		if (!FPackageName::DoesPackageExist(Package)) return nullptr;
		return LoadObject<T>(nullptr, *FString::Printf(TEXT("%s.%s"), *Package, Name));
	}

	/** The scanned steel barrier: one length of beam with two posts, its front towards +Y. Null if it isn't imported. */
	UStaticMesh* FindRail()
	{
		return FindOwnAsset<UStaticMesh>(TEXT("SM_UK_Rail"));
	}
	constexpr float RailLength = 400.0f;  // from one to the next; the beams overlap a little beyond it
	constexpr float RailFront = 7.5f;     // its front from its origin
	constexpr float RailTaller = 1.2f;    // lifts its beam to about the height of a British one
	constexpr float RailSunk = 6.0f;      // its posts' feet below the road's surface

	/** The share of plants that the player's Foliage setting shows. */
	float PlantShare()
	{
		const IConsoleVariable* Foliage = IConsoleManager::Get().FindConsoleVariable(TEXT("sg.FoliageQuality"));
		const float Shares[] = { 0.3f, 0.5f, 0.75f, 1.0f };
		return Shares[FMath::Clamp(Foliage ? Foliage->GetInt() : 3, 0, 3)] * CVarVDSVergePlants.GetValueOnGameThread();
	}
}

bool VDSUKMotorway::IsOn()
{
	return CVarVDSUKMotorway.GetValueOnGameThread() != 0;
}

UMaterialInterface* VDSUKMotorway::FindMaterial(int32 Section)
{
	if (!IsOn()) return nullptr;
	switch (Section)
	{
	case 0: return FindOwnAsset<UMaterialInterface>(TEXT("M_UK_Grass_Ground"));
	case 1: return FindOwnAsset<UMaterialInterface>(TEXT("M_UK_Asphalt"));
	case 2: return FindOwnAsset<UMaterialInterface>(TEXT("M_UK_Paint"));
	case 3:
	case 6: return FindOwnAsset<UMaterialInterface>(TEXT("M_UK_Concrete"));
	default: return nullptr;
	}
}

void VDSUKMotorway::BuildStretch(FRoadMeshBuilder& Mesh, float X0, float X1, FNearGap NearGap)
{
	// Lane lines. Only their tops are ever seen.
	for (const float X : VDS::UK::LaneLineXs(X0, X1))
	{
		for (const float CentreY : { 0.0f, VDS::Road::FarCentreY })
		{
			for (const float Y : { -VDS::Road::LaneWidth, 0.0f, VDS::Road::LaneWidth })
			{
				AddStrip(Mesh, 2, X, X + VDS::UK::LaneLineLength, FVector2D(CentreY + Y - VDS::UK::LaneLineHalfWidth, 1.7),
					FVector2D(CentreY + Y + VDS::UK::LaneLineHalfWidth, 1.7), FVector2D(CentreY + Y, -50.0), PaintWhite);
			}
		}
	}

	// A concrete barrier down the middle: a low step, sloping sides and a flat top.
	const FVector2D Side[] = { { 45.0, 0.0 }, { 45.0, 8.0 }, { 42.0, 14.0 }, { 38.0, 98.0 }, { 33.0, 105.0 } };
	const FVector2D Middle(VDS::Road::CentralBarrierY, 50.0);
	for (const double Left : { -1.0, 1.0 })
	{
		for (int32 i = 0; i + 1 < UE_ARRAY_COUNT(Side); ++i)
		{
			AddStrip(Mesh, 3, X0, X1, FVector2D(Middle.X + Left * Side[i].X, Side[i].Y),
				FVector2D(Middle.X + Left * Side[i + 1].X, Side[i + 1].Y), Middle, ConcreteCol);
		}
	}
	AddStrip(Mesh, 3, X0, X1, FVector2D(Middle.X - 33.0, 105.0), FVector2D(Middle.X + 33.0, 105.0), Middle, ConcreteCol);

	// Steel barriers beside the hard shoulders.
	if (!FindRail())
	{
		OutsideGap(X0, X1, VDS::Road::HalfW, VDS::Road::HalfW + 2.0f * VDS::Road::BarrierHalfW, NearGap, [&](float From, float To) { AddSteelBeam(Mesh, From, To, true); });
		AddSteelBeam(Mesh, X0, X1, false);
	}

	// Timber rails along the top of both banks.
	for (const float Y : { -FenceY, FenceY })
	{
		for (const float Z : { 45.0f, 80.0f, 115.0f })
		{
			Mesh.AddRun(5, X0, X1, Y, VDS::EmbankmentTopZ + Z, 2.0f, 5.0f, TimberCol, 0.006f);
		}
	}

	// Twin-armed lamps in the central reserve, on the game's own spacing.
	for (int32 i = FMath::CeilToInt32((X0 - VDS::Road::LampX) / VDS::Road::LampSpacing); VDS::Road::LampX + i * VDS::Road::LampSpacing < X1; ++i)
	{
		const float X = VDS::Road::LampX + i * VDS::Road::LampSpacing;
		if (!VDS::UK::HasLamp(X)) continue;
		Mesh.AddBox(4, FVector(X, VDS::Road::CentralBarrierY, VDS::UK::LampZ * 0.5f), FVector(9.0f, 9.0f, VDS::UK::LampZ * 0.5f), SteelCol, 0.006f);
		Mesh.AddBox(4, FVector(X, VDS::Road::CentralBarrierY, VDS::UK::LampZ), FVector(4.0f, VDS::UK::LampReach - 30.0f, 4.0f), SteelCol, 0.006f);
		for (const float Arm : { -1.0f, 1.0f })
		{
			Mesh.AddBox(4, FVector(X, VDS::Road::CentralBarrierY + Arm * VDS::UK::LampReach, VDS::UK::LampZ - 3.0f), FVector(16.0f, 38.0f, 6.0f), SteelCol, 0.006f);
		}
	}

	for (const float X : VDS::UK::BridgeXs())
	{
		if (X >= X0 && X < X1) AddBridge(Mesh, X);
	}
	for (const VDS::UK::Gantry& Gantry : VDS::UK::Gantries())
	{
		if (Gantry.X >= X0 && Gantry.X < X1) AddGantry(Mesh, Gantry);
	}
}

void VDSUKMotorway::BuildDetails(FRoadMeshBuilder& Mesh, float X0, float X1, int32 Layout, FNearGap NearGap)
{
	auto InGap = [&](float X, float InnerY, float OuterY)
	{
		float GapMin = 0.0f, GapMax = 0.0f;
		return NearGap(InnerY, OuterY, GapMin, GapMax) && X > GapMin - 20.0f && X < GapMax + 20.0f;
	};

	for (const VDS::UK::Stud& Stud : VDS::UK::PlanStuds(Layout, X0, X1))
	{
		FLinearColor Colour = PaintWhite;
		switch (Stud.Colour)
		{
		case VDS::UK::StudColour::Red: Colour = FLinearColor(0.55f, 0.02f, 0.02f); break;
		case VDS::UK::StudColour::Amber: Colour = FLinearColor(0.75f, 0.28f, 0.01f); break;
		case VDS::UK::StudColour::Green: Colour = FLinearColor(0.02f, 0.40f, 0.10f); break;
		default: break;
		}
		Mesh.AddMark(Stud.X - 5.0f, Stud.X + 5.0f, Stud.Y, 1.8f, 5.0f, Colour);
	}

	// Posts under the steel beams, and under the timber rails.
	if (!FindRail()) ForEachAlong(X0, X1, BarrierPostSpacing, [&](float X)
	{
		if (!InGap(X, VDS::Road::HalfW, VDS::Road::HalfW + 2.0f * VDS::Road::BarrierHalfW))
		{
			Mesh.AddBox(4, FVector(X, NearFace - 14.0f, 36.0f), FVector(3.0f, 5.5f, 38.0f), SteelCol, 0.006f);
		}
		Mesh.AddBox(4, FVector(X, FarFace + 14.0f, 36.0f), FVector(3.0f, 5.5f, 38.0f), SteelCol, 0.006f);
	});
	ForEachAlong(X0, X1, FenceSpacing, [&](float X)
	{
		for (const float Y : { -FenceY, FenceY })
		{
			Mesh.AddBox(5, FVector(X, Y, VDS::EmbankmentTopZ + 62.0f), FVector(6.0f, 6.0f, 66.0f), TimberCol, 0.006f);
		}
	});

	// A white post with a red band every 100 m, behind each hard shoulder.
	ForEachAlong(X0, X1, VDS::Road::MarkerSpacing, [&](float X)
	{
		for (const float Y : { NearFace - 130.0f, FarFace + 130.0f })
		{
			if (Y < 0.0f && InGap(X, VDS::Road::HalfW + 120.0f, VDS::Road::HalfW + 140.0f)) continue;
			Mesh.AddBox(2, FVector(X, Y, 50.0f), FVector(2.5f, 6.0f, 54.0f), PaintWhite);
			Mesh.AddBox(2, FVector(X, Y, 88.0f), FVector(3.0f, 6.5f, 7.0f), FLinearColor(0.5f, 0.02f, 0.02f));
		}
	});

	// The gantries' lattice.
	for (const VDS::UK::Gantry& Gantry : VDS::UK::Gantries())
	{
		if (Gantry.X < X0 || Gantry.X >= X1) continue;
		const float Verge = SpanOf(Gantry).VergeY;
		for (float Share = 0.0f; Share <= 1.001f; Share += 0.1f)
		{
			const float Y = FMath::Lerp(Verge, VDS::Road::CentralBarrierY, Share);
			for (const float Along : { -32.0f, 32.0f })
			{
				Mesh.AddBox(4, FVector(Gantry.X + Along, Y, GantryBeamZ), FVector(3.5f, 3.5f, 65.0f), SteelCol, 0.004f);
			}
			for (const float Z : { GantryBeamZ - 65.0f, GantryBeamZ + 65.0f })
			{
				Mesh.AddBox(4, FVector(Gantry.X, Y, Z), FVector(32.0f, 3.5f, 3.5f), SteelCol, 0.004f);
			}
		}
	}
}

TArray<VDSUKMotorway::FSignText> VDSUKMotorway::SignTexts()
{
	TArray<FSignText> Result;
	for (const VDS::UK::Gantry& Gantry : VDS::UK::Gantries())
	{
		const VDS::UK::Exit& Sign = Gantry.Sign;
		if (Sign.Junction == 0) continue;
		const float Face = SpanOf(Gantry).Face;
		// Text reads from the side its X axis points to, which is towards the oncoming driver.
		const float Yaw = Face < 0.0f ? 180.0f : 0.0f;
		const FVector InFront(Face * 3.0f, 0.0f, 0.0f);
		FString Exit = FString::Printf(TEXT("J%d  %hs<br>%hs"), Sign.Junction, Sign.Road, Sign.Place);
		if (Sign.Distance[0]) Exit += FString::Printf(TEXT("<br>%hs"), Sign.Distance);
		Result.Add({ BoardPlace(Gantry, true) + InFront, Yaw, 48.0f, Exit });
		Result.Add({ BoardPlace(Gantry, false) + InFront, Yaw, 56.0f, FString::Printf(TEXT("%hs<br>M1"), Sign.Ahead) });
	}
	return Result;
}

void UVDSMotorwayDressing::Clear(int32 Stretch)
{
	for (int32 i = Sets.Num() - 1; i >= 0; --i)
	{
		if (Sets[i].Stretch != Stretch) continue;
		if (UInstancedStaticMeshComponent* Mesh = Sets[i].Mesh.Get()) Mesh->DestroyComponent();
		Sets.RemoveAtSwap(i);
	}
}

void UVDSMotorwayDressing::Build(int32 Stretch, int32 Layout, float X0, float X1, VDSUKMotorway::FNearGap NearGap)
{
	Clear(Stretch);
	BuildRails(Stretch, X0, X1, NearGap);
	BuildPlants(Stretch, Layout);
}

void UVDSMotorwayDressing::BuildRails(int32 Stretch, float X0, float X1, VDSUKMotorway::FNearGap NearGap)
{
	UStaticMesh* Rail = FindRail();
	AActor* Owner = GetOwner();
	if (!Rail || !Owner) return;

	TArray<FTransform> Places;
	auto AddLine = [&](float From, float To, bool bNear)
	{
		if (To - From < RailLength * 0.25f) return;
		// A whole number of lengths, each stretched a little to fit.
		const int32 Count = FMath::Max(1, FMath::RoundToInt32((To - From) / RailLength));
		const float Step = (To - From) / Count;
		const FVector Scale(Step / RailLength, 1.0f, RailTaller);
		for (int32 i = 0; i < Count; ++i)
		{
			// The far side's are turned to face the traffic, so each starts at its other end.
			Places.Add(bNear
				? FTransform(FRotator::ZeroRotator, FVector(From + i * Step, NearFace - RailFront, -RailSunk), Scale)
				: FTransform(FRotator(0.0f, 180.0f, 0.0f), FVector(From + (i + 1) * Step, FarFace + RailFront, -RailSunk), Scale));
		}
	};
	OutsideGap(X0, X1, VDS::Road::HalfW, VDS::Road::HalfW + 2.0f * VDS::Road::BarrierHalfW, NearGap, [&](float From, float To) { AddLine(From, To, true); });
	AddLine(X0, X1, false);
	if (Places.Num() == 0) return;

	UHierarchicalInstancedStaticMeshComponent* Set = NewObject<UHierarchicalInstancedStaticMeshComponent>(Owner);
	Set->SetupAttachment(Owner->GetRootComponent());
	Set->SetStaticMesh(Rail);
	Set->SetCollisionEnabled(ECollisionEnabled::NoCollision); // the arena's own solid barrier stops cars
	Set->bAffectDistanceFieldLighting = false;
	Set->RegisterComponent();
	Set->AddInstances(Places, false, true);
	Sets.Add({ Stretch, Set });
}

void UVDSMotorwayDressing::BuildPlants(int32 Stretch, int32 Layout)
{
	const float Share = PlantShare();
	AActor* Owner = GetOwner();
	if (Share <= 0.0f || !Owner) return;

	// The meshes there are for each kind, and a set of instances for each.
	TArray<UStaticMesh*> Meshes[VDS::UK::PlantKinds];
	TArray<TArray<FTransform>> Places[VDS::UK::PlantKinds];
	for (int32 Kind = 0; Kind < VDS::UK::PlantKinds; ++Kind)
	{
		for (const TCHAR* Name : PlantMeshes[Kind].Names)
		{
			if (!Name) break;
			if (UStaticMesh* Mesh = FindOwnAsset<UStaticMesh>(Name)) Meshes[Kind].Add(Mesh);
		}
		Places[Kind].SetNum(Meshes[Kind].Num());
	}

	int32 Index = 0;
	for (const VDS::UK::Plant& Plant : VDS::UK::PlanVerge(Layout, Stretch))
	{
		++Index;
		const int32 Kind = static_cast<int32>(Plant.Kind);
		if (Plant.Rank >= Share || Meshes[Kind].Num() == 0) continue;
		Places[Kind][Index % Meshes[Kind].Num()].Add(
			FTransform(FRotator(0.0f, Plant.YawDeg, 0.0f), FVector(Plant.X, Plant.Y, Plant.Z), FVector(Plant.Scale)));
	}

	for (int32 Kind = 0; Kind < VDS::UK::PlantKinds; ++Kind)
	{
		for (int32 i = 0; i < Meshes[Kind].Num(); ++i)
		{
			if (Places[Kind][i].Num() == 0) continue;
			UHierarchicalInstancedStaticMeshComponent* Set = NewObject<UHierarchicalInstancedStaticMeshComponent>(Owner);
			Set->SetupAttachment(Owner->GetRootComponent());
			Set->SetStaticMesh(Meshes[Kind][i]);
			Set->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			// Only bushes are big enough for their shadows to be missed.
			const bool bBush = Kind == static_cast<int32>(VDS::UK::PlantKind::Shrub);
			Set->SetCastShadow(bBush);
			Set->bVisibleInRayTracing = bBush;
			Set->bAffectDistanceFieldLighting = false;
			Set->SetCullDistances(PlantMeshes[Kind].CullCm * 3 / 4, PlantMeshes[Kind].CullCm);
			Set->RegisterComponent();
			Set->AddInstances(Places[Kind][i], false, true);
			Sets.Add({ Stretch, Set });
		}
	}
}
