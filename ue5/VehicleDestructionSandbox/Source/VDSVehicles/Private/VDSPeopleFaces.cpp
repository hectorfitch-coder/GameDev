#include "VDSPeopleFaces.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "ReferenceSkeleton.h"

namespace
{
	TAutoConsoleVariable<int32> CVarFaces(
		TEXT("vds.Faces"), 1,
		TEXT("1: people have real faces, if this copy of the game has them. 0: plain heads. Read when a person is made."));

	template <typename T>
	T* LoadPersonAsset(const TCHAR* Prefix, const TCHAR* Id)
	{
		const FString Name = FString(Prefix) + Id;
		const FString Package = TEXT("/Game/VDSPeople/") + Name;
		// Asked first, so that a copy without the faces does not log a warning for every person.
		return FPackageName::DoesPackageExist(Package) ? LoadObject<T>(nullptr, *(Package + TEXT(".") + Name)) : nullptr;
	}
}

FVDSFace VDSFindFace(bool bFemale, int32 VariantSeed)
{
	// Keep in step with PEOPLE in make_people_faces.py.
	static const TCHAR* const Men[2] = { TEXT("m_001"), TEXT("m_002") };
	static const TCHAR* const Women[2] = { TEXT("f_005"), TEXT("f_003") };
	const TCHAR* Id = (bFemale ? Women : Men)[(VariantSeed >> 2) & 1];

	FVDSFace Person;
	if (CVarFaces.GetValueOnGameThread() == 0)
	{
		return Person;
	}
	Person.Face = LoadPersonAsset<USkeletalMesh>(TEXT("SK_VDS_Face_"), Id);
	if (Person.Face)
	{
		Person.Hair = LoadPersonAsset<UStaticMesh>(TEXT("SM_VDS_Hair_"), Id);
		Person.Skin = LoadPersonAsset<UMaterialInterface>(TEXT("MI_VDS_Skin_"), Id);
	}
	return Person;
}

bool VDSHeadAtRest(const USkeletalMesh& Body, FTransform& OutHead)
{
	const FReferenceSkeleton& Skeleton = Body.GetRefSkeleton();
	const int32 Head = Skeleton.FindBoneIndex(TEXT("head"));
	OutHead = FTransform::Identity;
	for (int32 Bone = Head; Bone != INDEX_NONE; Bone = Skeleton.GetParentIndex(Bone))
	{
		OutHead = OutHead * Skeleton.GetRefBonePose()[Bone];
	}
	return Head != INDEX_NONE;
}

void VDSPutOnFace(const FVDSFace& Person, USkeletalMeshComponent* FaceComp, USkeletalMeshComponent* Body)
{
	FaceComp->SetSkeletalMeshAsset(Person.Face);
	FaceComp->SetLeaderPoseComponent(Body);
	FaceComp->bUseBoundsFromLeaderPoseComponent = true;
	if (Person.Skin)
	{
		Body->SetMaterial(0, Person.Skin); // the crowd bodies have one material
	}
}
