#include "VVNevadaWorld.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProceduralMeshComponent.h"
#include "VVNevadaUtilities.h"
#include "VVNevadaWater.h"

namespace
{
	using namespace VVNevadaData;
	DEFINE_LOG_CATEGORY_STATIC(LogVVNevada, Log, All);

	constexpr int32 OverviewPatchSize = 64;
	constexpr int32 LoadRadius = 6;
	constexpr int32 UnloadRadius = 9;

	TMap<TWeakObjectPtr<UWorld>, TWeakObjectPtr<AVVNevadaWorld>> ActiveNevadaWorlds;

	UMaterialInterface* LoadNVMat(const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/VV/Materials/%s.%s"), Name, Name);
		return LoadObject<UMaterialInterface>(nullptr, *Path);
	}
}

AVVNevadaWorld::AVVNevadaWorld()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

AVVNevadaWorld* AVVNevadaWorld::FindActive(UWorld* World)
{
	if (!World) return nullptr;
	if (const TWeakObjectPtr<AVVNevadaWorld>* Entry = ActiveNevadaWorlds.Find(World))
	{
		if (AVVNevadaWorld* Found = Entry->Get()) return Found;
	}
	for (TActorIterator<AVVNevadaWorld> It(World); It; ++It)
	{
		ActiveNevadaWorlds.Add(World, *It);
		return *It;
	}
	return nullptr;
}

void AVVNevadaWorld::LoadMaterials()
{
	LoadedMaterialRefs.Reset();
	auto LoadKeep = [this](const TCHAR* Name) -> UMaterialInterface*
	{
		UMaterialInterface* M = LoadNVMat(Name);
		if (M) LoadedMaterialRefs.Add(M);
		return M;
	};
	Materials.Terrain = LoadKeep(TEXT("M_VV_NevadaTerrain"));
	Materials.Asphalt = LoadKeep(TEXT("M_VV_NevadaAsphalt"));
	Materials.Gravel = LoadKeep(TEXT("M_VV_NevadaShoulder"));
	Materials.White = LoadKeep(TEXT("M_VV_NevadaWhitePaint"));
	Materials.Yellow = LoadKeep(TEXT("M_VV_NevadaYellowPaint"));
	Materials.SignBoard = LoadKeep(TEXT("M_VV_NevadaSignBoard"));
	Materials.WoodPole = LoadKeep(TEXT("M_VV_NevadaWoodPole"));
	Materials.DistantAsphalt = LoadKeep(TEXT("M_VV_NevadaDistantRoad"));
	Materials.Water = LoadKeep(TEXT("M_VV_NevadaWater"));
	LoadKeep(TEXT("M_VV_NevadaStarDome"));
}

bool AVVNevadaWorld::InitializeWorldSync()
{
	if (bReady) return true;
	ActiveNevadaWorlds.Add(GetWorld(), this);
	LoadMaterials();
	GeoRoot = DefaultRoot();

	FString Error;
	if (!ReadRegion(GeoRoot, RegionInfo, Error))
	{
		UE_LOG(LogVVNevada, Error, TEXT("Nevada region load failed: %s"), *Error);
		return false;
	}
	if (!ReadOverview(GeoRoot, Overview, Error))
	{
		UE_LOG(LogVVNevada, Warning, TEXT("Nevada overview unavailable: %s"), *Error);
	}

	bReady = true;
	const FIntPoint SpawnKey = KeyAt(RegionInfo.Spawn);
	for (int32 DY = -3; DY <= 3; ++DY)
	{
		for (int32 DX = -3; DX <= 3; ++DX)
		{
			LoadTile(SpawnKey + FIntPoint(DX, DY));
		}
	}

	if (!Overview.Vertices.IsEmpty())
	{
		const int32 PX = FMath::DivideAndRoundUp(Overview.Size.X - 1, OverviewPatchSize);
		const int32 PY = FMath::DivideAndRoundUp(Overview.Size.Y - 1, OverviewPatchSize);
		TArray<FIntPoint> AllPatches;
		for (int32 Y = 0; Y < PY; ++Y)
		{
			for (int32 X = 0; X < PX; ++X) AllPatches.Add(FIntPoint(X, Y));
		}
		const FVector2D SpawnPatch = (RegionInfo.Spawn - Overview.Origin) / (Overview.StepCm * OverviewPatchSize);
		AllPatches.Sort([&](const FIntPoint& A, const FIntPoint& B)
		{
			return FVector2D::DistSquared(FVector2D(A), SpawnPatch) < FVector2D::DistSquared(FVector2D(B), SpawnPatch);
		});
		for (int32 I = 0; I < AllPatches.Num(); ++I)
		{
			if (I < 96) RefreshOverviewPatch(AllPatches[I]);
			else DirtyOverviewPatches.Add(AllPatches[I]);
		}
	}

	FParse::Value(FCommandLine::Get(), TEXT("SolarHour="), SolarHours);
	if (FParse::Param(FCommandLine::Get(), TEXT("Night")))
	{
		SolarHours = 23.5;
	}
	CacheLightingActors();
	RefreshLighting(true);

	UE_LOG(LogVVNevada, Display, TEXT("VV Nevada ready at spawn (%.0f, %.0f) yaw=%.1f solar=%.2f"),
		RegionInfo.Spawn.X, RegionInfo.Spawn.Y, RegionInfo.SpawnYaw, SolarHours);
	return Tiles.Contains(SpawnKey);
}

