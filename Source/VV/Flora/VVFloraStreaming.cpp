#include "VVFloraStreaming.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Nevada/VVNevadaWorld.h"

AVVFloraStreaming::AVVFloraStreaming()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("FloraRoot"));
	RootComponent = SceneRoot;

	// The root must be Static: the HISM components this actor owns are Static mobility, and
	// a Static child cannot attach to a Movable parent. The actor is spawned at runtime but
	// never moves, so Static is correct and avoids "cannot attach to non-static" spam plus
	// the components silently failing to register.
	SceneRoot->SetMobility(EComponentMobility::Static);
	SetActorEnableCollision(false);
}

void AVVFloraStreaming::SetQuality(float InDensityScale, float InDistanceScale, int32 InViewCells)
{
	DensityScale = FMath::Clamp(InDensityScale, 0.05f, 2.f);
	DistanceScale = FMath::Clamp(InDistanceScale, 0.1f, 2.f);
	ViewCells = FMath::Clamp(InViewCells, 1, 12);
}

void AVVFloraStreaming::BeginPlay()
{
	Super::BeginPlay();
	InitializeSync();
}

void AVVFloraStreaming::InitializeSync()
{
	// The game mode calls this before the player spawns (so collision and the nearest
	// vegetation exist on frame one) and BeginPlay calls it again when the actor starts.
	// Without this guard the whole world was built twice: 2x the components, 2x the
	// instances, 2x the build time, and two overlapping copies of every plant.
	if (bInitialized)
	{
		return;
	}
	bInitialized = true;
	const bool bRegional = AVVNevadaWorld::FindActive(GetWorld()) != nullptr;
	if (bRegional)
	{
		CellSizeCm = VVNevadaData::TileSizeCm;
		ViewCells = FMath::Clamp(ViewCells + 2, 5, 11);
		DistanceScale = FMath::Max(DistanceScale, 1.45f);
	}

	const int32 SpeciesCount = bRegional ? VVFlora::NumStreamedSpecies : VVFlora::NumSpecies;
	SpeciesMeshes.SetNum(SpeciesCount);
	MeshResolved.Init(false, SpeciesCount);

	// Preload every species mesh up front. Loading inside a cell build would hitch while
	// driving, and the whole point of this class is to remove those hitches.
	if (!bRegional)
	{
		for (int32 Index = 0; Index < SpeciesCount; ++Index)
		{
			ResolveMesh(Index);
		}
	}

	const FVector Origin = GetActorLocation();
	RebuildAround(Origin);

	UE_LOG(LogTemp, Display, TEXT("VVFlora: initialized, %d components, %d instances, %d species bound"),
		GetComponentCount(), LiveInstanceCount, SpeciesCount);
}

void AVVFloraStreaming::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (TPair<FCellKey, FCell>& Pair : Components)
	{
		if (Pair.Value.Comp)
		{
			Pair.Value.Comp->DestroyComponent();
		}
	}
	Components.Reset();
	LiveCells.Reset();
	DistantCells.Reset();
	OverviewCells.Reset();
	LiveInstanceCount = 0;
	Super::EndPlay(EndPlayReason);
}

UStaticMesh* AVVFloraStreaming::ResolveMesh(int32 SpeciesIndex)
{
	if (!MeshResolved.IsValidIndex(SpeciesIndex))
	{
		return nullptr;
	}
	if (MeshResolved[SpeciesIndex])
	{
		return SpeciesMeshes[SpeciesIndex];
	}

	MeshResolved[SpeciesIndex] = true;
	const VVFlora::FSpecies& Species = VVFlora::StreamedSpecies(SpeciesIndex);
	const TCHAR* Path = Species.AssetPath;
	if (!Path[0])
	{
		return nullptr;
	}
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Path);
	SpeciesMeshes[SpeciesIndex] = Mesh;

	if (!Mesh && !ReportedMissing.Contains(SpeciesIndex))
	{
		ReportedMissing.Add(SpeciesIndex);
		UE_LOG(LogTemp, Warning, TEXT("VVFlora: species '%s' has no asset at %s (skipped)"),
			Species.Id, Path);
	}
	return Mesh;
}

