// Ported from DLSS5ForUE5 v0.6.1 (commit ca42a4eb6d296e435c57728dc693e9acc3267d49),
// Copyright (c) 2026 Praveen Kumar, MIT licence (see the plugin's LICENSE).
// MODIFIED for Pileup Lab: see the plugin's NOTICE.md.
#include "DLSS5NRViewExtension.h"

#include "DLSS5NRCVars.h"
#include "DLSS5NRMotionVectorPass.h"
#include "VDSNRGate.h"

#include "RenderGraphBuilder.h"
#include "RenderGraphResources.h"
#include "RenderGraphUtils.h"
#include "ScreenPass.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "RHI.h"
#include "SceneManagement.h"
#include "SceneTexturesConfig.h"
#include "SceneRendering.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace
{
    FIntRect ClampRectToExtent(const FIntRect& Rect, const FIntPoint& Extent)
    {
        return FIntRect(
            FMath::Clamp(Rect.Min.X, 0, Extent.X),
            FMath::Clamp(Rect.Min.Y, 0, Extent.Y),
            FMath::Clamp(Rect.Max.X, 0, Extent.X),
            FMath::Clamp(Rect.Max.Y, 0, Extent.Y));
    }

    bool IsGuideOutputCompatible(const FIntPoint& GuideSize, const FIntPoint& OutputSize)
    {
        if (GuideSize.X <= 0 || GuideSize.Y <= 0 || OutputSize.X <= 0 || OutputSize.Y <= 0)
        {
            return false;
        }

        // The generic RenoDX NR path explicitly rejects incompatible guide/output dimensions.
        // Keep the native UE integration conservative: guides may be lower resolution than the
        // final image, but they must fit inside it and preserve the same display aspect ratio.
        if (GuideSize.X > OutputSize.X || GuideSize.Y > OutputSize.Y)
        {
            return false;
        }

        const double GuideAspect = static_cast<double>(GuideSize.X) / static_cast<double>(GuideSize.Y);
        const double OutputAspect = static_cast<double>(OutputSize.X) / static_cast<double>(OutputSize.Y);
        return FMath::Abs(GuideAspect - OutputAspect) <= FMath::Max<double>(0.01, OutputAspect * 0.01);
    }

    bool IsSupportedNRView(const FSceneView& View)
    {
        if (!View.bIsViewInfo || !View.State || !View.Family || !View.Family->Scene ||
            View.bIsSceneCapture || View.bIsReflectionCapture || View.bIsPlanarReflection ||
            !View.IsPerspectiveProjection() || View.Family->EngineShowFlags.HitProxies)
        {
            return false;
        }
        const UWorld* World = View.Family->Scene->GetWorld();
        // Asset thumbnails and material/mesh previews must not consume NR history.
        return World && (World->WorldType == EWorldType::Editor ||
            World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Game);
    }

    uint32 GetStableViewKey(const FSceneView& View)
    {
        if (View.State)
        {
            const uint32 Key = View.State->GetViewKey();
            if (Key != 0)
            {
                return Key;
            }
        }
        return PointerHash(View.Family);
    }
}

FDLSS5NRViewExtension::FDLSS5NRViewExtension(const FAutoRegister& AutoRegister)
    : FSceneViewExtensionBase(AutoRegister)
{
}

void FDLSS5NRViewExtension::SubscribeToPostProcessingPass(
    EPostProcessingPass Pass,
    const FSceneView& InView,
    FDLSS5NRPostProcessDelegateArray& InOutPassCallbacks,
    bool bIsPassEnabled)
{
    if (Pass != EPostProcessingPass::Tonemap)
    {
        return;
    }

    if (DLSS5NR::GetEnable() == 0 || !VDSNR::CanEvaluate())
    {
        // If NR is disabled for one or more frames, do not reuse stale history when it comes back.
        HistoryByView.Reset();
        return;
    }

    // Tonemap remains the v0.4 insertion point: temporal upscaling / DLSS has already produced
    // the current color path, while Slate UI is still downstream. Scene depth/velocity remain
    // available through FPostProcessMaterialInputs::SceneTextures.
    if (bIsPassEnabled && IsSupportedNRView(InView))
    {
        InOutPassCallbacks.Add(
            FAfterPassCallbackDelegate::CreateRaw(this, &FDLSS5NRViewExtension::AfterTonemap_RenderThread));
    }
}

