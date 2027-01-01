// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).
#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"
#include "VDSSettledMeshComponent.generated.h"

/**
 * A procedural mesh that is as cheap to draw as a static mesh while its shape stays the same. A plain procedural mesh is
 * set up for drawing again in every frame, section by section. A settled one is set up once and the renderer keeps that.
 *
 * While settled, its sections must only be changed through the functions below: the engine's own UpdateMeshSection and
 * SetMeshSectionVisible expect the engine's scene proxy. Creating and clearing sections and changing materials are safe.
 */
UCLASS()
class VDSDEFORMATION_API UVDSSettledMeshComponent : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	/** Either way the mesh's buffers are made again, which takes a few milliseconds for a car's body. */
	void SetSettled(bool bInSettled);
	bool IsSettled() const { return bSettled; }

	/** Call before UpdateMeshSection. Does nothing to meshes that are not settled or not of this class. */
	static void PrepareToChange(UProceduralMeshComponent* Mesh);

	/** In place of SetMeshSectionVisible, for a mesh of any class. */
	static void SetSectionShown(UProceduralMeshComponent* Mesh, int32 Section, bool bShown);

	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;

private:
	bool bSettled = false;
};
