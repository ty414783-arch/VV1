#include "VVGameMode.h"

#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"
#include "VVCharacter.h"
#include "VVEndlessRoad.h"
#include "VVFloraStreaming.h"
#include "VVFloridaGeo.h"
#include "Render/VVMeasure.h"
#include "VVHUD.h"
#include "VVPerf.h"
#include "VVRenderProfile.h"
#include "VVTundraPawn.h"
#include "Widgets/SWindow.h"

namespace VVSpawn
{
	/** The ground probe starts this far above the authored PlayerStart. */
	constexpr float ProbeHeight = 1400.f;

	/** ...and looks this far down before falling back to the authored height. */
	constexpr float ProbeDepth = 8000.f;

	/** Gap kept between the capsule bottom and the ground, in cm. */
	constexpr float GroundClearance = 2.f;

	/** Capsule size assumed if the pawn is not an ACharacter (never expected here). */
	constexpr float FallbackRadius = 42.f;
	constexpr float FallbackHalfHeight = 96.f;
}

AVVGameMode::AVVGameMode()
{
	DefaultPawnClass = AVVCharacter::StaticClass();
	HUDClass = AVVHUD::StaticClass();

	// Keep the template player controller so the existing input setup keeps working.
	static ConstructorHelpers::FClassFinder<APlayerController> ControllerClass(
		TEXT("/Game/ThirdPerson/Blueprints/BP_ThirdPersonPlayerController"));
	if (ControllerClass.Succeeded())
	{
		PlayerControllerClass = ControllerClass.Class;
	}
}

