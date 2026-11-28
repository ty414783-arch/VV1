#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "VVGameMode.generated.h"

/**
 * Game mode used only by the VV map (set as a per-map World Settings override),
 * so the original Third Person template map and its blueprints stay untouched.
 */
UCLASS(Blueprintable)
class VV_API AVVGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AVVGameMode();

	virtual void StartPlay() override;

	virtual void Tick(float DeltaSeconds) override;

	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;

	virtual void RestartPlayer(AController* NewPlayer) override;

protected:
	/**
	 * Drop the freshly spawned pawn onto the ground found by a downward trace from the
	 * PlayerStart, instead of trusting the authored spawn height.
	 *
	 * The map is built from generated static meshes whose collision is not guaranteed to
	 * agree with the visual ground, so the capsule is placed from a trace result and the
	 * remaining overlap is reported: a collider that swallows the spawn is what used to
	 * launch the player into the sky.
	 */
	void PlacePawnOnGround(APawn* Pawn, const FVector& StartLocation, const FRotator& StartRotation);

	/** The start actor picked by ChoosePlayerStart, reused by RestartPlayer. */
	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> ChosenStart;
};