UMaterialInterface* AVVFloraStreaming::ResolveMaterial(int32 SpeciesIndex)
{
	// The mesh's own material is authoritative; species-level overrides can come later.
	if (UStaticMesh* Mesh = SpeciesMeshes.IsValidIndex(SpeciesIndex) ? SpeciesMeshes[SpeciesIndex] : nullptr)
	{
		return Mesh->GetMaterial(0);
	}
	return nullptr;
}

FIntPoint AVVFloraStreaming::WorldToCell(const FVector& WorldPos) const
{
	return FIntPoint(
		FMath::FloorToInt(WorldPos.X / CellSizeCm),
		FMath::FloorToInt(WorldPos.Y / CellSizeCm));
}

bool AVVFloraStreaming::IsCellInRange(const FIntPoint& Cell, const FIntPoint& Centre) const
{
	return FMath::Abs(Cell.X - Centre.X) <= ViewCells
		&& FMath::Abs(Cell.Y - Centre.Y) <= ViewCells;
}

void AVVFloraStreaming::BuildCell(int32 CellX, int32 CellY)
{
	const FIntPoint CellKey(CellX, CellY);
	VVFlora::FScatterParams Params;
	Params.Region = AVVNevadaWorld::FindActive(GetWorld());
	Params.DensityScale = Params.Region ? FMath::Clamp(DensityScale * 1.58f, .52f, 1.4f) : DensityScale;
	Params.DistanceScale = DistanceScale;
	Params.ChunkSizeCm = CellSizeCm;
	if (Params.Region) Params.MaxPerChunk = 16000;
	const FVector CellCentre((CellX + 0.5f) * CellSizeCm, (CellY + 0.5f) * CellSizeCm, 0.f);
	VVNevadaData::FSample Ground;
	bool bOverview = false;
	if (Params.Region)
	{
		const FIntPoint Delta = CellKey - LastCentreCell;
		const int32 DetailRadius = DistantCells.Contains(CellKey) ? 3 : 4;
		bOverview = !Params.Region->TrySample(FVector2D(CellCentre), Ground);
		Params.bRegionalDistant = FMath::Max(FMath::Abs(Delta.X), FMath::Abs(Delta.Y)) > DetailRadius
			|| bOverview;
	}
	if (LiveCells.Contains(CellKey))
	{
		if (Params.bRegionalDistant == DistantCells.Contains(CellKey) && bOverview == OverviewCells.Contains(CellKey)) return;
		ReleaseCell(CellX, CellY);
	}
	if (Params.bRegionalDistant) DistantCells.Add(CellKey);
	if (bOverview) OverviewCells.Add(CellKey);

	TArray<VVFlora::FInstanceRequest> Requests;
	int32 Skipped = 0;
	VVFlora::ScatterChunk(FIntPoint(CellX, CellY), Params, Requests, &Skipped);

	if (Requests.IsEmpty())
	{
		LiveCells.Add(CellKey);
		return;
	}

	// Group requests by MESH, not by species. Several species deliberately share one mesh
	// (live oak and laurel oak are both the broadleaf canopy; sabal and royal palm share the
	// royal palm; saw palmetto and keys thatch share the fan palm), so keying by species
	// created duplicate components drawing the same mesh in the same cell. Keying by mesh
	// lets the renderer batch them and cuts the component count substantially.
	TMap<UStaticMesh*, TArray<const VVFlora::FInstanceRequest*>> ByMesh;
	for (const VVFlora::FInstanceRequest& Req : Requests)
	{
		UStaticMesh* Mesh = ResolveMesh(Req.SpeciesIndex);
		if (Mesh)
		{
			ByMesh.FindOrAdd(Mesh).Add(&Req);
		}
	}

	int32 MeshSlot = 0;
	for (TPair<UStaticMesh*, TArray<const VVFlora::FInstanceRequest*>>& Pair : ByMesh)
	{
		UStaticMesh* Mesh = Pair.Key;

		// One component can only have one draw window and one shadow setting, so take the
		// widest range and the "most demanding" flags among the species sharing this mesh.
		float FarEnd = 0.f;
		bool bCastShadow = false;
		bool bCollidable = false;
		for (const VVFlora::FInstanceRequest* Req : Pair.Value)
		{
			const VVFlora::FSpecies& Sp = VVFlora::StreamedSpecies(Req->SpeciesIndex);
			const float Range = Params.Region && Sp.Habit == VVFlora::EHabit::Grass ? 38500.f : Sp.FarEndCm;
			FarEnd = FMath::Max(FarEnd, Range);
			bCastShadow |= Sp.bCastShadow;
			bCollidable |= Sp.bCollidable;
		}

		UHierarchicalInstancedStaticMeshComponent* Comp =
			NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
		Comp->SetupAttachment(RootComponent);
		Comp->SetStaticMesh(Mesh);
		Comp->SetMobility(EComponentMobility::Static);
		Comp->SetCollisionEnabled(bCollidable
			? ECollisionEnabled::QueryAndPhysics
			: ECollisionEnabled::NoCollision);
		Comp->SetCanEverAffectNavigation(false);
		Comp->SetCastShadow(bCastShadow);
		Comp->bAffectDistanceFieldLighting = false;
		Comp->bUseGpuLodSelection = true;

		// Keep 3D scanned cliffs visible across 2.5-4.0 km! Keep scrub crisp well beyond 400 m.
		const bool bGiantCliff = FarEnd >= 180000.f;
		const int32 EndCm = bGiantCliff ? FMath::RoundToInt(FarEnd * (Params.Region ? 1.25f : 1.f))
			: FMath::RoundToInt(FMath::Max(FarEnd, 32000.f) * DistanceScale);
		Comp->SetCullDistances(0, EndCm);

		const float LodScale = bGiantCliff ? 1.0f : (Params.Region && FarEnd >= 45000.f ? .75f : .45f);
		Comp->SetLODDistanceScale(FMath::Clamp(LodScale / FMath::Max(0.25f, DistanceScale), 0.25f, 1.f));

		// Wind only within 58 m; past that the vertex shader cost is not paid.
		Comp->WorldPositionOffsetDisableDistance = 5800;

		// Instance custom data carries the per-instance tint so a stand of one species does
		// not look cloned. The material reads it; a mesh without the node ignores it.
		Comp->NumCustomDataFloats = 1;

		Comp->RegisterComponent();

		TArray<FTransform> Transforms;
		TArray<float> CustomData;
		Transforms.Reserve(Pair.Value.Num());
		CustomData.Reserve(Pair.Value.Num());
		for (const VVFlora::FInstanceRequest* Req : Pair.Value)
		{
			Transforms.Add(FTransform(Req->Rotation, Req->Location, Req->Scale));
			CustomData.Add(Req->Tint);
		}

		Comp->AddInstances(Transforms, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true);
		for (int32 i = 0; i < CustomData.Num(); ++i)
		{
			Comp->SetCustomDataValue(i, 0, CustomData[i], false);
		}

		FCell& Cell = Components.Add(FCellKey{ CellX, CellY, MeshSlot++ });
		Cell.Comp = Comp;
		Cell.InstanceCount = Transforms.Num();
		Cell.Centre = CellCentre;
		LiveInstanceCount += Transforms.Num();
	}

	LiveCells.Add(CellKey);
}