FScreenPassTexture FDLSS5NRViewExtension::AfterTonemap_RenderThread(
    FRDGBuilder& GraphBuilder,
    const FSceneView& View,
    const FPostProcessMaterialInputs& Inputs)
{
    const FScreenPassTexture SceneColor = FScreenPassTexture::CopyFromSlice(
        GraphBuilder, Inputs.GetInput(EPostProcessMaterialInput::SceneColor));
    if (!SceneColor.IsValid() || DLSS5NR::GetEnable() == 0 || !VDSNR::CanEvaluate() || !IsSupportedNRView(View))
    {
        return SceneColor;
    }

    const FIntRect ColorRect = SceneColor.ViewRect;
    if (ColorRect.Width() <= 0 || ColorRect.Height() <= 0)
    {
        return SceneColor;
    }

    // The scene guide buffers belong to the primary render view. With DLSS/TSR active this may
    // be lower resolution than the post-upscale color rect, so keep independent subrects.
    const FIntRect RenderRect = static_cast<const FViewInfo&>(View).ViewRect;
    if (RenderRect.Width() <= 0 || RenderRect.Height() <= 0)
    {
        return SceneColor;
    }

    FRDGTextureRef SceneDepth = nullptr;
    FRDGTextureRef SceneVelocity = nullptr;
    if (TRDGUniformBuffer<FSceneTextureUniformParameters>* SceneTextureUB = Inputs.SceneTextures.SceneTextures.GetUniformBuffer())
    {
        if (const FSceneTextureUniformParameters* SceneTextureContents = SceneTextureUB->GetContents())
        {
            SceneDepth = SceneTextureContents->SceneDepthTexture;
            SceneVelocity = SceneTextureContents->GBufferVelocityTexture;
        }
    }

    const bool bSceneGuidesEnabled = DLSS5NR::GetEnableSceneGuides() != 0;
    const bool bFeedSceneGuides = bSceneGuidesEnabled && DLSS5NR::GetFeedSceneGuides() != 0;
    // Generate requested guides whenever the master switch is enabled so diagnostics can verify
    // them without immediately handing fresh D3D12 resources to NGX. Feeding is a separate,
    // deliberately conservative switch in v0.4.6.
    const bool bDepthRequested = bSceneGuidesEnabled && DLSS5NR::GetUseDepth() != 0;
    const bool bMotionRequested = bSceneGuidesEnabled && DLSS5NR::GetUseMotionVectors() != 0;
    const bool bDepthAvailable = SceneDepth != nullptr;
    const bool bVelocityAvailable = SceneVelocity != nullptr;

    // Use the actual pre-upscale rectangle, not the display rectangle or allocation extent.
    // Editor scene textures can contain padding and other viewports.
    const FIntRect GuideSourceRect = bDepthAvailable
        ? ClampRectToExtent(RenderRect, SceneDepth->Desc.Extent)
        : FIntRect();

    FRDGTextureRef ResolvedDepth = nullptr;
    FIntRect DepthRect;
    if (bDepthRequested && bDepthAvailable && GuideSourceRect.Width() > 0 && GuideSourceRect.Height() > 0)
    {
        ResolvedDepth = AddDLSS5NRDepthResolvePass(GraphBuilder, View, SceneDepth, GuideSourceRect, ColorRect.Size());
        if (ResolvedDepth)
        {
            DepthRect = FIntRect(FIntPoint::ZeroValue, ResolvedDepth->Desc.Extent);
        }
    }

    FRDGTextureRef DenseMotion = nullptr;
    FIntRect MotionRect;
    if (bMotionRequested && bDepthAvailable &&
        GuideSourceRect.Width() > 0 && GuideSourceRect.Height() > 0)
    {
        DenseMotion = AddDLSS5NRMotionVectorResolvePass(
            GraphBuilder, View, SceneDepth, SceneVelocity, GuideSourceRect, ColorRect.Size());
        if (DenseMotion)
        {
            MotionRect = FIntRect(FIntPoint::ZeroValue, DenseMotion->Desc.Extent);
        }
    }

    const bool bDepthCompatible = ResolvedDepth && IsGuideOutputCompatible(ResolvedDepth->Desc.Extent, ColorRect.Size());
    const bool bMotionCompatible = DenseMotion && IsGuideOutputCompatible(DenseMotion->Desc.Extent, ColorRect.Size());
    const bool bUseDepth = bFeedSceneGuides && bDepthCompatible;
    const bool bUseMotion = bFeedSceneGuides && bMotionCompatible;

    // NR receives post-upscale color, so its input has no sampling jitter.
    const FVector2f JitterPixels = FVector2f::ZeroVector;
    const float PreExposure = View.State ? FMath::Max(View.State->GetPreExposure(), KINDA_SMALL_NUMBER) : 1.0f;

    FString ResetReason;
    bool bReset = false;
    const uint32 ViewKey = GetStableViewKey(View);
    const uint64 FrameNumber = GFrameNumberRenderThread;
    for (auto It = HistoryByView.CreateIterator(); It; ++It)
    {
        if (FrameNumber > It.Value().LastFrame + 120) It.RemoveCurrent();
    }
    const FViewHistoryState* Previous = HistoryByView.Find(ViewKey);

    // A first evaluation always starts a new NR history, independent of the automatic-reset toggle.
    if (!Previous || !Previous->bValid || FrameNumber > Previous->LastFrame + 1)
    {
        bReset = true;
        ResetReason = TEXT("first NR frame");
    }

    if (View.bCameraCut)
    {
        bReset = true;
        ResetReason = TEXT("UE camera cut");
    }
    else if (View.bForceCameraVisibilityReset)
    {
        bReset = true;
        ResetReason = TEXT("UE forced camera visibility reset");
    }
    else if (DLSS5NR::GetAutoResetHistory() != 0 && Previous && Previous->bValid)
    {
        if (Previous->ColorRect != ColorRect || Previous->RenderRect != RenderRect)
        {
            bReset = true;
            ResetReason = TEXT("view/subrect changed");
        }
        else if (Previous->DepthExtent != (bUseDepth ? ResolvedDepth->Desc.Extent : FIntPoint::ZeroValue) ||
                 Previous->VelocityExtent != (bUseMotion ? DenseMotion->Desc.Extent : FIntPoint::ZeroValue))
        {
            bReset = true;
            ResetReason = TEXT("scene guide extent changed");
        }
        else if (Previous->bDepthAvailable != bUseDepth || Previous->bMotionAvailable != bUseMotion)
        {
            bReset = true;
            ResetReason = TEXT("scene guide availability changed");
        }
        else
        {
            const float ExposureRatioLimit = FMath::Max(1.1f, DLSS5NR::GetExposureResetRatio());
            const float ExposureRatio = FMath::Max(
                PreExposure / FMath::Max(Previous->PreExposure, KINDA_SMALL_NUMBER),
                Previous->PreExposure / FMath::Max(PreExposure, KINDA_SMALL_NUMBER));
            if (ExposureRatio > ExposureRatioLimit)
            {
                bReset = true;
                ResetReason = FString::Printf(TEXT("pre-exposure discontinuity x%.2f"), ExposureRatio);
            }
        }
    }

    FViewHistoryState& CurrentHistory = HistoryByView.FindOrAdd(ViewKey);
    CurrentHistory.bValid = true;
    CurrentHistory.LastFrame = FrameNumber;
    CurrentHistory.ColorRect = ColorRect;
    CurrentHistory.RenderRect = RenderRect;
    CurrentHistory.DepthExtent = bUseDepth ? ResolvedDepth->Desc.Extent : FIntPoint::ZeroValue;
    CurrentHistory.VelocityExtent = bUseMotion ? DenseMotion->Desc.Extent : FIntPoint::ZeroValue;
    CurrentHistory.bDepthAvailable = bUseDepth;
    CurrentHistory.bMotionAvailable = bUseMotion;
    CurrentHistory.PreExposure = PreExposure;

    // NOT IMPLEMENTED: creating and evaluating the Neural Rendering feature.
    // NVIDIA has published no feature name or parameters for it. When it does, do it here
    // through NVIDIA's NGX core only, using ResolvedDepth, DenseMotion, bReset and
    // AddDLSS5NRHighlightPass. Never load nvngx_dlssnr.dll or call its exports directly.
    // Until then VDSNR::CanEvaluate() is false and the image passes through untouched.
    return SceneColor;
}
