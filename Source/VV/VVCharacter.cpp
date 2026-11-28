#include "VVCharacter.h"

#include "Animation/AnimInstance.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"
#include "VVFloridaGeo.h"
#include "VVTundraPawn.h"

AVVCharacter::AVVCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	bInteractWasDown = false;
	bSprintKeyDown = false;
	bWantsToSprint = false;
	bSprintOverridden = false;
	WalkSpeed = 300.f;
	SprintSpeed = 600.f;
	StepDistanceAccumulator = 0.f;
	LastFootstepIndex = 0;
	DesiredArmLength = 400.f;
	InteractCooldownUntil = -10.f;
	bLookAppliedThisFrame = false;

	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);

	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	Movement->RotationRate = FRotator(0.f, 500.f, 0.f);
	Movement->JumpZVelocity = 500.f;
	Movement->AirControl = 0.35f;
	Movement->MaxWalkSpeed = WalkSpeed;
	Movement->MaxWalkSpeedCrouched = 140.f;

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 400.f;
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->SocketOffset = FVector(0.f, 55.f, 65.f);

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;
	FollowCamera->FieldOfView = 95.f;

	// The template mannequin and its locomotion graph, so the player is visible and animates.
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MannequinMesh(
		TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	if (MannequinMesh.Succeeded())
	{
		GetMesh()->SetSkeletalMesh(MannequinMesh.Object);
	}
	GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -96.f), FRotator(0.f, -90.f, 0.f));

	static ConstructorHelpers::FClassFinder<UAnimInstance> MannequinAnim(
		TEXT("/Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed"));
	if (MannequinAnim.Succeeded())
	{
		GetMesh()->SetAnimInstanceClass(MannequinAnim.Class);
	}
}

void AVVCharacter::BeginPlay()
{
	Super::BeginPlay();

	// The template ships these; reusing them keeps locomotion identical to the starter map.
	MoveAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Move.IA_Move"));
	LookAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Look.IA_Look"));
	MouseLookAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_MouseLook.IA_MouseLook"));
	JumpAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Jump.IA_Jump"));
	MappingContext = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Input/IMC_Default.IMC_Default"));
	MouseLookMappingContext = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Input/IMC_MouseLook.IMC_MouseLook"));

	FootstepSounds.Reset();
	for (int32 i = 1; i <= 4; ++i)
	{
		const FString Path = FString::Printf(TEXT("/Game/VV/Audio/sfx_footstep_%d.sfx_footstep_%d"), i, i);
		if (USoundBase* Step = LoadObject<USoundBase>(nullptr, *Path))
		{
			FootstepSounds.Add(Step);
		}
	}
	WetFootstepSounds.Reset();
	for (int32 i = 1; i <= 2; ++i)
	{
		const FString Path = FString::Printf(TEXT("/Game/VV/Audio/sfx_footstep_wet_%d.sfx_footstep_wet_%d"), i, i);
		if (USoundBase* Step = LoadObject<USoundBase>(nullptr, *Path))
		{
			WetFootstepSounds.Add(Step);
		}
	}
	GrassFootstepSounds.Reset();
	for (int32 i = 1; i <= 2; ++i)
	{
		const FString Path = FString::Printf(TEXT("/Game/VV/Audio/sfx_footstep_grass_%d.sfx_footstep_grass_%d"), i, i);
		if (USoundBase* Step = LoadObject<USoundBase>(nullptr, *Path))
		{
			GrassFootstepSounds.Add(Step);
		}
	}

	AddMappingContext();
}

void AVVCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();
	AddMappingContext();
	if (APlayerController* PlayerController = Cast<APlayerController>(Controller))
	{
		PlayerController->SetShowMouseCursor(false);
		PlayerController->SetInputMode(FInputModeGameOnly());
	}
}

void AVVCharacter::AddMappingContext()
{
	if (APlayerController* PlayerController = Cast<APlayerController>(Controller))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem =
			ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()))
		{
			if (MappingContext)
			{
				Subsystem->AddMappingContext(MappingContext, 5);
			}
			if (MouseLookMappingContext)
			{
				Subsystem->AddMappingContext(MouseLookMappingContext, 6);
			}
		}
	}
}

void AVVCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (!MoveAction)
	{
		MoveAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Move.IA_Move"));
	}
	if (!LookAction)
	{
		LookAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Look.IA_Look"));
	}
	if (!MouseLookAction)
	{
		MouseLookAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_MouseLook.IA_MouseLook"));
	}
	if (!JumpAction)
	{
		JumpAction = LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Jump.IA_Jump"));
	}
	if (!MappingContext)
	{
		MappingContext = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Input/IMC_Default.IMC_Default"));
	}
	if (!MouseLookMappingContext)
	{
		MouseLookMappingContext = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Input/IMC_MouseLook.IMC_MouseLook"));
	}

	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!Input)
	{
		return;
	}
	if (MoveAction)
	{
		Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AVVCharacter::Input_Move);
	}
	if (LookAction)
	{
		Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AVVCharacter::Input_Look);
	}
	if (MouseLookAction)
	{
		Input->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &AVVCharacter::Input_Look);
	}
	if (JumpAction)
	{
		Input->BindAction(JumpAction, ETriggerEvent::Started, this, &ACharacter::Jump);
		Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
	}
	AddMappingContext();
}

void AVVCharacter::Input_Move(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	if (!Controller || Axis.IsNearlyZero())
	{
		return;
	}
	const FRotator YawRotation(0.f, Controller->GetControlRotation().Yaw, 0.f);
	const FVector Forward = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	const FVector Right = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);
	AddMovementInput(Forward, Axis.Y);
	AddMovementInput(Right, Axis.X);
}

void AVVCharacter::Input_Look(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	if (!Axis.IsNearlyZero())
	{
		bLookAppliedThisFrame = true;
		AddControllerYawInput(Axis.X);
		AddControllerPitchInput(Axis.Y);
	}
}

bool AVVCharacter::Interact()
{
	if (IsDriving())
	{
		if (AVVTundraPawn* Vehicle = CurrentVehicle.Get())
		{
			Vehicle->ExitVehicle();
			return true;
		}
		return false;
	}
	if (AVVTundraPawn* Vehicle = FindEnterableVehicle())
	{
		Vehicle->EnterVehicle(this);
		return true;
	}
	return false;
}

void AVVCharacter::PollInteractKey()
{
	const APlayerController* PlayerController = Cast<APlayerController>(Controller);
	if (!PlayerController)
	{
		bInteractWasDown = false;
		return;
	}

	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	// Edge detection + exit cooldown so exiting the truck with E never immediately re-enters on the same keypress.
	const bool bDown = PlayerController->IsInputKeyDown(EKeys::E);
	if (!bDown || bInteractWasDown || Now < InteractCooldownUntil)
	{
		bInteractWasDown = bDown;
		return;
	}
	bInteractWasDown = true;
	Interact();
}

void AVVCharacter::SetSprintEnabled(bool bEnabled)
{
	bSprintOverridden = true;
	bWantsToSprint = bEnabled;
	ApplyWalkSpeed();
}

void AVVCharacter::ClearSprintOverride()
{
	bSprintOverridden = false;
	bSprintKeyDown = false;
	bWantsToSprint = false;
	ApplyWalkSpeed();
}

void AVVCharacter::PollSprintKey()
{
	// A script that called SetSprintEnabled owns the state until it hands it back.
	if (bSprintOverridden)
	{
		return;
	}

	const APlayerController* PlayerController = Cast<APlayerController>(Controller);
	const bool bDown = PlayerController &&
		(PlayerController->IsInputKeyDown(EKeys::LeftShift) ||
		 PlayerController->IsInputKeyDown(EKeys::RightShift));
	if (bDown == bSprintKeyDown)
	{
		return;
	}
	bSprintKeyDown = bDown;
	bWantsToSprint = bDown;
	ApplyWalkSpeed();
}

void AVVCharacter::ApplyWalkSpeed()
{
	// Sprinting is capped while driving so a leftover Shift cannot speed the truck up.
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->MaxWalkSpeed = bWantsToSprint ? SprintSpeed : WalkSpeed;
	}
}

AVVTundraPawn* AVVCharacter::FindEnterableVehicle() const
{
	AVVTundraPawn* Best = nullptr;
	float BestDistance = TNumericLimits<float>::Max();
	for (TActorIterator<AVVTundraPawn> It(GetWorld()); It; ++It)
	{
		AVVTundraPawn* Candidate = *It;
		if (!Candidate || !Candidate->CanBeEnteredBy(this))
		{
			continue;
		}
		const float Distance = FVector::Dist2D(GetActorLocation(), Candidate->GetActorLocation());
		if (Distance < BestDistance)
		{
			BestDistance = Distance;
			Best = Candidate;
		}
	}
	return Best;
}

