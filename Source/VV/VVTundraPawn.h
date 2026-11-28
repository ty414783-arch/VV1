#pragma once

#include "CoreMinimal.h"
#include "WheeledVehiclePawn.h"
#include "World/VVNevadaSand.h"
#include "VVTundraPawn.generated.h"

class UAudioComponent;
class UAudioMotorModelComponent;
class UCameraComponent;
class UMaterialInterface;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMotorPhysicsSimComponent;
class UPointLightComponent;
class URevLimiterMotorSimComponent;
class USoundBase;
class USpotLightComponent;
class USpringArmComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UThrottleStateMotorSimComponent;
class UVelocitySyncMotorSimComponent;
class UPrimitiveComponent;

UENUM(BlueprintType)
enum class EVVCameraMode : uint8
{
	Chase = 0,
	Hood = 1,
	Interior = 2
};

struct FVVSmokeParticle
{
	TObjectPtr<UStaticMeshComponent> Comp;
	TObjectPtr<UMaterialInstanceDynamic> DynMat;
	bool bActive = false;
	float Age = 0.f;
	float Lifetime = 1.f;
	FVector WorldPos = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	float Drag = 1.2f;
	float StartScale = 0.45f;
	float EndScale = 2.1f;
	float BaseOpacity = 0.55f;
	float Seed = 0.f;
	FLinearColor Tint = FLinearColor::White;
	bool bIsSpark = false;
};

struct FVVBeamNGDent
{
	bool bActive = false;
	FVector LocalPos = FVector::ZeroVector;
	FVector LocalCrush = FVector::ZeroVector;
	float Radius = 115.f;
	float Severity = 0.f;
};

/**
 * Official UE 5.8 SKM_SportsCar with:
 * - Full 3D interior cockpit, live steering wheel & digital RPM gauge cluster
 * - 4 animated 3D forged alloy wheels synced to Chaos Spherecast suspension
 * - Planted high-speed aero downforce & rear-biased stability tuning
 * - BeamNG-style GPU soft-body crumple shader + detachable flying panels & wheels + R repair
 */
UCLASS(Blueprintable)
class VV_API AVVTundraPawn : public AWheeledVehiclePawn
{
	GENERATED_BODY()

public:
	AVVTundraPawn();

	virtual void PreRegisterAllComponents() override;
	virtual void PostInitializeComponents() override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintCallable, Category = "VV|Vehicle")
	void EnterVehicle(APawn* Driver);

	UFUNCTION(BlueprintCallable, Category = "VV|Vehicle")
	void ExitVehicle();

	UFUNCTION(BlueprintCallable, Category = "VV|Vehicle")
	void ResetToRoad();

	UFUNCTION(BlueprintCallable, Category = "VV|Vehicle")
	void RepairVehicle();

	UFUNCTION(BlueprintPure, Category = "VV|Vehicle")
	float GetIntegrityPercent() const { return FMath::Clamp(StructuralIntegrity * 100.f, 0.f, 100.f); }

	UFUNCTION(BlueprintPure, Category = "VV|Vehicle")
	bool IsOccupied() const { return DriverPawn != nullptr; }

	UFUNCTION(BlueprintPure, Category = "VV|Vehicle")
	APawn* GetDriverPawn() const { return DriverPawn.Get(); }

	UFUNCTION(BlueprintPure, Category = "VV|Vehicle")
	float GetSpeedKph() const;

	UFUNCTION(BlueprintPure, Category = "VV|Vehicle")
	int32 GetCurrentGearDisplay() const;

	UFUNCTION(BlueprintPure, Category = "VV|Vehicle")
	bool CanBeEnteredBy(const APawn* Other) const;

	UFUNCTION(BlueprintCallable, Category = "VV|Vehicle")
	void ConfigureWheels();

	UFUNCTION(BlueprintCallable, Category = "VV|Vehicle")
	void SetExternalDriveInput(float Throttle, float Steer, float Brake, bool bHandbrake);

	UFUNCTION(BlueprintCallable, Category = "VV|Vehicle")
	void ClearExternalDriveInput();

	UFUNCTION(BlueprintCallable, Category = "VV|Camera")
	void CycleCameraMode();

	UFUNCTION(BlueprintCallable, Category = "VV|Camera")
	void SetCameraMode(EVVCameraMode NewMode);

	UFUNCTION(BlueprintPure, Category = "VV|Camera")
	EVVCameraMode GetCameraMode() const { return CameraMode; }

	FString GetCameraModeLabel() const;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VV|Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VV|Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

