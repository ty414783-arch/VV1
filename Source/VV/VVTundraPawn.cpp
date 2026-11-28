#include "VVTundraPawn.h"

#include "AudioMotorModelComponent.h"
#include "Animation/AnimInstance.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "ChaosVehicleWheel.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "MotorPhysicsSimComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "RevLimiterMotorSimComponent.h"
#include "Sound/SoundBase.h"
#include "ThrottleStateMotorSimComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "VelocitySyncMotorSimComponent.h"
#include "VVCharacter.h"
#include "VVEndlessRoad.h"
#include "VVFloridaGeo.h"
#include "World/VVWorldSurface.h"
#include "Nevada/VVNevadaWorld.h"
#include "VVTundraWheels.h"

namespace VVTundraLayout
{
	// Exact hub positions matching SKM_SportsCar wheel arches & brake calipers
	const FVector WheelOffsets[4] = {
		FVector( 136.0f, -89.0f, 34.0f), // Front Left
		FVector( 136.0f,  89.0f, 34.0f), // Front Right
		FVector(-129.0f, -91.0f, 35.0f), // Rear Left
		FVector(-129.0f,  91.0f, 35.0f), // Rear Right
	};
	constexpr bool bIsRightWheel[4] = {false, true, false, true};
	constexpr float WheelRadii[4] = {37.0f, 37.0f, 37.5f, 37.5f};
}

AVVTundraPawn::AVVTundraPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	InteractRadius = 560.f;
	SpeedLimitCms = 308.f / .036f;
	SteeringRampTime = 0.20f;
	bWheelsConfigured = false;
	bExitWasDown = false;
	bHornWasDown = false;
	bCameraKeyWasDown = false;
	bRepairKeyWasDown = false;
	bIsBrakingNow = false;
	bWasBrakingPrev = false;
	bIsReversingNow = false;
	CameraMode = EVVCameraMode::Chase;
	EnterTimestamp = -10.f;
	SteerAccumulator = 0.f;
	CurrentThrottle = 0.f;
	OrbitYaw = 0.f;
	OrbitPitch = -13.5f;
	InteriorYawOffset = 0.f;
	InteriorPitchOffset = -3.5f;
	DesiredArmLength = 655.f;
	LastManualCameraTime = -10.f;
	LastBumpSoundTime = -10.f;
	LastCrashSoundTime = -10.f;
	LastBrakeBiteTime = -10.f;
	VfxSmokeAccum = 0.f;
	NextSmokeSlot = 0;
	NextDebrisSlot = 0;
	NextSkidSlot = 0;
	bBurnoutActive = false;
	StuckAccumSeconds = 0.f;
	GlassCrackAmount = 0.f;
	StructuralIntegrity = 1.0f;
	EngineDamageSmokeAccum = 0.f;
	bHoodDetached = false;
	bWingDetached = false;
	bFrontBumperDetached = false;
	bRearBumperDetached = false;
	bLeftDoorDetached = false;
	bRightDoorDetached = false;
	bExternalInput = false;
	ExternalThrottle = 0.f;
	ExternalSteer = 0.f;
	ExternalBrake = 0.f;
	bExternalHandbrake = false;

	for (int32 i = 0; i < 4; ++i)
	{
		PrevSuspOffsets[i] = 0.f;
		WheelSpinDeg[i] = 0.f;
		bWheelDetached[i] = false;
		LastSkidWheelPos[i] = FVector::ZeroVector;
		bSkidWheelPrimed[i] = false;
		LocalDents[i] = FVVBeamNGDent{};
	}

	if (USkeletalMeshComponent* VehicleMesh = GetMesh())
	{
		VehicleMesh->SetCollisionProfileName(TEXT("Vehicle"));
		VehicleMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		VehicleMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		VehicleMesh->SetSimulatePhysics(true);
		VehicleMesh->SetGenerateOverlapEvents(true);
		VehicleMesh->SetNotifyRigidBodyCollision(true);
		VehicleMesh->bNavigationRelevant = false;
		VehicleMesh->SetBoundsScale(2.8f);
	}

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	if (USkeletalMeshComponent* VehicleMesh = GetMesh())
	{
		CameraBoom->SetupAttachment(VehicleMesh);
	}
	else
	{
		CameraBoom->SetupAttachment(RootComponent);
	}
	CameraBoom->TargetArmLength = DesiredArmLength;
	CameraBoom->SocketOffset = FVector::ZeroVector;
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bInheritPitch = false;
	CameraBoom->bInheritRoll = false;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 9.f;
	CameraBoom->CameraLagMaxDistance = 70.f;
	CameraBoom->bUseCameraLagSubstepping = true;
	CameraBoom->CameraLagMaxTimeStep = 1.f / 120.f;
	CameraBoom->PrimaryComponentTick.TickGroup = TG_PostPhysics;
	CameraBoom->AddTickPrerequisiteActor(this);
	CameraBoom->bEnableCameraRotationLag = false;
	CameraBoom->bDoCollisionTest = true;
	CameraBoom->ProbeSize = 10.f;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;
	FollowCamera->FieldOfView = 82.f;
	FollowCamera->PostProcessSettings.bOverride_MotionBlurAmount = true;
	FollowCamera->PostProcessSettings.MotionBlurAmount = .08f;

	AudioMotorModel = CreateDefaultSubobject<UAudioMotorModelComponent>(TEXT("AudioMotorModel"));
	MotorPhysicsSim = CreateDefaultSubobject<UMotorPhysicsSimComponent>(TEXT("MotorPhysicsSim"));
	RevLimiterSim = CreateDefaultSubobject<URevLimiterMotorSimComponent>(TEXT("RevLimiterSim"));
	ThrottleStateSim = CreateDefaultSubobject<UThrottleStateMotorSimComponent>(TEXT("ThrottleStateSim"));
	VelocitySyncSim = CreateDefaultSubobject<UVelocitySyncMotorSimComponent>(TEXT("VelocitySyncSim"));

	// Register cooked references on CDO (GameThread only — safe for FAsyncLoadingThread2!)
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> SportsMeshFinder(
		TEXT("/ChaosModularVehicleExamples/Models/SportsCar/SKM_SportsCar.SKM_SportsCar"));
	static ConstructorHelpers::FObjectFinder<UPhysicsAsset> SportsPAFinder(
		TEXT("/ChaosModularVehicleExamples/Models/SportsCar/SportsCar_PhysicsAsset.SportsCar_PhysicsAsset"));
	if (IsInGameThread())
	{
		if (USkeletalMeshComponent* VehicleMesh = GetMesh())
		{
			if (SportsMeshFinder.Succeeded() && VehicleMesh->GetSkeletalMeshAsset() != SportsMeshFinder.Object)
			{
				VehicleMesh->SetSkeletalMeshAsset(SportsMeshFinder.Object);
			}
			if (SportsPAFinder.Succeeded())
			{
				VehicleMesh->SetPhysicsAsset(SportsPAFinder.Object, true);
			}
			VehicleMesh->SetAnimInstanceClass(nullptr);
		}
	}
	ConfigureWheels();
}

void AVVTundraPawn::ConfigureSportsCarMesh()
{
	if (!IsInGameThread())
	{
		return;
	}
	USkeletalMeshComponent* VehicleMesh = GetMesh();
	if (!VehicleMesh)
	{
		return;
	}
	static const TCHAR* SportsCarPath = TEXT("/ChaosModularVehicleExamples/Models/SportsCar/SKM_SportsCar.SKM_SportsCar");
	if (USkeletalMesh* SportsMesh = LoadObject<USkeletalMesh>(nullptr, SportsCarPath))
	{
		if (VehicleMesh->GetSkeletalMeshAsset() != SportsMesh)
		{
			VehicleMesh->SetSkeletalMeshAsset(SportsMesh);
		}
	}
	if (UPhysicsAsset* SportsPA = LoadObject<UPhysicsAsset>(nullptr, TEXT("/ChaosModularVehicleExamples/Models/SportsCar/SportsCar_PhysicsAsset.SportsCar_PhysicsAsset")))
	{
		VehicleMesh->SetPhysicsAsset(SportsPA, true);
	}
	// Disable ModularVehicle AnimBP so it never teleports wheel bones to (0,0,0) inside the cabin!
	VehicleMesh->SetAnimInstanceClass(nullptr);
	VehicleMesh->SetBoundsScale(2.8f);
}

void AVVTundraPawn::PreRegisterAllComponents()
{
	ConfigureSportsCarMesh();
	bWheelsConfigured = false;
	ConfigureWheels();
	ApplyTuning();
	Super::PreRegisterAllComponents();
}

void AVVTundraPawn::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	ConfigureSportsCarMesh();
	ApplyTuning();
}

void AVVTundraPawn::BeginPlay()
{
	Super::BeginPlay();

	ConfigureSportsCarMesh();
	if (UChaosWheeledVehicleMovementComponent* Movement = Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement()))
	{
		bWheelsConfigured = false;
		ConfigureWheels();
		ApplyTuning();
		Movement->RecreatePhysicsState();
		Movement->ResetVehicleState();
	}

	SetupBeamNGMaterialsAndParts();
	SetupVisualWheelsAndSuspension();
	SetupVehicleLights();
	InitAudioComponents();
	InitAudioMotorSim();
	SetupTireSmokeVFX();
	RepairVehicle();

	OrbitYaw = GetActorRotation().Yaw;
	OrbitPitch = -13.5f;

	if (USkeletalMeshComponent* VehicleMesh = GetMesh())
	{
		VehicleMesh->SetSimulatePhysics(true);
		VehicleMesh->WakeAllRigidBodies();
		VehicleMesh->OnComponentHit.AddUniqueDynamic(this, &AVVTundraPawn::OnChassisHit);
	}
}

void AVVTundraPawn::ConfigureWheels()
{
	if (bWheelsConfigured)
	{
		return;
	}
	UChaosWheeledVehicleMovementComponent* Movement = Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement());
	if (!Movement)
	{
		return;
	}

	// CRITICAL FIX: SKM_SportsCar's Phys_Wheel_* bones all sit at (0,0,0) in RefPose!
	// Anchor to Root + exact WheelOffsets so the car has its true 2.65m wheelbase & 1.80m wide track!
	Movement->WheelSetups.Reset();
	for (int32 i = 0; i < 4; ++i)
	{
		FChaosWheelSetup& Setup = Movement->WheelSetups.AddDefaulted_GetRef();
		Setup.BoneName = FName(TEXT("Root"));
		Setup.WheelClass = (i < 2) ? UVVTundraFrontWheel::StaticClass() : UVVTundraRearWheel::StaticClass();
		Setup.AdditionalOffset = VVTundraLayout::WheelOffsets[i];
	}

	ApplyTuning();
	bWheelsConfigured = true;
}

