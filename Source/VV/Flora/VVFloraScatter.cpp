#include "VVFloraScatter.h"

#include "VVFloridaGeo.h"
#include "World/VVWorldSurface.h"
#include "Nevada/VVNevadaWorld.h"

namespace VVFlora
{
	// ---------------------------------------------------------------- hashing

	uint32 Hash3D(int32 A, int32 B, uint32 Salt)
	{
		uint32 H = static_cast<uint32>(A) * 374761393u
			^ static_cast<uint32>(B) * 668265263u
			^ Salt * 2246822519u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}

	float HashFloat3D(int32 A, int32 B, uint32 Salt)
	{
		return static_cast<float>(Hash3D(A, B, Salt) & 0xFFFFu) / 65535.f;
	}

	// ---------------------------------------------------------------- weights

	float FZoneWeights::Get(EZone Zone) const
	{
		switch (Zone)
		{
		case EZone::EvergladesMarsh: return EvergladesMarsh;
		case EZone::BigCypressSwamp: return BigCypressSwamp;
		case EZone::PineFlatwoods:   return PineFlatwoods;
		case EZone::HardwoodHammock: return HardwoodHammock;
		case EZone::MangroveCoast:   return MangroveCoast;
		case EZone::AtlanticBeach:   return AtlanticBeach;
		case EZone::GulfBeach:       return GulfBeach;
		case EZone::FloridaKeys:     return FloridaKeys;
		case EZone::LakeShore:       return LakeShore;
		case EZone::CanalVerge:      return CanalVerge;
		default:                     return 0.f;
		}
	}

	float FZoneWeights::Sum() const
	{
		float Total = 0.f;
		for (uint8 i = 0; i < static_cast<uint8>(EZone::Count); ++i)
		{
			Total += Get(static_cast<EZone>(i));
		}
		return Total;
	}

	void FZoneWeights::Normalize()
	{
		const float Total = Sum();
		if (Total <= KINDA_SMALL_NUMBER)
		{
			return;
		}
		const float Inv = 1.f / Total;
		EvergladesMarsh *= Inv;
		BigCypressSwamp *= Inv;
		PineFlatwoods *= Inv;
		HardwoodHammock *= Inv;
		MangroveCoast *= Inv;
		AtlanticBeach *= Inv;
		GulfBeach *= Inv;
		FloridaKeys *= Inv;
		LakeShore *= Inv;
		CanalVerge *= Inv;
	}

	namespace
	{
		using VVNevadaData::FSample;

		void AddRegionalInstance(TArray<FInstanceRequest>& Out, int32 SpeciesIndex, const FVector2D& Position,
			const FSample& Ground, float Yaw, float Scale, float HeightScale, float SinkCm = 5.f, float PitchDeg = 0.f)
		{
			FInstanceRequest& Request = Out.AddDefaulted_GetRef();
			Request.SpeciesIndex = SpeciesIndex;
			Request.Location = FVector(Position, Ground.GroundCm - SinkCm);
			Request.Rotation = FRotator(PitchDeg, Yaw, 0.);
			Request.Scale = FVector(Scale, Scale, Scale * HeightScale);
			Request.Tint = FMath::Fmod(FMath::Abs(Yaw) / 360.f, 1.f);
			Request.bInWater = Ground.Water != 0;
		}