bool AVVNevadaWorld::ResolveSpawn(FTransform& Out) const
{
	if (!bReady) return false;
	FRoadSample Road;
	if (TryRoad(RegionInfo.Spawn, 6000.0, Road))
	{
		FVector2D Tan = Road.Tangent;
		const FVector2D WantDir(FMath::Cos(FMath::DegreesToRadians(RegionInfo.SpawnYaw)),
			FMath::Sin(FMath::DegreesToRadians(RegionInfo.SpawnYaw)));
		if (FVector2D::DotProduct(Tan, WantDir) < 0.0) Tan = -Tan;
		const FVector2D Right(-Tan.Y, Tan.X);
		const FVector2D PosXY = Road.Closest + Right * 165.0;
		const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(Tan.Y, Tan.X));
		Out = FTransform(FRotator(0.0, Yaw, 0.0), FVector(PosXY.X, PosXY.Y, Road.DeckCm + 2.0));
		return true;
	}
	FSample S;
	if (TrySample(RegionInfo.Spawn, S))
	{
		Out = FTransform(FRotator(0.0, RegionInfo.SpawnYaw, 0.0), FVector(RegionInfo.Spawn, S.GroundCm + 2.0));
		return true;
	}
	return false;
}

bool AVVNevadaWorld::LoadTile(FIntPoint Key)
{
	if (Tiles.Contains(Key)) return true;
	if (MissingTiles.Contains(Key)) return false;

	FResident Resident;
	FString Error;
	if (!ReadTile(GeoRoot, Key, Resident.Data, Error))
	{
		MissingTiles.Add(Key);
		return false;
	}

	// Strictly enforce roadbed clearance under all paved highways so zero ground ever pokes through!
	if (!Resident.Data.bGradedRoadbed && !Resident.Data.Roads.IsEmpty())
	{
		const int32 Side = Resident.Data.Quads + 1;
		const double Step = double(TileSizeCm) / Resident.Data.Quads;
		for (int32 Y = 0; Y < Side; ++Y)
		{
			for (int32 X = 0; X < Side; ++X)
			{
				const FVector2D LocalXY(X * Step, Y * Step);
				double BestD = 2400.0;
				double RoadDeckCm = 0.0;
				bool bHit = false;
				for (const FRoad& Road : Resident.Data.Roads)
				{
					if (Road.Flags & Bridge) continue;
					const double HalfW = Road.WidthCm * 0.5;
					for (int32 P = 1; P < Road.Points.Num(); ++P)
					{
						const FVector2D A(Road.Points[P - 1].X, Road.Points[P - 1].Y);
						const FVector2D B(Road.Points[P].X, Road.Points[P].Y);
						const FVector2D AB = B - A;
						const double L2 = AB.SizeSquared();
						if (L2 < 1.0) continue;
						const double T = FMath::Clamp(FVector2D::DotProduct(LocalXY - A, AB) / L2, 0.0, 1.0);
						const double D = FVector2D::Distance(LocalXY, A + AB * T) - HalfW;
						if (D < BestD)
						{
							BestD = D;
							RoadDeckCm = FMath::Lerp(Road.Points[P - 1].Z, Road.Points[P].Z, T);
							bHit = true;
						}
					}
				}
				if (bHit && BestD < 1800.0)
				{
					FVertex& V = Resident.Data.Vertices[X + Y * Side];
					const double TargetMax = RoadDeckCm - 26.0;
					const double Alpha = FMath::Clamp((BestD - 420.0) / 1380.0, 0.0, 1.0);
					const double SmoothA = Alpha * Alpha * (3.0 - 2.0 * Alpha);
					const double Allowed = FMath::Lerp(TargetMax, double(V.GroundCm), SmoothA);
					if (double(V.GroundCm) > Allowed)
					{
						V.GroundCm = static_cast<int16>(FMath::Clamp(FMath::RoundToInt(Allowed), -32000, 32700));
					}
				}
			}
		}
	}

	Resident.Meshes.Add(VVNevadaMesh::CreateTerrain(*this, Resident.Data, Materials));
	if (!Resident.Data.Roads.IsEmpty())
	{
		TArray<FTile> Neighbors;
		for (int32 Y = -1; Y <= 1; ++Y)
		{
			for (int32 X = -1; X <= 1; ++X)
			{
				if (!X && !Y) continue;
				FTile Adjacent;
				if (ReadTile(GeoRoot, Key + FIntPoint(X, Y), Adjacent, Error))
				{
					Neighbors.Add(MoveTemp(Adjacent));
				}
			}
		}
		Resident.Meshes.Add(VVNevadaMesh::CreateRoads(*this, Resident.Data, Neighbors, Materials));
	}
	if (UProceduralMeshComponent* Utilities = VVNevadaMesh::CreateUtilities(*this, Resident.Data, Materials))
	{
		Resident.Meshes.Add(Utilities);
	}
	if (UProceduralMeshComponent* Water = VVNevadaWater::CreateTileMesh(this, Resident.Data))
	{
		Resident.Meshes.Add(Water);
	}
	RemoveDistantRoads(Key);
	Tiles.Add(Key, MoveTemp(Resident));
	QueueOverviewTile(Key);
	return true;
}

