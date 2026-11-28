#include "VVNevadaGameMode.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "VVFloraStreaming.h"
#include "VVNevadaWorld.h"
#include "VVPerf.h"
#include "VVRenderProfile.h"
#include "VVTundraPawn.h"

void AVVNevadaGameMode::StartPlay()
{
	VVRenderProfile::EnableGameProfile();
	VVRenderProfile::Apply();
	VVPerf::EPreset Preset;
	if (!VVPerf::ParsePresetFromCommandLine(Preset))
	{
		Preset = VVPerf::DetectPreset();
	}
	VVPerf::ApplyPreset(Preset);

	UWorld* World = GetWorld();
	Region = AVVNevadaWorld::FindActive(World);
	if (!Region && World)
	{
		Region = World->SpawnActor<AVVNevadaWorld>();
	}

	FTransform Start;
	const bool bCanPlay = Region && Region->InitializeWorldSync() && Region->ResolveSpawn(Start);
	AGameModeBase::StartPlay();
	if (!bCanPlay)
	{
		UE_LOG(LogTemp, Error, TEXT("VV Nevada V4: failed to initialize Content/VVGeo/Nevada!"));
		return;
	}

	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		if (!PC->GetPawn())
		{
			RestartPlayer(PC);
		}
	}

	// Spawn ONLY the player's own sports car cleanly parked ahead on the right lane — ZERO AI traffic!
	const FVector Forward = Start.GetRotation().GetForwardVector();
	const FVector Advance = Start.GetLocation() + Forward * 820.0;
	VVNevadaData::FRoadSample Road;
	if (Region->TryRoad(FVector2D(Advance.X, Advance.Y), 2000.0, Road))
	{
		FVector2D Tan = Road.Tangent;
		if (FVector2D::DotProduct(Tan, FVector2D(Forward.X, Forward.Y)) < 0.0) Tan = -Tan;
		const FVector2D Right(-Tan.Y, Tan.X);
		const FVector2D CarXY = Road.Closest + Right * 215.0;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FVector Parked(CarXY.X, CarXY.Y, Road.DeckCm + 32.0);
		const FRotator Rot(0.0, FMath::RadiansToDegrees(FMath::Atan2(Tan.Y, Tan.X)), 0.0);
		World->SpawnActor<AVVTundraPawn>(Parked, Rot, Params);
	}

	IConsoleVariable* FloraSetting = IConsoleManager::Get().FindConsoleVariable(TEXT("vv.FloraSystem"));
	if (!FloraSetting || FloraSetting->GetInt() != 0)
	{
		const FTransform FloraSpawn(Start.GetRotation(), FVector(Start.GetLocation().X, Start.GetLocation().Y, 0.0));
		AVVFloraStreaming* Flora = World->SpawnActorDeferred<AVVFloraStreaming>(
			AVVFloraStreaming::StaticClass(), FloraSpawn);
		if (Flora)
		{
			Flora->SetQuality(VVPerf::GetFloraDensityScale(), VVPerf::GetFloraDistanceScale(),
				VVPerf::GetFloraViewCells());
			Flora->FinishSpawning(FloraSpawn);
		}
	}
}

void AVVNevadaGameMode::RestartPlayer(AController* NewPlayer)
{
	FTransform Start;
	if (NewPlayer && Region && Region->ResolveSpawn(Start)
		&& Region->PrimeAt(FVector2D(Start.GetLocation().X, Start.GetLocation().Y)))
	{
		Start.AddToTranslation(FVector(0.0, 0.0, 102.0));
		RestartPlayerAtTransform(NewPlayer, Start);
	}
}