void AVVTundraPawn::SetupBeamNGMaterialsAndParts()
{
	USkeletalMeshComponent* VehicleMesh = GetMesh();
	if (!VehicleMesh)
	{
		return;
	}

	UMaterialInterface* PaintBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_CarPaint_BeamNG.M_VV_CarPaint_BeamNG"));
	UMaterialInterface* ChassisBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_CarChassis_BeamNG.M_VV_CarChassis_BeamNG"));
	UMaterialInterface* GlassBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_CarGlass_BeamNG.M_VV_CarGlass_BeamNG"));
	UMaterialInterface* HiddenMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_HiddenPart.M_VV_HiddenPart"));

	if (ChassisBase)
	{
		ChassisDMI = UMaterialInstanceDynamic::Create(ChassisBase, this);
		VehicleMesh->SetMaterial(0, ChassisDMI);
	}
	if (GlassBase)
	{
		GlassDMI = UMaterialInstanceDynamic::Create(GlassBase, this);
		VehicleMesh->SetMaterial(1, GlassDMI);
	}
	if (PaintBase)
	{
		BodyDMI = UMaterialInstanceDynamic::Create(PaintBase, this);
		VehicleMesh->SetMaterial(2, BodyDMI);
	}
	// Hide SKM_SportsCar's un-animated (0,0,0) internal wheel/tire slots so our 4 real 3D SportWheels shine!
	if (HiddenMat)
	{
		VehicleMesh->SetMaterial(3, HiddenMat);
		VehicleMesh->SetMaterial(4, HiddenMat);
	}

	SportWheelMeshAsset = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Cars/BeamNG/SM_VV_SportWheel/SM_VV_SportWheel/StaticMeshes/SM_VV_SportWheel.SM_VV_SportWheel"));
	PartHoodMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Cars/BeamNG/SM_VV_Part_Hood/SM_VV_Part_Hood/StaticMeshes/SM_VV_Part_Hood.SM_VV_Part_Hood"));
	PartWingMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Cars/BeamNG/SM_VV_Part_Wing/SM_VV_Part_Wing/StaticMeshes/SM_VV_Part_Wing.SM_VV_Part_Wing"));
	PartBumperFMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Cars/BeamNG/SM_VV_Part_BumperF/SM_VV_Part_BumperF/StaticMeshes/SM_VV_Part_BumperF.SM_VV_Part_BumperF"));
	PartBumperRMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Cars/BeamNG/SM_VV_Part_BumperR/SM_VV_Part_BumperR/StaticMeshes/SM_VV_Part_BumperR.SM_VV_Part_BumperR"));
	PartDoorLMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Cars/BeamNG/SM_VV_Part_DoorL/SM_VV_Part_DoorL/StaticMeshes/SM_VV_Part_DoorL.SM_VV_Part_DoorL"));
	PartDoorRMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Cars/BeamNG/SM_VV_Part_DoorR/SM_VV_Part_DoorR/StaticMeshes/SM_VV_Part_DoorR.SM_VV_Part_DoorR"));

	// 1. Full 3D Interior Cockpit + Wheel-Arch Inner Liners + Illuminated Digital Gauge Cluster
	if (UStaticMesh* CockpitAsset = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Cars/BeamNG/SM_VV_SportsCockpit/SM_VV_SportsCockpit/StaticMeshes/SM_VV_SportsCockpit.SM_VV_SportsCockpit")))
	{
		if (CockpitMesh) { CockpitMesh->DestroyComponent(); }
		CockpitMesh = NewObject<UStaticMeshComponent>(this);
		CockpitMesh->SetupAttachment(VehicleMesh);
		CockpitMesh->SetStaticMesh(CockpitAsset);
		CockpitMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		CockpitMesh->SetCastShadow(true);
		CockpitMesh->RegisterComponent();

		if (UMaterialInterface* GaugeBase = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_CockpitGauges.M_VV_CockpitGauges")))
		{
			CockpitGaugeDMI = UMaterialInstanceDynamic::Create(GaugeBase, this);
			CockpitMesh->SetMaterial(2, CockpitGaugeDMI);
		}
	}

	// 2. Live Rotating 3D GT Sport Steering Wheel
	if (UStaticMesh* SteerAsset = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Cars/BeamNG/SM_VV_SportSteeringWheel/SM_VV_SportSteeringWheel/StaticMeshes/SM_VV_SportSteeringWheel.SM_VV_SportSteeringWheel")))
	{
		if (SteeringWheelMesh) { SteeringWheelMesh->DestroyComponent(); }
		SteeringWheelMesh = NewObject<UStaticMeshComponent>(this);
		SteeringWheelMesh->SetupAttachment(VehicleMesh);
		SteeringWheelMesh->SetStaticMesh(SteerAsset);
		SteeringWheelMesh->SetRelativeLocation(FVector(19.f, -38.f, 75.5f));
		SteeringWheelMesh->SetRelativeRotation(FRotator(-21.f, 0.f, 0.f));
		SteeringWheelMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SteeringWheelMesh->SetCastShadow(false);
		SteeringWheelMesh->RegisterComponent();
	}

	// 3. Crystal-clear curved Front Windshield & Side Windows matching SKM_SportsCar UV cutouts (0mm seam!)
	if (UStaticMesh* GlassAsset = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Cars/BeamNG/SM_VV_SportsWindshield/SM_VV_SportsWindshield/StaticMeshes/SM_VV_SportsWindshield.SM_VV_SportsWindshield")))
	{
		if (WindshieldGlassComp) { WindshieldGlassComp->DestroyComponent(); }
		WindshieldGlassComp = NewObject<UStaticMeshComponent>(this);
		WindshieldGlassComp->SetupAttachment(VehicleMesh);
		WindshieldGlassComp->SetStaticMesh(GlassAsset);
		WindshieldGlassComp->SetRelativeLocation(FVector::ZeroVector);
		WindshieldGlassComp->SetRelativeRotation(FRotator::ZeroRotator);
		WindshieldGlassComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		WindshieldGlassComp->SetCastShadow(false);
		WindshieldGlassComp->bDisallowNanite = true;
		if (GlassDMI) { WindshieldGlassComp->SetMaterial(0, GlassDMI); }
		WindshieldGlassComp->RegisterComponent();
	}

	// 4. Pooled asphalt rubber Skidmark decals (160 ring-buffered decals for heavy braking, drift & burnout)
	for (UDecalComponent* D : SkidMarkPool) { if (D) { D->DestroyComponent(); } }
	SkidMarkPool.Reset();
	NextSkidSlot = 0;
	SkidMarkMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_SkidMark.M_VV_SkidMark"));
	if (SkidMarkMat)
	{
		for (int32 i = 0; i < 160; ++i)
		{
			UDecalComponent* Decal = NewObject<UDecalComponent>(this);
			Decal->SetupAttachment(RootComponent);
			Decal->SetUsingAbsoluteLocation(true);
			Decal->SetUsingAbsoluteRotation(true);
			Decal->SetUsingAbsoluteScale(true);
			Decal->SetDecalMaterial(SkidMarkMat);
			Decal->DecalSize = FVector(18.f, 22.f, 58.f);
			Decal->FadeScreenSize = 0.0002f;
			Decal->SetVisibility(false);
			Decal->RegisterComponent();
			SkidMarkPool.Add(Decal);
		}
	}

	// 4. Reusable Chaos Rigid-Body Debris Pool (analytical Box collider + visual StaticMesh)
	for (UBoxComponent* B : DetachedDebrisBoxes) { if (B) { B->DestroyComponent(); } }
	for (UStaticMeshComponent* M : DetachedDebrisPool) { if (M) { M->DestroyComponent(); } }
	DetachedDebrisBoxes.Reset();
	DetachedDebrisPool.Reset();
	NextDebrisSlot = 0;

	constexpr int32 NumDebrisSlots = 10;
	for (int32 i = 0; i < NumDebrisSlots; ++i)
	{
		UBoxComponent* Box = NewObject<UBoxComponent>(this);
		Box->SetupAttachment(RootComponent);
		Box->SetUsingAbsoluteLocation(true);
		Box->SetUsingAbsoluteRotation(true);
		Box->SetUsingAbsoluteScale(true);
		Box->InitBoxExtent(FVector(36.f, 45.f, 14.f));
		Box->SetCollisionProfileName(TEXT("PhysicsActor"));
		Box->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Ignore);
		Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Box->SetSimulatePhysics(false);
		Box->SetHiddenInGame(true);
		Box->RegisterComponent();

		UStaticMeshComponent* Vis = NewObject<UStaticMeshComponent>(this);
		Vis->SetupAttachment(Box);
		Vis->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Vis->SetCastShadow(true);
		Vis->SetVisibility(false);
		Vis->RegisterComponent();

		DetachedDebrisBoxes.Add(Box);
		DetachedDebrisPool.Add(Vis);
	}
}

void AVVTundraPawn::SetupVisualWheelsAndSuspension()
{
	for (UStaticMeshComponent* C : VisualWheels)
	{
		if (C)
		{
			C->DestroyComponent();
		}
	}
	VisualWheels.Reset();

	USkeletalMeshComponent* VehicleMesh = GetMesh();
	if (!VehicleMesh || !SportWheelMeshAsset)
	{
		return;
	}

	for (int32 i = 0; i < 4; ++i)
	{
		UStaticMeshComponent* WheelComp = NewObject<UStaticMeshComponent>(this);
		WheelComp->SetupAttachment(VehicleMesh);
		WheelComp->SetStaticMesh(SportWheelMeshAsset);
		WheelComp->SetRelativeLocation(VVTundraLayout::WheelOffsets[i]);
		const float RearWiden = (i >= 2) ? 1.05f : 1.0f;
		WheelComp->SetRelativeScale3D(FVector(1.0f, RearWiden, 1.0f));
		WheelComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		WheelComp->SetCastShadow(true);
		WheelComp->RegisterComponent();
		VisualWheels.Add(WheelComp);
	}
}

void AVVTundraPawn::UpdateVisualWheelsAndSuspension(float DeltaSeconds)
{
	UChaosWheeledVehicleMovementComponent* Movement =
		Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement());

	const float FwdCms = FVector::DotProduct(GetVelocity(), GetActorForwardVector());
	const bool bBurnout = IsOccupied() && bBurnoutActive;

	for (int32 i = 0; i < VisualWheels.Num() && i < 4; ++i)
	{
		UStaticMeshComponent* W = VisualWheels[i];
		if (!W)
		{
			continue;
		}
		if (bWheelDetached[i])
		{
			W->SetVisibility(false);
			continue;
		}
		W->SetVisibility(true);

		float SuspZ = 0.f;
		float SteerDeg = 0.f;
		if (Movement && i < Movement->Wheels.Num())
		{
			SuspZ = FMath::Clamp(Movement->GetSuspensionOffset(i), -14.f, 12.f);
			if (i < 2)
			{
				SteerDeg = Movement->Wheels[i] ? Movement->Wheels[i]->GetSteerAngle() : (SteerAccumulator * 30.f);
			}
		}

		const float Radius = VVTundraLayout::WheelRadii[i];
		float LinearRollCms = FwdCms;
		if (bBurnout && i >= 2)
		{
			LinearRollCms += 1800.f;
		}
		WheelSpinDeg[i] = FMath::Fmod(WheelSpinDeg[i] + (LinearRollCms / Radius) * (180.f / PI) * DeltaSeconds, 360.f);

		W->SetRelativeLocation(VVTundraLayout::WheelOffsets[i] + FVector(0.f, 0.f, SuspZ));

		const FQuat SteerQ(FVector::UpVector, FMath::DegreesToRadians(SteerDeg));
		const FQuat RollSpinQ(FVector::RightVector, -FMath::DegreesToRadians(WheelSpinDeg[i]));
		const FQuat SideFlipQ = VVTundraLayout::bIsRightWheel[i] ? FQuat::Identity : FQuat(FVector::UpVector, PI);
		W->SetRelativeRotation((SteerQ * RollSpinQ * SideFlipQ).Rotator());
	}

	// Live 3D Steering Wheel rotation in cockpit
	if (SteeringWheelMesh)
	{
		const FQuat ColumnTilt(FVector::RightVector, FMath::DegreesToRadians(-21.f));
		const FQuat TurnWheel(FVector::ForwardVector, FMath::DegreesToRadians(SteerAccumulator * 135.f));
		SteeringWheelMesh->SetRelativeRotation((ColumnTilt * TurnWheel).Rotator());
	}

	// Live Digital Tachometer bar in cockpit
	if (CockpitGaugeDMI && Movement)
	{
		const float RpmNorm = FMath::Clamp((Movement->GetEngineRotationSpeed() - 900.f) / 6500.f, 0.08f, 0.98f);
		CockpitGaugeDMI->SetScalarParameterValue(TEXT("RPMRatio"), IsOccupied() ? RpmNorm : 0.05f);
	}
}

void AVVTundraPawn::UpdateBeamNGDeformation(float DeltaSeconds)
{
	const FTransform CarXf = GetActorTransform();

	auto PushDentsToDMI = [&](UMaterialInstanceDynamic* DMI)
	{
		if (!DMI)
		{
			return;
		}
		for (int32 i = 0; i < 4; ++i)
		{
			const FName PosName(*FString::Printf(TEXT("DentPos%d"), i));
			const FName VecName(*FString::Printf(TEXT("DentVec%d"), i));
			if (LocalDents[i].bActive && LocalDents[i].Severity > 0.005f)
			{
				const FVector WPos = CarXf.TransformPosition(LocalDents[i].LocalPos);
				const FVector WVec = CarXf.TransformVectorNoScale(LocalDents[i].LocalCrush);
				DMI->SetVectorParameterValue(PosName, FLinearColor(WPos.X, WPos.Y, WPos.Z, LocalDents[i].Radius));
				DMI->SetVectorParameterValue(VecName, FLinearColor(WVec.X, WVec.Y, WVec.Z, LocalDents[i].Severity));
			}
			else
			{
				DMI->SetVectorParameterValue(PosName, FLinearColor(0.f, 0.f, -999999.f, 100.f));
				DMI->SetVectorParameterValue(VecName, FLinearColor(0.f, 0.f, 0.f, 0.f));
			}
		}
	};

	PushDentsToDMI(BodyDMI);
	PushDentsToDMI(ChassisDMI);

	if (GlassDMI)
	{
		GlassDMI->SetScalarParameterValue(TEXT("GlassDamage"), GlassCrackAmount);
	}

	// Continuous BeamNG mechanical symptoms: dark engine smoke under crumpled hood & dragging rotor sparks!
	const float SpeedCms = GetVelocity().Size();
	if (StructuralIntegrity < 0.68f)
	{
		const float DamageSeverity = 1.f - StructuralIntegrity;
		EngineDamageSmokeAccum += DeltaSeconds * (3.5f + 11.f * DamageSeverity);
		while (EngineDamageSmokeAccum >= 1.f)
		{
			EngineDamageSmokeAccum -= 1.f;
			const FVector HoodWorld = CarXf.TransformPosition(FVector(155.f, FMath::FRandRange(-28.f, 28.f), 64.f));
			const FVector SmokeVel = GetVelocity() * 0.25f + FVector(FMath::FRandRange(-35.f, 35.f), FMath::FRandRange(-35.f, 35.f), FMath::FRandRange(85.f, 155.f));
			const float Darkness = FMath::Lerp(0.45f, 0.10f, DamageSeverity);
			SpawnSmokePuff(HoodWorld, SmokeVel, FMath::FRandRange(1.1f, 1.8f), 0.35f, FMath::FRandRange(1.6f, 2.5f),
				FMath::Clamp(0.22f + DamageSeverity * 0.38f, 0.2f, 0.6f), FLinearColor(Darkness, Darkness, Darkness * 1.05f, 1.f), false);
		}
	}

	if (SpeedCms > 220.f)
	{
		for (int32 w = 0; w < 4; ++w)
		{
			if (bWheelDetached[w] && FMath::FRand() < (DeltaSeconds * 18.f))
			{
				const FVector HubWorld = CarXf.TransformPosition(VVTundraLayout::WheelOffsets[w] + FVector(0.f, 0.f, -24.f));
				SpawnSparkBurst(HubWorld, FVector::UpVector, 2, 0.7f);
			}
		}
	}
}

void AVVTundraPawn::SpawnDetachedPart(UStaticMesh* PartMesh, const FVector& LocalOffset, const FVector& ImpulseDir, float EjectSpeed)
{
	if (!PartMesh || DetachedDebrisBoxes.Num() == 0)
	{
		return;
	}
	const int32 Slot = NextDebrisSlot;
	NextDebrisSlot = (NextDebrisSlot + 1) % DetachedDebrisBoxes.Num();

	UBoxComponent* Box = DetachedDebrisBoxes[Slot];
	UStaticMeshComponent* Vis = DetachedDebrisPool[Slot];
	if (!Box || !Vis)
	{
		return;
	}

	const FTransform CarXf = GetActorTransform();
	const FVector SpawnPos = CarXf.TransformPosition(LocalOffset) + FVector(0.f, 0.f, 18.f);
	Vis->SetStaticMesh(PartMesh);
	Vis->SetVisibility(true);

	Box->SetSimulatePhysics(false);
	Box->SetWorldLocationAndRotation(SpawnPos, GetActorRotation());
	Box->SetWorldScale3D(FVector(1.f));
	Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Box->SetSimulatePhysics(true);
	Box->SetPhysicsLinearVelocity(GetVelocity() * 0.65f + ImpulseDir * EjectSpeed + FVector(0.f, 0.f, FMath::FRandRange(220.f, 480.f)));
	Box->SetPhysicsAngularVelocityInDegrees(FVector(
		FMath::FRandRange(-320.f, 320.f),
		FMath::FRandRange(-320.f, 320.f),
		FMath::FRandRange(-320.f, 320.f)));
}

void AVVTundraPawn::SpawnSparkBurst(const FVector& WorldPos, const FVector& Normal, int32 Count, float SpeedScale)
{
	const FVector BaseVel = GetVelocity() * 0.35f;
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector RandDir = (Normal * 0.6f + FMath::VRand()).GetSafeNormal();
		const FVector SparkVel = BaseVel + RandDir * FMath::FRandRange(280.f, 760.f) * SpeedScale + FVector(0.f, 0.f, 140.f);
		SpawnSmokePuff(
			WorldPos,
			SparkVel,
			FMath::FRandRange(0.18f, 0.38f),
			0.11f,
			0.03f,
			0.95f,
			FLinearColor(1.0f, FMath::FRandRange(0.45f, 0.82f), 0.12f, 1.0f),
			/*bSpark=*/true);
	}
}

void AVVTundraPawn::ApplyBeamNGImpact(const FVector& WorldHitPoint, const FVector& WorldNormal, float ImpulseMag)
{
	const FTransform CarXf = GetActorTransform();
	FVector LocalHit = CarXf.InverseTransformPosition(WorldHitPoint);
	LocalHit.X = FMath::Clamp(LocalHit.X, -235.f, 245.f);
	LocalHit.Y = FMath::Clamp(LocalHit.Y, -112.f, 112.f);
	LocalHit.Z = FMath::Clamp(LocalHit.Z, 8.f, 118.f);

	// Inward soft-body crush direction: blends impact normal with inward pull toward chassis core
	const FVector LocalNormal = CarXf.InverseTransformVectorNoScale(WorldNormal).GetSafeNormal();
	const FVector ToCore = (FVector(0.f, 0.f, 45.f) - LocalHit).GetSafeNormal();
	FVector CrushDir = (LocalNormal * 0.55f + ToCore * 0.45f).GetSafeNormal();
	CrushDir.Z = FMath::Clamp(CrushDir.Z, -0.35f, 0.55f); // Prevent vertices crushing underground

	const float HitStrength = FMath::Clamp((ImpulseMag - 38000.f) / 420000.f, 0.10f, 1.0f);
	const float CrushDepthCm = FMath::Lerp(9.f, 46.f, HitStrength);
	const float DentRadius = FMath::Lerp(85.f, 155.f, HitStrength);

	// Merge into nearby existing dent zone (< 88 cm) or allocate free/weakest slot
	int32 BestSlot = -1;
	for (int32 i = 0; i < 4; ++i)
	{
		if (LocalDents[i].bActive && FVector::Dist(LocalDents[i].LocalPos, LocalHit) < 88.f)
		{
			BestSlot = i;
			break;
		}
	}
	if (BestSlot < 0)
	{
		for (int32 i = 0; i < 4; ++i)
		{
			if (!LocalDents[i].bActive)
			{
				BestSlot = i;
				break;
			}
		}
	}
	if (BestSlot < 0)
	{
		BestSlot = 0;
		for (int32 i = 1; i < 4; ++i)
		{
			if (LocalDents[i].Severity < LocalDents[BestSlot].Severity)
			{
				BestSlot = i;
			}
		}
		LocalDents[BestSlot] = FVVBeamNGDent{};
	}

	FVVBeamNGDent& D = LocalDents[BestSlot];
	if (!D.bActive)
	{
		D.bActive = true;
		D.LocalPos = LocalHit;
		D.LocalCrush = CrushDir * CrushDepthCm;
		D.Radius = DentRadius;
		D.Severity = HitStrength;
	}
	else
	{
		D.LocalPos = FMath::Lerp(D.LocalPos, LocalHit, 0.35f);
		D.LocalCrush += CrushDir * (CrushDepthCm * 0.65f);
		if (D.LocalCrush.Size() > 54.f)
		{
			D.LocalCrush = D.LocalCrush.GetSafeNormal() * 54.f;
		}
		D.Radius = FMath::Clamp(FMath::Max(D.Radius, DentRadius * 1.08f), 85.f, 170.f);
		D.Severity = FMath::Clamp(D.Severity + HitStrength * 0.55f, 0.1f, 1.0f);
	}

	StructuralIntegrity = FMath::Clamp(StructuralIntegrity - HitStrength * 0.24f, 0.05f, 1.0f);

	// Spiderweb windshield cracks on medium/heavy front or roof hits
	if (HitStrength > 0.24f && (LocalHit.X > 40.f || LocalHit.Z > 75.f))
	{
		GlassCrackAmount = FMath::Clamp(GlassCrackAmount + HitStrength * 0.65f, 0.f, 1.0f);
	}

	// Spark shower at impact point
	SpawnSparkBurst(WorldHitPoint, WorldNormal, FMath::Clamp(FMath::RoundToInt(4 + HitStrength * 10.f), 4, 14), 1.0f);

	// Detachable BeamNG Panels & Wheels!
	const FVector EjectDir = (WorldNormal + FVector(0.f, 0.f, 0.45f)).GetSafeNormal();
	if (LocalHit.X > 95.f)
	{
		if (!bFrontBumperDetached && HitStrength > 0.28f)
		{
			bFrontBumperDetached = true;
			SpawnDetachedPart(PartBumperFMesh, FVector(226.f, 0.f, 24.f), EjectDir, 420.f + HitStrength * 450.f);
		}
		if (!bHoodDetached && (HitStrength > 0.44f || StructuralIntegrity < 0.62f))
		{
			bHoodDetached = true;
			SpawnDetachedPart(PartHoodMesh, FVector(142.f, 0.f, 76.f), (GetActorUpVector() + EjectDir).GetSafeNormal(), 480.f + HitStrength * 520.f);
		}
	}
	if (LocalHit.X < -95.f)
	{
		if (!bWingDetached && HitStrength > 0.26f)
		{
			bWingDetached = true;
			SpawnDetachedPart(PartWingMesh, FVector(-195.f, 0.f, 92.f), EjectDir, 460.f + HitStrength * 480.f);
		}
		if (!bRearBumperDetached && HitStrength > 0.42f)
		{
			bRearBumperDetached = true;
			SpawnDetachedPart(PartBumperRMesh, FVector(-212.f, 0.f, 28.f), EjectDir, 390.f + HitStrength * 420.f);
		}
	}
	if (LocalHit.Y < -62.f && !bLeftDoorDetached && HitStrength > 0.38f && FMath::Abs(LocalHit.X) < 115.f)
	{
		bLeftDoorDetached = true;
		SpawnDetachedPart(PartDoorLMesh, FVector(12.f, -98.f, 52.f), -GetActorRightVector(), 430.f + HitStrength * 420.f);
	}
	if (LocalHit.Y > 62.f && !bRightDoorDetached && HitStrength > 0.38f && FMath::Abs(LocalHit.X) < 115.f)
	{
		bRightDoorDetached = true;
		SpawnDetachedPart(PartDoorRMesh, FVector(12.f, 98.f, 52.f), GetActorRightVector(), 430.f + HitStrength * 420.f);
	}

	// Extreme BeamNG corner crash: rip off nearest wheel!
	if (HitStrength > 0.68f && SportWheelMeshAsset)
	{
		for (int32 w = 0; w < 4; ++w)
		{
			if (!bWheelDetached[w] && FVector::Dist2D(LocalHit, VVTundraLayout::WheelOffsets[w]) < 82.f)
			{
				bWheelDetached[w] = true;
				const FVector SideOut = VVTundraLayout::bIsRightWheel[w] ? GetActorRightVector() : -GetActorRightVector();
				SpawnDetachedPart(SportWheelMeshAsset, VVTundraLayout::WheelOffsets[w], (SideOut + FVector(0.f, 0.f, 0.35f)).GetSafeNormal(), 650.f);
				break;
			}
		}
	}
}

void AVVTundraPawn::RepairVehicle()
{
	StructuralIntegrity = 1.0f;
	GlassCrackAmount = 0.f;
	EngineDamageSmokeAccum = 0.f;
	bHoodDetached = false;
	bWingDetached = false;
	bFrontBumperDetached = false;
	bRearBumperDetached = false;
	bLeftDoorDetached = false;
	bRightDoorDetached = false;

	for (int32 i = 0; i < 4; ++i)
	{
		LocalDents[i] = FVVBeamNGDent{};
		bWheelDetached[i] = false;
		if (i < VisualWheels.Num() && VisualWheels[i])
		{
			VisualWheels[i]->SetVisibility(true);
		}
	}

	for (int32 i = 0; i < DetachedDebrisBoxes.Num(); ++i)
	{
		if (DetachedDebrisBoxes[i])
		{
			DetachedDebrisBoxes[i]->SetSimulatePhysics(false);
			DetachedDebrisBoxes[i]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		if (i < DetachedDebrisPool.Num() && DetachedDebrisPool[i])
		{
			DetachedDebrisPool[i]->SetVisibility(false);
		}
	}

	UpdateBeamNGDeformation(0.f);
}

void AVVTundraPawn::SetupVehicleLights()
{
	USkeletalMeshComponent* Root = GetMesh();
	if (!Root)
	{
		return;
	}

	auto MakeHeadlight = [&](const FVector& RelLoc) -> USpotLightComponent*
	{
		USpotLightComponent* Light = NewObject<USpotLightComponent>(this);
		Light->SetupAttachment(Root);
		Light->SetRelativeLocation(RelLoc);
		Light->SetRelativeRotation(FRotator(-1.8f, 0.f, 0.f));
		Light->SetLightColor(FLinearColor(0.94f, 0.97f, 1.0f));
		Light->SetIntensity(380000.f);
		Light->SetAttenuationRadius(36000.f);
		Light->SetInnerConeAngle(18.f);
		Light->SetOuterConeAngle(46.f);
		Light->SetSourceRadius(14.f);
		Light->SetVolumetricScatteringIntensity(2.6f);
		Light->SetCastShadows(false);
		Light->RegisterComponent();
		return Light;
	};

	auto MakePointLight = [&](const FVector& RelLoc, const FLinearColor& Color, float Intensity, float Radius) -> UPointLightComponent*
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(Root);
		Light->SetRelativeLocation(RelLoc);
		Light->SetLightColor(Color);
		Light->SetIntensity(Intensity);
		Light->SetAttenuationRadius(Radius);
		Light->SetSourceRadius(7.f);
		Light->SetCastShadows(false);
		Light->RegisterComponent();
		return Light;
	};

	HeadlightLeft = MakeHeadlight(FVector(222.f, -72.f, 56.f));
	HeadlightRight = MakeHeadlight(FVector(222.f, 72.f, 56.f));

	BrakelightLeft = MakePointLight(FVector(-226.f, -62.f, 68.f), FLinearColor(1.0f, 0.05f, 0.03f), 320.f, 72.f);
	BrakelightRight = MakePointLight(FVector(-226.f, 62.f, 68.f), FLinearColor(1.0f, 0.05f, 0.03f), 320.f, 72.f);

	ReverselightLeft = MakePointLight(FVector(-226.f, -48.f, 58.f), FLinearColor(0.95f, 0.96f, 1.0f), 0.f, 90.f);
	ReverselightRight = MakePointLight(FVector(-226.f, 48.f, 58.f), FLinearColor(0.95f, 0.96f, 1.0f), 0.f, 90.f);

	CabinLight = MakePointLight(FVector(12.f, -20.f, 92.f), FLinearColor(0.76f, 0.85f, 1.0f), 0.f, 95.f);
}

void AVVTundraPawn::UpdateVehicleLights()
{
	const float HeadIntensity = IsOccupied() ? 420000.f : 18000.f;
	if (HeadlightLeft)  { HeadlightLeft->SetIntensity(HeadIntensity); }
	if (HeadlightRight) { HeadlightRight->SetIntensity(HeadIntensity); }

	// Clean tail light glow without overflowing red spill inside rear wheel wells
	const float TailIntensity = !IsOccupied() ? 180.f : (bIsBrakingNow ? 2600.f : 420.f);
	if (BrakelightLeft)  { BrakelightLeft->SetIntensity(TailIntensity); }
	if (BrakelightRight) { BrakelightRight->SetIntensity(TailIntensity); }

	const float RevIntensity = (IsOccupied() && bIsReversingNow) ? 3600.f : 0.f;
	if (ReverselightLeft)  { ReverselightLeft->SetIntensity(RevIntensity); }
	if (ReverselightRight) { ReverselightRight->SetIntensity(RevIntensity); }

	if (CabinLight)
	{
		const bool bInteriorLit = IsOccupied() && (CameraMode == EVVCameraMode::Interior);
		CabinLight->SetIntensity(bInteriorLit ? 95.f : 0.f);
	}
}

void AVVTundraPawn::InitAudioComponents()
{
	USkeletalMeshComponent* Root = GetMesh();
	if (!Root)
	{
		return;
	}

	auto MakeLoopAudio = [&](const TCHAR* AssetPath) -> UAudioComponent*
	{
		USoundBase* Sound = LoadObject<USoundBase>(nullptr, AssetPath);
		if (!Sound)
		{
			return nullptr;
		}
		UAudioComponent* Comp = NewObject<UAudioComponent>(this);
		Comp->SetupAttachment(Root);
		Comp->SetSound(Sound);
		Comp->bAutoActivate = false;
		Comp->bAllowSpatialization = true;
		Comp->RegisterComponent();
		return Comp;
	};

	EngineIdleAudio = MakeLoopAudio(TEXT("/Game/VV/Audio/sfx_sportscar_idle.sfx_sportscar_idle"));
	EngineMidAudio = MakeLoopAudio(TEXT("/Game/VV/Audio/sfx_sportscar_mid.sfx_sportscar_mid"));
	EngineHighAudio = MakeLoopAudio(TEXT("/Game/VV/Audio/sfx_sportscar_high.sfx_sportscar_high"));
	SuperchargerAudio = MakeLoopAudio(TEXT("/Game/VV/Audio/sfx_supercharger_loop.sfx_supercharger_loop"));
	TireRollAudio = MakeLoopAudio(TEXT("/Game/VV/Audio/sfx_tire_roll.sfx_tire_roll"));
	TireSquealAudio = MakeLoopAudio(TEXT("/Game/VV/Audio/sfx_tire_squeal.sfx_tire_squeal"));
	BrakeScreechAudio = MakeLoopAudio(TEXT("/Game/VV/Audio/sfx_brake_screech.sfx_brake_screech"));
	WindAudio = MakeLoopAudio(TEXT("/Game/VV/Audio/sfx_wind_loop.sfx_wind_loop"));
	OffroadAudio = MakeLoopAudio(TEXT("/Game/VV/Audio/sfx_offroad_loop.sfx_offroad_loop"));
	BushRustleAudio = MakeLoopAudio(TEXT("/Game/VV/Audio/sfx_bush_rustle.sfx_bush_rustle"));

	EngineStartSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_engine_start.sfx_engine_start"));
	TurboBlowoffSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_turbo_blowoff.sfx_turbo_blowoff"));
	TreeCrashSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_tree_crash.sfx_tree_crash"));
	BrakeBiteSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_brake_bite.sfx_brake_bite"));
	HornSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_horn.sfx_horn"));
	DoorOpenSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_door_open.sfx_door_open"));
	DoorCloseSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_door_close.sfx_door_close"));
	SuspBumpFrontSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_susp_bump_front.sfx_susp_bump_front"));
	SuspBumpRearSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_susp_bump_rear.sfx_susp_bump_rear"));
	CrashSound1 = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_crash_1.sfx_crash_1"));
	CrashSound2 = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_crash_2.sfx_crash_2"));
	ScrapeSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_scrape.sfx_scrape"));
}

void AVVTundraPawn::InitAudioMotorSim()
{
	if (!AudioMotorModel)
	{
		return;
	}
	AudioMotorModel->RemoveAllMotorSimComponents();
	if (VelocitySyncSim)
	{
		VelocitySyncSim->SpeedThreshold = 240.f;
		VelocitySyncSim->NoThrottleTime = 0.12f;
		AudioMotorModel->AddMotorSimComponent(VelocitySyncSim, 0);
	}
	if (MotorPhysicsSim)
	{
		MotorPhysicsSim->Weight = 1620.f;
		MotorPhysicsSim->EngineTorque = 3600.f;
		MotorPhysicsSim->BrakingHorsePower = 7200.f;
		MotorPhysicsSim->GearRatios = {3.65f, 2.25f, 1.56f, 1.15f, 0.87f, 0.67f};
		MotorPhysicsSim->UpShiftMaxRpm = 0.96f;
		MotorPhysicsSim->DownShiftStartRpm = 0.48f;
		MotorPhysicsSim->EngineGearRatio = 64.f;
		MotorPhysicsSim->WindResistancePerVelocity = 0.012f;
		MotorPhysicsSim->OnGearChangedEvent.AddUniqueDynamic(this, &AVVTundraPawn::OnSimGearChanged);
		AudioMotorModel->AddMotorSimComponent(MotorPhysicsSim, 1);
	}
	if (ThrottleStateSim)
	{
		ThrottleStateSim->BlowoffMinThrottleTime = 0.65f;
		ThrottleStateSim->OnEngineBlowoff.AddUniqueDynamic(this, &AVVTundraPawn::OnSimBlowoff);
		AudioMotorModel->AddMotorSimComponent(ThrottleStateSim, 2);
	}
	if (RevLimiterSim)
	{
		RevLimiterSim->LimitTime = 0.12f;
		RevLimiterSim->SideSpeedThreshold = 580.f;
		RevLimiterSim->LimiterMaxRpm = 0.97f;
		AudioMotorModel->AddMotorSimComponent(RevLimiterSim, 3);
	}
	AudioMotorModel->Reset();
}

void AVVTundraPawn::OnSimGearChanged(int32 NewGear)
{
	// Deliberately silent on upshifts: eliminate sharp explosion-like pops during hard acceleration.
	(void)NewGear;
}

void AVVTundraPawn::OnSimBlowoff(float Strength)
{
	// Gentle quiet pneumatic flutter ONLY on hard off-throttle turbo vent > 18 m/s (never while accelerating!)
	if (IsOccupied() && TurboBlowoffSound && Strength > 0.72f && CurrentThrottle < 0.05f && GetVelocity().Size() > 1800.f)
	{
		UGameplayStatics::PlaySoundAtLocation(
			this, TurboBlowoffSound, GetActorLocation() + GetActorForwardVector() * 120.f,
			FMath::Clamp(Strength * 0.14f, 0.06f, 0.16f), FMath::FRandRange(0.95f, 1.05f));
	}
}

void AVVTundraPawn::UpdateVehicleAudio(float DeltaSeconds)
{
	UChaosWheeledVehicleMovementComponent* Movement =
		Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement());
	if (!Movement)
	{
		return;
	}

	const bool bRunning = IsOccupied();
	auto EnsurePlaying = [&](UAudioComponent* Comp, float Vol, float Pitch)
	{
		if (!Comp)
		{
			return;
		}
		if (Vol > 0.01f)
		{
			if (!Comp->IsPlaying())
			{
				Comp->Play();
			}
			Comp->SetVolumeMultiplier(Vol);
			Comp->SetPitchMultiplier(Pitch);
		}
		else if (Comp->IsPlaying())
		{
			Comp->Stop();
		}
	};

	if (!bRunning)
	{
		EnsurePlaying(EngineIdleAudio, 0.f, 1.f);
		EnsurePlaying(EngineMidAudio, 0.f, 1.f);
		EnsurePlaying(EngineHighAudio, 0.f, 1.f);
		EnsurePlaying(SuperchargerAudio, 0.f, 1.f);
		EnsurePlaying(TireRollAudio, 0.f, 1.f);
		EnsurePlaying(TireSquealAudio, 0.f, 1.f);
		EnsurePlaying(BrakeScreechAudio, 0.f, 1.f);
		EnsurePlaying(WindAudio, 0.f, 1.f);
		EnsurePlaying(OffroadAudio, 0.f, 1.f);
		EnsurePlaying(BushRustleAudio, 0.f, 1.f);
		bWasBrakingPrev = false;
		return;
	}

	const FVector Vel = GetVelocity();
	const float SpeedCms = Vel.Size();
	const float SpeedMs = SpeedCms / 100.f;
	const float ForwardCms = FVector::DotProduct(Vel, GetActorForwardVector());
	const float LateralMs = FMath::Abs(FVector::DotProduct(Vel, GetActorRightVector())) / 100.f;

	int32 GroundedWheels = 0;
	for (int32 w = 0; w < Movement->GetNumWheels(); ++w)
	{
		if (Movement->GetWheelState(w).bInContact)
		{
			++GroundedWheels;
		}
	}

	float SimNormRpm = 0.f;
	if (AudioMotorModel)
	{
		FAudioMotorSimInputContext SimIn;
		SimIn.DeltaTime = DeltaSeconds;
		SimIn.Speed = SpeedCms;
		SimIn.ForwardSpeed = ForwardCms;
		SimIn.SideSpeed = LateralMs * 100.f;
		SimIn.UpSpeed = Vel.Z;
		SimIn.Throttle = FMath::Clamp(CurrentThrottle, 0.f, 1.f);
		SimIn.Brake = bIsBrakingNow ? 1.f : 0.f;
		SimIn.bDriving = bRunning;
		SimIn.bGrounded = (GroundedWheels >= 2);
		SimIn.bCanShift = true;
		AudioMotorModel->Update(SimIn);
		SimNormRpm = FMath::Clamp(AudioMotorModel->GetRpm(), 0.f, 1.f);
	}

	const float ChaosRpm = FMath::Clamp(Movement->GetEngineRotationSpeed(), 950.f, 7500.f);
	const float ChaosNormRpm = FMath::Clamp((ChaosRpm - 950.f) / (7400.f - 950.f), 0.f, 1.f);
	const float NormRpm = FMath::Clamp(FMath::Lerp(ChaosNormRpm, SimNormRpm, 0.45f), 0.f, 1.f);

	const float LoadBoost = 0.85f + 0.32f * FMath::Abs(CurrentThrottle);
	const float IdleVol = FMath::Clamp(1.f - NormRpm * 1.9f, 0.f, 1.f) * 0.50f;
	const float MidVol = FMath::Clamp(1.f - FMath::Abs(NormRpm - 0.44f) * 2.0f, 0.f, 1.f) * 0.72f * LoadBoost;
	const float HighVol = FMath::Clamp((NormRpm - 0.40f) * 1.80f, 0.f, 1.f) * 0.85f * LoadBoost;
	const float BlowerVol = FMath::Clamp(NormRpm * 0.40f * (0.20f + 0.80f * FMath::Abs(CurrentThrottle)), 0.f, 0.34f);

	EnsurePlaying(EngineIdleAudio, IdleVol, 0.86f + NormRpm * 0.46f);
	EnsurePlaying(EngineMidAudio, MidVol, 0.80f + NormRpm * 0.62f);
	EnsurePlaying(EngineHighAudio, HighVol, 0.82f + NormRpm * 0.65f);
	EnsurePlaying(SuperchargerAudio, BlowerVol, 0.68f + NormRpm * 1.15f);

	const float DriftFactor = SpeedMs > 3.0f ? FMath::Clamp((LateralMs - 2.2f) / 5.2f, 0.f, 1.f) : 0.f;

	const float AccelLoad = FMath::Clamp(FMath::Abs(CurrentThrottle), 0.f, 1.f);
	const float RollAlpha = FMath::Clamp((SpeedMs - 1.5f) / 28.f, 0.f, 1.f);
	const float RollVol = RollAlpha * (0.35f + 0.48f * AccelLoad);
	const float RollPitch = 0.78f + FMath::Clamp(SpeedMs / 52.f, 0.f, 0.76f) + 0.10f * AccelLoad;
	EnsurePlaying(TireRollAudio, RollVol, RollPitch);

	const APlayerController* PC = Cast<APlayerController>(Controller);
	const bool bHandbrakeHeld = PC && (PC->IsInputKeyDown(EKeys::SpaceBar) || PC->IsInputKeyDown(EKeys::LeftShift));
	const float BurnoutFactor = bBurnoutActive ? 1.0f : 0.f;

	const float BrakeActiveStrength = ((bIsBrakingNow && !bIsReversingNow) || bHandbrakeHeld) && SpeedMs > 2.2f
		? FMath::Clamp((SpeedMs - 2.2f) / 11.f, 0.25f, 1.f)
		: 0.f;

	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	const bool bBrakeNow = (bIsBrakingNow && !bIsReversingNow) || bHandbrakeHeld;
	if (bBrakeNow && !bWasBrakingPrev && SpeedMs > 6.5f && (Now - LastBrakeBiteTime) > 0.55f && BrakeBiteSound)
	{
		LastBrakeBiteTime = Now;
		UGameplayStatics::PlaySoundAtLocation(
			this, BrakeBiteSound, GetActorLocation(),
			FMath::Clamp(SpeedMs / 26.f, 0.20f, 0.45f), FMath::FRandRange(0.94f, 1.04f));
	}
	bWasBrakingPrev = bBrakeNow;

	EnsurePlaying(TireSquealAudio, FMath::Max(DriftFactor * 0.88f, BurnoutFactor * 0.96f), 0.90f + FMath::Max(DriftFactor, BurnoutFactor) * 0.22f);
	EnsurePlaying(BrakeScreechAudio, BrakeActiveStrength * 0.55f, 0.88f + BrakeActiveStrength * 0.16f);

	const float WindFactor = FMath::Clamp((SpeedMs - 16.f) / 36.f, 0.f, 1.f);
	EnsurePlaying(WindAudio, WindFactor * 0.36f, 0.85f + WindFactor * 0.35f);

	const VVFloridaGeo::FRoadQuery RoadQ = VVWorldSurface::Road(GetWorld(), GetActorLocation().X, GetActorLocation().Y, 1400., GetActorLocation().Z);
	const bool bOffRoad = !RoadQ.bValid || RoadQ.Dist > (RoadQ.HalfWidth + 60.f) || !RoadQ.bIsPaved;
	const float OffroadVol = (bOffRoad && SpeedMs > 2.5f) ? FMath::Clamp(SpeedMs / 20.f, 0.22f, 0.65f) : 0.f;
	EnsurePlaying(OffroadAudio, OffroadVol, 0.85f + FMath::Clamp(SpeedMs / 35.f, 0.f, 0.45f));

	const bool bInGrassOrBrush = bOffRoad && SpeedMs > 2.2f;
	const float BrushVol = bInGrassOrBrush ? FMath::Clamp(SpeedMs / 18.f, 0.22f, 0.65f) : 0.f;
	EnsurePlaying(BushRustleAudio, BrushVol, 0.88f + FMath::Clamp(SpeedMs / 32.f, 0.f, 0.32f));

	if (Movement->Wheels.Num() >= 4 && (Now - LastBumpSoundTime) > 0.65f && DeltaSeconds > 0.001f)
	{
		float MaxDelta = 0.f;
		bool bFrontBump = true;
		for (int32 i = 0; i < 4; ++i)
		{
			const float Cur = Movement->GetSuspensionOffset(i);
			const float Delta = FMath::Abs(Cur - PrevSuspOffsets[i]);
			PrevSuspOffsets[i] = Cur;
			if (Delta > MaxDelta)
			{
				MaxDelta = Delta;
				bFrontBump = (i < 2);
			}
		}
		if (bOffRoad && MaxDelta > 8.2f && SpeedMs > 7.5f)
		{
			LastBumpSoundTime = Now;
			USoundBase* BumpSound = bFrontBump ? SuspBumpFrontSound.Get() : SuspBumpRearSound.Get();
			if (BumpSound)
			{
				UGameplayStatics::PlaySoundAtLocation(
					this, BumpSound, GetActorLocation(),
					FMath::Clamp((MaxDelta - 7.f) / 10.f, 0.12f, 0.28f),
					FMath::FRandRange(0.92f, 1.06f));
			}
		}
	}
}