void AVVNevadaWorld::UnloadTile(FIntPoint Key)
{
	FResident Resident;
	if (!Tiles.RemoveAndCopyValue(Key, Resident)) return;
	for (UProceduralMeshComponent* Mesh : Resident.Meshes)
	{
		if (Mesh) Mesh->DestroyComponent();
	}
	QueueOverviewTile(Key);
}

bool AVVNevadaWorld::PrimeAt(const FVector2D& Position)
{
	return bReady && LoadTile(KeyAt(Position));
}

bool AVVNevadaWorld::TrySample(const FVector2D& Position, FSample& Out) const
{
	if (const FResident* Tile = FindTile(KeyAt(Position)))
	{
		Out = Tile->Data.Sample(Position - Tile->Data.Origin());
		return true;
	}
	return false;
}

bool AVVNevadaWorld::TryOverviewSample(const FVector2D& Position, FSample& Out) const
{
	if (TrySample(Position, Out)) return true;
	if (Overview.Vertices.IsEmpty()) return false;
	const FVector2D Grid = (Position - Overview.Origin) / Overview.StepCm;
	if (Grid.X < 0 || Grid.Y < 0 || Grid.X >= Overview.Size.X || Grid.Y >= Overview.Size.Y) return false;
	const int32 X = FMath::Min(FMath::FloorToInt(Grid.X), Overview.Size.X - 2);
	const int32 Y = FMath::Min(FMath::FloorToInt(Grid.Y), Overview.Size.Y - 2);
	const double U = FMath::Clamp(Grid.X - X, 0.0, 1.0), V = FMath::Clamp(Grid.Y - Y, 0.0, 1.0);
	const FVertex& Source = Overview.Vertex(X + int32(U >= .5), Y + int32(V >= .5));
	const double Z00 = Overview.Vertex(X, Y).GroundCm, Z11 = Overview.Vertex(X + 1, Y + 1).GroundCm;
	Out.GroundCm = (U >= V
		? Z00 * (1.0 - U) + Overview.Vertex(X + 1, Y).GroundCm * (U - V) + Z11 * V
		: Z00 * (1.0 - V) + Overview.Vertex(X, Y + 1).GroundCm * (V - U) + Z11 * U) - 18.0;
	Out.Color = FLinearColor(Source.Color);
	Out.Biome = Source.Biome;
	Out.Water = Source.Water;
	Out.WaterCm = Source.WaterCm;
	return true;
}

