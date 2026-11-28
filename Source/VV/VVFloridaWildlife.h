#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VVFloridaWildlife.generated.h"

class USkeletalMeshComponent;
class UAnimSequence;

USTRUCT()
struct FVVGatorAgent
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Mesh = nullptr;

	FVector2D PatrolCenter = FVector2D::ZeroVector;
	float PatrolRx = 2800.f;
	float PatrolRy = 1800.f;
	float Phase = 0.f;
	float AngularSpeed = 0.045f;
	float Scale = 1.0f;
	bool bSwimming = true;
};

USTRUCT()
struct FVVHeronAgent
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Mesh = nullptr;

	FVector2D Center = FVector2D::ZeroVector;
	float OrbitRadius = 8500.f;
	float BaseAltitude = 2400.f;
	float Phase = 0.f;
	float AngularSpeed = 0.095f;
};

/**
 * Spawns and animates autonomous South Florida Everglades wildlife:
 * - Rigged swimming/basking American Alligators (SKM_VV_Alligator + AS_Alligator_Swim) in swamps & roadside canals
 * - Rigged soaring Florida Great Herons (SKM_VV_Heron + AS_Heron_Fly) circling wetlands & coasts
 */
UCLASS()
class VV_API AVVFloridaWildlife : public AActor
{
	GENERATED_BODY()

public:
	AVVFloridaWildlife();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void SpawnAlligators();
	void SpawnHerons();

	UPROPERTY()
	TArray<FVVGatorAgent> Gators;

	UPROPERTY()
	TArray<FVVHeronAgent> Herons;
};