void AVVTundraPawn::SetupTireSmokeVFX()
{
	VfxPlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	VfxSmokeMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/VFX/M_VV_VfxSmoke.M_VV_VfxSmoke"));
	VfxSparkMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/VFX/M_VV_VfxSpark.M_VV_VfxSpark"));

	if (!VfxPlaneMesh || !VfxSmokeMat || !RootComponent)
	{
		return;
	}

	for (FVVSmokeParticle& P : SmokePool)
	{
		if (P.Comp)
		{
			P.Comp->DestroyComponent();
		}
	}
	SmokePool.SetNum(48);
	NextSmokeSlot = 0;

	for (FVVSmokeParticle& P : SmokePool)
	{
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this);
		Comp->SetupAttachment(RootComponent);
		Comp->SetUsingAbsoluteLocation(true);
		Comp->SetUsingAbsoluteRotation(true);
		Comp->SetUsingAbsoluteScale(true);
		Comp->SetStaticMesh(VfxPlaneMesh);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetGenerateOverlapEvents(false);
		Comp->SetCastShadow(false);
		Comp->SetVisibility(false);
		Comp->RegisterComponent();
		P.Comp = Comp;
		P.DynMat = UMaterialInstanceDynamic::Create(VfxSmokeMat, this);
		if (P.DynMat)
		{
			Comp->SetMaterial(0, P.DynMat);
		}
		P.bActive = false;
	}
}