bool AVVNevadaWorld::TryRoad(const FVector2D& Position, double RadiusCm, FRoadSample& Out, TOptional<double> ReferenceZ) const
{
	const double SafeRadius = FMath::Clamp(RadiusCm, 0.0, 4.0 * TileSizeCm);
	const FVector2D Extent(SafeRadius + 4000.0);
	const FIntPoint Min = KeyAt(Position - Extent);
	const FIntPoint Max = KeyAt(Position + Extent);
	bool bFound = false;
	double Best = TNumericLimits<double>::Max();
	for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
	{
		for (int32 X = Min.X; X <= Max.X; ++X)
		{
			const FResident* Tile = FindTile(FIntPoint(X, Y));
			FRoadSample Cand;
			if (!Tile || !FindRoad(Tile->Data, Position, SafeRadius, Cand, ReferenceZ)) continue;
			const double Score = FMath::Max(0.0, Cand.DistanceCm - Cand.HalfWidthCm)
				+ (ReferenceZ.IsSet() ? 2.0 * FMath::Abs(Cand.DeckCm - ReferenceZ.GetValue()) : 0.0)
				+ Cand.DistanceCm * 0.001;
			if (Score < Best)
			{
				Best = Score;
				Out = Cand;
				bFound = true;
			}
		}
	}
	return bFound;
}

void AVVNevadaWorld::QueueOverviewTile(FIntPoint Key)
{
	if (Overview.Vertices.IsEmpty()) return;
	const FVector2D Local = (FVector2D(Key.X, Key.Y) * TileSizeCm - Overview.Origin) / Overview.StepCm;
	const FVector2D LocalEnd = Local + FVector2D(TileSizeCm / Overview.StepCm);
	const FIntPoint From(FMath::FloorToInt(Local.X / OverviewPatchSize), FMath::FloorToInt(Local.Y / OverviewPatchSize));
	const FIntPoint To(FMath::FloorToInt(LocalEnd.X / OverviewPatchSize), FMath::FloorToInt(LocalEnd.Y / OverviewPatchSize));
	for (int32 Y = From.Y; Y <= To.Y; ++Y)
	{
		for (int32 X = From.X; X <= To.X; ++X)
		{
			if (X >= 0 && Y >= 0 && X * OverviewPatchSize < Overview.Size.X - 1 && Y * OverviewPatchSize < Overview.Size.Y - 1)
			{
				DirtyOverviewPatches.Add(FIntPoint(X, Y));
			}
		}
	}
}

void AVVNevadaWorld::RefreshOverviewPatch(FIntPoint Key)
{
	const FIntPoint From = Key * OverviewPatchSize;
	const FIntPoint To(FMath::Min(From.X + OverviewPatchSize, Overview.Size.X - 1),
		FMath::Min(From.Y + OverviewPatchSize, Overview.Size.Y - 1));
	TObjectPtr<UProceduralMeshComponent> Old = nullptr;
	if (OverviewMeshes.RemoveAndCopyValue(Key, Old) && Old) Old->DestroyComponent();
	auto Covered = [this](FVector2D TopLeft, double Step)
	{
		const FIntPoint Min = KeyAt(TopLeft + FVector2D(1.0));
		const FIntPoint Max = KeyAt(TopLeft + FVector2D(Step - 1.0));
		for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
		{
			for (int32 X = Min.X; X <= Max.X; ++X)
			{
				if (!Tiles.Contains(FIntPoint(X, Y))) return false;
			}
		}
		return true;
	};
	if (UProceduralMeshComponent* Mesh = VVNevadaMesh::CreateOverviewPatch(*this, Overview, From, To, Materials, Covered))
	{
		OverviewMeshes.Add(Key, Mesh);
	}
}

