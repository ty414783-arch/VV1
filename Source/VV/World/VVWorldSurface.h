#pragma once

#include "VVFloridaGeo.h"

class AVVNevadaWorld;
class UWorld;

namespace VVWorldSurface
{
	VVFloridaGeo::FRoadQuery Road(const AVVNevadaWorld* Region, double X, double Y,
		double RadiusCm = 1400., TOptional<double> ReferenceZ = {});
	VVFloridaGeo::FRoadQuery Road(UWorld* World, double X, double Y, double RadiusCm = 1400.,
		TOptional<double> ReferenceZ = {});
	VVFloridaGeo::FBiomeSample Biome(const AVVNevadaWorld* Region, double X, double Y);
	VVFloridaGeo::FBiomeSample Biome(UWorld* World, double X, double Y);
	float Ground(const AVVNevadaWorld* Region, double X, double Y,
		VVFloridaGeo::FBiomeSample* OutBiome = nullptr, VVFloridaGeo::FRoadQuery* OutRoad = nullptr,
		bool bPreferRoad = true);
	float Ground(UWorld* World, double X, double Y, TOptional<double> ReferenceZ = {});
	FColor MapColor(const AVVNevadaWorld& Region, double X, double Y);
}