void AVVTundraPawn::SpawnSmokePuff(const FVector& WorldPos, const FVector& Velocity,
	float Lifetime, float StartScale, float EndScale, float BaseOpacity, const FLinearColor& Tint, bool bSpark)
{
	if (SmokePool.Num() == 0)
	{
		return;
	}
	FVVSmokeParticle* Slot = &SmokePool[NextSmokeSlot];
	NextSmokeSlot = (NextSmokeSlot + 1) % SmokePool.Num();
	if (!Slot->Comp)
	{
		return;
	}

	Slot->bActive = true;
	Slot->Age = 0.f;
	Slot->Lifetime = FMath::Max(0.12f, Lifetime);
	Slot->WorldPos = WorldPos;
	Slot->Velocity = Velocity;
	Slot->Drag = bSpark ? 0.55f : 1.35f;
	Slot->StartScale = StartScale;
	Slot->EndScale = EndScale;
	Slot->BaseOpacity = BaseOpacity;
	Slot->Seed = FMath::FRandRange(0.f, 12.f);
	Slot->Tint = Tint;
	Slot->bIsSpark = bSpark;

	if (bSpark && VfxSparkMat)
	{
		Slot->Comp->SetMaterial(0, VfxSparkMat);
	}
	else if (Slot->DynMat)
	{
		Slot->Comp->SetMaterial(0, Slot->DynMat);
	}

	Slot->Comp->SetWorldLocation(WorldPos);
	Slot->Comp->SetWorldScale3D(FVector(StartScale));
	Slot->Comp->SetVisibility(true);
}