void AVVNevadaWorld::UpdateTiles(FVector Position, FVector Velocity)
{
	const FVector2D Center(Position.X, Position.Y);
	const FIntPoint CenterKey = KeyAt(Center + FVector2D(Velocity.X, Velocity.Y) * 0.45);

	TArray<FIntPoint> ToUnload;
	for (const auto& Pair : Tiles)
	{
		const FIntPoint D = Pair.Key - CenterKey;
		if (FMath::Max(FMath::Abs(D.X), FMath::Abs(D.Y)) > UnloadRadius) ToUnload.Add(Pair.Key);
	}
	for (FIntPoint K : ToUnload) UnloadTile(K);

	int32 LoadedThisTick = 0;
	for (int32 R = 0; R <= LoadRadius && LoadedThisTick < 8; ++R)
	{
		for (int32 DY = -R; DY <= R && LoadedThisTick < 8; ++DY)
		{
			for (int32 DX = -R; DX <= R && LoadedThisTick < 8; ++DX)
			{
				if (FMath::Max(FMath::Abs(DX), FMath::Abs(DY)) != R) continue;
				const FIntPoint K = CenterKey + FIntPoint(DX, DY);
				if (!Tiles.Contains(K) && !MissingTiles.Contains(K) && LoadTile(K))
				{
					++LoadedThisTick;
				}
			}
		}
	}

	int32 Refreshed = 0;
	for (auto It = DirtyOverviewPatches.CreateIterator(); It && Refreshed < 10; ++It)
	{
		RefreshOverviewPatch(*It);
		It.RemoveCurrent();
		++Refreshed;
	}
}