void AVVGameMode::StartPlay()
{
	// Frame-time measurement is opt-in (-VVMeasure) and must start before anything heavy so
	// its warm-up window covers the world build rather than being polluted by it.
	PrimaryActorTick.bCanEverTick = true;

	// This game mode only runs while the game is actually being played, so Play In Editor
	// gets the same tuned profile as a packaged build. Before this, PIE rendered at full
	// quality (no TSR downscale, no per-instance foliage LOD) and the horizon crawled.
	VVRenderProfile::EnableGameProfile();

	// Refract a half-resolution copy of the scene; the water surface itself
	// still renders at full resolution, with its original waves and material.
	if (IConsoleVariable* Refraction = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Water.SingleLayer.RefractionDownsampleFactor")))
	{
		Refraction->Set(2, ECVF_SetByGameSetting);
	}
	if (!GIsEditor && GEngine)
	{
		if (UGameUserSettings* Settings = GEngine->GetGameUserSettings())
		{
			if (Settings->GetFullscreenMode() != EWindowMode::Windowed || Settings->GetScreenResolution().X < 800)
			{
				Settings->SetFullscreenMode(EWindowMode::Windowed);
				Settings->SetScreenResolution(FIntPoint(1600, 900));
				Settings->ApplySettings(false);
			}
		}
	}

	VVRenderProfile::Apply();

	// Pick the quality preset that this machine can actually run, and let -VVQuality=...
	// override it. VVRenderProfile keeps the structural settings (TSR, GPU foliage LOD);
	// the preset owns everything that costs frame time.
	{
		VVPerf::EPreset Preset;
		if (!VVPerf::ParsePresetFromCommandLine(Preset))
		{
			Preset = VVPerf::DetectPreset();
		}
		VVPerf::ApplyPreset(Preset);
	}

	if (!GIsEditor && GEngine && GEngine->GameViewport)
	{
		if (TSharedPtr<SWindow> Window = GEngine->GameViewport->GetWindow())
		{
			Window->SetTitle(FText::FromString(VVRenderProfile::IsOptimized()
				? TEXT("VV | Florida Render R3 | Lumen + TSR")
				: TEXT("VV | Florida Render R3 | Full Quality")));
		}
	}

	// Spawn & initialize Florida highway & terrain collision BEFORE Super::StartPlay() runs RestartPlayer()!
	if (UWorld* World = GetWorld())
	{
		AVVEndlessRoad* Road = AVVEndlessRoad::FindActive(World);
		if (!Road)
		{
			Road = World->SpawnActor<AVVEndlessRoad>();
		}
		if (Road)
		{
			Road->InitializeWorldSync();
		}

		// Vegetation. The streamed terrain above builds ground and roads; this builds the
		// plants, as chunked HISM per species from the table in VVFloraSpecies.h. Spawned
		// here, after the quality preset has been applied, so the preset's density and draw
		// distances are in effect for the first cell build instead of being applied late.
		if (IConsoleVariable* FloraSystem = IConsoleManager::Get().FindConsoleVariable(TEXT("vv.FloraSystem")))
		{
			if (FloraSystem->GetInt() != 0)
			{
				if (AVVFloraStreaming* Flora = World->SpawnActor<AVVFloraStreaming>())
				{
					Flora->SetQuality(
						VVPerf::GetFloraDensityScale(),
						VVPerf::GetFloraDistanceScale(),
						VVPerf::GetFloraViewCells());
					Flora->InitializeSync();
					UE_LOG(LogTemp, Display, TEXT("VVFlora: %s"), *Flora->GetStats());
				}
			}
		}
	}

	Super::StartPlay();

	// Kick off the optional frame measurement once the world and the player exist.
	VVMeasure::MaybeStart(GetWorld());

	// Ensure player & vehicle always rest cleanly ON TOP of the Florida road/ground after initial placement!
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (APawn* P = PC->GetPawn())
			{
				FVector PLoc = P->GetActorLocation();
				const float MinZ = VVFloridaGeo::SampleGroundZ(PLoc.X, PLoc.Y) + 98.f;
				if (PLoc.Z < MinZ - 5.f)
				{
					PLoc.Z = MinZ + 4.f;
					if (ACharacter* Ch = Cast<ACharacter>(P))
					{
						if (UCharacterMovementComponent* Mv = Ch->GetCharacterMovement())
						{
							Mv->StopMovementImmediately();
						}
					}
					P->TeleportTo(PLoc, P->GetActorRotation(), false, true);
				}
			}
		}
		for (TActorIterator<AVVTundraPawn> It(World); It; ++It)
		{
			if (AVVTundraPawn* Car = *It)
			{
				FVector Loc = Car->GetActorLocation();
				const float RoadZ = VVFloridaGeo::SampleGroundZ(Loc.X, Loc.Y);
				if (Loc.Z < RoadZ - 15.f || Loc.Z > RoadZ + 200.f)
				{
					Loc.Z = RoadZ + 14.f;
					Car->SetActorLocation(Loc, false, nullptr, ETeleportType::ResetPhysics);
				}
			}
		}
	}
}

AActor* AVVGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	// Use the authored PlayerStart. Falling back to a raw spawn can drop the character high
	// above the map, where it then falls for a long time and lands far from the truck.
	AActor* Start = Super::ChoosePlayerStart_Implementation(Player);
	if (!Start)
	{
		TArray<AActor*> Starts;
		UGameplayStatics::GetAllActorsOfClass(GetWorld(), APlayerStart::StaticClass(), Starts);
		if (Starts.Num() > 0)
		{
			Start = Starts[0];
		}
	}
	ChosenStart = Start;
	return Start;
}

void AVVGameMode::RestartPlayer(AController* NewPlayer)
{
	Super::RestartPlayer(NewPlayer);

	APawn* Pawn = NewPlayer ? NewPlayer->GetPawn() : nullptr;
	if (!Pawn)
	{
		return;
	}

	// Snap to the ground under the same start the game mode picked, so the player appears
	// where the map author intended instead of wherever the capsule happened to land.
	AActor* Start = ChosenStart.Get();
	if (!Start)
	{
		TArray<AActor*> Starts;
		UGameplayStatics::GetAllActorsOfClass(GetWorld(), APlayerStart::StaticClass(), Starts);
		Start = Starts.Num() > 0 ? Starts[0] : nullptr;
	}
	const FVector StartLocation = Start ? Start->GetActorLocation() : Pawn->GetActorLocation();
	const FRotator StartRotation = Start ? Start->GetActorRotation() : Pawn->GetActorRotation();

	PlacePawnOnGround(Pawn, StartLocation, StartRotation);
}