		void ScatterRegional(const FIntPoint& Cell, const FScatterParams& Params, TArray<FInstanceRequest>& Out)
		{
			const AVVNevadaWorld& Region = *Params.Region;
			const double Size = Params.ChunkSizeCm;
			const FVector2D Origin = FVector2D(Cell) * Size;
			const int32 Initial = Out.Num();

			auto EstimateSlope = [&](const FVector2D& Pos, double BaseZ, FVector2D& OutDownhill) -> float
			{
				FSample SX0, SX1, SY0, SY1;
				const double D = 450.0;
				const double GX0 = Region.TryOverviewSample(Pos - FVector2D(D, 0), SX0) ? SX0.GroundCm : BaseZ;
				const double GX1 = Region.TryOverviewSample(Pos + FVector2D(D, 0), SX1) ? SX1.GroundCm : BaseZ;
				const double GY0 = Region.TryOverviewSample(Pos - FVector2D(0, D), SY0) ? SY0.GroundCm : BaseZ;
				const double GY1 = Region.TryOverviewSample(Pos + FVector2D(0, D), SY1) ? SY1.GroundCm : BaseZ;
				const float DzDx = float((GX1 - GX0) / (2.0 * D));
				const float DzDy = float((GY1 - GY0) / (2.0 * D));
				OutDownhill = FVector2D(-DzDx, -DzDy);
				return OutDownhill.Size();
			};

			const int32 ShrubSide = FMath::Max(1, FMath::RoundToInt(Size / 510.));
			const double ShrubStep = Size / ShrubSide;
			for (int32 Row = 0; Row < ShrubSide && Out.Num() - Initial < Params.MaxPerChunk; ++Row)
			{
				for (int32 Col = 0; Col < ShrubSide && Out.Num() - Initial < Params.MaxPerChunk; ++Col)
				{
					const FIntPoint Plot = Cell * ShrubSide + FIntPoint(Col, Row);
					const auto Random = [&](uint32 Salt) { return HashFloat3D(Plot.X, Plot.Y, Salt); };
					const FVector2D Position = Origin + FVector2D(Col + .15 + .70 * Random(111),
						Row + .15 + .70 * Random(113)) * ShrubStep;
					if (Params.bRegionalDistant && Random(109) >= .48f) continue;
					FSample Ground;
					if (!Region.TryOverviewSample(Position, Ground) || Ground.Water != 0 || Ground.Biome == 7 || Ground.Biome == 8)
					{
						continue;
					}

					const VVFloridaGeo::FRoadQuery Road = VVWorldSurface::Road(&Region, Position.X, Position.Y, 9500.);
					if (Road.bValid && Road.Dist < Road.HalfWidth + 320.)
					{
						continue;
					}

					FVector2D Downhill;
					const float Slope = EstimateSlope(Position, Ground.GroundCm, Downhill);
					const float Patch = VVFloridaGeo::SmoothStep01(
						VVFloridaGeo::ValueNoise2D(Position.X / 4800., Position.Y / 4800.));

					// Exposed rock only on lower sandstone walls. Keep the range silhouette continuous.
					if (!Params.bRegionalDistant && Ground.Biome == 3 && Slope >= .55f
						&& (!Road.bValid || Road.Dist > Road.HalfWidth + 2550.0))
					{
						if (Random(123) < .017f * Params.DensityScale)
						{
							const int32 CliffIdx = 7 + FMath::Min(2, int32(Random(125) * 3.f));
							if (CliffIdx < NumRegionalTrees)
							{
								const FSpecies& CliffSpec = GRegionalTrees[CliffIdx].Species;
								const float Scale = FMath::Lerp(CliffSpec.MinScale, CliffSpec.MaxScale, Random(131));
								const float DownYaw = FMath::RadiansToDegrees(FMath::Atan2(Downhill.Y, Downhill.X))
									+ (Random(137) - 0.5f) * 55.f;
								const float Sink = CliffSpec.MatureHeightCm * Scale * .54f;
								AddRegionalInstance(Out, NumSpecies + CliffIdx, Position, Ground, DownYaw, Scale,
									FMath::Lerp(.76f, 1.05f, Random(139)), Sink, -10.f);
							}
						}
						continue;
					}

					if (Slope > .52f || (Params.bRegionalDistant && Ground.GroundCm > 9700.0)) continue;

					int32 TreeIdx = INDEX_NONE;
					if (Ground.Biome == 5 && Ground.GroundCm > 15000.0)
					{
						if (Random(121) < 0.28f * Patch * Params.DensityScale)
						{
							TreeIdx = 0; // nv_sierrapine on high alpine peaks ONLY!
						}
					}
					else
					{
						const float Roll = Random(121);
						const float Cover = Ground.Biome == 3 ? .24f : .44f;
						const float Cluster = FMath::Lerp(.25f, 1.65f, Patch);
						if (Roll < Cover * Params.DensityScale * Cluster)
						{
							TreeIdx = 1 + FMath::Min(3, int32(Random(129) * 4.f));
						}
						else if (!Params.bRegionalDistant && Random(135) < .025f
							&& (!Road.bValid || Road.Dist > Road.HalfWidth + 2400.))
						{
							TreeIdx = 5 + (Random(133) < 0.5f ? 0 : 1); // Small low field stones >= 24m from road!
						}
					}

					if (TreeIdx == INDEX_NONE || TreeIdx >= NumRegionalTrees) continue;
					const FSpecies& Species = GRegionalTrees[TreeIdx].Species;
					const float Scale = FMath::Lerp(Species.MinScale, Species.MaxScale, Random(131));
					AddRegionalInstance(Out, NumSpecies + TreeIdx, Position, Ground, Random(137) * 360.f, Scale, 1.f, 6.f);
				}
			}

			if (Params.bRegionalDistant) return;

			// =========================================================================
			// PASS 2: Golden-Blonde Dry Nevada Bunchgrass & Low Sagebrush Steppe
			// =========================================================================
			const int32 SteppeSide = FMath::Max(1, FMath::RoundToInt(Size / 285.));
			const double SteppeStep = Size / SteppeSide;
			for (int32 Row = 0; Row < SteppeSide && Out.Num() - Initial < Params.MaxPerChunk; ++Row)
			{
				for (int32 Col = 0; Col < SteppeSide && Out.Num() - Initial < Params.MaxPerChunk; ++Col)
				{
					const FIntPoint Plot = Cell * SteppeSide + FIntPoint(Col, Row);
					const auto Random = [&](uint32 Salt) { return HashFloat3D(Plot.X, Plot.Y, Salt); };
					const FVector2D Position = Origin + FVector2D(Col + .08 + .84 * Random(211),
						Row + .08 + .84 * Random(213)) * SteppeStep;
					FSample Ground;
					if (!Region.TrySample(Position, Ground) || Ground.Water != 0 || Ground.Biome == 7 || Ground.Biome == 8)
					{
						continue;
					}
					const VVFloridaGeo::FRoadQuery Road = VVWorldSurface::Road(&Region, Position.X, Position.Y, 2200.);
					if (Road.bValid && Road.Dist < Road.HalfWidth + 255.)
					{
						continue; // Keep asphalt & 2.4m gravel shoulder 100% clean!
					}
					FVector2D Downhill;
					if (EstimateSlope(Position, Ground.GroundCm, Downhill) > 0.40f) continue;

					const float Patch = VVFloridaGeo::ValueNoise2D(Position.X / 2600. + 60., Position.Y / 2600.);
					// Slightly richer golden grass fringe right along the outer highway verge (like Photo 3!)
					const bool bRoadVerge = Road.bValid && Road.Dist < Road.HalfWidth + 1400.;
					const float Cover = (bRoadVerge ? .82f : FMath::Lerp(.15f, .59f, Patch)) * Params.DensityScale;
					if (Random(217) >= Cover) continue;

					// 62% golden-blonde dry Nevada bunchgrass (0..3), 38% 3D sagebrush/rabbitbrush (4..6)
					const int32 GIdx = (Random(225) < (bRoadVerge ? 0.74f : 0.60f))
						? FMath::Min(3, int32(Random(227) * 4.f))
						: (4 + FMath::Min(2, int32(Random(229) * 3.f)));
					const int32 SpecIdx = FirstRegionalGround + GIdx;
					if (SpecIdx >= NumStreamedSpecies) continue;
					const FSpecies& Spec = StreamedSpecies(SpecIdx);
					const float Scale = FMath::Lerp(Spec.MinScale, Spec.MaxScale, Random(231));
					AddRegionalInstance(Out, SpecIdx, Position, Ground, Random(233) * 360.f, Scale,
						FMath::Lerp(0.85f, 1.20f, Random(239)), 3.f);
				}
			}
		}