void AVVTundraPawn::UpdateTireSmokeVFX(float DeltaSeconds)
{
	UpdateNevadaSand(DeltaSeconds);
	UChaosWheeledVehicleMovementComponent* Movement =
		Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement());
	const UWorld* World = GetWorld();

	FVector CamPos = GetActorLocation() - GetActorForwardVector() * 500.f + FVector(0.f, 0.f, 180.f);
	if (World)
	{
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			if (PC->PlayerCameraManager)
			{
				CamPos = PC->PlayerCameraManager->GetCameraLocation();
			}
		}
	}

	for (FVVSmokeParticle& P : SmokePool)
	{
		if (!P.bActive || !P.Comp)
		{
			continue;
		}
		P.Age += DeltaSeconds;
		const float Alpha = P.Age / P.Lifetime;
		if (Alpha >= 1.f)
		{
			P.bActive = false;
			P.Comp->SetVisibility(false);
			continue;
		}

		P.Velocity *= FMath::Exp(-P.Drag * DeltaSeconds);
		P.Velocity.Z += (P.bIsSpark ? -980.f : 45.f) * DeltaSeconds;
		P.WorldPos += P.Velocity * DeltaSeconds;

		const float Scale = FMath::Lerp(P.StartScale, P.EndScale, FMath::Sqrt(Alpha));
		const FVector ToCam = (CamPos - P.WorldPos).GetSafeNormal();
		const FRotator FacingRot = ToCam.IsNearlyZero()
			? FRotator::ZeroRotator
			: FRotationMatrix::MakeFromZX(ToCam, FVector::UpVector).Rotator();

		P.Comp->SetWorldLocationAndRotation(P.WorldPos, FacingRot);
		P.Comp->SetWorldScale3D(FVector(Scale));

		if (!P.bIsSpark && P.DynMat)
		{
			const float FadeIn = FMath::Clamp(Alpha * 4.5f, 0.f, 1.f);
			const float FadeOut = 1.f - FMath::Pow(Alpha, 1.4f);
			P.DynMat->SetScalarParameterValue(TEXT("FrameIndex"), P.Seed + Alpha * 2.5f);
			P.DynMat->SetScalarParameterValue(TEXT("Opacity"), P.BaseOpacity * FadeIn * FadeOut);
			P.DynMat->SetVectorParameterValue(TEXT("SmokeTint"), P.Tint);
		}
	}

	if (!IsOccupied() || !Movement)
	{
		return;
	}

	const FTransform ActorXform = GetActorTransform();
	const FVector Vel = GetVelocity();
	const float SpeedMs = Vel.Size() / 100.f;
	const float LateralMs = FMath::Abs(FVector::DotProduct(Vel, GetActorRightVector())) / 100.f;

	const APlayerController* PC = Cast<APlayerController>(Controller);
	const bool bHandbrakeHeld = PC && (PC->IsInputKeyDown(EKeys::SpaceBar) || PC->IsInputKeyDown(EKeys::LeftShift));
	const float DriftAlpha = SpeedMs > 3.5f ? FMath::Clamp((LateralMs - 2.2f) / 4.8f, 0.f, 1.f) : 0.f;
	const float BurnoutAlpha = bBurnoutActive ? 1.f : 0.f;
	const float SmokeStrength = FMath::Max(DriftAlpha, BurnoutAlpha);

	const VVFloridaGeo::FRoadQuery RoadQ = VVWorldSurface::Road(GetWorld(), GetActorLocation().X, GetActorLocation().Y, 1400., GetActorLocation().Z);
	const bool bOnPavedAsphalt = RoadQ.bValid && RoadQ.bIsPaved && RoadQ.Dist <= (RoadQ.HalfWidth + 45.f);

	// Stamp dark rubber asphalt skidmarks on braking lockups, drifting, or line-lock burnouts!
	if (SkidMarkPool.Num() > 0 && bOnPavedAsphalt)
	{
		const bool bHardBrakeSkid = (bIsBrakingNow && !bIsReversingNow && SpeedMs > 6.5f) || (bHandbrakeHeld && SpeedMs > 3.5f);
		for (int32 w = 0; w < 4 && w < Movement->GetNumWheels(); ++w)
		{
			if (bWheelDetached[w]) continue;
			const FWheelStatus& WS = Movement->GetWheelState(w);
			const bool bWheelSkid = (bBurnoutActive && w >= 2)
				|| (bHardBrakeSkid && (w >= 2 || bIsBrakingNow))
				|| (WS.bInContact && (WS.bIsSkidding || WS.SlipMagnitude > 160.f));

			if (!bWheelSkid || !WS.bInContact)
			{
				bSkidWheelPrimed[w] = false;
				continue;
			}

			const float SuspZ = (w < Movement->Wheels.Num()) ? Movement->GetSuspensionOffset(w) : 0.f;
			const FVector PatchW = ActorXform.TransformPosition(VVTundraLayout::WheelOffsets[w] + FVector(0.f, 0.f, -35.f + SuspZ));
			const float GroundZ = VVWorldSurface::Ground(GetWorld(), PatchW.X, PatchW.Y, PatchW.Z);
			const FVector TrackPos(PatchW.X, PatchW.Y, GroundZ + 0.8f);

			if (!bSkidWheelPrimed[w] || FVector::Dist2D(TrackPos, LastSkidWheelPos[w]) >= 34.f || bBurnoutActive)
			{
				if (bSkidWheelPrimed[w] && FVector::Dist2D(TrackPos, LastSkidWheelPos[w]) < 16.f && !bBurnoutActive)
				{
					continue;
				}
				const FVector DirVec = bSkidWheelPrimed[w] && FVector::Dist2D(TrackPos, LastSkidWheelPos[w]) > 2.f
					? (TrackPos - LastSkidWheelPos[w]).GetSafeNormal2D()
					: GetActorForwardVector().GetSafeNormal2D();
				const float SegLen = bSkidWheelPrimed[w]
					? FMath::Clamp(FVector::Dist2D(TrackPos, LastSkidWheelPos[w]) * 0.72f, 26.f, 68.f)
					: 32.f;

				UDecalComponent* Decal = SkidMarkPool[NextSkidSlot];
				NextSkidSlot = (NextSkidSlot + 1) % SkidMarkPool.Num();
				if (Decal)
				{
					// Project downwards (-Z); Decal Local X = Depth, Y = Tire Width, Z = Track Length
					const FRotator DecalRot = FRotationMatrix::MakeFromXZ(FVector::DownVector, DirVec).Rotator();
					Decal->SetWorldLocationAndRotation(bSkidWheelPrimed[w] ? ((TrackPos + LastSkidWheelPos[w]) * 0.5f) : TrackPos, DecalRot);
					Decal->DecalSize = FVector(22.f, 16.f, SegLen);
					Decal->SetVisibility(true);
				}
				LastSkidWheelPos[w] = TrackPos;
				bSkidWheelPrimed[w] = true;
			}
		}
	}

	if (SmokeStrength <= 0.15f)
	{
		return;
	}

	const bool bOffRoad = !bOnPavedAsphalt;
	const FLinearColor SmokeTint = bOffRoad
		? FLinearColor(0.32f, 0.29f, 0.24f, 1.0f)
		: FLinearColor(0.84f, 0.87f, 0.92f, 1.0f);

	VfxSmokeAccum += SmokeStrength * 22.f * DeltaSeconds;
	while (VfxSmokeAccum >= 1.f)
	{
		VfxSmokeAccum -= 1.f;
		const int32 WheelIdx = FMath::RandRange(2, 3);
		if (bWheelDetached[WheelIdx])
		{
			continue;
		}
		const float SuspZ = (Movement->Wheels.Num() >= 4) ? Movement->GetSuspensionOffset(WheelIdx) : 0.f;
		const FVector PatchWorld = ActorXform.TransformPosition(
			VVTundraLayout::WheelOffsets[WheelIdx] + FVector(-14.f, 0.f, -36.f + SuspZ));
		const FVector PuffVel = Vel * 0.18f - GetActorForwardVector() * FMath::FRandRange(60.f, 140.f) +
			FVector(FMath::FRandRange(-55.f, 55.f), FMath::FRandRange(-55.f, 55.f), FMath::FRandRange(55.f, 110.f));
		SpawnSmokePuff(
			PatchWorld, PuffVel, FMath::FRandRange(0.9f, 1.35f),
			0.48f, FMath::FRandRange(1.8f, 2.4f),
			FMath::Clamp(0.28f + SmokeStrength * 0.32f, 0.22f, 0.62f), SmokeTint, false);
	}
}

