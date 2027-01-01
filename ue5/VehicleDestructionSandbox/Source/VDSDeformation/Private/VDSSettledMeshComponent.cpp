// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSSettledMeshComponent.h"
#include "VDSCrashSkip.h"
#include "DynamicMeshBuilder.h"
#include "HAL/IConsoleManager.h"
#include "LocalVertexFactory.h"
#include "MaterialDomain.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "PrimitiveSceneProxy.h"
#include "RayTracingGeometry.h"
#include "RayTracingInstance.h"
#include "RenderUtils.h"
#include "SceneInterface.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "StaticMeshResources.h"
#include "UObject/UObjectIterator.h"

namespace
{
	TAutoConsoleVariable<int32> CVarSettledMeshes(
		TEXT("vds.SettledMeshes"), 1,
		TEXT("1 draws the road, loose parts and cars that have stopped changing shape the way static meshes are drawn. 0 sets them up again in every frame. 2 is 1 with a shadow for each part, to see what merging them saves."),
		FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*)
		{
			for (TObjectIterator<UVDSSettledMeshComponent> It; It; ++It)
			{
				if (It->IsSettled() && It->IsRenderStateCreated()) It->MarkRenderStateDirty();
			}
		}));

	/** -VDSOldCars, from Play-Pileup-Lab-DLSS-Safe.bat, draws everything the old way. */
	bool AreSettledMeshesOn()
	{
		static const bool bOldCars = FParse::Param(FCommandLine::Get(), TEXT("VDSOldCars"));
		return !bOldCars && CVarSettledMeshes.GetValueOnGameThread() != 0;
	}

	/**
	 * Draws all sections from one vertex and one index buffer, which never change. How it is split into static mesh
	 * batches and ray tracing segments follows RealtimeMeshComponent (MIT, https://github.com/TriAxis-Games/RealtimeMeshComponent).
	 */
	class FVDSSettledMeshProxy final : public FPrimitiveSceneProxy
	{
	public:
		explicit FVDSSettledMeshProxy(UVDSSettledMeshComponent& Component)
			: FPrimitiveSceneProxy(&Component)
			, VertexFactory(GetScene().GetFeatureLevel(), "FVDSSettledMeshProxy")
			, MaterialRelevance(Component.GetMaterialRelevance(GetScene().GetShaderPlatform()))
		{
			bVerifyUsedMaterials = false;
			bCastsShadow = Component.CastShadow;
			// Or the scene would take the batches out and gather them again at every move of a wheel or a loose part.
			bStaticElementsAlwaysUseProxyPrimitiveUniformBuffer = true;

			// Sections with one material become one part. Opaque parts come first, one-sided and then two-sided, so that each
			// of these two groups can cast its shadows in one piece.
			struct FSource { const FProcMeshSection* Section; UMaterialInterface* Material; int32 Group; int32 MaterialOrder; };
			TArray<FSource> Sources;
			TArray<UMaterialInterface*> Materials;
			int32 NumVertices = 0;
			int32 NumIndices = 0;
			for (int32 i = 0; i < Component.GetNumSections(); ++i)
			{
				const FProcMeshSection* Section = ShownSection(Component, i);
				if (!Section) continue;
				UMaterialInterface* Material = Component.GetMaterial(i);
				if (!Material) Material = UMaterial::GetDefaultMaterial(MD_Surface);
				Sources.Add({ Section, Material, GetShadowGroup(*Material), Materials.AddUnique(Material) });
				NumVertices += Section->ProcVertexBuffer.Num();
				NumIndices += Section->ProcIndexBuffer.Num();
			}
			Sources.StableSort([](const FSource& A, const FSource& B)
			{
				return A.Group != B.Group ? A.Group < B.Group : A.MaterialOrder < B.MaterialOrder;
			});

			TArray<FDynamicMeshVertex> Vertices;
			Vertices.Reserve(NumVertices);
			IndexBuffer.Indices.Reserve(NumIndices);
			auto Extend = [](FPart& Part, FMaterialRenderProxy* Material, uint32 FirstIndex, uint32 NumTriangles, uint32 FirstVertex, uint32 NumPartVertices)
			{
				if (!Part.Material)
				{
					Part.Material = Material;
					Part.FirstIndex = FirstIndex;
					Part.FirstVertex = FirstVertex;
				}
				Part.NumTriangles += NumTriangles;
				Part.LastVertex = FirstVertex + NumPartVertices - 1;
			};
			const UMaterialInterface* LastMaterial = nullptr;
			for (const FSource& Source : Sources)
			{
				FMaterialRenderProxy* Material = Source.Material->GetRenderProxy();
				const uint32 FirstIndex = IndexBuffer.Indices.Num();
				const uint32 FirstVertex = Vertices.Num();
				const uint32 NumTriangles = Source.Section->ProcIndexBuffer.Num() / 3;
				const uint32 NumSectionVertices = Source.Section->ProcVertexBuffer.Num();
				if (Source.Material != LastMaterial)
				{
					LastMaterial = Source.Material;
					Parts.AddDefaulted_GetRef().ShadowGroup = Source.Group;
					if (Source.Group < NumShadowGroups) ++ShadowGroups[Source.Group].NumParts;
				}
				Extend(Parts.Last(), Material, FirstIndex, NumTriangles, FirstVertex, NumSectionVertices);
				if (Source.Group < NumShadowGroups)
				{
					Extend(ShadowGroups[Source.Group], Material, FirstIndex, NumTriangles, FirstVertex, NumSectionVertices);
				}
				for (uint32 n = 0; n < NumTriangles * 3; ++n)
				{
					IndexBuffer.Indices.Add(FirstVertex + Source.Section->ProcIndexBuffer[n]);
				}
				for (const FProcMeshVertex& From : Source.Section->ProcVertexBuffer)
				{
					FDynamicMeshVertex& Vertex = Vertices.AddDefaulted_GetRef();
					Vertex.Position = FVector3f(From.Position);
					Vertex.Color = From.Color;
					Vertex.TextureCoordinate[0] = FVector2f(From.UV0);
					Vertex.TextureCoordinate[1] = FVector2f(From.UV1);
					Vertex.TextureCoordinate[2] = FVector2f(From.UV2);
					Vertex.TextureCoordinate[3] = FVector2f(From.UV3);
					Vertex.TangentX = From.Tangent.TangentX;
					Vertex.TangentZ = From.Normal;
					Vertex.TangentZ.Vector.W = From.Tangent.bFlipTangentY ? -127 : 127;
				}
			}
			// Fills the buffers here and sends the command that puts them on the graphics card.
			VertexBuffers.InitFromDynamicVertex(&VertexFactory, Vertices, 4);
			BeginInitResource(&IndexBuffer);
		}

		virtual ~FVDSSettledMeshProxy() override
		{
			VertexBuffers.PositionVertexBuffer.ReleaseResource();
			VertexBuffers.StaticMeshVertexBuffer.ReleaseResource();
			VertexBuffers.ColorVertexBuffer.ReleaseResource();
			IndexBuffer.ReleaseResource();
			VertexFactory.ReleaseResource();
#if RHI_RAYTRACING
			RayTracingGeometry.ReleaseResource();
#endif
		}

		/** 0 for materials that fill every pixel where the mesh is, 1 for two-sided ones, NumShadowGroups for all others. */
		static int32 GetShadowGroup(const UMaterialInterface& Material)
		{
			const UMaterial* Base = Material.GetMaterial();
			const FMaterialRelevance Relevance = Material.GetRelevance_Concurrent(GMaxRHIShaderPlatform);
			const bool bFillsItsShape = Base && Base->MaterialDomain == MD_Surface && Material.GetBlendMode() == BLEND_Opaque && !Material.IsMasked()
				&& !Material.IsThinSurface() && !Relevance.bUsesWorldPositionOffset && !Relevance.bUsesPixelDepthOffset;
			return !bFillsItsShape ? NumShadowGroups : (Material.IsTwoSided() ? 1 : 0);
		}

		/** Null for a section that draws nothing. */
		static const FProcMeshSection* ShownSection(UVDSSettledMeshComponent& Component, int32 Index)
		{
			const FProcMeshSection* Section = Component.GetProcMeshSection(Index);
			return Section && Section->bSectionVisible && Section->ProcIndexBuffer.Num() >= 3 && Section->ProcVertexBuffer.Num() > 0 ? Section : nullptr;
		}

		virtual SIZE_T GetTypeHash() const override
		{
			static size_t UniquePointer;
			return reinterpret_cast<size_t>(&UniquePointer);
		}

		virtual void CreateRenderThreadResources(FRHICommandListBase& RHICmdList) override
		{
			FPrimitiveSceneProxy::CreateRenderThreadResources(RHICmdList);
#if RHI_RAYTRACING
			if (!IsRayTracingEnabled()) return;
			FRayTracingGeometryInitializer Initializer;
			Initializer.DebugName = TEXT("VDSSettledMesh");
			Initializer.IndexBuffer = IndexBuffer.IndexBufferRHI;
			Initializer.IndexBufferStride = sizeof(uint32);
			Initializer.GeometryType = RTGT_Triangles;
			Initializer.bFastBuild = true;
			Initializer.bAllowUpdate = false;
			for (const FPart& Part : Parts)
			{
				FRayTracingGeometrySegment& Segment = Initializer.Segments.AddDefaulted_GetRef();
				Segment.VertexBuffer = VertexBuffers.PositionVertexBuffer.VertexBufferRHI;
				Segment.MaxVertices = VertexBuffers.PositionVertexBuffer.GetNumVertices();
				Segment.FirstPrimitive = Part.FirstIndex / 3;
				Segment.NumPrimitives = Part.NumTriangles;
				Initializer.TotalPrimitiveCount += Part.NumTriangles;
			}
			RayTracingGeometry.SetInitializer(Initializer);
			RayTracingGeometry.InitResource(RHICmdList);
#endif
		}

		virtual void DrawStaticElements(FStaticPrimitiveDrawInterface* PDI) override
		{
			// A shadow needs no more than the shape, so all opaque parts cast theirs in one piece. So does the depth pass, but
			// only for what never moves: as in Unreal's own static meshes, whose rules these are.
			const bool bMerge = CVarSettledMeshes.GetValueOnAnyThread() != 2;
			const bool bMergeDepth = !IsMovable() && ShouldUseAsOccluder();
			for (int32 Group = 0; Group < NumShadowGroups && bMerge && (bCastsShadow || bMergeDepth); ++Group)
			{
				if (ShadowGroups[Group].NumParts < 2) continue;
				FMeshBatch Batch;
				FillBatch(Batch, ShadowGroups[Group], Parts.Num() + Group, IsLocalToWorldDeterminantNegative());
				Batch.bUseForMaterial = false;
				Batch.bUseForDepthPass = bMergeDepth;
				Batch.bUseAsOccluder = bMergeDepth;
				PDI->DrawMesh(Batch, FLT_MAX);
			}
			for (int32 i = 0; i < Parts.Num(); ++i)
			{
				FMeshBatch Batch;
				FillBatch(Batch, Parts[i], i, IsLocalToWorldDeterminantNegative());
				if (bMerge && Parts[i].ShadowGroup < NumShadowGroups && ShadowGroups[Parts[i].ShadowGroup].NumParts >= 2)
				{
					Batch.CastShadow = false; // CastRayTracedShadow stays
					if (bMergeDepth)
					{
						Batch.bUseForDepthPass = false;
						Batch.bUseAsOccluder = false;
					}
				}
				PDI->DrawMesh(Batch, FLT_MAX);
			}
		}

		/** Only for views that replace the materials, such as wireframe. */
		virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily, uint32 VisibilityMap, FMeshElementCollector& Collector) const override
		{
			for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
			{
				if (!(VisibilityMap & (1u << ViewIndex))) continue;
				for (int32 i = 0; i < Parts.Num(); ++i)
				{
					FMeshBatch& Batch = Collector.AllocateMesh();
					FillBatch(Batch, Parts[i], i, IsLocalToWorldDeterminantNegative());
					Batch.bWireframe = ViewFamily.EngineShowFlags.Wireframe;
					Batch.bCanApplyViewModeOverrides = true;
					Collector.AddMesh(ViewIndex, Batch);
				}
			}
		}

		virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
		{
			const bool bReplacedMaterials = IsRichView(*View->Family) || View->Family->EngineShowFlags.Wireframe || IsSelected();
			FPrimitiveViewRelevance Result;
			Result.bDrawRelevance = IsShown(View);
			Result.bShadowRelevance = IsShadowCast(View);
			Result.bStaticRelevance = !bReplacedMaterials;
			Result.bDynamicRelevance = bReplacedMaterials;
			Result.bRenderInMainPass = ShouldRenderInMainPass();
			Result.bUsesLightingChannels = GetLightingChannelMask() != GetDefaultLightingChannelMask();
			Result.bRenderCustomDepth = ShouldRenderCustomDepth();
			Result.bTranslucentSelfShadow = bCastVolumetricTranslucentShadow;
			MaterialRelevance.SetPrimitiveViewRelevance(Result);
			Result.bVelocityRelevance = DrawsVelocity() && Result.bOpaque && Result.bRenderInMainPass;
			return Result;
		}

		virtual bool CanBeOccluded() const override { return !MaterialRelevance.bDisableDepthTest; }
		virtual uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }
		uint32 GetAllocatedSize() const { return FPrimitiveSceneProxy::GetAllocatedSize() + Parts.GetAllocatedSize(); }