		/** Sample the biome once at the chunk centre and derive zone weights from it. */
		FZoneWeights WeightsAt(float X, float Y)
		{
			const VVFloridaGeo::FBiomeSample Bio = VVFloridaGeo::EvaluateBiome(X, Y);
			const VVFloridaGeo::FRoadQuery Road = VVFloridaGeo::QueryRoadNetwork(X, Y);

			FZoneWeights W;

			// Water bodies short-circuit the land zones.
			if (Bio.bHasLakeWater)
			{
				W.LakeShore = 1.f;
				return W;
			}
			if (Bio.PeninsulaMask < 0.f)
			{
				// Open water: nothing to scatter except the Keys shore, handled below.
				W.MangroveCoast = 0.2f;
				return W;
			}

			// The land zones are the biome factors the geography already computes, so the
			// vegetation and the terrain agree by construction instead of by coincidence.
			W.EvergladesMarsh = Bio.SawgrassFactor;
			W.BigCypressSwamp = Bio.SwampFactor;
			W.PineFlatwoods = Bio.PineFieldFactor;
			W.HardwoodHammock = Bio.HammockFactor;
			W.MangroveCoast = Bio.MangroveFactor;

			// Beaches are split by which ocean is nearer, which the sign of Y tells us.
			const float Sand = Bio.SandFactor;
			if (Sand > 0.f)
			{
				if (Y >= 0.f)
				{
					W.AtlanticBeach = Sand;
				}
				else
				{
					W.GulfBeach = Sand;
				}
			}

			// Keys are their own zone; the coast SDF already folds the islands in.
			if (FMath::Abs(Bio.RegionName ? FCString::Strcmp(Bio.RegionName, TEXT("FLORIDA KEYS")) : 1) == 0)
			{
				W.FloridaKeys = 1.f;
				W.AtlanticBeach = 0.f;
				W.GulfBeach = 0.f;
			}

			// Canal verge: a narrow band along any paved road. This is the vegetation the
			// player sees most, because it is the strip beside the highway they drive on.
			if (Road.bValid && Road.Dist < Road.HalfWidth + 900.f)
			{
				const float T = 1.f - VVFloridaGeo::SmoothStep01(
					(Road.Dist - Road.HalfWidth) / 900.f);
				W.CanalVerge = FMath::Clamp(T, 0.f, 1.f) * 0.9f;
			}

			// Lake Okeechobee shore band.
			const float LakeDist = VVFloridaGeo::EvaluateLakeOkeechobeeDist(X, Y);
			if (LakeDist > -4000.f && LakeDist < 4000.f)
			{
				W.LakeShore = FMath::Max(W.LakeShore, 0.85f);
			}

			// Guarantee at least one zone so a chunk is never empty.
			if (W.Sum() < KINDA_SMALL_NUMBER)
			{
				W.PineFlatwoods = 1.f;
			}
			W.Normalize();
			return W;
		}

