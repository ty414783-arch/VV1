#pragma once

#include "CoreMinimal.h"
#include "VVFloraSpecies.h"

class AVVNevadaWorld;

/**
 * Deterministic vegetation scatter: decides WHICH species grow WHERE in one chunk.
 *
 * Data-only, no engine objects, no tick. Given a chunk coordinate it returns a flat list
 * of instance requests; the streaming code turns those into HISM instances.
 *
 * Why this replaces the old scatter: the previous routine scattered 240 trees, 180 small
 * palms, 540 understory and 1800 grass per 400 m chunk with the same mix everywhere, then
 * doubled the grass next to roads. It had no concept of biome, so the Everglades marsh,
 * the pine flatwoods and the mangrove coast all looked like the same generic jungle, and
 * the density could not be tuned per zone. Here every request comes from a species whose
 * EZone matches the biome weights at that point, so a marsh chunk gets sawgrass and a
 * flatwoods chunk gets palmetto and pine.
 *
 * Determinism matters: the same chunk must produce the same plants every time it streams
 * in, otherwise the world reshuffles as the player drives. All randomness comes from a
 * hash of (chunk, species, index).
 */

namespace VVFlora
{
	/** One plant to spawn. Position is world space, in cm. */
	struct FInstanceRequest
	{
		int32 SpeciesIndex = INDEX_NONE;
		FVector Location = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		FVector Scale = FVector::OneVector;

		/** Colour jitter in 0..1, consumed as instance custom data by the material. */
		float Tint = 0.5f;

		/** True if this instance sits in standing water (drives the wet/lit material variant). */
		bool bInWater = false;
	};

	/** Tunables, set from the quality preset. */
	struct FScatterParams
	{
		const AVVNevadaWorld* Region = nullptr;
		bool bRegionalDistant = false;

		/** Global multiplier on every species' PerChunk. */
		float DensityScale = 1.0f;

		/** Global multiplier on draw distances, applied when instances are submitted. */
		float DistanceScale = 1.0f;

		/** Chunk edge length in cm. */
		float ChunkSizeCm = 40000.f;

		/** Minimum biome weight before a species of that zone is considered at all. */
		float ZoneWeightThreshold = 0.18f;

		/** 0..1: how far the player is from the world origin, used to thin far chunks. */
		float FarChunkDensityFalloff = 0.55f;

		/** Hard cap on requests per chunk, as a safety rail against a bad species table. */
		int32 MaxPerChunk = 6000;
	};

	/** Biome weights used to pick zones, mirrors FBiomeSample without the engine types. */
	struct FZoneWeights
	{
		float EvergladesMarsh = 0.f;
		float BigCypressSwamp = 0.f;
		float PineFlatwoods = 0.f;
		float HardwoodHammock = 0.f;
		float MangroveCoast = 0.f;
		float AtlanticBeach = 0.f;
		float GulfBeach = 0.f;
		float FloridaKeys = 0.f;
		float LakeShore = 0.f;
		float CanalVerge = 0.f;

		float Get(EZone Zone) const;
		void Normalize();
		float Sum() const;
	};

	/**
	 * Scatter one chunk.
	 *
	 * OutRequests is appended to, not cleared, so several chunks can be gathered into one
	 * buffer. OutSkipped counts species that produced nothing (missing asset, wrong zone,
	 * zero weight) so the caller can log which species are dead weight.
	 */
	void ScatterChunk(
		const FIntPoint& ChunkCoord,
		const FScatterParams& Params,
		TArray<FInstanceRequest>& OutRequests,
		int32* OutSkipped = nullptr);

	/** Deterministic 0..1 hash of a chunk coordinate and a salt, matching the old Hash2D. */
	uint32 Hash3D(int32 A, int32 B, uint32 Salt);

	/** Deterministic float 0..1 from the same hash. */
	float HashFloat3D(int32 A, int32 B, uint32 Salt);

	/** Human-readable one-line summary of what a chunk would contain, for verification. */
	FString DescribeChunk(const FIntPoint& ChunkCoord, const FScatterParams& Params);
}
