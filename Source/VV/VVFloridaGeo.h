#pragma once

#include "CoreMinimal.h"

/**
 * Real-scale South Florida geography.
 *
 * Replaces the previous synthetic model, which was a 9 km x 24 km strip with a 4 km
 * puddle for Lake Okeechobee. Measured against the reference map and real coordinates
 * that was 15x too narrow and 30x too short, so the world could never read as Florida.
 *
 * This file is pure analytical geometry - no assets, no engine state - so it can be
 * sampled thousands of times per chunk build and tested in isolation.
 *
 * Units: Unreal centimeters (1 m = 100 cm, 1 km = 100,000 cm).
 * Orientation: +X = North, -X = South, +Y = East (Atlantic), -Y = West (Gulf of Mexico).
 * Origin (0,0) = US-41 Tamiami Trail at Miami, 25.76 N / 80.20 W. The player spawn,
 * the main spine road and every existing call site keep working at that point.
 *
 * Real-world scale used for the conversion:
 *   1 degree of latitude  = 111.0 km
 *   1 degree of longitude = 100.0 km at 26 N (111.32 * cos(26 deg))
 */
namespace VVFloridaGeo
{
	inline constexpr float Meter = 100.f;
	inline constexpr float Km = 100000.f;

	/** Degrees -> meters, used by the coordinate conversion below. */
	inline constexpr double DegLatMeters = 111000.0;
	inline constexpr double DegLonMeters = 100000.0;
	inline constexpr double OriginLat = 25.76;
	inline constexpr double OriginLon = -80.20;

	// Sea level Z = 0.0f. South Florida is famously flat: the Everglades sit 1-2 m above
	// sea level, Lake Okeechobee is at 4 m, and the highest ground in the whole southern
	// peninsula is under 8 m. These match that range instead of the old invented hills.
	inline constexpr float OceanLevelZ = 0.f;
	inline constexpr float SwampWaterZ = 58.f;
	inline constexpr float LakeOkeechobeeZ = 400.f;

	/** Road deck height above sea level, in cm (2.25 m - a normal South Florida embankment). */
	inline constexpr float RoadDeckZ = 225.f;

	struct FRoadQuery
	{
		bool bValid = false;
		bool bIsPaved = true;
		bool bIsBridge = false;
		bool bAtIntersection = false;
		int32 RoadId = -1;
		float Dist = 1e9f;
		float HalfWidth = 460.f;
		float CenterOffsetSigned = 0.f;
		float SurfaceZ = RoadDeckZ;
		FVector2D ClosestPt = FVector2D::ZeroVector;
		FVector2D Tangent = FVector2D(1.f, 0.f);
	};

	struct FBiomeSample
	{
		float PeninsulaMask = 0.f;    // > 0 inside land, < 0 open water (cm)
		float OceanDepth = 0.f;       // 0 at the shore -> 1 in deep water
		float LakeMask = 0.f;         // > 0 inside a lake basin (cm)
		float SwampFactor = 0.f;      // cypress swamp / deep muck
		float SawgrassFactor = 0.f;   // Everglades sawgrass prairie
		float PineFieldFactor = 0.f;  // pine flatwoods & dry prairie
		float HammockFactor = 0.f;    // hardwood / palm tree islands
		float SandFactor = 0.f;       // beach sand
		float MangroveFactor = 0.f;   // mangrove coast
		float RawTerrainZ = 0.f;      // natural ground height before road grading
		bool bHasSwampWater = false;
		bool bHasLakeWater = false;
		const TCHAR* RegionName = TEXT("EVERGLADES");
	};

	// ------------------------------------------------------------------ noise

	FORCEINLINE float SmoothStep01(float t)
	{
		const float c = FMath::Clamp(t, 0.f, 1.f);
		return c * c * (3.f - 2.f * c);
	}

