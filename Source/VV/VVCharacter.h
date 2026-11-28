#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "VVCharacter.generated.h"

class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class USoundBase;
class USpringArmComponent;
class AVVTundraPawn;

/**
 * Third person player character for the VV map.
 *
 * Move, look and jump reuse the template's Enhanced Input assets (IA_Move,
 * IA_Look, IA_Jump mapped in IMC_Default), so locomotion behaves exactly like
 * the original project. E is polled directly and seats the player in the nearest
 * drivable pickup, or gets them back out.
 */
UCLASS(Blueprintable)
class VV_API AVVCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AVVCharacter();

	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void PawnClientRestart() override;

	/** Called by the vehicle when the player takes the wheel. */
	void SetInVehicle(AVVTundraPawn* Vehicle);

	/** Called by the vehicle when the player steps out. */
	void ClearVehicle();

	UFUNCTION(BlueprintPure, Category = "VV|Player")
	AVVTundraPawn* GetCurrentVehicle() const { return CurrentVehicle.Get(); }

	UFUNCTION(BlueprintPure, Category = "VV|Player")
	bool IsDriving() const { return CurrentVehicle != nullptr; }

	/** True if a drivable truck is within enter range right now. */
	UFUNCTION(BlueprintPure, Category = "VV|Player")
	bool HasEnterableVehicle() const { return FindEnterableVehicle() != nullptr; }

	/** True while the player is running (Shift held, or forced from script). */
	UFUNCTION(BlueprintPure, Category = "VV|Player")
	bool IsSprinting() const { return bWantsToSprint; }

	/**
	 * Force sprinting on or off, overriding the Shift poll.
	 *
	 * Unreal's Python API has no key injection, so the movement test drives sprint through
	 * this function; it is the same state the Shift poll sets every frame.
	 */
	UFUNCTION(BlueprintCallable, Category = "VV|Player")
	void SetSprintEnabled(bool bEnabled);

	/** Hand the sprint state back to the Shift key poll. */
	UFUNCTION(BlueprintCallable, Category = "VV|Player")
	void ClearSprintOverride();

protected:
	virtual void BeginPlay() override;

	/** Nearest truck the player could get into right now, or null. */
	UFUNCTION(BlueprintCallable, Category = "VV|Player")
	AVVTundraPawn* FindEnterableVehicle() const;

	/**
	 * Enter or leave the nearest truck. This is the single interaction path: the E key
	 * calls it, so calling it from script exercises exactly what the player does.
	 */
	UFUNCTION(BlueprintCallable, Category = "VV|Player")
	bool Interact();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VV|Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VV|Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> MappingContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> MouseLookMappingContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MouseLookAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(Transient)
	TObjectPtr<AVVTundraPawn> CurrentVehicle;

private:
	void Input_Move(const struct FInputActionValue& Value);
	void Input_Look(const struct FInputActionValue& Value);

	void AddMappingContext();
	void PollInteractKey();
	void PollSprintKey();
	void ApplyWalkSpeed();
	void UpdateFootstepAudio(float DeltaSeconds);
	void UpdateFreeLookAndZoom(float DeltaSeconds);

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> FootstepSounds;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> WetFootstepSounds;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> GrassFootstepSounds;

	float StepDistanceAccumulator;
	int32 LastFootstepIndex;
	float DesiredArmLength;
	float InteractCooldownUntil;
	bool bLookAppliedThisFrame;

	bool bInteractWasDown;

	/** Shift state from the keyboard poll, ignored while the script override is set. */
	bool bSprintKeyDown;
	bool bWantsToSprint;

	/** Set once a script calls SetSprintEnabled, so the Shift poll stops fighting it. */
	bool bSprintOverridden;

	/** Speeds the character moves at; also what the movement test measures against. */
	UPROPERTY(EditDefaultsOnly, Category = "VV|Player")
	float WalkSpeed;

	UPROPERTY(EditDefaultsOnly, Category = "VV|Player")
	float SprintSpeed;
};
