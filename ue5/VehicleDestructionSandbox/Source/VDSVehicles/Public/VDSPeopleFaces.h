#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class USkeletalMesh;
class USkeletalMeshComponent;
class UStaticMesh;

/** One person's look, made from the crowd pack by tools/assets/make_people_faces.py. */
struct FVDSFace
{
	/** Null when this copy of the game has no faces: a plain head is drawn instead. */
	USkeletalMesh* Face = nullptr;
	UStaticMesh* Hair = nullptr;
	/** The body's skin in the face's colour. Can be null. */
	UMaterialInterface* Skin = nullptr;
};

/** The same seed always gives the same person. */
VDSVEHICLES_API FVDSFace VDSFindFace(bool bFemale, int32 VariantSeed);

/**
 * The head bone in a body's rest pose, in component space. Hair is authored where it sits on the resting body, so its
 * place on the head bone is the inverse of this. False if the body has no head bone.
 */
VDSVEHICLES_API bool VDSHeadAtRest(const USkeletalMesh& Body, FTransform& OutHead);

/** The face moves with the body's neck and head, like the clothes. */
VDSVEHICLES_API void VDSPutOnFace(const FVDSFace& Person, USkeletalMeshComponent* FaceComp, USkeletalMeshComponent* Body);