void AVVGameMode::PlacePawnOnGround(APawn* Pawn, const FVector& StartLocation, const FRotator& StartRotation)
{
	UWorld* World = GetWorld();
	if (!World || !Pawn)
	{
		return;
	}

	// Pawns are not ground: the drivable pickup is a simulated physics body, and while its
	// collider was oversized it covered the whole map and counted as a floor 45 m up.
	FCollisionQueryParams GroundParams(TEXT("VVPlacePawnOnGround"), false, Pawn);
	for (TActorIterator<APawn> It(World); It; ++It)
	{
		if (*It != Pawn)
		{
			GroundParams.AddIgnoredActor(*It);
		}
	}

	float Radius = VVSpawn::FallbackRadius;
	float HalfHeight = VVSpawn::FallbackHalfHeight;
	if (const ACharacter* Character = Cast<ACharacter>(Pawn))
	{
		const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
		Radius = Capsule->GetScaledCapsuleRadius();
		HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	}

	const FVector Probe = StartLocation + FVector(0.f, 0.f, VVSpawn::ProbeHeight);
	const FVector ProbeEnd = Probe - FVector(0.f, 0.f, VVSpawn::ProbeDepth);
	FHitResult GroundHit;
	const bool bHitGround =
		World->LineTraceSingleByChannel(GroundHit, Probe, ProbeEnd, ECC_WorldStatic, GroundParams);

	// Fall back directly to exact analytical Florida road/terrain surface if trace didn't hit yet
	const float GeoGroundZ = VVFloridaGeo::SampleGroundZ(StartLocation.X, StartLocation.Y);
	const float GroundZ = bHitGround ? FMath::Max(GroundHit.ImpactPoint.Z, GeoGroundZ - 5.f) : GeoGroundZ;
	const FVector Target(StartLocation.X, StartLocation.Y, GroundZ + HalfHeight + VVSpawn::GroundClearance);

	// The first spawn frames already built up falling velocity; clear it before teleporting.
	if (ACharacter* Character = Cast<ACharacter>(Pawn))
	{
		if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
		}
	}
	Pawn->TeleportTo(Target, StartRotation, false, true);

	const AActor* GroundActor = bHitGround ? GroundHit.GetActor() : nullptr;
	UE_LOG(LogTemp, Display,
		TEXT("VV: spawn placed at %s (start=%s, ground=%.1f via %s)"),
		*Target.ToString(), *StartLocation.ToString(), GroundZ,
		GroundActor ? *GroundActor->GetName() : TEXT("no hit"));

	// Anything still overlapping the capsule here will eject the player next tick, which is
	// exactly the bug this function exists to catch, so name it in the log.
	FCollisionQueryParams OverlapParams(TEXT("VVPlacePawnOnGroundOverlap"), false, Pawn);
	TArray<FOverlapResult> Overlaps;
	const FCollisionShape Capsule = FCollisionShape::MakeCapsule(Radius, HalfHeight);
	if (World->OverlapMultiByChannel(Overlaps, Target, FQuat::Identity, ECC_Pawn, Capsule, OverlapParams))
	{
		for (const FOverlapResult& Overlap : Overlaps)
		{
			const AActor* Blocker = Overlap.GetActor();
			UE_LOG(LogTemp, Warning,
				TEXT("VV: spawn capsule at %s overlaps %s (%s) - this collider will eject the player"),
				*Target.ToString(), Blocker ? *Blocker->GetName() : TEXT("?"),
				Blocker ? *Blocker->GetClass()->GetName() : TEXT("?"));
		}
	}
}

void AVVGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	VVMeasure::Tick(GetWorld(), DeltaSeconds);
}