void AVVNevadaWorld::KeepPawnInCoverage(APawn& Pawn)
{
	const FVector Loc = Pawn.GetActorLocation();
	FSample S;
	if (TrySample(FVector2D(Loc.X, Loc.Y), S))
	{
		if (Loc.Z < S.GroundCm - 800.0)
		{
			Pawn.SetActorLocation(FVector(Loc.X, Loc.Y, S.GroundCm + 120.0), false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
}

void AVVNevadaWorld::CacheLightingActors()
{
	UWorld* World = GetWorld();
	if (!World) return;

	if (!SunLight.IsValid())
	{
		for (TActorIterator<ADirectionalLight> It(World); It; ++It)
		{
			SunLight = *It;
			if (UDirectionalLightComponent* DLC = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
			{
				DLC->SetMobility(EComponentMobility::Movable);
			}
			break;
		}
	}
	if (!SkyLightActor.IsValid())
	{
		for (TActorIterator<ASkyLight> It(World); It; ++It)
		{
			SkyLightActor = *It;
			if (USkyLightComponent* SLC = It->GetLightComponent())
			{
				SLC->SetMobility(EComponentMobility::Movable);
			}
			break;
		}
	}
	if (!FogActor.IsValid())
	{
		for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
		{
			FogActor = *It;
			if (UExponentialHeightFogComponent* FC = It->GetComponent())
			{
				FC->SetMobility(EComponentMobility::Movable);
			}
			break;
		}
	}
	if (!StarDomeActor.IsValid())
	{
		for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
		{
			UStaticMeshComponent* SMC = It->GetStaticMeshComponent();
			UMaterialInterface* Mat = SMC ? SMC->GetMaterial(0) : nullptr;
			if (Mat && Mat->GetName().Contains(TEXT("StarDome")))
			{
				StarDomeActor = *It;
				StarDomeMID = SMC->CreateDynamicMaterialInstance(0, Mat);
				break;
			}
		}
	}
}

void AVVNevadaWorld::RefreshLighting(bool bForceSkyRecapture)
{
	CacheLightingActors();

	// 24h solar curve: ~06:25 sunrise, 12:30 high noon (+65 deg), ~18:35 sunset, 00:30 midnight (-59 deg)
	const float ElevDeg = 3.0f + 62.0f * FMath::Cos(((float(SolarHours) - 12.5f) / 12.0f) * UE_PI);
	const float SunYaw = 132.0f + (float(SolarHours) - 12.5f) * 9.0f;
	const float SunAlpha = FMath::Clamp(ElevDeg / 22.0f, 0.f, 1.f);
	const float NightAlpha = FMath::Clamp((-ElevDeg) / 6.5f, 0.f, 1.f);

	if (ADirectionalLight* Sun = SunLight.Get())
	{
		// Negative pitch tilts sun beam downward from sky; positive pitch puts sun below horizon (night)
		const float Pitch = FMath::Clamp(-ElevDeg, -75.0f, 45.0f);
		Sun->SetActorRotation(FRotator(Pitch, SunYaw, 0.0f));
		if (UDirectionalLightComponent* DLC = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
		{
			if (ElevDeg > 0.f)
			{
				DLC->SetIntensity(FMath::Lerp(0.18f, 9.5f, FMath::Pow(SunAlpha, 0.72f)));
				DLC->SetLightColor(FMath::Lerp(FLinearColor(1.0f, 0.34f, 0.12f), FLinearColor(1.0f, 0.96f, 0.90f), SunAlpha));
			}
			else
			{
				// Ruthless dark Nevada night: cut sun light completely to 0 once below horizon!
				DLC->SetIntensity(FMath::Lerp(0.12f, 0.0f, NightAlpha));
				DLC->SetLightColor(FLinearColor(0.38f, 0.44f, 0.72f));
			}
		}
	}

	if (ASkyLight* Sky = SkyLightActor.Get())
	{
		if (USkyLightComponent* SLC = Sky->GetLightComponent())
		{
			const float SkyIntensity = (ElevDeg > 0.f)
				? FMath::Lerp(0.09f, 1.05f, SunAlpha)
				: FMath::Lerp(0.09f, 0.004f, NightAlpha);
			SLC->SetIntensity(SkyIntensity);
			if (bForceSkyRecapture || FMath::Abs(NightAlpha - LastSkyRecaptureNight) >= 0.06f)
			{
				LastSkyRecaptureNight = NightAlpha;
				SLC->RecaptureSky();
			}
		}
	}

	if (AExponentialHeightFog* Fog = FogActor.Get())
	{
		if (UExponentialHeightFogComponent* FC = Fog->GetComponent())
		{
			const FLinearColor FogCol = (ElevDeg > 0.f)
				? FMath::Lerp(FLinearColor(0.032f, 0.024f, 0.042f), FLinearColor(0.32f, 0.40f, 0.56f), SunAlpha)
				: FMath::Lerp(FLinearColor(0.025f, 0.018f, 0.032f), FLinearColor(0.0002f, 0.0003f, 0.0007f), NightAlpha);
			FC->SetFogInscatteringColor(FogCol);
			FC->SetFogDensity(FMath::Lerp(0.000055f, 0.000018f, NightAlpha));
		}
	}

	if (StarDomeMID)
	{
		StarDomeMID->SetScalarParameterValue(TEXT("NightFactor"), NightAlpha);
	}
}

void AVVNevadaWorld::UpdateDayNightCycle(float DeltaSeconds, const FVector& CamLoc)
{
	SolarHours += (double(DeltaSeconds) * 24.0) / FMath::Max(60.f, DayLengthSeconds);
	while (SolarHours >= 24.0) SolarHours -= 24.0;
	while (SolarHours < 0.0) SolarHours += 24.0;

	if (AStaticMeshActor* Dome = StarDomeActor.Get())
	{
		Dome->SetActorLocation(CamLoc);
	}
	RefreshLighting(false);
}

void AVVNevadaWorld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bReady) return;
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		FVector CamLoc = FVector(RegionInfo.Spawn, 200.0);
		FRotator CamRot(0.0, RegionInfo.SpawnYaw, 0.0);
		PC->GetPlayerViewPoint(CamLoc, CamRot);
		APawn* Pawn = PC->GetPawn();
		const FVector Pos = Pawn ? Pawn->GetActorLocation() : CamLoc;
		const FVector Vel = Pawn ? Pawn->GetVelocity() : FVector::ZeroVector;

		const bool bNDown = PC->IsInputKeyDown(EKeys::N);
		if (bNDown && !bNightKeyWasDown)
		{
			if (SolarHours < 17.5) SolarHours = 18.28;
			else if (SolarHours < 20.5) SolarHours = 23.50;
			else SolarHours = 15.25;
			RefreshLighting(true);
		}
		bNightKeyWasDown = bNDown;

		UpdateDayNightCycle(DeltaSeconds, CamLoc);
		UpdateTiles(Pos, Vel);
		UpdateDistantRoads(Pos, CamRot.Vector());
		if (Pawn) KeepPawnInCoverage(*Pawn);
	}
}

void AVVNevadaWorld::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bDistantRoadReading) DistantRoadRead.Wait();
	ActiveNevadaWorlds.Remove(GetWorld());
	Super::EndPlay(EndPlayReason);
}