void AVVTundraPawn::OnChassisHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	const float ImpulseMag = NormalImpulse.Size();

	// Ignore gentle bottoming on flat horizontal asphalt normals unless impact is huge
	const bool bNearlyFlatGround = IsOrdinaryRoadContact(OtherActor, Hit, ImpulseMag);
	if (bNearlyFlatGround || ImpulseMag <= 42000.f || (Now - LastCrashSoundTime) < 0.14f)
	{
		return;
	}

	LastCrashSoundTime = Now;

	// Apply BeamNG soft-body crumple, glass spiderweb cracks, spark shower & detachable debris!
	ApplyBeamNGImpact(Hit.ImpactPoint, Hit.ImpactNormal, ImpulseMag);

	const bool bTreeOrForestHit = OtherActor && OtherActor->IsA<AVVEndlessRoad>() && FMath::Abs(Hit.ImpactNormal.Z) < 0.55f;
	USoundBase* Sound = bTreeOrForestHit && TreeCrashSound
		? TreeCrashSound.Get()
		: ((ImpulseMag > 280000.f && ScrapeSound)
			? ScrapeSound.Get()
			: ((FMath::RandBool() && CrashSound2) ? CrashSound2.Get() : CrashSound1.Get()));
	if (Sound)
	{
		const float Vol = FMath::Clamp(ImpulseMag / 380000.f, 0.38f, 1.0f);
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Hit.ImpactPoint, Vol, FMath::FRandRange(0.90f, 1.08f));
	}
}

void AVVTundraPawn::ApplyTuning()
{
	UChaosWheeledVehicleMovementComponent* Movement = Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement());
	if (!Movement)
	{
		return;
	}

	Movement->TransmissionSetup.bUseAutomaticGears = true;
	Movement->TransmissionSetup.bUseAutoReverse = true;
	Movement->TransmissionSetup.FinalRatio = 3.25f;
	Movement->TransmissionSetup.ForwardGearRatios.Reset();
	for (const float Ratio : {3.45f, 2.24f, 1.56f, 1.15f, 0.88f, 0.68f})
	{
		Movement->TransmissionSetup.ForwardGearRatios.Add(Ratio);
	}
	Movement->TransmissionSetup.ReverseGearRatios.Reset();
	Movement->TransmissionSetup.ReverseGearRatios.Add(3.35f);
	Movement->TransmissionSetup.ChangeUpRPM = 7400.f;
	Movement->TransmissionSetup.ChangeDownRPM = 3000.f;
	Movement->TransmissionSetup.GearChangeTime = 0.12f;

	// Planted 38/62 AWD split: pulls nose straight out of high-speed corners without snap spinout!
	Movement->DifferentialSetup.DifferentialType = EVehicleDifferential::AllWheelDrive;
	Movement->DifferentialSetup.FrontRearSplit = 0.62f;

	Movement->SteeringSetup.SteeringType = ESteeringType::Ackermann;
	Movement->SteeringSetup.AngleRatio = 0.82f;
	FRichCurve* SteerCurve = Movement->SteeringSetup.SteeringCurve.GetRichCurve();
	SteerCurve->Reset();
	// Speed-sensitive supercar steering curve (km/h -> steer multiplier): rock-steady up to 300 km/h!
	SteerCurve->AddKey(0.f,   1.00f);
	SteerCurve->AddKey(35.f,  0.78f);
	SteerCurve->AddKey(75.f,  0.48f);
	SteerCurve->AddKey(120.f, 0.28f);
	SteerCurve->AddKey(170.f, 0.17f);
	SteerCurve->AddKey(230.f, 0.11f);
	SteerCurve->AddKey(310.f, 0.085f);

	Movement->Mass = 1620.f;
	Movement->InertiaTensorScale = FVector(1.25f, 1.25f, 1.35f);

	// Low, slightly forward-biased CoM eliminates high-speed pendulum oversteer
	Movement->bEnableCenterOfMassOverride = true;
	Movement->CenterOfMassOverride = FVector(18.f, 0.f, -26.f);

	Movement->ChassisWidth = 198.f;
	Movement->ChassisHeight = 126.f;
	Movement->DragCoefficient = 0.11f;
	Movement->DownforceCoefficient = 1.05f;

	Movement->EngineSetup.MaxTorque = 1380.f;
	Movement->EngineSetup.MaxRPM = 8000.f;
	Movement->EngineSetup.EngineIdleRPM = 1050.f;
	Movement->EngineSetup.EngineBrakeEffect = 0.08f;
	Movement->EngineSetup.EngineRevUpMOI = 0.56f;
	Movement->EngineSetup.EngineRevDownRate = 2.0f;
	FRichCurve* Torque = Movement->EngineSetup.TorqueCurve.GetRichCurve();
	Torque->Reset();
	Torque->AddKey(0.f,    0.84f);
	Torque->AddKey(1200.f, 0.89f);
	Torque->AddKey(3200.f, 0.96f);
	Torque->AddKey(5500.f, 1.00f);
	Torque->AddKey(7000.f, 0.97f);
	Torque->AddKey(7700.f, 0.91f);
	Torque->AddKey(8000.f, 0.65f);

	Movement->bReverseAsBrake = true;
	Movement->bThrottleAsBrake = true;
}

void AVVTundraPawn::CycleCameraMode()
{
	const uint8 Next = (static_cast<uint8>(CameraMode) + 1) % 3;
	SetCameraMode(static_cast<EVVCameraMode>(Next));
}

void AVVTundraPawn::SetCameraMode(EVVCameraMode NewMode)
{
	CameraMode = NewMode;
	InteriorYawOffset = 0.f;
	InteriorPitchOffset = (CameraMode == EVVCameraMode::Interior) ? -3.2f : -2.8f;
	OrbitYaw = GetActorRotation().Yaw;
	OrbitPitch = -13.5f;
	LastManualCameraTime = -10.f;
	ApplyCameraModeLayout();
	UpdateVehicleLights();
}

FString AVVTundraPawn::GetCameraModeLabel() const
{
	switch (CameraMode)
	{
	case EVVCameraMode::Hood:
		return TEXT("Капот");
	case EVVCameraMode::Interior:
		return TEXT("Салон");
	case EVVCameraMode::Chase:
	default:
		return TEXT("Сзади");
	}
}