#if RHI_RAYTRACING
		virtual bool IsRayTracingRelevant() const override { return true; }
		virtual bool HasRayTracingRepresentation() const override { return true; }

		virtual void GetDynamicRayTracingInstances(FRayTracingInstanceCollector& Collector) override
		{
			if (!RayTracingGeometry.IsInitialized()) return;
			if (RayTracingGeometry.IsEvicted())
			{
				Collector.AddReferencedGeometry(RayTracingGeometry.GetGeometryHandle());
				return;
			}
			if (RayTracingGeometry.HasPendingBuildRequest())
			{
				RayTracingGeometry.BoostBuildPriority();
				Collector.AddReferencedGeometry(RayTracingGeometry.GetGeometryHandle());
				return;
			}
			if (!RayTracingGeometry.IsValid()) return;

			FRayTracingInstance Instance;
			Instance.Geometry = &RayTracingGeometry;
			Instance.InstanceTransformsView = MakeArrayView(&GetLocalToWorld(), 1);
			for (int32 i = 0; i < Parts.Num(); ++i)
			{
				FillBatch(Instance.Materials.AddDefaulted_GetRef(), Parts[i], i, IsCullingReversedByComponent());
			}
			const TConstArrayView<const FSceneView*> Views = Collector.GetViews();
			for (int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
			{
				if (Collector.GetVisibilityMap() & (1u << ViewIndex)) Collector.AddRayTracingInstance(ViewIndex, Instance);
			}
		}
#endif

	private:
		struct FPart
		{
			FMaterialRenderProxy* Material = nullptr;
			uint32 FirstIndex = 0;
			uint32 NumTriangles = 0;
			uint32 FirstVertex = 0;
			uint32 LastVertex = 0;
			int32 ShadowGroup = 0; // of a part
			int32 NumParts = 0; // of a group
		};
		static constexpr int32 NumShadowGroups = 2;

		void FillBatch(FMeshBatch& Batch, const FPart& Part, int32 PartIndex, bool bReverseCulling) const
		{
			Batch.VertexFactory = &VertexFactory;
			Batch.MaterialRenderProxy = Part.Material;
			Batch.ReverseCulling = bReverseCulling;
			Batch.Type = PT_TriangleList;
			Batch.DepthPriorityGroup = SDPG_World;
			Batch.bCanApplyViewModeOverrides = false;
			Batch.CastShadow = bCastsShadow;
#if RHI_RAYTRACING
			Batch.CastRayTracedShadow = bCastsShadow;
#endif
			Batch.LODIndex = 0; // the scene picks static batches by level, and none has the default, -1
			Batch.SegmentIndex = static_cast<uint8>(PartIndex);
			Batch.MeshIdInPrimitive = static_cast<uint16>(PartIndex);
			FMeshBatchElement& Element = Batch.Elements[0];
			Element.PrimitiveUniformBuffer = GetUniformBuffer();
			Element.IndexBuffer = &IndexBuffer;
			Element.FirstIndex = Part.FirstIndex;
			Element.NumPrimitives = Part.NumTriangles;
			Element.MinVertexIndex = Part.FirstVertex;
			Element.MaxVertexIndex = Part.LastVertex;
			Element.MinScreenSize = 0.0f;
			Element.MaxScreenSize = FLT_MAX; // the only level, at any size
		}

		TArray<FPart> Parts;
		FPart ShadowGroups[NumShadowGroups]; // each covers all its parts, which lie next to each other
		FStaticMeshVertexBuffers VertexBuffers;
		FDynamicMeshIndexBuffer32 IndexBuffer;
		FLocalVertexFactory VertexFactory;
		FMaterialRelevance MaterialRelevance;
		bool bCastsShadow = true;
#if RHI_RAYTRACING
		FRayTracingGeometry RayTracingGeometry;
#endif
	};
}