		/** True if a species can grow at this exact spot, given the biome there. */
		bool AcceptsSpot(const FSpecies& Species, const VVFloridaGeo::FBiomeSample& Bio,
			const VVFloridaGeo::FRoadQuery& Road, float GroundZ)
		{
			// Keep plants out of the road surface itself and off the paved shoulder.
			if (Road.bValid && Road.Dist < Road.HalfWidth + 60.f)
			{
				return false;
			}
			// No plants in deep water: only species with high water affinity get in, and
			// only where the water is shallow.
			if (GroundZ < VVFloridaGeo::SwampWaterZ - 40.f && Species.WaterAffinity < 0.7f)
			{
				return false;
			}
			// Beach species stay on sand, forest species stay off bare sand.
			if (Species.Zone == EZone::AtlanticBeach || Species.Zone == EZone::GulfBeach)
			{
				return Bio.SandFactor > 0.25f;
			}
			if (Bio.SandFactor > 0.75f && Species.Habit != EHabit::Grass && Species.Habit != EHabit::Ground)
			{
				return false;
			}
			return true;
		}
	}

	// ---------------------------------------------------------------- scatter

	void ScatterChunk(
		const FIntPoint& ChunkCoord,
		const FScatterParams& Params,
		TArray<FInstanceRequest>& OutRequests,
		int32* OutSkipped)
	{
		if (Params.Region)
		{
			ScatterRegional(ChunkCoord, Params, OutRequests);
			if (OutSkipped) *OutSkipped = 0;
			return;
		}
		const float ChunkSize = Params.ChunkSizeCm;
		const float X0 = ChunkCoord.X * ChunkSize;
		const float Y0 = ChunkCoord.Y * ChunkSize;

		// Cheap reject: a chunk whose centre is deep ocean produces nothing at all.
		const VVFloridaGeo::FBiomeSample CentreBio =
			VVFloridaGeo::EvaluateBiome(X0 + ChunkSize * 0.5f, Y0 + ChunkSize * 0.5f);
		const bool bCentreIsWater = CentreBio.PeninsulaMask < -30000.f && !CentreBio.bHasLakeWater;
		if (bCentreIsWater)
		{
			return;
		}

		const FZoneWeights Weights = WeightsAt(X0 + ChunkSize * 0.5f, Y0 + ChunkSize * 0.5f);

		int32 Skipped = 0;
		const int32 StartCount = OutRequests.Num();

		for (int32 SpeciesIndex = 0; SpeciesIndex < NumSpecies; ++SpeciesIndex)
		{
			const FSpecies& Species = GSpecies[SpeciesIndex];

			// A species with no asset cannot be spawned; count it so the gap is visible.
			if (Species.AssetPath[0] == 0)
			{
				++Skipped;
				continue;
			}

			const float ZoneWeight = Weights.Get(Species.Zone);
			if (ZoneWeight < Params.ZoneWeightThreshold)
			{
				continue;
			}

			// Per-chunk count: species density scaled by how strongly this chunk is its zone.
			const float Density = static_cast<float>(Species.PerChunk) * ZoneWeight * Params.DensityScale;
			int32 Count = FMath::RoundToInt(Density);
			if (Count <= 0)
			{
				continue;
			}

			// Deterministic per (chunk, species) jitter so chunk borders do not show a seam
			// in density, while the same chunk always produces the same count.
			const float CountJitter = 0.85f + 0.30f * HashFloat3D(ChunkCoord.X, ChunkCoord.Y,
				static_cast<uint32>(SpeciesIndex) * 7919u + 13u);
			Count = FMath::Max(1, FMath::RoundToInt(Count * CountJitter));

			for (int32 i = 0; i < Count; ++i)
			{
				if (OutRequests.Num() - StartCount >= Params.MaxPerChunk)
				{
					break;
				}

				const uint32 Salt = static_cast<uint32>(SpeciesIndex) * 104729u + 7u;
				const float RX = HashFloat3D(ChunkCoord.X, ChunkCoord.Y, Salt + static_cast<uint32>(i) * 3u);
				const float RY = HashFloat3D(ChunkCoord.X, ChunkCoord.Y, Salt + static_cast<uint32>(i) * 3u + 1u);
				const float RS = HashFloat3D(ChunkCoord.X, ChunkCoord.Y, Salt + static_cast<uint32>(i) * 3u + 2u);

				// Keep instances off the chunk edge so neighbouring chunks do not overlap.
				const float Margin = 40.f;
				const float PX = X0 + Margin + RX * (ChunkSize - 2.f * Margin);
				const float PY = Y0 + Margin + RY * (ChunkSize - 2.f * Margin);

				VVFloridaGeo::FBiomeSample Bio;
				VVFloridaGeo::FRoadQuery Road;
				const float GroundZ = VVFloridaGeo::SampleGroundZ(PX, PY, &Bio, &Road);

				if (!AcceptsSpot(Species, Bio, Road, GroundZ))
				{
					continue;
				}

				FInstanceRequest& Req = OutRequests.AddDefaulted_GetRef();
				Req.SpeciesIndex = SpeciesIndex;

				// Sink slightly into the ground so no gap shows under the base.
				Req.Location = FVector(PX, PY, GroundZ - 4.f);

				// Yaw only, plus a tiny tilt: plants that lean read as wind-affected, but a
				// large random tilt on a trunk looks broken.
				const float Yaw = RS * 360.f;
				const float Tilt = (RS - 0.5f) * 3.f;
				Req.Rotation = FRotator(Tilt, Yaw, 0.f);

				const float S = FMath::Lerp(Species.MinScale, Species.MaxScale, RS);
				// Height jitter is separate from uniform scale so a stand of one species is
				// not obviously the same model repeated.
				const float HeightJitter = 0.92f + 0.16f * RX;
				Req.Scale = FVector(S, S, S * HeightJitter);

				Req.Tint = RX;
				Req.bInWater = GroundZ < VVFloridaGeo::SwampWaterZ + 10.f;
			}
		}

		if (OutSkipped)
		{
			*OutSkipped += Skipped;
		}
	}