private:
	void ReadDriverInput(float DeltaSeconds);
	void UpdateCameraOrbit(APlayerController* PlayerController, float DeltaSeconds);
	void UpdateCameraEffects(float DeltaSeconds);
	void ApplyCameraModeLayout();
	float ForwardThrottle(float Pedal, float SpeedCms) const;
	bool IsOrdinaryRoadContact(AActor* Other, const FHitResult& Hit, float Impulse) const;
	void SetupVisualWheelsAndSuspension();
	void UpdateVisualWheelsAndSuspension(float DeltaSeconds);
	void SetupBeamNGMaterialsAndParts();
	void UpdateBeamNGDeformation(float DeltaSeconds);
	void ApplyBeamNGImpact(const FVector& WorldHitPoint, const FVector& WorldNormal, float ImpulseMag);
	void SpawnDetachedPart(UStaticMesh* PartMesh, const FVector& LocalOffset, const FVector& ImpulseDir, float EjectSpeed);
	void SpawnSparkBurst(const FVector& WorldPos, const FVector& Normal, int32 Count, float SpeedScale = 1.f);
	void SetupVehicleLights();
	void UpdateVehicleLights();
	void InitAudioComponents();
	void UpdateVehicleAudio(float DeltaSeconds);
	void SetupTireSmokeVFX();
	void UpdateTireSmokeVFX(float DeltaSeconds);
	void UpdateNevadaSand(float DeltaSeconds);
	void SpawnSmokePuff(const FVector& WorldPos, const FVector& Velocity,
		float Lifetime, float StartScale, float EndScale, float BaseOpacity, const FLinearColor& Tint, bool bSpark = false);
	void ApplyTuning();

	UFUNCTION()
	void OnChassisHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	UFUNCTION()
	void OnSimGearChanged(int32 NewGear);

	UFUNCTION()
	void OnSimBlowoff(float Strength);

	void ConfigureSportsCarMesh();
	void InitAudioMotorSim();

	UPROPERTY(Transient)
	TObjectPtr<APawn> DriverPawn;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> VisualWheels;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> CockpitMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> SteeringWheelMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> WindshieldGlassComp;

	UPROPERTY(Transient)
	TArray<TObjectPtr<class UDecalComponent>> SkidMarkPool;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> SkidMarkMat;

	UPROPERTY(Transient)
	TArray<TObjectPtr<class UBoxComponent>> DetachedDebrisBoxes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> DetachedDebrisPool;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BodyDMI;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ChassisDMI;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> GlassDMI;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CockpitGaugeDMI;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> SportWheelMeshAsset;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> PartHoodMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> PartWingMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> PartBumperFMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> PartBumperRMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> PartDoorLMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> PartDoorRMesh;

	UPROPERTY(Transient)
	TObjectPtr<USpotLightComponent> HeadlightLeft;

	UPROPERTY(Transient)
	TObjectPtr<USpotLightComponent> HeadlightRight;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> BrakelightLeft;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> BrakelightRight;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> ReverselightLeft;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> ReverselightRight;

	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> CabinLight;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> VfxPlaneMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> VfxSmokeMat;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> VfxSparkMat;

	TArray<FVVSmokeParticle> SmokePool;
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> SandGrains;
	FVVLooseSand Sand;
	int32 NextSmokeSlot;
	int32 NextDebrisSlot;

	FVVBeamNGDent LocalDents[4];
	float GlassCrackAmount;
	float StructuralIntegrity;
	float EngineDamageSmokeAccum;
	float WheelSpinDeg[4];
	bool bHoodDetached;
	bool bWingDetached;
	bool bFrontBumperDetached;
	bool bRearBumperDetached;
	bool bLeftDoorDetached;
	bool bRightDoorDetached;
	bool bWheelDetached[4];
	bool bRepairKeyWasDown;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> EngineIdleAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> EngineMidAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> EngineHighAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> SuperchargerAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> TireRollAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> TireSquealAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> BrakeScreechAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> WindAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> OffroadAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> BushRustleAudio;

	UPROPERTY()
	TObjectPtr<UAudioMotorModelComponent> AudioMotorModel;

	UPROPERTY()
	TObjectPtr<UMotorPhysicsSimComponent> MotorPhysicsSim;

	UPROPERTY()
	TObjectPtr<URevLimiterMotorSimComponent> RevLimiterSim;

	UPROPERTY()
	TObjectPtr<UThrottleStateMotorSimComponent> ThrottleStateSim;

	UPROPERTY()
	TObjectPtr<UVelocitySyncMotorSimComponent> VelocitySyncSim;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> EngineStartSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> TurboBlowoffSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> TreeCrashSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> BrakeBiteSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> HornSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> DoorOpenSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> DoorCloseSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> SuspBumpFrontSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> SuspBumpRearSound;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> CrashSound1;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> CrashSound2;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> ScrapeSound;

	UPROPERTY(EditDefaultsOnly, Category = "VV|Vehicle")
	float InteractRadius;

	UPROPERTY(EditDefaultsOnly, Category = "VV|Vehicle")
	float SpeedLimitCms;

	UPROPERTY(EditDefaultsOnly, Category = "VV|Vehicle")
	float SteeringRampTime;

	bool bWheelsConfigured;
	bool bExitWasDown;
	bool bHornWasDown;
	bool bCameraKeyWasDown;
	bool bIsBrakingNow;
	bool bWasBrakingPrev;
	bool bIsReversingNow;
	bool bBurnoutActive;
	EVVCameraMode CameraMode;
	float EnterTimestamp;
	float SteerAccumulator;
	float CurrentThrottle;
	float StuckAccumSeconds;
	float OrbitYaw;
	float OrbitPitch;
	float InteriorYawOffset;
	float InteriorPitchOffset;
	float DesiredArmLength;
	float LastManualCameraTime;
	float PrevSuspOffsets[4];
	FVector LastSkidWheelPos[4];
	bool bSkidWheelPrimed[4];
	int32 NextSkidSlot;
	float LastBumpSoundTime;
	float LastCrashSoundTime;
	float LastBrakeBiteTime;
	float VfxSmokeAccum;

	bool bExternalInput;
	float ExternalThrottle;
	float ExternalSteer;
	float ExternalBrake;
	bool bExternalHandbrake;
};
