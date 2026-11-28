#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VVFloraSpecies.h"
#include "VVFloraScatter.h"
#include "VVFloraStreaming.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;

/**
 * Vegetation streaming: turns FInstanceRequest lists into chunked HISM components.
 *
 * Why chunked HISM instead of the old flat ISM pools:
 *
 * The old world kept ONE UInstancedStaticMeshComponent per mesh type, with instances
 * spread over a 2 km grid. A component's bounds then covered 2 km, so frustum culling
 * and HZB occlusion could never reject it: every frame submitted every instance of every
 * pool. Measured, that was 82% of the frame (63.4 ms with the flora, 11.6 ms without).
 *
 * Here the unit of rendering is (species x spatial cell). A cell is ~128 m, so a component
 * holds a few dozen to a few hundred instances and its bounds are small enough that the
 * renderer can actually cull it. HISM also builds a cluster tree, which gives per-cluster
 * CPU culling and makes foliage.MinimumScreenSize live (it is read by
 * HierarchicalInstancedStaticMesh, not by the Foliage plugin, and plain ISM passes
 * InstancedLODRange=0 so the per-instance test is skipped entirely).
 *
 * This actor owns no assets and does no scatter maths itself; it asks VVFlora::ScatterChunk
 * what goes in a cell and builds components from the answer.
 */
UCLASS()
class VV_API AVVFloraStreaming : public AActor
{
	GENERATED_BODY()

public:
	AVVFloraStreaming();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Called by the game mode before the player spawns, so collision exists immediately. */
	void InitializeSync();

	/** Force a full rebuild around a position; used after a teleport or respawn. */
	void RebuildAround(const FVector& WorldPos);

	/** Current statistics, for the HUD and for verification logs. */
	FString GetStats() const;

	/** Number of live instances across all components. */
	int32 GetLiveInstanceCount() const { return LiveInstanceCount; }

	/** Number of live components. */
	int32 GetComponentCount() const { return Components.Num(); }

	/** Quality knobs, applied from the preset before InitializeSync. */
	void SetQuality(float InDensityScale, float InDistanceScale, int32 InViewCells);

protected:
	/** One spatial cell of vegetation, for one species. */
	struct FCellKey
	{
		int32 CellX = 0;
		int32 CellY = 0;
		int32 Species = 0;

		bool operator==(const FCellKey& Other) const
		{
			return CellX == Other.CellX && CellY == Other.CellY && Species == Other.Species;
		}

		friend uint32 GetTypeHash(const FCellKey& Key)
		{
			return HashCombine(HashCombine(::GetTypeHash(Key.CellX), ::GetTypeHash(Key.CellY)),
				::GetTypeHash(Key.Species));
		}
	};

	/** A built cell. */
	struct FCell
	{
		UPROPERTY(Transient)
		TObjectPtr<UHierarchicalInstancedStaticMeshComponent> Comp;

		int32 InstanceCount = 0;
		FVector Centre = FVector::ZeroVector;
	};

	/** Load the mesh for a species once; returns null if the asset is missing. */
	UStaticMesh* ResolveMesh(int32 SpeciesIndex);
	UMaterialInterface* ResolveMaterial(int32 SpeciesIndex);

	/** Build every species present in one cell. */
	void BuildCell(int32 CellX, int32 CellY);

	/** Destroy one cell's components. */
	void ReleaseCell(int32 CellX, int32 CellY);

	/** Cell coordinate from a world position. */
	FIntPoint WorldToCell(const FVector& WorldPos) const;

	/** True if the cell is inside the current view radius. */
	bool IsCellInRange(const FIntPoint& Cell, const FIntPoint& Centre) const;

	/** Recompute which cells should exist; called on a timer, not every frame. */
	void UpdateStreaming(const FVector& ViewerPos, bool bForce);

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> SceneRoot;

	/** Loaded meshes, indexed by species. Null entries are documented gaps. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMesh>> SpeciesMeshes;

	/** True once ResolveMesh has been attempted, so a miss is not retried every cell. */
	TArray<bool> MeshResolved;

	/** Live cells keyed by (cell, species). */
	TMap<FCellKey, FCell> Components;

	/** Cells whose components exist, so a release can walk them without the map. */
	TSet<FIntPoint> LiveCells;
	TSet<FIntPoint> DistantCells;
	TSet<FIntPoint> OverviewCells;

	FIntPoint LastCentreCell = FIntPoint(MAX_int32, MAX_int32);
	float NextStreamTime = 0.f;
	int32 LiveInstanceCount = 0;

	/** Tunables. */
	float DensityScale = 1.f;
	float DistanceScale = 1.f;
	int32 ViewCells = 2;

	/**
	 * Cell edge in cm.
	 *
	 * 400 m matches the terrain chunk, so one vegetation cell maps to one ground chunk and
	 * the scatter maths is shared. It also keeps the component count sane: at 128 m cells a
	 * 4-cell radius produced 2131 HISM components holding ~14 instances each, which is a
	 * draw-call disaster. At 400 m the same world is ~25 cells, so each component holds a
	 * few hundred instances and the renderer can actually batch them.
	 */
	float CellSizeCm = 40000.f;
	float StreamIntervalSeconds = 0.35f;

	/** Set once the world has been built; guards against the double init described above. */
	bool bInitialized = false;

	/** Species that were skipped because their asset is missing, logged once. */
	TSet<int32> ReportedMissing;
};
