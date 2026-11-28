#include "VVTundraTools.h"

#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/BoxElem.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "DynamicWindImportData.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "UObject/SavePackage.h"
#endif

namespace
{
	const TCHAR* VehiclePhysicsPackage = TEXT("/Game/VV/Vehicles/VV_Tundra_PhysicsAsset");
	const TCHAR* VehiclePhysicsAssetName = TEXT("VV_Tundra_PhysicsAsset");

	/**
	 * Component-space scale of a bone, accumulated down the parent chain.
	 *
	 * The truck FBX is authored in metres in Blender, and the importer keeps that by putting
	 * a x100 scale on the bone chain instead of scaling the vertices. FKBoxElem sizes are
	 * expressed in BONE space, so a box written as "480 cm" on a bone scaled x100 became a
	 * 480 METRE collider. Its world AABB measured 516 x 320 x 90 m, which swallowed the
	 * player start and threw the character 37 m into the air on spawn. Box dimensions must
	 * therefore be divided by this scale to come out at the intended size in the world.
	 */
	float BoneComponentScale(const FReferenceSkeleton& RefSkeleton, int32 BoneIndex)
	{
		const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
		FVector Scale(1.0, 1.0, 1.0);
		for (int32 Index = BoneIndex; Index != INDEX_NONE; Index = RefSkeleton.GetRefBoneInfo()[Index].ParentIndex)
		{
			if (RefPose.IsValidIndex(Index))
			{
				Scale *= RefPose[Index].GetScale3D();
			}
		}
		return static_cast<float>(FMath::Max3(FMath::Abs(Scale.X), FMath::Abs(Scale.Y), FMath::Abs(Scale.Z)));
	}
}

FString UVVTundraTools::DescribePhysicsAsset(USkeletalMesh* Mesh)
{
	if (!Mesh)
	{
		return TEXT("no mesh");
	}
	UPhysicsAsset* Physics = Mesh->GetPhysicsAsset();
	if (!Physics)
	{
		return TEXT("mesh has no physics asset");
	}
	FString Report = FString::Printf(TEXT("physics asset %s bodies=%d"), *Physics->GetPathName(), Physics->SkeletalBodySetups.Num());
	// Where the x100 that used to inflate the collider comes from: the reference pose scale is
	// reported next to the resulting box size, so both factors are visible in one log line.
	{
		const int32 ChassisIndex = Mesh->GetRefSkeleton().FindBoneIndex(FName(TEXT("chassis")));
		if (ChassisIndex != INDEX_NONE && Mesh->GetRefSkeleton().GetRefBonePose().IsValidIndex(ChassisIndex))
		{
			const FVector PoseScale = Mesh->GetRefSkeleton().GetRefBonePose()[ChassisIndex].GetScale3D();
			Report += FString::Printf(TEXT(" chassis_pose_scale=(%.2f,%.2f,%.2f)"), PoseScale.X, PoseScale.Y, PoseScale.Z);
		}
	}
	for (const TObjectPtr<USkeletalBodySetup>& Body : Physics->SkeletalBodySetups)
	{
		if (Body)
		{
			Report += FString::Printf(TEXT(" [%s box=%d]"), *Body->BoneName.ToString(), Body->AggGeom.BoxElems.Num());
			// Report the box in both bone and world units: a box stored in bone space on a
			// scaled bone is the reason the collider used to be 100x too large, and the two
			// numbers side by side make that impossible to miss in a log.
			const int32 BoneIndex = Mesh->GetRefSkeleton().FindBoneIndex(Body->BoneName);
			const float BoneScale = BoneIndex == INDEX_NONE
				? 1.f
				: BoneComponentScale(Mesh->GetRefSkeleton(), BoneIndex);
			for (const FKBoxElem& Box : Body->AggGeom.BoxElems)
			{
				Report += FString::Printf(
					TEXT(" box(bone %.1fx%.1fx%.1f -> world %.1fx%.1fx%.1f cm, bone scale x%.2f)"),
					Box.X, Box.Y, Box.Z, Box.X * BoneScale, Box.Y * BoneScale, Box.Z * BoneScale, BoneScale);
			}
		}
	}
	return Report;
}

