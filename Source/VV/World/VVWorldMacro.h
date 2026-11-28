#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;
class UMaterialInterface;

/**
 * The two coarse meshes that carry the far horizon: the ocean plane and the peninsula
 * silhouette.
 *
 * Why these exist at all: the streamed terrain only covers a few kilometres around the
 * player. Everything beyond that has to be a cheap stand-in, and it is what the player
 * actually looks at when they look down a road - the whole point of a Florida driving
 * game is that you can see for miles across flat marsh.
 *
 * The previous version of this covered a 3.4 km x 1.6 km patch with a 4 km lake, which
 * was 15x too narrow and 30x too short to read as Florida. These builders sample the real
 * coastline from VVFloridaGeo, so the silhouette, the Keys chain, Tampa Bay, Charlotte
 * Harbor and Lake Okeechobee all appear where they belong.
 *
 * Resolution is chosen by how far the mesh is from the camera, not uniformly: a quad
 * every 2 km on the peninsula is enough for a silhouette at 50 km, and the ocean needs
 * even less because it is a flat plane with a colour gradient.
 */
namespace VVWorldMacro
{
	/** Grid resolution for the peninsula silhouette, in cm. 2 km per quad. */
	inline constexpr float PeninsulaQuadCm = 200000.f;

	/** Grid resolution for the ocean plane, in cm. 4 km per quad. */
	inline constexpr float OceanQuadCm = 400000.f;

	/** How far the ocean extends past the land, in cm. */
	inline constexpr float OceanMarginCm = 40000000.f;

	/**
	 * Rebuild the peninsula silhouette mesh.
	 *
	 * Vertices inside the coastline sit at a low plateau height so they hide the seam with
	 * the streamed chunks; vertices outside are pushed below sea level so the ocean shows
	 * through. A single material handles both, using vertex colour as the blend mask.
	 */
	void BuildPeninsula(UProceduralMeshComponent* Mesh, UMaterialInterface* Material);

	/**
	 * Rebuild the ocean plane.
	 *
	 * Vertex colour stores a depth factor (0 at the shore, 1 in deep water) so the material
	 * can go from turquoise shallows to deep blue without a texture, and a second channel
	 * marks where land is so the plane can be pushed under it.
	 */
	void BuildOcean(UProceduralMeshComponent* Mesh, UMaterialInterface* Material);

	/** Diagnostics: vertex and triangle counts of the last build. */
	FString GetLastBuildReport();
}