void AVVCharacter::UpdateFreeLookAndZoom(float DeltaSeconds)
{
	APlayerController* PlayerController = Cast<APlayerController>(Controller);
	if (!PlayerController || IsDriving())
	{
		bLookAppliedThisFrame = false;
		return;
	}

	if (CameraBoom)
	{
		if (PlayerController->WasInputKeyJustPressed(EKeys::MouseScrollUp))
		{
			DesiredArmLength = FMath::Clamp(DesiredArmLength - 45.f, 200.f, 680.f);
		}
		else if (PlayerController->WasInputKeyJustPressed(EKeys::MouseScrollDown))
		{
			DesiredArmLength = FMath::Clamp(DesiredArmLength + 45.f, 200.f, 680.f);
		}
		CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, DesiredArmLength, DeltaSeconds, 12.f);
	}

	// Ensure holding RMB (or moving mouse freely in a window) ALWAYS rotates the camera cleanly!
	float MouseX = 0.f;
	float MouseY = 0.f;
	PlayerController->GetInputMouseDelta(MouseX, MouseY);
	const bool bRmbHeld = PlayerController->IsInputKeyDown(EKeys::RightMouseButton);
	if (bRmbHeld)
	{
		PlayerController->SetShowMouseCursor(false);
	}
	if ((!bLookAppliedThisFrame || bRmbHeld) && (FMath::Abs(MouseX) > 0.0005f || FMath::Abs(MouseY) > 0.0005f))
	{
		if (!bLookAppliedThisFrame)
		{
			FRotator CtrlRot = PlayerController->GetControlRotation();
			CtrlRot.Yaw = FRotator::NormalizeAxis(CtrlRot.Yaw + MouseX * 1.55f);
			CtrlRot.Pitch = FMath::Clamp(FRotator::NormalizeAxis(CtrlRot.Pitch) + MouseY * 1.55f, -72.f, 32.f);
			PlayerController->SetControlRotation(CtrlRot);
		}
	}
	bLookAppliedThisFrame = false;
}

void AVVCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateFreeLookAndZoom(DeltaSeconds);
	PollInteractKey();
	PollSprintKey();
	UpdateFootstepAudio(DeltaSeconds);
}

void AVVCharacter::SetInVehicle(AVVTundraPawn* Vehicle)
{
	CurrentVehicle = Vehicle;
	SetActorHiddenInGame(true);
	SetActorEnableCollision(false);
	GetCharacterMovement()->DisableMovement();
}

void AVVCharacter::ClearVehicle()
{
	CurrentVehicle = nullptr;
	bInteractWasDown = true;
	InteractCooldownUntil = (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f) + 0.50f;
	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);
	GetCharacterMovement()->SetMovementMode(MOVE_Walking);
}

void AVVCharacter::UpdateFootstepAudio(float DeltaSeconds)
{
	if (IsDriving() || FootstepSounds.Num() == 0)
	{
		return;
	}
	const UCharacterMovementComponent* Move = GetCharacterMovement();
	if (!Move || !Move->IsMovingOnGround())
	{
		StepDistanceAccumulator = 0.f;
		return;
	}
	const float Speed2D = GetVelocity().Size2D();
	if (Speed2D < 30.f)
	{
		StepDistanceAccumulator = 0.f;
		return;
	}
	StepDistanceAccumulator += Speed2D * DeltaSeconds;
	const float StrideLength = bWantsToSprint ? 150.f : 125.f;
	if (StepDistanceAccumulator >= StrideLength)
	{
		StepDistanceAccumulator -= StrideLength;
		LastFootstepIndex = LastFootstepIndex + 1;

		const FVector Loc = GetActorLocation();
		VVFloridaGeo::FBiomeSample Bio;
		VVFloridaGeo::FRoadQuery Rd;
		VVFloridaGeo::SampleGroundZ(Loc.X, Loc.Y, &Bio, &Rd);

		USoundBase* Step = nullptr;
		if ((Loc.Z < VVFloridaGeo::SwampWaterZ + 115.f || Bio.bHasSwampWater) && WetFootstepSounds.Num() > 0)
		{
			Step = WetFootstepSounds[LastFootstepIndex % WetFootstepSounds.Num()];
		}
		else if ((!Rd.bValid || Rd.Dist > Rd.HalfWidth) && GrassFootstepSounds.Num() > 0)
		{
			Step = GrassFootstepSounds[LastFootstepIndex % GrassFootstepSounds.Num()];
		}
		else if (FootstepSounds.Num() > 0)
		{
			Step = FootstepSounds[LastFootstepIndex % FootstepSounds.Num()];
		}

		if (Step)
		{
			UGameplayStatics::PlaySoundAtLocation(
				this, Step, Loc - FVector(0.f, 0.f, 88.f),
				bWantsToSprint ? 1.05f : 0.85f,
				FMath::FRandRange(0.92f, 1.08f));
		}
	}
}
