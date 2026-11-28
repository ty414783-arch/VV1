#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "VVTundraTools.generated.h"

class USkeletalMesh;

/** Editor-side helpers that fix up the imported truck, callable from Python or blueprints. */
UCLASS()
class VV_API UVVTundraTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Rebuild the physics asset of a vehicle mesh as a single chassis body.
	 *
	 * A physics asset generated for every bone turns the truck into a ragdoll: it settles
	 * under gravity, but ChaosVehicles has no single rigid body to apply engine torque to,
	 * so the truck never drives. This keeps only the chassis bone with one box sized to the
	 * mesh bounds.
	 *
	 * Returns a human readable report; on failure the report says why.
	 */
	UFUNCTION(BlueprintCallable, Category = "VV|Vehicle")
	static FString RebuildVehiclePhysicsAsset(USkeletalMesh* Mesh, FName ChassisBone);

	/** Describe the physics asset of a mesh: body count and bone names. */
	UFUNCTION(BlueprintCallable, Category = "VV|Vehicle")
	static FString DescribePhysicsAsset(USkeletalMesh* Mesh);

	/**
	 * Zero out reference-pose rotations on the skeleton hierarchy while keeping every bone's
	 * component-space position intact and rebuilding inverse-bind matrices, so chassis & wheel
	 * bones align cleanly with Actor +X forward for ChaosVehicles.
	 */
	UFUNCTION(BlueprintCallable, Category = "VV|Vehicle")
	static FString AlignVehicleSkeletonForwardX(USkeletalMesh* Mesh);

	/** Import official UE 5.8 DynamicWind skeletal group JSON onto a Quixel/PVE tree SkeletalMesh. */
	UFUNCTION(BlueprintCallable, Category = "VV|Foliage")
	static FString ImportDynamicWindJson(USkeletalMesh* Mesh, const FString& JsonFilePath);
};