void AVVFloraStreaming::ReleaseCell(int32 CellX, int32 CellY)
{
	const FIntPoint CellKey(CellX, CellY);
	if (!LiveCells.Contains(CellKey))
	{
		return;
	}

	// Components for this cell are keyed by (cell, mesh slot); walk every slot that could
	// exist and drop the ones that do.
	TArray<FCellKey> ToRemove;
	for (const TPair<FCellKey, FCell>& Pair : Components)
	{
		if (Pair.Key.CellX == CellX && Pair.Key.CellY == CellY)
		{
			ToRemove.Add(Pair.Key);
		}
	}
	for (const FCellKey& Key : ToRemove)
	{
		FCell Removed;
		if (Components.RemoveAndCopyValue(Key, Removed))
		{
			if (Removed.Comp)
			{
				LiveInstanceCount -= Removed.InstanceCount;
				// Destroying the component is cheaper and safer than removing instances one
				// by one: HISM has no incremental tree rebuild, so per-instance removal
				// forces a full rebuild anyway.
				Removed.Comp->DestroyComponent();
			}
		}
	}
	LiveCells.Remove(CellKey);
	DistantCells.Remove(CellKey);
	OverviewCells.Remove(CellKey);
}

void AVVFloraStreaming::RebuildAround(const FVector& WorldPos)
{
	LastCentreCell = WorldToCell(WorldPos);

	// Build the ring that contains the player first, then outward, so the nearest plants
	// exist before the far ones and a slow build never leaves a hole around the camera.
	TArray<FIntPoint> Wanted;
	Wanted.Reserve((2 * ViewCells + 1) * (2 * ViewCells + 1));
	for (int32 dx = -ViewCells; dx <= ViewCells; ++dx)
	{
		for (int32 dy = -ViewCells; dy <= ViewCells; ++dy)
		{
			Wanted.Add(FIntPoint(LastCentreCell.X + dx, LastCentreCell.Y + dy));
		}
	}
	Wanted.Sort([this](const FIntPoint& A, const FIntPoint& B)
	{
		const float DA = FVector2D::DistSquared(FVector2D(A.X, A.Y), FVector2D(LastCentreCell.X, LastCentreCell.Y));
		const float DB = FVector2D::DistSquared(FVector2D(B.X, B.Y), FVector2D(LastCentreCell.X, LastCentreCell.Y));
		return DA < DB;
	});

	const bool bNevada = AVVNevadaWorld::FindActive(GetWorld()) != nullptr;
	int32 RegionalBuildBudget = 12;
	for (const FIntPoint& Cell : Wanted)
	{
		if (bNevada && !LiveCells.Contains(Cell)
			&& FVector2D::DistSquared(FVector2D(Cell), FVector2D(LastCentreCell)) > 9.0
			&& RegionalBuildBudget-- <= 0) break;
		BuildCell(Cell.X, Cell.Y);
	}

	// Release anything now out of range.
	TArray<FIntPoint> ToRelease;
	for (const FIntPoint& Live : LiveCells)
	{
		if (!IsCellInRange(Live, LastCentreCell))
		{
			ToRelease.Add(Live);
		}
	}
	for (const FIntPoint& Cell : ToRelease)
	{
		ReleaseCell(Cell.X, Cell.Y);
	}
}