void AVVTundraPawn::ApplyCameraModeLayout()
{
	if (!CameraBoom || !FollowCamera)
	{
		return;
	}

	if (CameraMode == EVVCameraMode::Chase)
	{
		CameraBoom->bUsePawnControlRotation = true;
		CameraBoom->bInheritPitch = false;
		CameraBoom->bInheritYaw = true;
		CameraBoom->bInheritRoll = false;
		CameraBoom->SetAbsolute(false, true, false);
		CameraBoom->SetRelativeLocation(FVector(5.f, 0.f, 95.f));
		CameraBoom->SetRelativeRotation(FRotator::ZeroRotator);
		CameraBoom->TargetArmLength = DesiredArmLength;
		CameraBoom->bEnableCameraLag = true;
		CameraBoom->bDoCollisionTest = true;
		CameraBoom->ProbeChannel = ECC_Camera;
		FollowCamera->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	else if (CameraMode == EVVCameraMode::Hood)
	{
		// Rock-solid hood camera cleanly above hood panel looking down the highway!
		CameraBoom->bUsePawnControlRotation = false;
		CameraBoom->bInheritPitch = true;
		CameraBoom->bInheritYaw = true;
		CameraBoom->bInheritRoll = true;
		CameraBoom->SetAbsolute(false, false, false);
		CameraBoom->SetRelativeLocation(FVector(74.f, 0.f, 114.f));
		CameraBoom->SetRelativeRotation(FRotator(InteriorPitchOffset, InteriorYawOffset, 0.f));
		CameraBoom->TargetArmLength = 0.f;
		CameraBoom->SocketOffset = FVector::ZeroVector;
		CameraBoom->bEnableCameraLag = false;
		CameraBoom->bDoCollisionTest = false;
		FollowCamera->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	}
	else // EVVCameraMode::Interior
	{
		// Unobstructed driver eye inside cockpit behind wheel & digital dash, looking clearly through SM_VV_SportsWindshield!
		CameraBoom->bUsePawnControlRotation = false;
		CameraBoom->bInheritPitch = true;
		CameraBoom->bInheritYaw = true;
		CameraBoom->bInheritRoll = true;
		CameraBoom->SetAbsolute(false, false, false);
		CameraBoom->SetRelativeLocation(FVector(-10.f, -35.f, 96.5f));
		CameraBoom->SetRelativeRotation(FRotator(InteriorPitchOffset, InteriorYawOffset, 0.f));
		CameraBoom->TargetArmLength = 0.f;
		CameraBoom->SocketOffset = FVector::ZeroVector;
		CameraBoom->bEnableCameraLag = false;
		CameraBoom->bDoCollisionTest = false;
		FollowCamera->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
	}
}

void AVVTundraPawn::UpdateCameraOrbit(APlayerController* PlayerController, float DeltaSeconds)
{
	if (!PlayerController || !CameraBoom)
	{
		return;
	}

	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;

	float MouseX = 0.f;
	float MouseY = 0.f;
	PlayerController->GetInputMouseDelta(MouseX, MouseY);
	const bool bRmbHeld = PlayerController->IsInputKeyDown(EKeys::RightMouseButton);
	const bool bMouseMoved = FMath::Abs(MouseX) > 0.001f || FMath::Abs(MouseY) > 0.001f;

	if (CameraMode == EVVCameraMode::Chase)
	{
		if (PlayerController->WasInputKeyJustPressed(EKeys::MouseScrollUp))
		{
			DesiredArmLength = FMath::Clamp(DesiredArmLength - 55.f, 490.f, 950.f);
		}
		else if (PlayerController->WasInputKeyJustPressed(EKeys::MouseScrollDown))
		{
			DesiredArmLength = FMath::Clamp(DesiredArmLength + 55.f, 490.f, 950.f);
		}
		CameraBoom->TargetArmLength = FMath::FInterpTo(CameraBoom->TargetArmLength, DesiredArmLength, DeltaSeconds, 12.f);

		if (bMouseMoved)
		{
			const float Sensitivity = 1.60f;
			OrbitYaw = FRotator::NormalizeAxis(OrbitYaw + MouseX * Sensitivity);
			OrbitPitch = FMath::Clamp(OrbitPitch + MouseY * Sensitivity, -48.f, 14.f);
			LastManualCameraTime = Now;
		}
		else if (bRmbHeld)
		{
			LastManualCameraTime = Now;
		}
		else if ((Now - LastManualCameraTime) > 1.4f)
		{
			const FRotator Current(OrbitPitch, OrbitYaw, 0.f);
			const FRotator Target(-13.5f, GetActorRotation().Yaw, 0.f);
			const FRotator Blended = FMath::RInterpTo(Current, Target, DeltaSeconds, 3.8f);
			OrbitYaw = Blended.Yaw;
			OrbitPitch = Blended.Pitch;
		}

		PlayerController->SetControlRotation(FRotator(OrbitPitch, OrbitYaw, 0.f));
	}
	else
	{
		CameraBoom->TargetArmLength = 0.f;
		if (bMouseMoved)
		{
			const float Sensitivity = 1.45f;
			InteriorYawOffset = FMath::Clamp(InteriorYawOffset + MouseX * Sensitivity, -85.f, 85.f);
			InteriorPitchOffset = FMath::Clamp(InteriorPitchOffset + MouseY * Sensitivity, -24.f, 18.f);
			LastManualCameraTime = Now;
		}
		else if (bRmbHeld)
		{
			LastManualCameraTime = Now;
		}
		else if ((Now - LastManualCameraTime) > 1.5f)
		{
			const float DefaultPitch = (CameraMode == EVVCameraMode::Interior) ? -3.5f : -3.0f;
			const float CornerLook = SteerAccumulator * 5.0f;
			InteriorYawOffset = FMath::FInterpTo(InteriorYawOffset, CornerLook, DeltaSeconds, 4.5f);
			InteriorPitchOffset = FMath::FInterpTo(InteriorPitchOffset, DefaultPitch, DeltaSeconds, 4.5f);
		}

		// Local-space attachment guarantees Hood/Interior camera NEVER flips underground or detaches!
		CameraBoom->SetRelativeRotation(FRotator(InteriorPitchOffset, InteriorYawOffset, 0.f));
	}
}

void AVVTundraPawn::UpdateCameraEffects(float DeltaSeconds)
{
	if (!CameraBoom || !FollowCamera)
	{
		return;
	}

	const float SpeedAlpha = FMath::Clamp(GetSpeedKph() / 285.f, 0.f, 1.f);
	if (CameraMode == EVVCameraMode::Chase)
	{
		CameraBoom->SocketOffset = FVector::ZeroVector;
		const float TargetFov = 82.f + SpeedAlpha * 6.f;
		FollowCamera->FieldOfView = FMath::FInterpTo(FollowCamera->FieldOfView, TargetFov, DeltaSeconds, 6.f);
	}
	else if (CameraMode == EVVCameraMode::Hood)
	{
		CameraBoom->SocketOffset = FVector::ZeroVector;
		const float TargetFov = 91.f + SpeedAlpha * 8.f;
		FollowCamera->FieldOfView = FMath::FInterpTo(FollowCamera->FieldOfView, TargetFov, DeltaSeconds, 8.f);
	}
	else
	{
		CameraBoom->SocketOffset = FVector::ZeroVector;
		const float TargetFov = 88.f + SpeedAlpha * 4.f;
		FollowCamera->FieldOfView = FMath::FInterpTo(FollowCamera->FieldOfView, TargetFov, DeltaSeconds, 8.f);
	}
}

void AVVTundraPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateVisualWheelsAndSuspension(DeltaSeconds);
	UpdateBeamNGDeformation(DeltaSeconds);
	UpdateVehicleLights();
	UpdateVehicleAudio(DeltaSeconds);
	UpdateTireSmokeVFX(DeltaSeconds);
	UpdateCameraEffects(DeltaSeconds);

	UChaosWheeledVehicleMovementComponent* Movement =
		Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement());
	if (!Movement)
	{
		return;
	}

	if (!IsOccupied())
	{
		Movement->SetThrottleInput(0.f);
		Movement->SetSteeringInput(0.f);
		Movement->SetBrakeInput(0.35f);
		Movement->SetHandbrakeInput(true);
		SteerAccumulator = 0.f;
		CurrentThrottle = 0.f;
		bIsBrakingNow = false;
		bIsReversingNow = false;
		return;
	}

	if (bExternalInput)
	{
		const float FwdSpeed = FVector::DotProduct(GetVelocity(), GetActorForwardVector());
		Movement->SetSteeringInput(ExternalSteer);
		if (ExternalThrottle < -0.1f)
		{
			if (FwdSpeed <= 35.f && Movement->GetCurrentGear() >= 0)
			{
				Movement->SetTargetGear(-1, true);
			}
			Movement->SetThrottleInput(0.f);
			Movement->SetBrakeInput(-ExternalThrottle);
			bIsReversingNow = (FwdSpeed <= 35.f || Movement->GetCurrentGear() < 0);
			bIsBrakingNow = (FwdSpeed > 35.f) || bExternalHandbrake;
		}
		else if (ExternalThrottle > 0.1f)
		{
			if (FwdSpeed >= -35.f && Movement->GetCurrentGear() <= 0)
			{
				Movement->SetTargetGear(1, true);
			}
			Movement->SetThrottleInput(ForwardThrottle(ExternalThrottle, FwdSpeed));
			Movement->SetBrakeInput(0.f);
			bIsReversingNow = false;
			bIsBrakingNow = (FwdSpeed < -35.f) || bExternalHandbrake;
		}
		else
		{
			Movement->SetThrottleInput(0.f);
			Movement->SetBrakeInput(ExternalBrake);
			bIsReversingNow = false;
			bIsBrakingNow = ExternalBrake > 0.1f || bExternalHandbrake;
		}
		Movement->SetHandbrakeInput(bExternalHandbrake);
	}
	else
	{
		APlayerController* PlayerController = Cast<APlayerController>(Controller);
		if (!PlayerController)
		{
			return;
		}
		const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
		const bool bExitDown = PlayerController->IsInputKeyDown(EKeys::E);
		if (bExitDown && !bExitWasDown && (Now - EnterTimestamp) >= 0.35f)
		{
			bExitWasDown = true;
			ExitVehicle();
			return;
		}
		bExitWasDown = bExitDown;

		const bool bRepairDown = PlayerController->IsInputKeyDown(EKeys::R);
		if (bRepairDown && !bRepairKeyWasDown)
		{
			ResetToRoad();
		}
		bRepairKeyWasDown = bRepairDown;

		const bool bHornDown = PlayerController->IsInputKeyDown(EKeys::H);
		if (bHornDown && !bHornWasDown && HornSound)
		{
			UGameplayStatics::PlaySoundAtLocation(this, HornSound, GetActorLocation() + GetActorForwardVector() * 190.f, 0.9f, 0.88f);
		}
		bHornWasDown = bHornDown;

		const bool bCamDown = PlayerController->IsInputKeyDown(EKeys::V) || PlayerController->IsInputKeyDown(EKeys::C);
		if (bCamDown && !bCameraKeyWasDown)
		{
			CycleCameraMode();
		}
		bCameraKeyWasDown = bCamDown;

		UpdateCameraOrbit(PlayerController, DeltaSeconds);
		ReadDriverInput(DeltaSeconds);
	}

	if (USkeletalMeshComponent* VehicleMesh = GetMesh())
	{
		const FVector Velocity = GetVelocity();
		const float SpeedCms = Velocity.Size();
		int32 GroundedWheels = 0;
		for (int32 w = 0; w < Movement->GetNumWheels(); ++w)
		{
			if (Movement->GetWheelState(w).bInContact)
			{
				++GroundedWheels;
			}
		}

		if (SpeedCms > 10.f)
		{
			const float SpeedMs = SpeedCms / 100.f;
			const float DragNewton = 0.5f * 1.225f * 0.30f * SpeedMs * SpeedMs;
			const float RollingNewton = 1620.f * 9.81f * 0.013f;
			const FVector Direction = Velocity / SpeedCms;
			VehicleMesh->AddForce(-Direction * (DragNewton + RollingNewton) * 100.f, NAME_None, false);

			// Real Quadratic Aerodynamic Downforce when grounded: glues tires to road at 150-240 km/h!
			if (GroundedWheels >= 2 && SpeedMs > 8.f)
			{
				const float WingFactor = bWingDetached ? 0.55f : 1.0f;
				const float DownforceNewton = 0.5f * 1.225f * 2.35f * WingFactor * SpeedMs * SpeedMs;
				VehicleMesh->AddForce(-GetActorUpVector() * (DownforceNewton * 100.f), NAME_None, false);
			}
		}

		// Active Supercar Electronic Yaw-Stability Control (prevents snap-spinout at high speed unless drifting with Space!)
		const APlayerController* DrivePC = Cast<APlayerController>(Controller);
		const bool bHandbrakeDown = bExternalInput
			? bExternalHandbrake
			: (DrivePC && (DrivePC->IsInputKeyDown(EKeys::SpaceBar) || DrivePC->IsInputKeyDown(EKeys::LeftShift)));
		if (!bHandbrakeDown && GroundedWheels >= 3 && SpeedCms > 1100.f)
		{
			const FVector AngVelDeg = VehicleMesh->GetPhysicsAngularVelocityInDegrees();
			const float LocalYawRate = FVector::DotProduct(AngVelDeg, GetActorUpVector());
			const float SideSlipCms = FVector::DotProduct(Velocity, GetActorRightVector());
			const float SpeedFactor = FMath::Clamp((SpeedCms - 1100.f) / 3200.f, 0.f, 1.f);
			const float TargetYawRate = SteerAccumulator * FMath::Lerp(24.f, 13.f, SpeedFactor);
			const float Error = LocalYawRate - TargetYawRate;
			const float OutsideDeadZone = FMath::Sign(Error) * FMath::Max(0.f, FMath::Abs(Error) - 5.f);
			const float YawCorrection = FMath::Clamp(-OutsideDeadZone * .18f - SideSlipCms * .003f, -12.f, 12.f);
			VehicleMesh->AddTorqueInRadians(GetActorUpVector()
				* FMath::DegreesToRadians(YawCorrection * SpeedFactor * 7.f), NAME_None, true);
		}

		// BeamNG Mechanical Wheel-Loss Drag & Pull: if a corner lost a wheel, pull toward damaged side!
		if (SpeedCms > 150.f)
		{
			float PullDir = 0.f;
			int32 MissingCount = 0;
			for (int32 w = 0; w < 4; ++w)
			{
				if (bWheelDetached[w])
				{
					PullDir += VVTundraLayout::bIsRightWheel[w] ? 1.f : -1.f;
					++MissingCount;
				}
			}
			if (MissingCount > 0)
			{
				VehicleMesh->AddForce(-Velocity.GetSafeNormal() * (MissingCount * 3800.f * 100.f), NAME_None, false);
				VehicleMesh->AddTorqueInRadians(GetActorUpVector() * (PullDir * 5200000.f), NAME_None, false);
			}
		}

		// Smooth low-end launch torque converter assist
		const float FwdSpeedCms = FVector::DotProduct(Velocity, GetActorForwardVector());
		const bool bHoldingW = bExternalInput ? (ExternalThrottle > 0.1f) : (DrivePC && (DrivePC->IsInputKeyDown(EKeys::W) || DrivePC->IsInputKeyDown(EKeys::Up)));
		const bool bHoldingS = bExternalInput ? (ExternalThrottle < -0.1f) : (DrivePC && (DrivePC->IsInputKeyDown(EKeys::S) || DrivePC->IsInputKeyDown(EKeys::Down)));
		const bool bForwardLaunch = (bHoldingW && !bHoldingS && !bIsBrakingNow && FwdSpeedCms >= -30.f && FwdSpeedCms < 1100.f);
		const bool bReverseLaunch = (bHoldingS && !bHoldingW && bIsReversingNow && FwdSpeedCms <= 30.f && FwdSpeedCms > -1050.f);
		if ((bForwardLaunch || bReverseLaunch) && GroundedWheels >= 2)
		{
			const float LimitCms = bReverseLaunch ? 1050.f : 1100.f;
			const float ConverterFade = 1.f - FMath::Clamp(FMath::Abs(FwdSpeedCms) / LimitCms, 0.f, 1.f);
			const float Sign = bReverseLaunch ? -1.f : 1.f;
			const float ConverterNewton = 3800.f * Sign * ConverterFade * (GroundedWheels / 4.f) * Sand.Traction;
			VehicleMesh->AddForce(GetActorForwardVector() * (ConverterNewton * 100.f), NAME_None, false);
		}

		if (bHoldingW && !bHoldingS && FwdSpeedCms < -40.f)
		{
			VehicleMesh->AddForce(GetActorForwardVector() * (1620.f * 11.5f * 100.f), NAME_None, false);
		}
		else if (bHoldingS && !bHoldingW && FwdSpeedCms > 40.f)
		{
			VehicleMesh->AddForce(-GetActorForwardVector() * (1620.f * 9.5f * 100.f), NAME_None, false);
		}
	}

}