	FString DescribeChunk(const FIntPoint& ChunkCoord, const FScatterParams& Params)
	{
		TArray<FInstanceRequest> Requests;
		int32 Skipped = 0;
		ScatterChunk(ChunkCoord, Params, Requests, &Skipped);

		const float ChunkSize = Params.ChunkSizeCm;
		const VVFloridaGeo::FBiomeSample Bio =
			VVWorldSurface::Biome(Params.Region, ChunkCoord.X * ChunkSize + ChunkSize * 0.5f,
				ChunkCoord.Y * ChunkSize + ChunkSize * 0.5f);

		// Count per species so the output reads like a planting plan, not a number.
		TMap<int32, int32> PerSpecies;
		for (const FInstanceRequest& Req : Requests)
		{
			PerSpecies.FindOrAdd(Req.SpeciesIndex) += 1;
		}
		PerSpecies.ValueSort([](int32 A, int32 B) { return A > B; });

		FString Out = FString::Printf(TEXT("chunk=(%d,%d) region=%s total=%d skipped_species=%d top:"),
			ChunkCoord.X, ChunkCoord.Y,
			Bio.RegionName ? Bio.RegionName : TEXT("?"),
			Requests.Num(), Skipped);
		int32 Shown = 0;
		for (const TPair<int32, int32>& Pair : PerSpecies)
		{
			if (Shown++ >= 8)
			{
				break;
			}
			Out += FString::Printf(TEXT(" %s=%d"), StreamedSpecies(Pair.Key).Id, Pair.Value);
		}
		return Out;
	}
}
