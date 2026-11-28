#pragma once

#include "CoreMinimal.h"
#include "VVGameMode.h"
#include "VVNevadaGameMode.generated.h"

class AVVNevadaWorld;

UCLASS()
class VV_API AVVNevadaGameMode : public AVVGameMode
{
	GENERATED_BODY()

public:
	virtual void StartPlay() override;
	virtual void RestartPlayer(AController* NewPlayer) override;

private:
	UPROPERTY()
	TObjectPtr<AVVNevadaWorld> Region;
};