void AVVTundraPawn::SetExternalDriveInput(float Throttle, float Steer, float Brake, bool bHandbrake)
{
	bExternalInput = true;
	ExternalThrottle = FMath::Clamp(Throttle, -1.f, 1.f);
	ExternalSteer = FMath::Clamp(Steer, -1.f, 1.f);
	ExternalBrake = FMath::Clamp(Brake, 0.f, 1.f);
	bExternalHandbrake = bHandbrake;
}

void AVVTundraPawn::ClearExternalDriveInput()
{
	bExternalInput = false;
}

void AVVTundraPawn::ReadDriverInput(float DeltaSeconds)
{
	UChaosWheeledVehicleMovementComponent* Movement =
		Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement());
	APlayerController* PlayerController = Cast<APlayerController>(Controller);
	if (!Movement || !PlayerController)
	{
		return;
	}

	const float SteerDirection =
		(PlayerController->IsInputKeyDown(EKeys::D) || PlayerController->IsInputKeyDown(EKeys::Right) ? 1.f : 0.f) -
		(PlayerController->IsInputKeyDown(EKeys::A) || PlayerController->IsInputKeyDown(EKeys::Left) ? 1.f : 0.f);

	if (SteerDirection == 0.f)
	{
		SteerAccumulator = FMath::FInterpTo(SteerAccumulator, 0.f, DeltaSeconds, 11.5f);
	}
	else
	{
		const float CounterBoost = (SteerDirection * SteerAccumulator < 0.f) ? 1.45f : 1.f;
		const float RampTime = SteeringRampTime + .19f * FMath::Clamp((GetSpeedKph() - 75.f) / 125.f, 0.f, 1.f);
		const float RampStep = (DeltaSeconds / RampTime) * CounterBoost;
		SteerAccumulator = FMath::Clamp(SteerAccumulator + SteerDirection * RampStep, -1.f, 1.f);
	}

	const bool bThrottleDown = PlayerController->IsInputKeyDown(EKeys::W) || PlayerController->IsInputKeyDown(EKeys::Up);
	const bool bReverseDown = PlayerController->IsInputKeyDown(EKeys::S) || PlayerController->IsInputKeyDown(EKeys::Down);
	const bool bHandbrakeDown =
		PlayerController->IsInputKeyDown(EKeys::SpaceBar) ||
		PlayerController->IsInputKeyDown(EKeys::LeftShift) ||
		PlayerController->IsInputKeyDown(EKeys::RightShift);

	// Always wake Chaos physics bodies whenever driver presses controls (prevents sleeping-on-slope stuck bug!)
	if (bThrottleDown || bReverseDown || bHandbrakeDown || FMath::Abs(SteerDirection) > 0.f)
	{
		if (USkeletalMeshComponent* VM = GetMesh())
		{
			VM->WakeAllRigidBodies();
		}
	}

	const float ForwardSpeed = FVector::DotProduct(GetVelocity(), GetActorForwardVector());
	const bool bLineLockBurnout = bThrottleDown && (bReverseDown || (bHandbrakeDown && FMath::Abs(ForwardSpeed) < 750.f));
	bBurnoutActive = bLineLockBurnout;

	const bool bOnlyForwardKey = bThrottleDown && !bReverseDown && !bLineLockBurnout;
	const bool bOnlyReverseKey = bReverseDown && !bThrottleDown && !bLineLockBurnout;

	float ThrottleOut = 0.f;
	float BrakeOut = 0.f;
	bool bHandbrakeOut = bHandbrakeDown && !bLineLockBurnout;

	if (bLineLockBurnout)
	{
		// Line-lock Burnout: lock front brakes 100%, unlock rear brakes 0%, blast rear wheelspin & thick smoke!
		Movement->SetWheelMaxBrakeTorque(0, 12000.f);
		Movement->SetWheelMaxBrakeTorque(1, 12000.f);
		Movement->SetWheelMaxBrakeTorque(2, 0.f);
		Movement->SetWheelMaxBrakeTorque(3, 0.f);

		if (Movement->GetCurrentGear() <= 0)
		{
			Movement->SetTargetGear(1, true);
		}
		CurrentThrottle = FMath::FInterpTo(CurrentThrottle, 1.f, DeltaSeconds, 20.f);
		ThrottleOut = 1.0f;
		BrakeOut = 0.85f;
		bHandbrakeOut = false;

		if (USkeletalMeshComponent* VM = GetMesh())
		{
			// Anchor forward creep during standing burnout + gentle steering whip for smoky burnout donuts!
			if (ForwardSpeed > 240.f)
			{
				VM->AddForce(-GetActorForwardVector() * (1620.f * 9.f * 100.f), NAME_None, false);
			}
			if (FMath::Abs(SteerAccumulator) > 0.1f)
			{
				VM->AddTorqueInRadians(GetActorUpVector() * (SteerAccumulator * 3600000.f), NAME_None, false);
			}
		}
	}
	else
	{
		// Restore balanced street/sport brake balance
		Movement->SetWheelMaxBrakeTorque(0, 4800.f);
		Movement->SetWheelMaxBrakeTorque(1, 4800.f);
		Movement->SetWheelMaxBrakeTorque(2, 3400.f);
		Movement->SetWheelMaxBrakeTorque(3, 3400.f);

		if (bOnlyForwardKey)
		{
			if (ForwardSpeed >= -35.f && Movement->GetCurrentGear() <= 0)
			{
				Movement->SetTargetGear(1, true);
			}
			CurrentThrottle = FMath::FInterpTo(CurrentThrottle, 1.f, DeltaSeconds, 16.f);
			ThrottleOut = ForwardThrottle(CurrentThrottle, ForwardSpeed);
			BrakeOut = 0.f;
		}
		else if (bOnlyReverseKey)
		{
			if (ForwardSpeed <= 35.f && Movement->GetCurrentGear() >= 0)
			{
				Movement->SetTargetGear(-1, true);
			}
			CurrentThrottle = FMath::FInterpTo(CurrentThrottle, -1.f, DeltaSeconds, 16.f);
			ThrottleOut = 0.f;
			BrakeOut = 1.f;
		}
		else
		{
			CurrentThrottle = FMath::FInterpTo(CurrentThrottle, 0.f, DeltaSeconds, 12.f);
		}
	}

	// Anti-Stuck Watchdog: if holding W or S while not burning out and speed stays < 2.5 km/h, un-wedge cleanly!
	if ((bOnlyForwardKey || bOnlyReverseKey) && !bHandbrakeOut && GetSpeedKph() < 2.5f)
	{
		StuckAccumSeconds += DeltaSeconds;
		if (StuckAccumSeconds > 0.42f)
		{
			StuckAccumSeconds = 0.f;
			if (USkeletalMeshComponent* VM = GetMesh())
			{
				VM->WakeAllRigidBodies();
				const float Sign = bOnlyForwardKey ? 1.f : -1.f;
				VM->SetPhysicsLinearVelocity(GetActorForwardVector() * (Sign * 260.f) + FVector(0.f, 0.f, 75.f));
			}
		}
	}
	else
	{
		StuckAccumSeconds = 0.f;
	}

	Movement->SetSteeringInput(SteerAccumulator);
	Movement->SetThrottleInput(ThrottleOut);
	Movement->SetBrakeInput(BrakeOut);
	Movement->SetHandbrakeInput(bHandbrakeOut);

	bIsReversingNow = bOnlyReverseKey && (ForwardSpeed <= 35.f || Movement->GetCurrentGear() < 0);
	bIsBrakingNow = bLineLockBurnout || (bOnlyReverseKey && ForwardSpeed > 35.f) || (bOnlyForwardKey && ForwardSpeed < -35.f) || bHandbrakeOut;
}

float AVVTundraPawn::GetSpeedKph() const
{
	return GetVelocity().Size2D() * 0.036f;
}

int32 AVVTundraPawn::GetCurrentGearDisplay() const
{
	if (const UChaosWheeledVehicleMovementComponent* Movement =
		Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement()))
	{
		return Movement->GetCurrentGear();
	}
	return 0;
}

bool AVVTundraPawn::CanBeEnteredBy(const APawn* Other) const
{
	if (!Other || IsOccupied())
	{
		return false;
	}
	return FVector::Dist2D(Other->GetActorLocation(), GetActorLocation()) <= InteractRadius;
}

void AVVTundraPawn::ResetToRoad()
{
	RepairVehicle();

	const FVector Loc = GetActorLocation();
	const VVFloridaGeo::FRoadQuery Rd = VVWorldSurface::Road(GetWorld(), Loc.X, Loc.Y, 16000., Loc.Z);
	const FVector2D SnapXY = Rd.bValid ? Rd.ClosestPt : FVector2D(Loc.X, AVVNevadaWorld::FindActive(GetWorld()) ? Loc.Y : 0.);
	const FVector2D Tan = Rd.bValid ? Rd.Tangent : FVector2D(1.f, 0.f);
	const FRotator RoadRot(0.f, FMath::RadiansToDegrees(FMath::Atan2(Tan.Y, Tan.X)), 0.f);
	const float RoadZ = Rd.bValid ? Rd.SurfaceZ : VVWorldSurface::Ground(GetWorld(), SnapXY.X, SnapXY.Y, Loc.Z);

	if (USkeletalMeshComponent* VehicleMesh = GetMesh())
	{
		VehicleMesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
		VehicleMesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	}
	if (UChaosWheeledVehicleMovementComponent* Movement = Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement()))
	{
		Movement->ResetVehicleState();
	}
	SetActorLocationAndRotation(
		FVector(SnapXY.X, SnapXY.Y, RoadZ + 18.f), RoadRot,
		false, nullptr, ETeleportType::TeleportPhysics);
	OrbitYaw = RoadRot.Yaw;
	OrbitPitch = -13.5f;
}

void AVVTundraPawn::EnterVehicle(APawn* Driver)
{
	if (!Driver || IsOccupied())
	{
		return;
	}
	APlayerController* PlayerController = Cast<APlayerController>(Driver->GetController());
	if (!PlayerController || PlayerController->GetPawn() != Driver)
	{
		return;
	}

	DriverPawn = Driver;
	if (AVVCharacter* Character = Cast<AVVCharacter>(Driver))
	{
		Character->SetInVehicle(this);
	}
	ConfigureWheels();
	bExitWasDown = true;
	EnterTimestamp = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	SteerAccumulator = 0.f;
	CurrentThrottle = 0.f;
	OrbitYaw = GetActorRotation().Yaw;
	OrbitPitch = -13.5f;
	InteriorYawOffset = 0.f;
	InteriorPitchOffset = (CameraMode == EVVCameraMode::Interior) ? -3.2f : -2.8f;
	LastManualCameraTime = -10.f;
	bCameraKeyWasDown = false;
	ApplyCameraModeLayout();
	UpdateVehicleLights();

	PlayerController->Possess(this);
	PlayerController->SetShowMouseCursor(false);
	PlayerController->SetInputMode(FInputModeGameOnly());
	PlayerController->SetControlRotation(FRotator(OrbitPitch, OrbitYaw, 0.f));

	if (DoorOpenSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, DoorOpenSound, GetActorLocation(), 0.7f);
	}
	if (EngineStartSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, EngineStartSound, GetActorLocation(), 0.85f);
	}
}

void AVVTundraPawn::ExitVehicle()
{
	APawn* Driver = DriverPawn.Get();
	APlayerController* PlayerController = Cast<APlayerController>(Controller);
	if (!Driver || !PlayerController)
	{
		return;
	}

	const FVector DoorProbe = GetActorLocation() + GetActorRightVector() * -215.f + FVector(0.f, 0.f, 180.f);
	FVector ExitLocation(DoorProbe.X, DoorProbe.Y, VVWorldSurface::Ground(GetWorld(), DoorProbe.X, DoorProbe.Y, DoorProbe.Z) + 98.f);
	if (UWorld* World = GetWorld())
	{
		FHitResult Hit;
		FCollisionQueryParams Params(TEXT("VVVehicleExit"), false, this);
		Params.AddIgnoredActor(Driver);
		if (World->LineTraceSingleByChannel(Hit, DoorProbe, DoorProbe - FVector(0.f, 0.f, 1200.f), ECC_WorldStatic, Params))
		{
			ExitLocation = Hit.ImpactPoint + FVector(0.f, 0.f, 98.f);
		}
	}

	DriverPawn = nullptr;
	if (AVVCharacter* Character = Cast<AVVCharacter>(Driver))
	{
		Character->ClearVehicle();
	}

	Driver->SetActorLocation(ExitLocation, false, nullptr, ETeleportType::TeleportPhysics);
	const FRotator ExitRot(0.f, GetActorRotation().Yaw, 0.f);
	Driver->SetActorRotation(ExitRot);
	PlayerController->Possess(Driver);
	PlayerController->SetControlRotation(FRotator(-10.f, GetActorRotation().Yaw, 0.f));
	PlayerController->SetShowMouseCursor(false);
	PlayerController->SetInputMode(FInputModeGameOnly());

	if (DoorCloseSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, DoorCloseSound, GetActorLocation(), 0.75f);
	}
}