	FORCEINLINE float ValueNoise2D(float X, float Y)
	{
		const int32 ix = FMath::FloorToInt(X);
		const int32 iy = FMath::FloorToInt(Y);
		const float fx = X - ix;
		const float fy = Y - iy;
		const float ux = fx * fx * (3.f - 2.f * fx);
		const float uy = fy * fy * (3.f - 2.f * fy);

		auto Hash = [](int32 x, int32 y) -> float
		{
			uint32 h = static_cast<uint32>(x * 374761393 + y * 668265263);
			h = (h ^ (h >> 13)) * 1274126177u;
			return static_cast<float>((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
		};

		const float a = Hash(ix, iy);
		const float b = Hash(ix + 1, iy);
		const float c = Hash(ix, iy + 1);
		const float d = Hash(ix + 1, iy + 1);
		return FMath::Lerp(FMath::Lerp(a, b, ux), FMath::Lerp(c, d, ux), uy);
	}

	FORCEINLINE float Fbm2D(float X, float Y)
	{
		return ValueNoise2D(X, Y) * 0.55f
			+ ValueNoise2D(X * 2.13f + 17.3f, Y * 2.13f - 9.7f) * 0.30f
			+ ValueNoise2D(X * 4.41f - 5.1f, Y * 4.41f + 23.4f) * 0.15f;
	}

	// ------------------------------------------------------- coordinate helpers

	/** Latitude / longitude in degrees -> world position in cm. */
	FORCEINLINE FVector2D LatLon(double Lat, double Lon)
	{
		return FVector2D(
			static_cast<float>((Lat - OriginLat) * DegLatMeters * 100.0),
			static_cast<float>((Lon - OriginLon) * DegLonMeters * 100.0));
	}

	struct FLatLon
	{
		double Lat;
		double Lon;
	};

	// ------------------------------------------------------- coastline data
	//
	// Real Florida outline. Ordered counter-clockwise: down the Gulf coast, around
	// Cape Sable and Florida Bay, up the Atlantic coast, then closed across the north.
	// Tampa Bay, Charlotte Harbor and Biscayne Bay are carved as concave notches.

	inline const FLatLon GPeninsulaCoast[] =
	{
		// --- Gulf of Mexico coast, north to south ---
		{30.10, -84.00}, // Big Bend, the peninsula's north-west corner
		{29.86, -83.80},
		{29.70, -83.60}, // Steinhatchee
		{29.40, -83.20},
		{29.10, -82.80}, // Cedar Key
		{28.90, -82.70},
		{28.70, -82.65}, // Crystal River
		// Tampa Bay, carved inland
		{28.05, -82.78},
		{27.95, -82.62},
		{27.86, -82.46}, // Tampa, inside the bay
		{27.72, -82.46},
		{27.64, -82.56}, // Bradenton side
		{27.58, -82.72}, // Sarasota
		{27.20, -82.55},
		// Charlotte Harbor, carved inland
		{26.98, -82.35},
		{26.88, -82.20},
		{26.78, -82.28},
		{26.62, -82.15},
		{26.50, -82.18}, // Fort Myers / Caloosahatchee mouth
		{26.28, -81.95},
		{26.10, -81.80}, // Naples
		{25.95, -81.62},
		{25.90, -81.50}, // Marco Island
		{25.72, -81.32},
		{25.50, -81.20}, // Ten Thousand Islands
		{25.30, -81.14},
		{25.12, -81.10}, // Cape Sable, the south-west tip
		// --- Florida Bay / south shore ---
		{25.10, -80.95},
		{25.08, -80.80},
		{25.13, -80.68},
		{25.22, -80.55},
		{25.34, -80.42},
		{25.43, -80.30}, // Homestead / Biscayne Bay head
		// --- Atlantic coast, south to north ---
		{25.60, -80.28}, // Biscayne Bay
		{25.79, -80.13}, // Miami Beach
		{25.95, -80.11},
		{26.10, -80.10}, // Fort Lauderdale
		{26.40, -80.06},
		{26.70, -80.03}, // Palm Beach
		{27.00, -80.10},
		{27.20, -80.15}, // Jupiter
		{27.55, -80.30},
		{27.85, -80.45}, // Sebastian Inlet
		{28.10, -80.58},
		{28.40, -80.60},
		{28.60, -80.60}, // Cape Canaveral
		{28.90, -80.80},
		{29.20, -80.95}, // Daytona Beach
		{29.55, -81.10},
		{29.90, -81.30}, // St. Augustine
		{30.10, -81.36},
		{30.32, -81.39}, // Jacksonville
		{30.55, -81.42},
		{30.71, -81.44}, // Fernandina, the north-east corner
		// --- closed across the north edge of the playable map ---
		{30.71, -84.10},
	};

	/** Islands of the Florida Keys: centre plus radius in meters. */
	struct FKeyIsland
	{
		double Lat;
		double Lon;
		float RadiusM;
	};

	inline const FKeyIsland GKeyIslands[] =
	{
		{25.20, -80.32, 9000.f},  // Key Largo
		{25.09, -80.40, 3200.f},  // Rodriguez Key
		{25.01, -80.50, 4200.f},  // Islamorada
		{24.93, -80.60, 2600.f},  // Long Key
		{24.82, -80.80, 5000.f},  // Marathon / Vaca Key
		{24.75, -80.95, 2400.f},  // Bahia Honda
		{24.72, -81.02, 4000.f},  // Big Pine Key
		{24.67, -81.25, 2600.f},  // Cudjoe Key
		{24.62, -81.45, 2000.f},  // Sugarloaf Key
		{24.55, -81.78, 5000.f},  // Key West
	};

	/** Inland lakes and their radius. Lake Okeechobee is handled separately because it
	 *  is the one that matters for the biome mask and the dike road. */
	struct FLake
	{
		double Lat;
		double Lon;
		float RadiusM;
		float AspectY; // > 1 stretches the lake east-west
	};

	inline const FLake GInlandLakes[] =
	{
		{27.90, -81.20, 9000.f, 1.10f},  // Lake Kissimmee
		{27.55, -81.15, 5000.f, 1.30f},  // Lake Hatchineha area
		{27.35, -81.25, 5000.f, 1.20f},  // Lake Istokpoga
		{26.42, -81.48, 2500.f, 1.40f},  // Lake Trafford
		{28.62, -81.63, 8000.f, 1.15f},  // Lake Apopka
		{29.28, -81.60, 6000.f, 1.05f},  // Lake George
	};

	/** Lake Okeechobee, the state's inland sea: 50 km across, 120 km north of Tamiami. */
	inline constexpr double OkeechobeeLat = 26.94;
	inline constexpr double OkeechobeeLon = -80.80;
	inline constexpr float OkeechobeeRadiusM = 25000.f;

	// ------------------------------------------------------- polygon distance

	/** Squared distance from P to segment AB, plus the closest point and parameter. */
	FORCEINLINE float SegmentDistSq(const FVector2D& P, const FVector2D& A, const FVector2D& B,
		FVector2D* OutClosest = nullptr, float* OutT = nullptr)
	{
		const FVector2D AB = B - A;
		const float LenSq = AB.SizeSquared();
		float T = 0.f;
		if (LenSq > KINDA_SMALL_NUMBER)
		{
			T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LenSq, 0.f, 1.f);
		}
		const FVector2D C = A + AB * T;
		if (OutClosest) { *OutClosest = C; }
		if (OutT) { *OutT = T; }
		return FVector2D::DistSquared(P, C);
	}

	/** Even-odd point in polygon test for the coastline ring. */
	FORCEINLINE bool PointInRing(const FVector2D& P, const TArray<FVector2D>& Ring)
	{
		bool bInside = false;
		const int32 N = Ring.Num();
		for (int32 i = 0, j = N - 1; i < N; j = i++)
		{
			const FVector2D& A = Ring[i];
			const FVector2D& B = Ring[j];
			if (((A.Y > P.Y) != (B.Y > P.Y)) &&
				(P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X))
			{
				bInside = !bInside;
			}
		}
		return bInside;
	}

	/** Coastline ring in world space, built once from the latitude / longitude table. */
	inline const TArray<FVector2D>& PeninsulaRing()
	{
		static const TArray<FVector2D> Ring = []()
		{
			TArray<FVector2D> Out;
			const int32 N = UE_ARRAY_COUNT(GPeninsulaCoast);
			Out.Reserve(N);
			for (int32 i = 0; i < N; ++i)
			{
				Out.Add(LatLon(GPeninsulaCoast[i].Lat, GPeninsulaCoast[i].Lon));
			}
			return Out;
		}();
		return Ring;
	}

	/** Bounding box of the peninsula ring, used to reject far samples cheaply. */
	FORCEINLINE void PeninsulaBounds(FVector2D& OutMin, FVector2D& OutMax)
	{
		const TArray<FVector2D>& Ring = PeninsulaRing();
		OutMin = Ring[0];
		OutMax = Ring[0];
		for (const FVector2D& P : Ring)
		{
			OutMin.X = FMath::Min(OutMin.X, P.X);
			OutMin.Y = FMath::Min(OutMin.Y, P.Y);
			OutMax.X = FMath::Max(OutMax.X, P.X);
			OutMax.Y = FMath::Max(OutMax.Y, P.Y);
		}
	}

	/**
	 * Signed distance to the real Florida coastline, in cm: positive inland, negative at sea.
	 *
	 * This is a true polygon distance rather than the previous sine wave, so the peninsula
	 * silhouette, the Keys, Tampa Bay, Charlotte Harbor and Biscayne Bay all appear where
	 * they actually are. Segments are rejected against a per-edge bounding box first, which
	 * keeps the ~55 edge tests cheap enough for the per-chunk heightfield sampling.
	 */
	FORCEINLINE float EvaluateCoastSignedDist(float X, float Y)
	{
		const FVector2D P(X, Y);
		const TArray<FVector2D>& Ring = PeninsulaRing();
		const int32 N = Ring.Num();

		float BestSq = TNumericLimits<float>::Max();
		for (int32 i = 0; i < N; ++i)
		{
			const FVector2D& A = Ring[i];
			const FVector2D& B = Ring[(i + 1) % N];

			// Per-edge bounding box reject: most samples are far from most edges.
			const float MinX = FMath::Min(A.X, B.X);
			const float MaxX = FMath::Max(A.X, B.X);
			const float MinY = FMath::Min(A.Y, B.Y);
			const float MaxY = FMath::Max(A.Y, B.Y);
			const float DX = FMath::Max(FMath::Max(MinX - X, X - MaxX), 0.f);
			const float DY = FMath::Max(FMath::Max(MinY - Y, Y - MaxY), 0.f);
			const float BoxSq = DX * DX + DY * DY;
			if (BoxSq >= BestSq)
			{
				continue;
			}
			BestSq = FMath::Min(BestSq, SegmentDistSq(P, A, B));
		}

		float Dist = FMath::Sqrt(BestSq);

		// Organic shoreline: a few hundred metres of inlet / beach wiggle, scaled down
		// near the polygon edges so it never flips land and water.
		const float Wiggle = (Fbm2D(X * 0.0000042f + 11.f, Y * 0.0000042f) - 0.5f) * 900.f;
		Dist += Wiggle * SmoothStep01(Dist / 4000.f);

		const bool bInside = PointInRing(P, Ring);
		return bInside ? Dist : -Dist;
	}

	/** Signed distance inside Lake Okeechobee, in cm (>0 inside). */
	FORCEINLINE float EvaluateLakeOkeechobeeDist(float X, float Y)
	{
		const FVector2D C = LatLon(OkeechobeeLat, OkeechobeeLon);
		const float Dx = X - C.X;
		const float Dy = (Y - C.Y) / 1.06f; // very slightly wider east-west, as in reality
		const float R = FMath::Sqrt(Dx * Dx + Dy * Dy);
		const float ShoreNoise = (Fbm2D(X * 0.0000085f, Y * 0.0000085f) - 0.5f) * 3200.f;
		return (OkeechobeeRadiusM * Meter + ShoreNoise) - R;
	}

	/** Signed distance inside the nearest of the smaller inland lakes, in cm. */
	FORCEINLINE float EvaluateInlandLakesDist(float X, float Y)
	{
		float Best = -TNumericLimits<float>::Max();
		for (const FLake& Lake : GInlandLakes)
		{
			const FVector2D C = LatLon(Lake.Lat, Lake.Lon);
			const float Dx = X - C.X;
			const float Dy = (Y - C.Y) / Lake.AspectY;
			const float R = FMath::Sqrt(Dx * Dx + Dy * Dy);
			Best = FMath::Max(Best, (Lake.RadiusM * Meter) - R);
		}
		return Best;
	}

	// ------------------------------------------------------------ road network
	//
	// Every road is a polyline of real coordinates. Road ids are stable because the
	// vehicle, the HUD and the minimap all key off them.
	//
	//   0  US-27      north-south spine through the centre, past Lake Okeechobee
	//   1  US-41      Tamiami Trail, Miami -> Naples
	//   2  I-75       Alligator Alley, Fort Lauderdale -> Naples
	//   3  US-1/A1A   Atlantic coast
	//   4  Gulf Coast scenic, Big Bend -> Naples
	//   5  Lake Okeechobee Scenic Trail, ring on the dike
	//   6  Big Cypress gravel loop
	//   7  Overseas Highway US-1, Key Largo -> Key West

	struct FRoadDef
	{
		const FLatLon* Points;
		int32 Count;
		float HalfWidthCm;
		bool bPaved;
		float DeckZ;
	};

	inline const FLatLon GUS27[] =
	{
		{25.77, -80.20}, {25.85, -80.30}, {26.00, -80.40}, {26.15, -80.50},
		{26.35, -80.62}, {26.55, -80.72}, {26.75, -80.85}, {26.90, -80.98},
		{27.10, -81.05}, {27.35, -81.10}, {27.60, -81.05}, {27.85, -81.00},
		{28.10, -81.05}, {28.40, -81.10}, {28.70, -81.15}, {29.00, -81.25},
		{29.30, -81.30},
	};

	inline const FLatLon GUS41[] =
	{
		{25.76, -80.19}, {25.79, -80.40}, {25.82, -80.60}, {25.84, -80.80},
		{25.86, -81.00}, {25.90, -81.20}, {25.97, -81.40}, {26.05, -81.60},
		{26.14, -81.79},
	};

	inline const FLatLon GI75[] =
	{
		{26.15, -80.32}, {26.15, -80.60}, {26.14, -80.90}, {26.13, -81.20},
		{26.13, -81.50}, {26.15, -81.75},
	};

	inline const FLatLon GUS1[] =
	{
		{30.60, -81.45}, {30.32, -81.42}, {29.90, -81.35}, {29.20, -81.05},
		{28.60, -80.70}, {28.10, -80.65}, {27.85, -80.55}, {27.20, -80.25},
		{26.70, -80.15}, {26.10, -80.20}, {25.79, -80.20}, {25.43, -80.35},
		{25.20, -80.40},
	};

	inline const FLatLon GGulfScenic[] =
	{
		{30.05, -83.95}, {29.70, -83.55}, {29.10, -82.85}, {28.70, -82.70},
		{28.10, -82.70}, {27.60, -82.65}, {26.90, -82.25}, {26.50, -82.15},
		{26.10, -81.75}, {25.90, -81.45}, {25.50, -81.15},
	};

	inline const FLatLon GBigCypressLoop[] =
	{
		{25.95, -81.05}, {25.95, -81.35}, {25.78, -81.35}, {25.78, -81.05},
	};

	inline const FLatLon GOverseasHighway[] =
	{
		{25.20, -80.32}, {25.09, -80.40}, {25.01, -80.50}, {24.93, -80.60},
		{24.82, -80.80}, {24.75, -80.95}, {24.72, -81.02}, {24.67, -81.25},
		{24.62, -81.45}, {24.55, -81.78},
	};

	inline const FRoadDef GRoadDefs[] =
	{
		{ GUS27,            UE_ARRAY_COUNT(GUS27),            470.f, true,  RoadDeckZ },
		{ GUS41,            UE_ARRAY_COUNT(GUS41),            450.f, true,  RoadDeckZ },
		{ GI75,             UE_ARRAY_COUNT(GI75),             480.f, true,  RoadDeckZ + 5.f },
		{ GUS1,             UE_ARRAY_COUNT(GUS1),             430.f, true,  RoadDeckZ },
		{ GGulfScenic,      UE_ARRAY_COUNT(GGulfScenic),      420.f, true,  RoadDeckZ },
		{ nullptr,          0,                                420.f, true,  240.f }, // 5 = Okeechobee ring, procedural
		{ GBigCypressLoop,  UE_ARRAY_COUNT(GBigCypressLoop),  340.f, false, 165.f },
		{ GOverseasHighway, UE_ARRAY_COUNT(GOverseasHighway), 400.f, true,  380.f },
	};

	/** World-space polyline cache for one road, with its bounding box. */
	struct FRoadCache
	{
		TArray<FVector2D> Points;
		FVector2D Min = FVector2D::ZeroVector;
		FVector2D Max = FVector2D::ZeroVector;
		bool bValid = false;
	};

	inline const TArray<FRoadCache>& RoadCache()
	{
		static const TArray<FRoadCache> Cache = []()
		{
			TArray<FRoadCache> Out;
			const int32 NumDefs = UE_ARRAY_COUNT(GRoadDefs);
			Out.SetNum(NumDefs);

			for (int32 r = 0; r < NumDefs; ++r)
			{
				const FRoadDef& Def = GRoadDefs[r];
				FRoadCache& C = Out[r];
				if (Def.Points == nullptr || Def.Count < 2)
				{
					continue;
				}
				C.Points.Reserve(Def.Count);
				for (int32 i = 0; i < Def.Count; ++i)
				{
					C.Points.Add(LatLon(Def.Points[i].Lat, Def.Points[i].Lon));
				}
				C.Min = C.Points[0];
				C.Max = C.Points[0];
				for (const FVector2D& P : C.Points)
				{
					C.Min.X = FMath::Min(C.Min.X, P.X);
					C.Min.Y = FMath::Min(C.Min.Y, P.Y);
					C.Max.X = FMath::Max(C.Max.X, P.X);
					C.Max.Y = FMath::Max(C.Max.Y, P.Y);
				}
				C.bValid = true;
			}
			return Out;
		}();
		return Cache;
	}

	/** Y coordinate of the US-27 spine at a given X. Kept for existing call sites. */
	FORCEINLINE float GetMainSpineY(float X)
	{
		const TArray<FRoadCache>& Cache = RoadCache();
		if (!Cache.IsValidIndex(0) || !Cache[0].bValid)
		{
			return 0.f;
		}
		const TArray<FVector2D>& Pts = Cache[0].Points;
		for (int32 i = 0; i + 1 < Pts.Num(); ++i)
		{
			const FVector2D& A = Pts[i];
			const FVector2D& B = Pts[i + 1];
			const float MinX = FMath::Min(A.X, B.X);
			const float MaxX = FMath::Max(A.X, B.X);
			if (X >= MinX && X <= MaxX && FMath::Abs(B.X - A.X) > 1.f)
			{
				const float T = (X - A.X) / (B.X - A.X);
				return FMath::Lerp(A.Y, B.Y, T);
			}
		}
		return Pts.Last().Y;
	}

	/**
	 * Nearest road to a world position.
	 *
	 * Each road is rejected against its bounding box before its segments are tested, so a
	 * typical sample only walks one or two polylines instead of all of them. That matters:
	 * this is called roughly 12,000 times while a single 400 m chunk is built.
	 */
	FORCEINLINE FRoadQuery QueryRoadNetwork(float X, float Y)
	{
		FRoadQuery Best;
		const TArray<FRoadCache>& Cache = RoadCache();
		const int32 NumDefs = UE_ARRAY_COUNT(GRoadDefs);

		auto TestPolyline = [&](int32 RoadId, const TArray<FVector2D>& Pts, float HalfWidth,
			bool bPaved, float DeckZ, bool bBridge)
		{
			for (int32 i = 0; i + 1 < Pts.Num(); ++i)
			{
				FVector2D Closest;
				const float Sq = SegmentDistSq(FVector2D(X, Y), Pts[i], Pts[i + 1], &Closest);
				if (Sq < Best.Dist * Best.Dist)
				{
					Best.bValid = true;
					Best.RoadId = RoadId;
					Best.bIsPaved = bPaved;
					Best.bIsBridge = bBridge;
					Best.HalfWidth = HalfWidth;
					Best.Dist = FMath::Sqrt(Sq);
					Best.ClosestPt = Closest;
					Best.Tangent = (Pts[i + 1] - Pts[i]).GetSafeNormal();
					Best.SurfaceZ = DeckZ;
					const FVector2D Right(-Best.Tangent.Y, Best.Tangent.X);
					Best.CenterOffsetSigned = FVector2D::DotProduct(FVector2D(X, Y) - Closest, Right);
				}
			}
		};

		// Margin used for the bounding box reject: the polyline box plus a generous pad,
		// so a road that is currently the best candidate is never skipped.
		constexpr float RejectPad = 400000.f;

		for (int32 r = 0; r < NumDefs; ++r)
		{
			const FRoadDef& Def = GRoadDefs[r];
			if (!Cache.IsValidIndex(r) || !Cache[r].bValid)
			{
				continue;
			}
			const FRoadCache& C = Cache[r];
			if (X < C.Min.X - RejectPad || X > C.Max.X + RejectPad ||
				Y < C.Min.Y - RejectPad || Y > C.Max.Y + RejectPad)
			{
				continue;
			}

			// Overseas Highway runs on bridges over the Keys channels.
			const bool bBridge = (r == 7);
			TestPolyline(r, C.Points, Def.HalfWidthCm, Def.bPaved, Def.DeckZ, bBridge);
		}

		// 5: Lake Okeechobee Scenic Trail, a ring on the Herbert Hoover Dike.
		{
			const FVector2D C = LatLon(OkeechobeeLat, OkeechobeeLon);
			const FVector2D Delta(X - C.X, (Y - C.Y) / 1.06f);
			const float R = Delta.Size();
			const float RingR = (OkeechobeeRadiusM + 2600.f) * Meter;
			if (R > 100.f)
			{
				const float D = FMath::Abs(R - RingR);
				if (D < Best.Dist)
				{
					const FVector2D Radial = Delta / R;
					const FVector2D Tan(-Radial.Y, Radial.X);
					Best.bValid = true;
					Best.RoadId = 5;
					Best.bIsPaved = true;
					Best.bIsBridge = false;
					Best.HalfWidth = GRoadDefs[5].HalfWidthCm;
					Best.Dist = D;
					Best.ClosestPt = FVector2D(C.X + Radial.X * RingR, C.Y + Radial.Y * RingR);
					Best.Tangent = Tan;
					Best.SurfaceZ = GRoadDefs[5].DeckZ;
					Best.CenterOffsetSigned = (R - RingR);
				}
			}
		}

		// Crossing detection: two roads within 1.8 km of the sample means an intersection.
		if (Best.bValid && Best.Dist < 1800.f)
		{
			float SecondBest = 1e9f;
			for (int32 r = 0; r < NumDefs; ++r)
			{
				if (r == Best.RoadId || !Cache.IsValidIndex(r) || !Cache[r].bValid)
				{
					continue;
				}
				const FRoadCache& C = Cache[r];
				if (X < C.Min.X - RejectPad || X > C.Max.X + RejectPad ||
					Y < C.Min.Y - RejectPad || Y > C.Max.Y + RejectPad)
				{
					continue;
				}
				const TArray<FVector2D>& Pts = C.Points;
				for (int32 i = 0; i + 1 < Pts.Num(); ++i)
				{
					const float Sq = SegmentDistSq(FVector2D(X, Y), Pts[i], Pts[i + 1]);
					SecondBest = FMath::Min(SecondBest, Sq);
				}
			}
			if (SecondBest < 1800.f * 1800.f)
			{
				Best.bAtIntersection = true;
			}
		}

		return Best;
	}

	// ---------------------------------------------------------------- biomes

	/**
	 * Biome weights for a world position.
	 *
	 * The zones follow the real peninsula: sawgrass Everglades south of Lake Okeechobee,
	 * Big Cypress to the west, pine flatwoods and dry prairie on the higher centre and
	 * north, hardwood hammocks as tree islands, mangroves on the south-west and Keys
	 * coasts, and narrow sand beaches on both coasts.
	 */
	FORCEINLINE FBiomeSample EvaluateBiome(float X, float Y)
	{
		FBiomeSample B;

		const float CoastDist = EvaluateCoastSignedDist(X, Y);
		const float LakeDist = EvaluateLakeOkeechobeeDist(X, Y);
		const float SmallLakeDist = EvaluateInlandLakesDist(X, Y);

		// Keys are separate islands, so fold them into the land mask.
		float KeyDist = -TNumericLimits<float>::Max();
		for (const FKeyIsland& Key : GKeyIslands)
		{
			const FVector2D C = LatLon(Key.Lat, Key.Lon);
			const float Dx = X - C.X;
			const float Dy = Y - C.Y;
			const float R = FMath::Sqrt(Dx * Dx + Dy * Dy * 1.35f);
			const float Shore = (Fbm2D(X * 0.00004f + 3.f, Y * 0.00004f) - 0.5f) * Key.RadiusM * 0.35f;
			KeyDist = FMath::Max(KeyDist, (Key.RadiusM * Meter + Shore) - R);
		}

		B.PeninsulaMask = FMath::Max(CoastDist, KeyDist);
		B.LakeMask = FMath::Max(LakeDist, SmallLakeDist);

		// ---- open water -------------------------------------------------------
		if (B.PeninsulaMask < 0.f)
		{
			const float Offshore = -B.PeninsulaMask;
			// Atlantic and Gulf shelves are shallow close in and drop away further out.
			B.OceanDepth = SmoothStep01(Offshore / (Offshore > 60000.f ? 180000.f : 70000.f));
			B.RawTerrainZ = FMath::Lerp(-45.f, -900.f, B.OceanDepth);
			B.SandFactor = 0.9f;
			B.RegionName = (Y > 0.f) ? TEXT("ATLANTIC OCEAN") : TEXT("GULF OF MEXICO");
			if (X < 2400000.f && X > 400000.f)
			{
				B.RegionName = TEXT("FLORIDA BAY");
			}
			return B;
		}

		// ---- inland lake ------------------------------------------------------
		if (B.LakeMask > 0.f)
		{
			const float LakeIn = SmoothStep01(B.LakeMask / 6000.f);
			B.bHasLakeWater = true;
			B.LakeMask = LakeIn;
			B.SwampFactor = 0.35f;
			B.RawTerrainZ = FMath::Lerp(150.f, -260.f, LakeIn);
			B.RegionName = (LakeDist > 0.f) ? TEXT("LAKE OKEECHOBEE") : TEXT("INLAND LAKE");
			return B;
		}

		// ---- land -------------------------------------------------------------
		const float X_km = X / Km;   // north of Tamiami
		const float Y_km = Y / Km;   // east of Tamiami

		// Distance to the nearest coast, normalised: 0 at the shore, 1 far inland.
		const float Inland = SmoothStep01(B.PeninsulaMask / 26000.f);

		// Broad-scale terrain noise (kilometres) and detail noise (hundreds of metres).
		const float Macro = Fbm2D(X * 0.0000021f + 3.1f, Y * 0.0000021f - 4.7f);
		const float Detail = Fbm2D(X * 0.000021f - 8.2f, Y * 0.000021f + 1.9f);
		const float TreeIsland = ValueNoise2D(X * 0.0000075f + 19.f, Y * 0.0000075f - 13.f);

		// Real zonation. Everglades = south of the lake, east of Big Cypress.
		const float SouthOfLake = SmoothStep01((1.30f - X_km) / 0.55f);       // 1 south of ~130 km
		const float WestOfRidge = SmoothStep01((0.40f - Y_km) / 0.30f);       // 1 west of ~40 km east
		const float BigCypress = SmoothStep01((0.10f - Y_km) / 0.55f)
			* SmoothStep01((0.60f - FMath::Abs(X_km - 0.30f)) / 0.45f);

		B.SawgrassFactor = FMath::Clamp(SouthOfLake * WestOfRidge * (1.f - BigCypress * 0.45f), 0.f, 1.f);
		B.SwampFactor = FMath::Clamp(
			BigCypress * 0.95f
			+ SouthOfLake * (1.f - WestOfRidge) * 0.35f
			+ (1.f - SouthOfLake) * 0.30f * SmoothStep01((0.55f - Macro) / 0.30f),
			0.f, 1.f);

		// Pine flatwoods and dry prairie dominate the centre-north and the higher ground.
		B.PineFieldFactor = FMath::Clamp(
			(1.f - B.SawgrassFactor * 0.75f) * (1.f - B.SwampFactor * 0.55f)
			* SmoothStep01((Macro - 0.38f) / 0.32f) * Inland,
			0.f, 1.f);

		// Hardwood / palm hammocks: tree islands scattered through the marsh.
		B.HammockFactor = SmoothStep01((TreeIsland - 0.62f) / 0.22f) * Inland;

		// Beaches: a narrow strip right at the coast, wider on the Atlantic side.
		const float BeachWidth = (Y_km > 0.f) ? 700.f : 420.f;
		B.SandFactor = (1.f - SmoothStep01(B.PeninsulaMask / BeachWidth)) * 0.95f;

		// Mangroves: the south-west coast, the Keys and Florida Bay shores.
		const float SouthCoast = SmoothStep01((0.55f - X_km) / 0.45f);
		B.MangroveFactor = FMath::Clamp(
			SouthCoast * (1.f - SmoothStep01(B.PeninsulaMask / 4200.f))
			+ SmoothStep01((KeyDist - 300.f) / 2500.f) * 0.8f,
			0.f, 1.f);

		// Terrain height: South Florida is nearly flat, 0.5-8 m, dipping into sloughs.
		float Z = 130.f + (Macro - 0.50f) * 210.f + (Detail - 0.5f) * 38.f;
		Z -= B.SwampFactor * 150.f;
		Z -= B.SawgrassFactor * 95.f;
		Z += B.PineFieldFactor * 95.f;
		Z += B.HammockFactor * 165.f;
		Z += B.MangroveFactor * 35.f;
		// Taper down to the beach at the shoreline.
		Z = FMath::Lerp(18.f + Detail * 26.f, Z, SmoothStep01(B.PeninsulaMask / 2600.f));
		B.RawTerrainZ = FMath::Max(Z, 8.f);

		B.bHasSwampWater = (Z < SwampWaterZ + 26.f) && (B.SandFactor < 0.35f) && (Inland > 0.05f);

		if (KeyDist > 0.f)
		{
			B.RegionName = TEXT("FLORIDA KEYS");
		}
		else if (B.SandFactor > 0.55f)
		{
			B.RegionName = (Y_km > 0.f) ? TEXT("ATLANTIC BEACH") : TEXT("GULF BEACH");
		}
		else if (B.MangroveFactor > 0.45f)
		{
			B.RegionName = TEXT("MANGROVE COAST");
		}
		else if (B.HammockFactor > 0.45f)
		{
			B.RegionName = TEXT("HARDWOOD HAMMOCK");
		}
		else if (BigCypress > 0.55f)
		{
			B.RegionName = TEXT("BIG CYPRESS SWAMP");
		}
		else if (B.SawgrassFactor > 0.42f)
		{
			B.RegionName = TEXT("EVERGLADES MARSH");
		}
		else if (B.PineFieldFactor > 0.40f)
		{
			B.RegionName = TEXT("PINE FLATWOODS");
		}
		else
		{
			B.RegionName = TEXT("SOUTH FLORIDA PRAIRIE");
		}
		return B;
	}

	/** Final ground height, blending the graded road embankment into the natural terrain. */
	FORCEINLINE float SampleGroundZ(float X, float Y, FBiomeSample* OutBiome = nullptr, FRoadQuery* OutRoad = nullptr)
	{
		const FBiomeSample Bio = EvaluateBiome(X, Y);
		const FRoadQuery Road = QueryRoadNetwork(X, Y);
		if (OutBiome) { *OutBiome = Bio; }
		if (OutRoad) { *OutRoad = Road; }

		if (!Road.bValid)
		{
			return Bio.RawTerrainZ;
		}
		if (Road.Dist <= Road.HalfWidth + 95.f)
		{
			return Road.SurfaceZ - (Road.Dist > Road.HalfWidth ? (Road.Dist - Road.HalfWidth) * 0.12f : 0.f);
		}
		if (Road.bIsBridge)
		{
			return Bio.RawTerrainZ;
		}
		const float BlendOuter = Road.HalfWidth + 620.f;
		if (Road.Dist < BlendOuter)
		{
			const float T = SmoothStep01((Road.Dist - (Road.HalfWidth + 95.f)) / (BlendOuter - (Road.HalfWidth + 95.f)));
			return FMath::Lerp(Road.SurfaceZ - 12.f, Bio.RawTerrainZ, T);
		}
		return Bio.RawTerrainZ;
	}
}