FString UVVTundraTools::RebuildVehiclePhysicsAsset(USkeletalMesh* Mesh, FName ChassisBone)
{
	if (!Mesh)
	{
		return TEXT("FAILED: no mesh");
	}
	if (!Mesh->GetSkeleton())
	{
		return TEXT("FAILED: mesh has no skeleton");
	}
	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const int32 ChassisIndex = RefSkeleton.FindBoneIndex(ChassisBone);
	if (ChassisIndex == INDEX_NONE)
	{
		FString Names;
		for (int32 Index = 0; Index < RefSkeleton.GetNum(); ++Index)
		{
			Names += RefSkeleton.GetBoneName(Index).ToString() + TEXT(" ");
		}
		return FString::Printf(TEXT("FAILED: bone '%s' not found. bones: %s"), *ChassisBone.ToString(), *Names);
	}

	// Chassis box from the measured model, not from mesh bounds: a skeletal mesh with 75 bones
	// reports bounds spanning the whole bind pose (170 x 270 x 51 m here), which buried the
	// truck collider in the whole map and ejected the player spawn.
	// Measured in Blender: 2.47 x 5.83 x 2.28 m overall, wheel base 3.70 m, track 1.62 m.
	// The chassis itself is shorter than the body, and deliberately low in Z so the wheels
	// carry the truck instead of the box resting on the ground.
	const float HalfLength = 240.f;   // 4.80 m chassis length
	const float HalfWidth = 105.f;    // 2.10 m chassis width
	const float HalfHeight = 45.f;    // 0.90 m chassis height

	// FKBoxElem sizes are in bone space. The imported truck carries a x100 bone scale (the FBX
	// is authored in metres), so the box has to be divided by it or the collider comes out 100
	// times too large in the world.
	const float BoneScale = BoneComponentScale(RefSkeleton, ChassisIndex);
	const float BoxScale = BoneScale > UE_KINDA_SMALL_NUMBER ? 1.f / BoneScale : 1.f;

#if WITH_EDITOR
	UPackage* Package = CreatePackage(VehiclePhysicsPackage);
	UPhysicsAsset* Physics = FindObject<UPhysicsAsset>(Package, VehiclePhysicsAssetName);
	const bool bCreated = Physics == nullptr;
	if (bCreated)
	{
		Physics = NewObject<UPhysicsAsset>(Package, VehiclePhysicsAssetName, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Physics);
	}

	Physics->Modify();
	Physics->SkeletalBodySetups.Empty();
	Physics->BoundsBodies.Empty();
	Physics->ConstraintSetup.Empty();
	Physics->BodySetupIndexMap.Empty();
	Physics->CollisionDisableTable.Empty();

	USkeletalBodySetup* Body = NewObject<USkeletalBodySetup>(Physics, NAME_None, RF_Transactional);
	Body->BoneName = ChassisBone;
	Body->PhysicsType = PhysType_Default;
	Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	Body->CollisionReponse = EBodyCollisionResponse::BodyCollision_Enabled;
	Body->bConsiderForBounds = true;

	FKBoxElem Box;
	Box.Center = FVector::ZeroVector;
	Box.Rotation = FRotator::ZeroRotator;
	Box.X = HalfLength * 2.f * BoxScale;
	Box.Y = HalfWidth * 2.f * BoxScale;
	Box.Z = HalfHeight * 2.f * BoxScale;
	Box.SetName(TEXT("Chassis"));
	Body->AggGeom.BoxElems.Add(Box);

	Physics->SkeletalBodySetups.Add(Body);
	Physics->UpdateBodySetupIndexMap();
	Physics->UpdateBoundsBodiesArray();
	Physics->InvalidateAllPhysicsMeshes();
	Physics->PostEditChange();

	Mesh->Modify();
	Mesh->SetPhysicsAsset(Physics);
	Mesh->PostEditChange();
	Physics->RefreshPhysicsAssetChange();

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage::SavePackage(Package, Physics,
		*FPackageName::LongPackageNameToFilename(VehiclePhysicsPackage, FPackageName::GetAssetPackageExtension()), SaveArgs);

	Mesh->GetPackage()->MarkPackageDirty();
	UPackage::SavePackage(Mesh->GetPackage(), Mesh,
		*FPackageName::LongPackageNameToFilename(Mesh->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension()), SaveArgs);

	return FString::Printf(
		TEXT("OK: %s physics asset on bone '%s', chassis box %.0f x %.0f x %.0f cm, bodies=%d, ")
		TEXT("bone scale x%.2f so box written as %.3f x %.3f x %.3f bone units"),
		bCreated ? TEXT("created") : TEXT("rebuilt"), *ChassisBone.ToString(),
		HalfLength * 2.f, HalfWidth * 2.f, HalfHeight * 2.f, Physics->SkeletalBodySetups.Num(),
		BoneScale, Box.X, Box.Y, Box.Z);
#else
	return TEXT("FAILED: editor only");
#endif
}