void AVVFloraStreaming::UpdateStreaming(const FVector& ViewerPos, bool bForce)
{
	const FIntPoint Centre = WorldToCell(ViewerPos);
	if (!bForce && Centre == LastCentreCell)
	{
		return;
	}
	RebuildAround(ViewerPos);
}

void AVVFloraStreaming::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const float Now = World->GetTimeSeconds();
	if (Now < NextStreamTime)
	{
		return;
	}
	NextStreamTime = Now + StreamIntervalSeconds;

	APlayerController* PC = World->GetFirstPlayerController();
	if (!PC)
	{
		return;
	}
	if (AVVNevadaWorld::FindActive(World))
	{
		if (const APawn* Pawn = PC->GetPawn())
		{
			UpdateStreaming(Pawn->GetActorLocation(), true);
		}
		return;
	}
	FVector ViewPos = FVector::ZeroVector;
	FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewPos, ViewRot);

	UpdateStreaming(ViewPos, false);
}

FString AVVFloraStreaming::GetStats() const
{
	return FString::Printf(TEXT("flora cells=%d comps=%d instances=%d view=%d cell=%.0fm density=%.2f dist=%.2f"),
		LiveCells.Num(), Components.Num(), LiveInstanceCount, ViewCells,
		CellSizeCm / 100.f, DensityScale, DistanceScale);
}