void UVDSSettledMeshComponent::SetSettled(bool bInSettled)
{
	if (bSettled == bInSettled) return;
	bSettled = bInSettled;
	if (AreSettledMeshesOn())
	{
		MarkRenderStateDirty();
		for (int32 i = 0; i < GetNumSections(); ++i) VDSCrashSkip::VerticesMade += GetProcMeshSection(i)->ProcVertexBuffer.Num();
	}
}

void UVDSSettledMeshComponent::PrepareToChange(UProceduralMeshComponent* Mesh)
{
	// UpdateMeshSection leaves a scene proxy alone that is about to be made again, and the new one reads the new shape.
	if (UVDSSettledMeshComponent* Settled = Cast<UVDSSettledMeshComponent>(Mesh))
	{
		Settled->SetSettled(false);
	}
}

void UVDSSettledMeshComponent::SetSectionShown(UProceduralMeshComponent* Mesh, int32 Section, bool bShown)
{
	const UVDSSettledMeshComponent* Settled = Cast<UVDSSettledMeshComponent>(Mesh);
	if (!Settled)
	{
		Mesh->SetMeshSectionVisible(Section, bShown);
		return;
	}
	// The scene proxy may still be a settled one for the rest of this frame, whatever IsSettled says.
	FProcMeshSection* Data = Mesh->GetProcMeshSection(Section);
	if (Data && Data->bSectionVisible != bShown)
	{
		Data->bSectionVisible = bShown;
		Mesh->MarkRenderStateDirty();
	}
}

FPrimitiveSceneProxy* UVDSSettledMeshComponent::CreateSceneProxy()
{
	if (!bSettled || !AreSettledMeshesOn())
	{
		return Super::CreateSceneProxy();
	}
	for (int32 i = 0; i < GetNumSections(); ++i)
	{
		if (FVDSSettledMeshProxy::ShownSection(*this, i))
		{
			return new FVDSSettledMeshProxy(*this);
		}
	}
	return nullptr;
}
