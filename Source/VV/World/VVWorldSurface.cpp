#include "VVWorldSurface.h"
#include "Nevada/VVNevadaWorld.h"

namespace VVWorldSurface
{
	namespace
	{
		VVFloridaGeo::FBiomeSample MakeBiome(const VVNevadaData::FSample& S)
		{
			VVFloridaGeo::FBiomeSample B;
			B.RawTerrainZ = S.GroundCm;
			B.PeninsulaMask = S.Biome == 0 ? -60000.f : 100.f;
			B.OceanDepth = FMath::Clamp((S.WaterCm - S.GroundCm) / 2800., 0., 1.);
			B.bHasLakeWater = S.Water == 4;
			B.bHasSwampWater = false;
			B.SawgrassFactor = S.Biome == 2 ? 1.f : 0.f;
			B.SwampFactor = S.Biome == 3 ? 1.f : 0.f;
			B.PineFieldFactor = S.Biome == 5 ? 1.f : 0.f;
			B.SandFactor = (S.Biome == 7 || S.Biome == 9) ? 1.f : 0.f;
			switch (S.Biome)
			{
			case 2: B.RegionName = TEXT("GREAT BASIN STEPPE"); break;
			case 3: B.RegionName = TEXT("RED ROCK CANYON"); break;
			case 5: B.RegionName = TEXT("SIERRA ALPINE"); break;
			case 7: B.RegionName = TEXT("ALKALI SALT FLATS"); break;
			case 9: B.RegionName = TEXT("NEVADA SETTLEMENT"); break;
			default: B.RegionName = TEXT("NEVADA"); break;
			}
			return B;
		}

		VVFloridaGeo::FBiomeSample Uncovered()
		{
			VVFloridaGeo::FBiomeSample B;
			B.PeninsulaMask = -999999.f;
			B.RegionName = TEXT("OUTSIDE PLAYABLE AREA");
			return B;
		}
	}

	VVFloridaGeo::FRoadQuery Road(const AVVNevadaWorld* Region, double X, double Y,
		double RadiusCm, TOptional<double> ReferenceZ)
	{
		if (!Region) return VVFloridaGeo::QueryRoadNetwork(X, Y);
		VVFloridaGeo::FRoadQuery Result;
		VVNevadaData::FRoadSample S;
		if (Region->TryRoad({ X, Y }, RadiusCm, S, ReferenceZ))
		{
			Result.bValid = true;
			Result.bIsPaved = !!(S.Flags & VVNevadaData::Paved);
			Result.bIsBridge = !!(S.Flags & VVNevadaData::Bridge);
			Result.RoadId = static_cast<int32>(S.Id);
			Result.Dist = S.DistanceCm;
			Result.HalfWidth = S.HalfWidthCm;
			Result.CenterOffsetSigned = S.SignedOffsetCm;
			Result.ClosestPt = S.Closest;
			Result.SurfaceZ = S.DeckCm;
			Result.Tangent = S.Tangent;
		}
		return Result;
	}

	VVFloridaGeo::FRoadQuery Road(UWorld* World, double X, double Y, double RadiusCm, TOptional<double> ReferenceZ)
	{
		return Road(AVVNevadaWorld::FindActive(World), X, Y, RadiusCm, ReferenceZ);
	}

	VVFloridaGeo::FBiomeSample Biome(const AVVNevadaWorld* Region, double X, double Y)
	{
		if (!Region) return VVFloridaGeo::EvaluateBiome(X, Y);
		VVNevadaData::FSample S;
		return Region->TrySample({ X, Y }, S) ? MakeBiome(S) : Uncovered();
	}

	VVFloridaGeo::FBiomeSample Biome(UWorld* World, double X, double Y)
	{
		return Biome(AVVNevadaWorld::FindActive(World), X, Y);
	}

	float Ground(const AVVNevadaWorld* Region, double X, double Y,
		VVFloridaGeo::FBiomeSample* OutBiome, VVFloridaGeo::FRoadQuery* OutRoad, bool bPreferRoad)
	{
		if (!Region) return VVFloridaGeo::SampleGroundZ(X, Y, OutBiome, OutRoad);
		VVNevadaData::FSample S;
		const bool bLoaded = Region->TrySample({ X, Y }, S);
		if (OutBiome) *OutBiome = bLoaded ? MakeBiome(S) : Uncovered();
		const VVFloridaGeo::FRoadQuery R = (OutRoad || bPreferRoad) ? Road(Region, X, Y) : VVFloridaGeo::FRoadQuery{};
		if (OutRoad) *OutRoad = R;
		return bPreferRoad && R.bValid && R.Dist <= R.HalfWidth ? R.SurfaceZ : S.GroundCm;
	}

	float Ground(UWorld* World, double X, double Y, TOptional<double> ReferenceZ)
	{
		const AVVNevadaWorld* Region = AVVNevadaWorld::FindActive(World);
		if (!Region) return VVFloridaGeo::SampleGroundZ(X, Y);
		const VVFloridaGeo::FRoadQuery R = Road(Region, X, Y, 1400., ReferenceZ);
		return R.bValid && R.Dist <= R.HalfWidth && (!ReferenceZ || R.SurfaceZ <= ReferenceZ.GetValue() + 120.)
			? R.SurfaceZ : Ground(Region, X, Y, nullptr, nullptr, false);
	}

	FColor MapColor(const AVVNevadaWorld& Region, double X, double Y)
	{
		VVNevadaData::FSample S;
		if (!Region.TrySample({ X, Y }, S) && !Region.TryOverviewSample({ X, Y }, S))
		{
			return FColor(44, 42, 38);
		}
		const VVFloridaGeo::FRoadQuery R = Road(&Region, X, Y, 1150.);
		if (R.bValid && R.Dist <= R.HalfWidth + 120.)
		{
			return R.bIsPaved ? FColor(235, 185, 65) : FColor(152, 132, 102);
		}
		if (S.Water != 0)
		{
			return FColor(42, 112, 180);
		}
		return S.Color.ToFColor(true);
	}
}