FString UVVTundraTools::AlignVehicleSkeletonForwardX(USkeletalMesh* Mesh)
{
#if WITH_EDITOR
	if (!Mesh)
	{
		return TEXT("FAILED: no mesh");
	}
	const FReferenceSkeleton& OldRef = Mesh->GetRefSkeleton();
	const int32 NumBones = OldRef.GetNum();
	if (NumBones == 0)
	{
		return TEXT("FAILED: empty skeleton");
	}

	// Compute old component-space transforms for every bone
	TArray<FTransform> OldComp;
	OldComp.SetNum(NumBones);
	const TArray<FTransform>& OldPose = OldRef.GetRefBonePose();
	for (int32 i = 0; i < NumBones; ++i)
	{
		const int32 Parent = OldRef.GetParentIndex(i);
		OldComp[i] = (Parent == INDEX_NONE) ? OldPose[i] : (OldPose[i] * OldComp[Parent]);
	}

	// Preserve exact component-space translations & scales, but zero out component-space rotations
	// so chassis (+X forward) and all wheels align directly with Unreal's vehicle axes.
	TArray<FTransform> NewComp;
	NewComp.SetNum(NumBones);
	for (int32 i = 0; i < NumBones; ++i)
	{
		NewComp[i] = FTransform(FQuat::Identity, OldComp[i].GetTranslation(), OldComp[i].GetScale3D());
	}

	Mesh->Modify();
	{
		FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), Mesh->GetSkeleton());
		for (int32 i = 0; i < NumBones; ++i)
		{
			const int32 Parent = OldRef.GetParentIndex(i);
			const FTransform NewLocal = (Parent == INDEX_NONE)
				? NewComp[i]
				: NewComp[i].GetRelativeTransform(NewComp[Parent]);
			Modifier.UpdateRefPoseTransform(i, NewLocal);
		}
	}

	Mesh->GetRefBasesInvMatrix().Empty();
	Mesh->CalculateInvRefMatrices();
	Mesh->PostEditChange();

	if (USkeleton* Skel = Mesh->GetSkeleton())
	{
		Skel->Modify();
		Skel->RecreateBoneTree(Mesh);
		Skel->MarkPackageDirty();
	}

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage::SavePackage(Mesh->GetPackage(), Mesh,
		*FPackageName::LongPackageNameToFilename(Mesh->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension()), SaveArgs);
	if (USkeleton* Skel = Mesh->GetSkeleton())
	{
		UPackage::SavePackage(Skel->GetPackage(), Skel,
			*FPackageName::LongPackageNameToFilename(Skel->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension()), SaveArgs);
	}

	return FString::Printf(TEXT("OK: aligned %d bones to +X forward (Identity rotations)"), NumBones);
#else
	return TEXT("FAILED: editor only");
#endif
}

FString UVVTundraTools::ImportDynamicWindJson(USkeletalMesh* Mesh, const FString& JsonFilePath)
{
#if WITH_EDITOR
	if (!Mesh)
	{
		return TEXT("FAILED: no mesh");
	}
	FString JsonStr;
	if (!FFileHelper::LoadFileToString(JsonStr, *JsonFilePath))
	{
		return FString::Printf(TEXT("FAILED: could not read %s"), *JsonFilePath);
	}
	FDynamicWindSkeletalImportData ImportData;
	if (!FJsonObjectConverter::JsonObjectStringToUStruct<FDynamicWindSkeletalImportData>(JsonStr, &ImportData, 0, 0))
	{
		return FString::Printf(TEXT("FAILED: json parse %s"), *JsonFilePath);
	}
	int32 MaxGroupIdx = 0;
	for (const FDynamicWindJointImportData& J : ImportData.Joints)
	{
		MaxGroupIdx = FMath::Max(MaxGroupIdx, J.SimulationGroupIndex);
	}
	if (ImportData.SimulationGroups.IsEmpty())
	{
		for (int32 g = 0; g <= MaxGroupIdx; ++g)
		{
			FDynamicWindSimulationGroupData G;
			if (g == 0)
			{
				G.bIsTrunkGroup = true;
				G.bUseDualInfluence = true;
				G.MinInfluence = 0.0f;
				G.MaxInfluence = 0.32f;
				G.ShiftTop = 0.25f;
			}
			else
			{
				G.bIsTrunkGroup = false;
				G.bUseDualInfluence = false;
				G.Influence = FMath::Clamp(0.42f + 0.18f * g, 0.35f, 0.90f);
			}
			ImportData.SimulationGroups.Add(G);
		}
	}
	UDynamicWindSkeletalData* DWData = DynamicWind::ImportSkeletalData(*Mesh, ImportData);
	if (!DWData)
	{
		return TEXT("FAILED: ImportSkeletalData returned null");
	}
	DWData->bIsEnabled = true;
	DWData->RecalculateSkeletalDataHash();
	Mesh->Modify();
	Mesh->MarkPackageDirty();
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage::SavePackage(Mesh->GetPackage(), Mesh,
		*FPackageName::LongPackageNameToFilename(Mesh->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension()), SaveArgs);
	return FString::Printf(TEXT("OK: %s joints=%d groups=%d"), *Mesh->GetName(), ImportData.Joints.Num(), ImportData.SimulationGroups.Num());
#else
	return TEXT("FAILED: editor only");
#endif
}
