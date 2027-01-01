// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#pragma once

#include "CoreMinimal.h"
#include "Core/TrafficLayout.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "VDSMotorwayDressing.h"

// X of the arena's root, which the road meshes are placed from.
constexpr float CentreStretchX = VDS::Road::CentreMinX + VDS::Road::StretchLength * 0.5f;

/** Road geometry being built. Places are given in world cm; a solid's sides face outwards. */
struct FRoadMeshBuilder
{
	struct FSection
	{
		TArray<FVector> Verts;
		TArray<int32> Tris;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FLinearColor> Colors;
		TArray<FProcMeshTangent> Tangents;
	};

	// 0: Urban park/verge ground, 1: Asphalt deck, 2: Lane lines, 3: Concrete barriers & retaining walls,
	// 4: Steel gantries & pedestrian railings, 5: Motorway signs, 6: Elevated sidewalks & overpass decks,
	// 7: Emissive lamp/overpass light strips.
	FSection Secs[8];

	// Corners are local to the road meshes, which are centred on the original stretch.
	void AddFace(int32 SecIdx, const FVector& P0, const FVector& P1, const FVector& P2, const FVector& P3,
		const FVector& N, const FLinearColor& Col, float UVScale)
	{
		FSection& S = Secs[SecIdx];
		const int32 Base = S.Verts.Num();
		S.Verts.Add(P0); S.Verts.Add(P1); S.Verts.Add(P2); S.Verts.Add(P3);
		const FVector TangentDir = (P1 - P0).GetSafeNormal();
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector P = S.Verts[Base + i];
			const FVector2D UV = (FMath::Abs(N.Z) > 0.5f)
				? FVector2D(P.X * UVScale, P.Y * UVScale)
				: (FMath::Abs(N.X) > 0.5f ? FVector2D(P.Y * UVScale, P.Z * UVScale) : FVector2D(P.X * UVScale, P.Z * UVScale));
			S.Normals.Add(N);
			S.Colors.Add(Col);
			S.UVs.Add(UV);
			S.Tangents.Add(FProcMeshTangent(TangentDir, false));
		}
		S.Tris.Add(Base); S.Tris.Add(Base + 2); S.Tris.Add(Base + 1);
		S.Tris.Add(Base); S.Tris.Add(Base + 3); S.Tris.Add(Base + 2);
	}

	void AddBox(int32 SecIdx, const FVector& WorldCentre, const FVector& Half, const FLinearColor& Col, float UVScale = 0.004f)
	{
		const FVector Center = WorldCentre - FVector(CentreStretchX, 0.0f, 0.0f);
		auto AddQuad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N)
		{
			AddFace(SecIdx, Center + A, Center + B, Center + C, Center + D, N, Col, UVScale);
		};
		// UE5 front-face winding (clockwise in left-handed space): outward normal == cross(B-A, C-A).
		AddQuad({ Half.X, Half.Y,-Half.Z }, {-Half.X, Half.Y,-Half.Z }, {-Half.X, Half.Y, Half.Z }, { Half.X, Half.Y, Half.Z }, { 0, 1, 0 });
		AddQuad({-Half.X,-Half.Y,-Half.Z }, { Half.X,-Half.Y,-Half.Z }, { Half.X,-Half.Y, Half.Z }, {-Half.X,-Half.Y, Half.Z }, { 0,-1, 0 });
		AddQuad({-Half.X,-Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { Half.X, Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, { 0, 0, 1 });
		// Nobody sees under the grass and the road or where their stretches meet, and the puddles' mirror has to see through
		// them from below.
		if (SecIdx > 1)
		{
			AddQuad({ Half.X,-Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { 1, 0, 0 });
			AddQuad({-Half.X, Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, {-1, 0, 0 });
			AddQuad({-Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, { 0, 0,-1 });
		}
	}

	/** A straight run along the road. */
	void AddRun(int32 SecIdx, float X0, float X1, float Y, float Z, float HalfY, float HalfZ, const FLinearColor& Col, float UVScale = 0.004f)
	{
		if (X1 - X0 > 1.0f)
		{
			AddBox(SecIdx, FVector((X0 + X1) * 0.5f, Y, Z), FVector((X1 - X0) * 0.5f, HalfY, HalfZ), Col, UVScale);
		}
	}

	/** Paint or a stud: only its top, so that the puddles' mirror sees past it from below. */
	void AddMark(float X0, float X1, float Y, float TopZ, float HalfY, const FLinearColor& Col)
	{
		if (X1 - X0 < 1.0f) return;
		const float A = X0 - CentreStretchX;
		const float B = X1 - CentreStretchX;
		AddFace(2, FVector(A, Y - HalfY, TopZ), FVector(B, Y - HalfY, TopZ), FVector(B, Y + HalfY, TopZ), FVector(A, Y + HalfY, TopZ),
			FVector::UpVector, Col, 0.004f);
	}

	/** A solid with a sloping or angled top: four corners in world XY (Z = top), with sides down to BottomZ. */
	void AddSlab(int32 SecIdx, FVector A, FVector B, FVector C, FVector D, float BottomZ, const FLinearColor& Col, float UVScale = 0.004f)
	{
		A.X -= CentreStretchX; B.X -= CentreStretchX; C.X -= CentreStretchX; D.X -= CentreStretchX;
		if (FVector::CrossProduct(B - A, C - A).Z < 0.0)
		{
			Swap(B, D);
		}
		FVector Top = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		if (Top.IsNearlyZero()) Top = FVector::UpVector;
		AddFace(SecIdx, A, B, C, D, Top, Col, UVScale);
		const FVector Corners[4] = { A, B, C, D };
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector P = Corners[i];
			const FVector Q = Corners[(i + 1) % 4];
			const FVector N = FVector(Q.Y - P.Y, P.X - Q.X, 0.0).GetSafeNormal();
			AddFace(SecIdx, FVector(P.X, P.Y, BottomZ), FVector(Q.X, Q.Y, BottomZ), Q, P, N, Col, UVScale);
		}
	}

	/** Replaces the mesh with what has been built. AsphaltMID is made once and shared by the stretches. */
	void Apply(UProceduralMeshComponent* Mesh, UObject* Outer, TObjectPtr<UMaterialInstanceDynamic>& AsphaltMID)
	{
		Mesh->ClearAllMeshSections();
		const TCHAR* MatPaths[8] = {
			TEXT("/Game/Materials/M_VDS_Grass.M_VDS_Grass"),
			TEXT("/Game/Materials/M_VDS_Asphalt.M_VDS_Asphalt"),
			TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR"),
			TEXT("/Game/Materials/M_VDS_Concrete.M_VDS_Concrete"),
			TEXT("/Game/Materials/M_VDS_Steel.M_VDS_Steel"),
			TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR"),
			TEXT("/Game/Materials/M_VDS_Concrete.M_VDS_Concrete"),
			TEXT("/Game/Materials/M_VDS_LampGlow.M_VDS_LampGlow")
		};
		for (int32 i = 0; i < 8; ++i)
		{
			const FSection& S = Secs[i];
			if (S.Verts.Num() == 0) continue;
			Mesh->CreateMeshSection_LinearColor(i, S.Verts, S.Tris, S.Normals, S.UVs, S.Colors, S.Tangents, false);
			UMaterialInterface* Mat = VDSUKMotorway::FindMaterial(i);
			if (!Mat) Mat = LoadObject<UMaterialInterface>(nullptr, MatPaths[i]);
			if (!Mat && i == 7) Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_Emissive.M_VDS_Emissive"));
			if (!Mat) Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

			if (i == 1 && Mat)
			{
				if (!AsphaltMID) AsphaltMID = UMaterialInstanceDynamic::Create(Mat, Outer);
				Mesh->SetMaterial(i, AsphaltMID ? static_cast<UMaterialInterface*>(AsphaltMID.Get()) : Mat);
			}
			else
			{
				Mesh->SetMaterial(i, Mat);
			}
		}
	}
};
