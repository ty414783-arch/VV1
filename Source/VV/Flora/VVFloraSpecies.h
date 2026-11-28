#pragma once

#include "CoreMinimal.h"

/**
 * Vegetation species registry: what grows in South Florida, where, how big, how dense.
 *
 * DATA-ONLY header: no engine objects, no asset loading, no tick. It is the single source
 * of truth that the streaming and scatter code reads, so "35 species" is a table edit
 * rather than a code change.
 *
 * IMPORTANT - asset binding honesty
 * ---------------------------------
 * Every AssetPath below points at a mesh that ACTUALLY EXISTS in this project, verified
 * against Content/ on 2026-11-26. Where a real Florida species has no asset yet, the entry
 * keeps the correct species identity (name, habitat, size, density) and binds the closest
 * available stand-in, with a comment saying so. Entries whose AssetPath is empty are
 * documented gaps: the loader skips them and logs them, which keeps the missing list
 * honest instead of silently drawing the wrong plant.
 *
 * Species with no asset on the market (verified by two independent research passes):
 *   Sabal palmetto, Serenoa repens, Quercus virginiana, Rhizophora mangle,
 *   Avicennia germinans, Laguncularia racemosa, Conocarpus erectus, Cladium jamaicense,
 *   Peltandra/pickerelweed, and every Keys endemic. These need purchased or authored
 *   assets; see Docs/research/florida-trees.md and palms.md for the exact store links.
 *
 * Units: centimetres, +X north, +Y east, matching VVFloridaGeo.h.
 */

namespace VVFlora
{
	/** Broad growth habit; drives LOD, shadow and wind defaults. */
	enum class EHabit : uint8
	{
		CanopyTree,   // tall broad tree
		ColumnarTree, // tall narrow tree
		Palm,         // tall palm with a crown
		FanPalm,      // fan palm / palmetto
		Shrub,        // 1-3 m woody shrub
		Herb,         // 0.3-1.5 m non-woody plant
		Grass,        // grass / sedge / reed clump
		Aerial,       // epiphyte
		Ground,       // ground cover
	};

	/** Which zone a species belongs to. Mirrors FBiomeSample in VVFloridaGeo.h. */
	enum class EZone : uint8
	{
		EvergladesMarsh,
		BigCypressSwamp,
		PineFlatwoods,
		HardwoodHammock,
		MangroveCoast,
		AtlanticBeach,
		GulfBeach,
		FloridaKeys,
		LakeShore,
		CanalVerge,
		Count,
	};

	/** Wind animation class. */
	enum class EWind : uint8
	{
		None,
		Gentle,
		Fronds,
		Blades,
		Hanging,
	};

	/** How a species is represented at distance. */
	enum class EFarMode : uint8
	{
		Billboard,
		Imposter,
		LowPoly,
		Fade,
	};

	/**
	 * One species.
	 *
	 * NearEndCm / FarEndCm are instance draw distances. The far value is deliberately
	 * short here and extended by the streaming code's imposter tier: past ~150-400 m a
	 * masked clump is sub-pixel and pure cost, which is exactly what made the old world
	 * 15 FPS (a 28,602-triangle cypress drawn at full detail to 800 m).
	 */
	struct FSpecies
	{
		const TCHAR* Id = TEXT("");
		const TCHAR* CommonName = TEXT("");
		const TCHAR* LatinName = TEXT("");

		EHabit Habit = EHabit::Shrub;
		EZone Zone = EZone::EvergladesMarsh;
		EWind Wind = EWind::Gentle;
		EFarMode FarMode = EFarMode::Billboard;

		const TCHAR* AssetPath = TEXT("");

		/** Mature height and canopy width in cm. */
		float MatureHeightCm = 400.f;
		float MatureWidthCm = 300.f;

		float MinScale = 0.85f;
		float MaxScale = 1.20f;

		/** Draw window in cm. */
		float NearEndCm = 2000.f;
		float FarEndCm = 40000.f;

		/** Instances per 400 m x 400 m cell at reference density (density 1.0). */
		int32 PerChunk = 20;

		/** Real-world stems per hectare, for documentation and density validation. */
		float PerHectare = 0.f;

		/** 0 = dry upland, 1 = standing water. */
		float WaterAffinity = 0.f;

		bool bCastShadow = false;
		bool bCollidable = false;

		float HueJitter = 0.04f;
	};

	// ------------------------------------------------------------------ paths
	//
	// Shorthands so the table below stays readable. Every one of these was verified to
	// exist in Content/.
	#define VV_P_HRIS(Name) TEXT("/Game/VV/HyperReal/IS/" Name "/" Name "/StaticMeshes/" Name "." Name)
	#define VV_P_PH(Dir, Mesh) TEXT("/Game/VV/HyperReal/PH/" Dir "/" Dir "_1k/StaticMeshes/" Mesh "." Mesh)
	#define VV_P_FLW(Name) TEXT("/Game/VV/Florida/Wetland/" Name "/" Name "/StaticMeshes/" Name "." Name)
	#define VV_P_FPH(Dir, Mesh) TEXT("/Game/VV/Florida/PH/" Dir "/" Dir "_1k/StaticMeshes/" Mesh "." Mesh)
	#define VV_P_FOL(Dir, Mesh) TEXT("/Game/VV/Foliage/PH/" Dir "/" Dir "/StaticMeshes/" Mesh "." Mesh)

	inline const FSpecies GSpecies[] =
	{
		// ================================================ EVERGLADES MARSH
		// Sawgrass is the defining plant: near-monospecific, 80-90% of the marsh. The project
		// has a purpose-built dense sawgrass clump; it is the correct stand-in for Cladium.
		{ TEXT("sawgrass"), TEXT("Sawgrass"), TEXT("Cladium jamaicense"),
			EHabit::Grass, EZone::EvergladesMarsh, EWind::Blades, EFarMode::Fade,
			VV_P_FLW("SM_VV_Sawgrass_Dense_A"),
			180.f, 90.f, 0.80f, 1.35f, 1800.f, 16000.f, 260, 400000.f, 0.85f, false, false, 0.05f },

		// Muhly grass: the pink-flowered marl prairie grass. No dedicated asset; the tall
		// grass clump reads correctly at the distances it is used.
		{ TEXT("muhly"), TEXT("Muhly Grass"), TEXT("Muhlenbergia filipes"),
			EHabit::Grass, EZone::EvergladesMarsh, EWind::Blades, EFarMode::Fade,
			VV_P_HRIS("SM_HR_TallGrassClump"),
			120.f, 70.f, 0.70f, 1.10f, 1500.f, 13000.f, 90, 80000.f, 0.35f, false, false, 0.06f },

		// Maidencane: submerged-edge grass. Stand-in is the photogrammetry grass carpet.
		{ TEXT("maidencane"), TEXT("Maidencane"), TEXT("Panicum hemitomon"),
			EHabit::Grass, EZone::EvergladesMarsh, EWind::Blades, EFarMode::Fade,
			VV_P_PH("grass_medium_02", "grass_medium_02_e"),
			110.f, 65.f, 0.90f, 1.60f, 1200.f, 11000.f, 160, 30000.f, 0.80f, false, false, 0.05f },

		// Periphyton mat: the algae mat under open water. Ground cover, no shadow.
		{ TEXT("periphyton"), TEXT("Periphyton Mat"), TEXT("Periphyton complex"),
			EHabit::Ground, EZone::EvergladesMarsh, EWind::None, EFarMode::Fade,
			VV_P_PH("grass_medium_02", "grass_medium_02_a"),
			8.f, 200.f, 1.10f, 1.70f, 800.f, 8000.f, 220, 120000.f, 1.0f, false, false, 0.08f },

		// ================================================ BIG CYPRESS SWAMP
		// Bald cypress: the Everglades icon. Two purpose-built cypress meshes exist.
		{ TEXT("baldcypress"), TEXT("Bald Cypress"), TEXT("Taxodium distichum"),
			EHabit::ColumnarTree, EZone::BigCypressSwamp, EWind::Gentle, EFarMode::Imposter,
			VV_P_FLW("SM_VV_Cypress_Bald_A"),
			2400.f, 800.f, 0.75f, 1.20f, 2500.f, 60000.f, 26, 12.f, 0.95f, true, true, 0.03f },

		// Pond cypress: narrower, more columnar. The B variant of the same pair.
		{ TEXT("pondcypress"), TEXT("Pond Cypress"), TEXT("Taxodium ascendens"),
			EHabit::ColumnarTree, EZone::BigCypressSwamp, EWind::Gentle, EFarMode::Imposter,
			VV_P_FLW("SM_VV_Cypress_Bald_B"),
			1500.f, 450.f, 0.75f, 1.15f, 2500.f, 55000.f, 22, 15.f, 0.90f, true, true, 0.03f },

		// Columnar cypress: the tall narrow swamp tree, 40k tris at LOD0, 482 at LOD4.
		{ TEXT("columnarcypress"), TEXT("Columnar Cypress"), TEXT("Taxodium distichum"),
			EHabit::ColumnarTree, EZone::BigCypressSwamp, EWind::Gentle, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_CypressColumnar"),
			1200.f, 400.f, 0.80f, 1.30f, 2500.f, 70000.f, 20, 10.f, 0.90f, true, true, 0.03f },

		// Buttress swamp tree: the giant with flared roots, 39 m, 109k tris at LOD0.
		{ TEXT("buttresstree"), TEXT("Buttress Swamp Giant"), TEXT("Taxodium distichum"),
			EHabit::CanopyTree, EZone::BigCypressSwamp, EWind::Gentle, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_ButtressSwampTree"),
			3958.f, 1200.f, 0.45f, 0.70f, 3000.f, 80000.f, 6, 2.f, 0.95f, true, true, 0.03f },

		// Swamp banyan with aerial prop roots, 18.9 m, 108k tris at LOD0.
		{ TEXT("swampbanyan"), TEXT("Swamp Banyan"), TEXT("Ficus aurea"),
			EHabit::CanopyTree, EZone::BigCypressSwamp, EWind::Gentle, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_SwampBanyan_18m"),
			1890.f, 1100.f, 0.70f, 1.00f, 3000.f, 75000.f, 8, 3.f, 0.85f, true, true, 0.03f },

		// Cypress knees: the most recognisable Everglades silhouette detail. Stand-in is the
		// dead trunk cut down in scale; a purpose-built knee mesh is on the purchase list.
		{ TEXT("cypressknee"), TEXT("Cypress Knee"), TEXT("Taxodium distichum (knee)"),
			EHabit::Shrub, EZone::BigCypressSwamp, EWind::None, EFarMode::LowPoly,
			VV_P_FOL("tree_stump_01", "tree_stump_01"),
			60.f, 40.f, 0.60f, 1.30f, 1200.f, 18000.f, 60, 40.f, 0.85f, false, false, 0.05f },

		// Spanish moss: the signature epiphyte. The moss_01 set is a real moss scan, which
		// reads correctly hanging from branches.
		{ TEXT("spanishmoss"), TEXT("Spanish Moss"), TEXT("Tillandsia usneoides"),
			EHabit::Aerial, EZone::BigCypressSwamp, EWind::Hanging, EFarMode::Fade,
			VV_P_FPH("moss_01", "moss_01_tall_a_LOD0"),
			150.f, 120.f, 0.80f, 1.40f, 1500.f, 26000.f, 40, 20.f, 0.f, false, false, 0.07f },

		// Resurrection fern: epiphyte on trunks. moss_01_b is the closest scan.
		{ TEXT("resurrectionfern"), TEXT("Resurrection Fern"), TEXT("Pleopeltis michauxiana"),
			EHabit::Aerial, EZone::BigCypressSwamp, EWind::Hanging, EFarMode::Fade,
			VV_P_FPH("moss_01", "moss_01_b_LOD0"),
			30.f, 60.f, 0.80f, 1.30f, 900.f, 12000.f, 50, 25.f, 0.f, false, false, 0.08f },

		// Royal fern: tall swamp fern.
		{ TEXT("royalfern"), TEXT("Royal Fern"), TEXT("Osmunda regalis"),
			EHabit::Herb, EZone::BigCypressSwamp, EWind::Gentle, EFarMode::Fade,
			VV_P_FOL("fern_02", "fern_02_a"),
			140.f, 120.f, 0.85f, 1.25f, 1200.f, 16000.f, 90, 45.f, 0.75f, false, false, 0.06f },

		// Jungle fern clump: dense 4.9k-tri clump with 4 LODs down to 312 tris.
		{ TEXT("junglefern"), TEXT("Jungle Fern Clump"), TEXT("Blechnum serrulatum"),
			EHabit::Herb, EZone::BigCypressSwamp, EWind::Gentle, EFarMode::Fade,
			VV_P_HRIS("SM_HR_JungleFernClump"),
			300.f, 260.f, 0.80f, 1.25f, 1400.f, 20000.f, 80, 60.f, 0.70f, false, false, 0.06f },

		// Elephant ear clump: the big tropical leaves at the water's edge.
		{ TEXT("elephantear"), TEXT("Elephant Ear"), TEXT("Colocasia esculenta"),
			EHabit::Herb, EZone::BigCypressSwamp, EWind::Gentle, EFarMode::Fade,
			VV_P_HRIS("SM_HR_ElephantEarClump"),
			300.f, 240.f, 0.80f, 1.30f, 1400.f, 18000.f, 70, 50.f, 0.90f, false, false, 0.06f },

		// Broadleaf canopy: hammock canopy tree, 25 m, 51k tris at LOD0.
		{ TEXT("broadleaf"), TEXT("Broadleaf Canopy"), TEXT("Quercus virginiana"),
			EHabit::CanopyTree, EZone::HardwoodHammock, EWind::Gentle, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_BroadleafCanopy"),
			2499.f, 1600.f, 0.60f, 0.95f, 3000.f, 70000.f, 14, 6.f, 0.40f, true, true, 0.03f },

		// ================================================ PINE FLATWOODS
		// Slash pine: the flatwoods dominant. 54k tris at LOD0, 1358 at LOD3.
		{ TEXT("slashpine"), TEXT("Slash Pine"), TEXT("Pinus elliottii"),
			EHabit::ColumnarTree, EZone::PineFlatwoods, EWind::Gentle, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_PineMature"),
			1800.f, 600.f, 0.85f, 1.30f, 2500.f, 70000.f, 30, 18.f, 0.20f, true, true, 0.03f },

		// Pine sapling: the flatwoods understory pine.
		{ TEXT("pinesapling"), TEXT("Pine Sapling"), TEXT("Pinus elliottii (sapling)"),
			EHabit::Shrub, EZone::PineFlatwoods, EWind::Gentle, EFarMode::LowPoly,
			VV_P_FOL("pine_sapling_small", "pine_sapling_small_a"),
			250.f, 150.f, 0.80f, 1.30f, 1200.f, 24000.f, 90, 400.f, 0.15f, false, false, 0.05f },

		// Saw palmetto: the flatwoods ground palm. Stand-in is the low fan palm at a small
		// scale, which is visually the right shape; a real Serenoa asset is on the buy list.
		{ TEXT("sawpalmetto"), TEXT("Saw Palmetto"), TEXT("Serenoa repens"),
			EHabit::FanPalm, EZone::PineFlatwoods, EWind::Fronds, EFarMode::LowPoly,
			VV_P_HRIS("SM_HR_FanPalm_8m"),
			150.f, 220.f, 0.20f, 0.32f, 1500.f, 26000.f, 260, 900.f, 0.25f, false, false, 0.05f },

		// Wiregrass: the flatwoods ground grass.
		{ TEXT("wiregrass"), TEXT("Wiregrass"), TEXT("Aristida stricta"),
			EHabit::Grass, EZone::PineFlatwoods, EWind::Blades, EFarMode::Fade,
			VV_P_FOL("grass_bermuda_01", "grass_bermuda_01_small_a"),
			70.f, 50.f, 0.80f, 1.30f, 1000.f, 12000.f, 300, 150000.f, 0.15f, false, false, 0.05f },

		// Gallberry: the flatwoods shrub.
		{ TEXT("gallberry"), TEXT("Gallberry"), TEXT("Ilex glabra"),
			EHabit::Shrub, EZone::PineFlatwoods, EWind::Gentle, EFarMode::LowPoly,
			VV_P_PH("shrub_02", "shrub_02_c"),
			140.f, 150.f, 0.80f, 1.25f, 1200.f, 20000.f, 120, 500.f, 0.25f, false, false, 0.05f },

		// ================================================ HARDWOOD HAMMOCK
		// Live oak: the hammock canopy. Stand-in is the broadleaf canopy at full scale; a
		// dedicated Quercus asset with Spanish moss is on the buy list.
		{ TEXT("liveoak"), TEXT("Live Oak"), TEXT("Quercus virginiana"),
			EHabit::CanopyTree, EZone::HardwoodHammock, EWind::Gentle, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_BroadleafCanopy"),
			1900.f, 2000.f, 0.70f, 1.10f, 3000.f, 65000.f, 16, 8.f, 0.30f, true, true, 0.03f },

		// Laurel oak: narrower hammock oak.
		{ TEXT("laureloak"), TEXT("Laurel Oak"), TEXT("Quercus laurifolia"),
			EHabit::CanopyTree, EZone::HardwoodHammock, EWind::Gentle, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_BroadleafCanopy"),
			1700.f, 1400.f, 0.60f, 0.95f, 3000.f, 60000.f, 12, 7.f, 0.30f, true, true, 0.03f },

		// Gumbo limbo: the tourist-tree with peeling red bark. Stand-in is the tropical bush
		// scaled up; the bark colour is handled by the material.
		{ TEXT("gumbolimbo"), TEXT("Gumbo Limbo"), TEXT("Bursera simaruba"),
			EHabit::CanopyTree, EZone::HardwoodHammock, EWind::Gentle, EFarMode::LowPoly,
			VV_P_HRIS("SM_HR_TropicalBush2m"),
			1500.f, 1000.f, 1.60f, 2.40f, 2500.f, 45000.f, 8, 4.f, 0.25f, true, true, 0.04f },

		// Sea grape: the round-leaved coastal shrub.
		{ TEXT("seagrape"), TEXT("Sea Grape"), TEXT("Coccoloba uvifera"),
			EHabit::Shrub, EZone::HardwoodHammock, EWind::Gentle, EFarMode::LowPoly,
			VV_P_FPH("shrub_04", "shrub_04"),
			400.f, 500.f, 0.80f, 1.40f, 1500.f, 30000.f, 40, 60.f, 0.15f, false, true, 0.05f },

		// Coco plum: dense hammock-edge shrub.
		{ TEXT("cocoplum"), TEXT("Coco Plum"), TEXT("Chrysobalanus icaco"),
			EHabit::Shrub, EZone::HardwoodHammock, EWind::Gentle, EFarMode::LowPoly,
			VV_P_PH("shrub_02", "shrub_02_a"),
			200.f, 250.f, 0.90f, 1.50f, 1200.f, 24000.f, 60, 120.f, 0.20f, false, false, 0.05f },

		// Dahoon holly: wetland hammock shrub.
		{ TEXT("dahoonholly"), TEXT("Dahoon Holly"), TEXT("Ilex cassine"),
			EHabit::Shrub, EZone::HardwoodHammock, EWind::Gentle, EFarMode::LowPoly,
			VV_P_PH("shrub_02", "shrub_02_d"),
			500.f, 300.f, 0.80f, 1.25f, 1400.f, 26000.f, 40, 80.f, 0.45f, false, false, 0.05f },

		// Dense shrub: the generic hammock understory, 14.7k tris at LOD0.
		{ TEXT("denseshrub"), TEXT("Dense Understory Shrub"), TEXT("Psychotria nervosa"),
			EHabit::Shrub, EZone::HardwoodHammock, EWind::Gentle, EFarMode::LowPoly,
			VV_P_HRIS("SM_HR_DenseShrub"),
			300.f, 280.f, 0.80f, 1.30f, 1300.f, 22000.f, 90, 200.f, 0.40f, false, false, 0.05f },

		// Swamp bush broad: the wide wetland bush, 32k tris at LOD0.
		{ TEXT("swampbush"), TEXT("Broad Swamp Bush"), TEXT("Baccharis halimifolia"),
			EHabit::Shrub, EZone::BigCypressSwamp, EWind::Gentle, EFarMode::LowPoly,
			VV_P_HRIS("SM_HR_SwampBushBroad"),
			300.f, 320.f, 0.80f, 1.25f, 1300.f, 24000.f, 80, 180.f, 0.75f, false, false, 0.05f },

		// Tropical bush: the 2 m tropical understory, 42k tris at LOD0.
		{ TEXT("tropicalbush"), TEXT("Tropical Bush"), TEXT("Ardisia escallonioides"),
			EHabit::Shrub, EZone::HardwoodHammock, EWind::Gentle, EFarMode::LowPoly,
			VV_P_HRIS("SM_HR_TropicalBush2m"),
			300.f, 300.f, 0.75f, 1.20f, 1300.f, 22000.f, 100, 220.f, 0.30f, false, false, 0.05f },

		// Heliconia: the tropical flowering understory.
		{ TEXT("heliconia"), TEXT("Heliconia"), TEXT("Heliconia latispatha"),
			EHabit::Herb, EZone::HardwoodHammock, EWind::Gentle, EFarMode::Fade,
			VV_P_HRIS("SM_HR_HeliconiaClump"),
			300.f, 240.f, 0.80f, 1.25f, 1300.f, 18000.f, 50, 40.f, 0.60f, false, false, 0.06f },

		// Bird of paradise: the tall tropical flower.
		{ TEXT("birdofparadise"), TEXT("Bird of Paradise"), TEXT("Strelitzia reginae"),
			EHabit::Herb, EZone::HardwoodHammock, EWind::Gentle, EFarMode::Fade,
			VV_P_HRIS("SM_HR_BirdOfParadise"),
			300.f, 200.f, 0.80f, 1.25f, 1300.f, 16000.f, 40, 30.f, 0.50f, false, false, 0.06f },

		// Anthurium: the glossy-leaved tropical ground plant.
		{ TEXT("anthurium"), TEXT("Anthurium"), TEXT("Anthurium spp."),
			EHabit::Herb, EZone::HardwoodHammock, EWind::Gentle, EFarMode::Fade,
			VV_P_FPH("anthurium_botany_01", "anthurium_botany_01_a"),
			120.f, 120.f, 0.85f, 1.30f, 1100.f, 14000.f, 70, 60.f, 0.55f, false, false, 0.07f },

		// Calathea: the patterned tropical leaf.
		{ TEXT("calathea"), TEXT("Calathea"), TEXT("Calathea orbifolia"),
			EHabit::Herb, EZone::HardwoodHammock, EWind::Gentle, EFarMode::Fade,
			VV_P_FPH("calathea_orbifolia_01", "calathea_orbifolia_01_a"),
			110.f, 110.f, 0.85f, 1.30f, 1100.f, 14000.f, 70, 60.f, 0.55f, false, false, 0.07f },

		// ================================================ PALMS
		// Cabbage palm / Sabal: the Florida state tree. Stand-in is the royal palm at a
		// reduced scale with the crown kept; a real Sabal asset is on the buy list.
		{ TEXT("sabal"), TEXT("Cabbage Palm"), TEXT("Sabal palmetto"),
			EHabit::Palm, EZone::HardwoodHammock, EWind::Fronds, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_RoyalPalm_20m"),
			1800.f, 500.f, 0.55f, 0.90f, 2500.f, 70000.f, 40, 20.f, 0.30f, true, true, 0.03f },

		// Royal palm: the tall smooth-trunked palm, 62k tris at LOD0, 1552 at LOD3.
		{ TEXT("royalpalm"), TEXT("Royal Palm"), TEXT("Roystonea regia"),
			EHabit::Palm, EZone::HardwoodHammock, EWind::Fronds, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_RoyalPalm_20m"),
			1919.f, 600.f, 0.80f, 1.20f, 2500.f, 75000.f, 12, 5.f, 0.35f, true, true, 0.03f },

		// Coconut palm: the beach palm, 82k tris at LOD0, 2072 at LOD3.
		{ TEXT("coconutpalm"), TEXT("Coconut Palm"), TEXT("Cocos nucifera"),
			EHabit::Palm, EZone::AtlanticBeach, EWind::Fronds, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_CoconutPalm_15m"),
			1528.f, 550.f, 0.80f, 1.25f, 2500.f, 70000.f, 10, 4.f, 0.25f, true, true, 0.04f },

		// Detailed palm: the mid-height pinnate palm, 37k tris at LOD0.
		{ TEXT("palmdetailed"), TEXT("Cabbage Palm (young)"), TEXT("Sabal palmetto (young)"),
			EHabit::Palm, EZone::HardwoodHammock, EWind::Fronds, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_PalmDetailed"),
			888.f, 400.f, 0.80f, 1.25f, 2200.f, 60000.f, 18, 8.f, 0.35f, true, true, 0.03f },

		// Fan palm / paurotis: the clumping fan palm of the swamp edge.
		{ TEXT("fanpalm"), TEXT("Fan Palm"), TEXT("Acoelorrhaphe wrightii"),
			EHabit::FanPalm, EZone::BigCypressSwamp, EWind::Fronds, EFarMode::LowPoly,
			VV_P_HRIS("SM_HR_FanPalm_8m"),
			828.f, 400.f, 0.70f, 1.10f, 2000.f, 45000.f, 40, 30.f, 0.85f, false, true, 0.04f },

		// Young palm: the juvenile understory palm.
		{ TEXT("youngpalm"), TEXT("Young Palm"), TEXT("Sabal palmetto (juvenile)"),
			EHabit::FanPalm, EZone::PineFlatwoods, EWind::Fronds, EFarMode::LowPoly,
			VV_P_HRIS("SM_HR_YoungPalmLow"),
			300.f, 280.f, 0.80f, 1.30f, 1600.f, 35000.f, 120, 300.f, 0.25f, false, false, 0.05f },

		// Banana palm: the broad-leaved tropical.
		{ TEXT("bananapalm"), TEXT("Banana Palm"), TEXT("Musa spp."),
			EHabit::Herb, EZone::HardwoodHammock, EWind::Fronds, EFarMode::Fade,
			VV_P_HRIS("SM_HR_BananaPalm"),
			332.f, 260.f, 0.80f, 1.30f, 1500.f, 22000.f, 45, 35.f, 0.55f, false, false, 0.06f },

		// Tree fern: the 5 m swamp tree fern, 53k tris at LOD0.
		{ TEXT("treefern"), TEXT("Tree Fern"), TEXT("Blechnum brasiliense"),
			EHabit::Herb, EZone::BigCypressSwamp, EWind::Fronds, EFarMode::Fade,
			VV_P_HRIS("SM_HR_TreeFern_5m"),
			516.f, 320.f, 0.80f, 1.25f, 1600.f, 28000.f, 60, 50.f, 0.80f, false, false, 0.06f },

		// Fern clump: the low fern carpet clump.
		{ TEXT("fernclump"), TEXT("Fern Clump"), TEXT("Nephrolepis exaltata"),
			EHabit::Herb, EZone::BigCypressSwamp, EWind::Gentle, EFarMode::Fade,
			VV_P_HRIS("SM_HR_FernClumps"),
			300.f, 260.f, 0.80f, 1.30f, 1300.f, 18000.f, 90, 70.f, 0.65f, false, false, 0.06f },

		// ================================================ MANGROVE COAST
		// Red mangrove: prop-root fringe. No mangrove asset exists; the banyan's aerial
		// prop roots are the closest structural match, which is why it is bound here too.
		{ TEXT("redmangrove"), TEXT("Red Mangrove"), TEXT("Rhizophora mangle"),
			EHabit::CanopyTree, EZone::MangroveCoast, EWind::Gentle, EFarMode::Imposter,
			VV_P_HRIS("SM_HR_SwampBanyan_18m"),
			900.f, 700.f, 0.40f, 0.62f, 2200.f, 55000.f, 30, 40.f, 1.0f, true, true, 0.03f },

		// Black mangrove: the pneumatophore fringe.
		{ TEXT("blackmangrove"), TEXT("Black Mangrove"), TEXT("Avicennia germinans"),
			EHabit::CanopyTree, EZone::MangroveCoast, EWind::Gentle, EFarMode::LowPoly,
			VV_P_HRIS("SM_HR_SwampBushBroad"),
			1200.f, 600.f, 2.20f, 3.40f, 2000.f, 45000.f, 22, 30.f, 1.0f, true, true, 0.03f },

		// White mangrove: the inland mangrove shrub.
		{ TEXT("whitemangrove"), TEXT("White Mangrove"), TEXT("Laguncularia racemosa"),
			EHabit::Shrub, EZone::MangroveCoast, EWind::Gentle, EFarMode::LowPoly,
			VV_P_PH("shrub_02", "shrub_02_b"),
			700.f, 450.f, 1.20f, 2.00f, 1800.f, 32000.f, 18, 25.f, 0.95f, false, true, 0.04f },

		// Buttonwood: the coastal shrub at the mangrove landward edge.
		{ TEXT("buttonwood"), TEXT("Buttonwood"), TEXT("Conocarpus erectus"),
			EHabit::Shrub, EZone::MangroveCoast, EWind::Gentle, EFarMode::LowPoly,
			VV_P_FOL("shrub_01", "shrub_01"),
			600.f, 400.f, 0.80f, 1.40f, 1800.f, 30000.f, 16, 20.f, 0.90f, false, true, 0.04f },

		// Seagrass: subtidal bottom cover.
		{ TEXT("seagrass"), TEXT("Turtle Grass"), TEXT("Thalassia testudinum"),
			EHabit::Ground, EZone::MangroveCoast, EWind::Blades, EFarMode::Fade,
			VV_P_PH("grass_medium_02", "grass_medium_02_b"),
			25.f, 80.f, 1.20f, 2.00f, 600.f, 7000.f, 180, 200000.f, 1.0f, false, false, 0.06f },

		// ================================================ BEACHES
		{ TEXT("seaoats"), TEXT("Sea Oats"), TEXT("Uniola paniculata"),
			EHabit::Grass, EZone::AtlanticBeach, EWind::Blades, EFarMode::Fade,
			VV_P_FOL("grass_medium_01", "grass_medium_01_tall_a_LOD0"),
			120.f, 60.f, 0.70f, 1.10f, 1200.f, 14000.f, 180, 60000.f, 0.10f, false, false, 0.06f },

		{ TEXT("beachgrass"), TEXT("Beach Grass"), TEXT("Panicum amarum"),
			EHabit::Grass, EZone::GulfBeach, EWind::Blades, EFarMode::Fade,
			VV_P_FOL("grass_bermuda_01", "grass_bermuda_01_medium_a"),
			90.f, 55.f, 0.80f, 1.30f, 1100.f, 13000.f, 170, 50000.f, 0.10f, false, false, 0.06f },

		// ================================================ CANAL VERGE
		// Cattail dominates the canal the player drives past constantly - authentic, and it
		// is the single most-seen wetland plant in the game.
		{ TEXT("cattail"), TEXT("Dominican Cattail"), TEXT("Typha domingensis"),
			EHabit::Grass, EZone::CanalVerge, EWind::Blades, EFarMode::Fade,
			VV_P_FLW("SM_VV_Cattail_Clump_A"),
			260.f, 90.f, 0.80f, 1.30f, 1500.f, 16000.f, 240, 260000.f, 1.0f, false, false, 0.05f },

		// Common reed: the tall canal grass.
		{ TEXT("reed"), TEXT("Common Reed"), TEXT("Phragmites australis"),
			EHabit::Grass, EZone::CanalVerge, EWind::Blades, EFarMode::Fade,
			VV_P_HRIS("SM_HR_TallGrassClump"),
			300.f, 80.f, 0.85f, 1.25f, 1500.f, 15000.f, 110, 80000.f, 1.0f, false, false, 0.05f },

		// Torpedo grass: the low canal-bank grass.
		{ TEXT("torpedograss"), TEXT("Torpedo Grass"), TEXT("Panicum repens"),
			EHabit::Grass, EZone::CanalVerge, EWind::Blades, EFarMode::Fade,
			VV_P_FOL("grass_bermuda_01", "grass_bermuda_01_medium_c"),
			70.f, 50.f, 0.80f, 1.30f, 900.f, 11000.f, 200, 120000.f, 0.70f, false, false, 0.06f },

		// Primrose willow: the yellow-flowered canal shrub.
		{ TEXT("primrosewillow"), TEXT("Primrose Willow"), TEXT("Ludwigia peruviana"),
			EHabit::Herb, EZone::CanalVerge, EWind::Gentle, EFarMode::Fade,
			VV_P_FOL("flower_heliophila", "flower_heliophila_medium"),
			220.f, 160.f, 0.70f, 1.10f, 1200.f, 16000.f, 70, 40000.f, 0.95f, false, false, 0.06f },

		// Weed plant: the generic canal-bank weed.
		{ TEXT("canalweed"), TEXT("Canal Bank Weed"), TEXT("Various"),
			EHabit::Herb, EZone::CanalVerge, EWind::Gentle, EFarMode::Fade,
			VV_P_PH("weed_plant_02", "weed_plant_02_b_LOD0"),
			60.f, 60.f, 0.90f, 1.50f, 900.f, 10000.f, 150, 90000.f, 0.80f, false, false, 0.07f },

		// ================================================ LAKE OKEECHOBEE SHORE
		// The levee face is mowed grass, which the photogrammetry carpet reads as exactly.
		{ TEXT("leveegrass"), TEXT("Levee Grass"), TEXT("Cynodon dactylon"),
			EHabit::Grass, EZone::LakeShore, EWind::Blades, EFarMode::Fade,
			VV_P_PH("grass_medium_02", "grass_medium_02_c"),
			60.f, 60.f, 0.90f, 1.40f, 900.f, 10000.f, 160, 200000.f, 0.30f, false, false, 0.06f },

		// Pickerelweed: the purple-flowered shallow-water plant.
		{ TEXT("pickerelweed"), TEXT("Pickerelweed"), TEXT("Pontederia cordata"),
			EHabit::Herb, EZone::LakeShore, EWind::Gentle, EFarMode::Fade,
			VV_P_FOL("celandine_01", "celandine_01_a_LOD0"),
			90.f, 70.f, 0.90f, 1.40f, 1100.f, 14000.f, 90, 70000.f, 1.0f, false, false, 0.06f },

		// Alligator flag: the tall aquatic herb.
		{ TEXT("alligatorflag"), TEXT("Alligator Flag"), TEXT("Thalia geniculata"),
			EHabit::Herb, EZone::LakeShore, EWind::Gentle, EFarMode::Fade,
			VV_P_FOL("dandelion_01", "dandelion_01_b_LOD0"),
			250.f, 180.f, 1.00f, 1.60f, 1200.f, 15000.f, 60, 35000.f, 1.0f, false, false, 0.06f },

		// Water lily: the floating pad.
		{ TEXT("waterlily"), TEXT("Water Lily"), TEXT("Nymphaea odorata"),
			EHabit::Ground, EZone::LakeShore, EWind::None, EFarMode::Fade,
			VV_P_PH("grass_medium_02", "grass_medium_02_d"),
			20.f, 90.f, 1.40f, 2.40f, 800.f, 9000.f, 140, 90000.f, 1.0f, false, false, 0.07f },

		// ================================================ FLORIDA KEYS
		{ TEXT("joewood"), TEXT("Joe Wood"), TEXT("Jacquinia keyensis"),
			EHabit::Shrub, EZone::FloridaKeys, EWind::Gentle, EFarMode::LowPoly,
			VV_P_PH("shrub_03", "shrub_03_a"),
			300.f, 250.f, 0.90f, 1.40f, 1400.f, 24000.f, 30, 60.f, 0.10f, false, false, 0.05f },

		{ TEXT("keysthatch"), TEXT("Keys Thatch Palm"), TEXT("Leucothrinax morrisii"),
			EHabit::Palm, EZone::FloridaKeys, EWind::Fronds, EFarMode::LowPoly,
			VV_P_HRIS("SM_HR_FanPalm_8m"),
			600.f, 280.f, 0.55f, 0.80f, 1800.f, 38000.f, 20, 35.f, 0.15f, false, true, 0.04f },

		// ================================================ NON-PLANT SCENERY
		// Rocks and deadwood are not species but they belong in the same scatter pass, so
		// they get entries instead of a second system.
		{ TEXT("mossyrock"), TEXT("Mossy Swamp Rock"), TEXT("Limestone"),
			EHabit::Ground, EZone::BigCypressSwamp, EWind::None, EFarMode::LowPoly,
			VV_P_HRIS("SM_HR_MossySwampRocks"),
			300.f, 350.f, 0.70f, 1.40f, 1200.f, 22000.f, 30, 0.f, 0.60f, false, false, 0.08f },

		{ TEXT("boulder"), TEXT("Limestone Boulder"), TEXT("Limestone"),
			EHabit::Ground, EZone::PineFlatwoods, EWind::None, EFarMode::LowPoly,
			VV_P_FOL("boulder_01", "boulder_01"),
			200.f, 250.f, 0.60f, 1.30f, 1200.f, 20000.f, 12, 0.f, 0.20f, false, false, 0.08f },

		{ TEXT("rootcluster"), TEXT("Root Cluster"), TEXT("Live oak roots"),
			EHabit::Ground, EZone::HardwoodHammock, EWind::None, EFarMode::LowPoly,
			VV_P_PH("root_cluster_01", "root_cluster_01"),
			151.f, 200.f, 0.80f, 1.30f, 1200.f, 18000.f, 14, 0.f, 0.35f, false, false, 0.08f },

		{ TEXT("deadsnag"), TEXT("Dead Snag"), TEXT("Dead Taxodium"),
			EHabit::ColumnarTree, EZone::BigCypressSwamp, EWind::None, EFarMode::LowPoly,
			VV_P_FOL("dead_tree_trunk", "dead_tree_trunk"),
			900.f, 300.f, 0.70f, 1.30f, 1500.f, 30000.f, 8, 2.f, 0.80f, true, true, 0.05f },

		{ TEXT("deadsnag2"), TEXT("Dead Snag (b)"), TEXT("Dead Taxodium"),
			EHabit::ColumnarTree, EZone::BigCypressSwamp, EWind::None, EFarMode::LowPoly,
			VV_P_FOL("dead_tree_trunk_02", "dead_tree_trunk_02"),
			900.f, 300.f, 0.70f, 1.30f, 1500.f, 30000.f, 8, 2.f, 0.80f, true, true, 0.05f },

		{ TEXT("drybranches"), TEXT("Dry Branches"), TEXT("Deadwood"),
			EHabit::Ground, EZone::PineFlatwoods, EWind::None, EFarMode::Fade,
			VV_P_FOL("dry_branches_medium_01", "dry_branches_medium_01_a"),
			120.f, 160.f, 0.80f, 1.30f, 1000.f, 14000.f, 20, 0.f, 0.10f, false, false, 0.07f },

		{ TEXT("stump"), TEXT("Tree Stump"), TEXT("Deadwood"),
			EHabit::Ground, EZone::PineFlatwoods, EWind::None, EFarMode::LowPoly,
			VV_P_FOL("tree_stump_02", "tree_stump_02"),
			80.f, 120.f, 0.70f, 1.30f, 1000.f, 16000.f, 12, 0.f, 0.20f, false, false, 0.07f },
	};

	#undef VV_P_HRIS
	#undef VV_P_PH
	#undef VV_P_FLW
	#undef VV_P_FPH
	#undef VV_P_FOL

	struct FRegionalTree
	{
		FSpecies Species;
		float MaxWaterDepthCm;
	};

	#define VV_NV_SPEC(Id, Name, Latin, Habit, Zone, Asset, Height, Width, Min, Max, Collide, Flood) \
		{ { TEXT(Id), TEXT(Name), TEXT(Latin), EHabit::Habit, EZone::Zone, EWind::None, EFarMode::LowPoly, \
			Asset, Height, Width, Min, Max, 1600.f, 220000.f, 0, 0.f, 0.f, Collide, false }, Flood },
	inline const FRegionalTree GRegionalTrees[] =
	{
		#include "VVNevadaFlora.inl"
	};
	inline const FSpecies GRegionalGround[] =
	{
		{ TEXT("nv_goldgrass_a"), TEXT("Golden Nevada Bunchgrass A"), TEXT("Achnatherum hymenoides"), EHabit::Grass,
			EZone::PineFlatwoods, EWind::None, EFarMode::LowPoly,
			TEXT("/Game/VV/Nevada/V4/grass_medium_02/grass_medium_02/StaticMeshes/grass_medium_02_d.grass_medium_02_d"),
			26.f, 36.f, 1.55f, 2.75f, 1100.f, 140000.f, 0, 0.f, 0.f, false, false, 0.05f },
		{ TEXT("nv_goldgrass_b"), TEXT("Golden Nevada Bunchgrass B"), TEXT("Hesperostipa comata"), EHabit::Grass,
			EZone::PineFlatwoods, EWind::None, EFarMode::LowPoly,
			TEXT("/Game/VV/Nevada/V4/grass_medium_02/grass_medium_02/StaticMeshes/grass_medium_02_e.grass_medium_02_e"),
			40.f, 42.f, 1.35f, 2.35f, 1100.f, 145000.f, 0, 0.f, 0.f, false, false, 0.05f },
		{ TEXT("nv_goldgrass_c"), TEXT("Dry Basin Tuft C"), TEXT("Elymus elymoides"), EHabit::Grass,
			EZone::PineFlatwoods, EWind::None, EFarMode::LowPoly,
			TEXT("/Game/VV/Nevada/V4/grass_medium_01/grass_medium_01/StaticMeshes/grass_medium_01_large_a_LOD0.grass_medium_01_large_a_LOD0"),
			16.f, 32.f, 1.65f, 2.95f, 1100.f, 130000.f, 0, 0.f, 0.f, false, false, 0.05f },
		{ TEXT("nv_goldgrass_d"), TEXT("Tall Dry Ryegrass D"), TEXT("Leymus cinereus"), EHabit::Grass,
			EZone::PineFlatwoods, EWind::None, EFarMode::LowPoly,
			TEXT("/Game/VV/Nevada/V4/grass_medium_01/grass_medium_01/StaticMeshes/grass_medium_01_tall_a_LOD0.grass_medium_01_tall_a_LOD0"),
			32.f, 18.f, 1.55f, 2.65f, 1100.f, 140000.f, 0, 0.f, 0.f, false, false, 0.05f },
		{ TEXT("nv_sage_a"), TEXT("Great Basin Sagebrush A"), TEXT("Artemisia tridentata"), EHabit::Shrub,
			EZone::PineFlatwoods, EWind::None, EFarMode::LowPoly,
			TEXT("/Game/VV/Nevada/PH/wild_rooibos_bush/wild_rooibos_bush_1k/StaticMeshes/wild_rooibos_bush_a.wild_rooibos_bush_a"),
			54.f, 84.f, 1.05f, 2.05f, 1400.f, 210000.f, 0, 0.f, 0.f, false, false, 0.05f },
		{ TEXT("nv_sage_b"), TEXT("Great Basin Sagebrush B"), TEXT("Artemisia arbuscula"), EHabit::Shrub,
			EZone::PineFlatwoods, EWind::None, EFarMode::LowPoly,
			TEXT("/Game/VV/Nevada/PH/wild_rooibos_bush/wild_rooibos_bush_1k/StaticMeshes/wild_rooibos_bush_b.wild_rooibos_bush_b"),
			54.f, 52.f, 1.15f, 2.25f, 1400.f, 210000.f, 0, 0.f, 0.f, false, false, 0.05f },
		{ TEXT("nv_sage_c"), TEXT("Desert Rabbitbrush C"), TEXT("Chrysothamnus viscidiflorus"), EHabit::Shrub,
			EZone::PineFlatwoods, EWind::None, EFarMode::LowPoly,
			TEXT("/Game/VV/Nevada/PH/wild_rooibos_bush/wild_rooibos_bush_1k/StaticMeshes/wild_rooibos_bush_c.wild_rooibos_bush_c"),
			45.f, 47.f, 1.25f, 2.35f, 1400.f, 200000.f, 0, 0.f, 0.f, false, false, 0.05f },
	};
	#undef VV_NV_SPEC

	inline constexpr int32 NumSpecies = UE_ARRAY_COUNT(GSpecies);
	inline constexpr int32 NumRegionalTrees = UE_ARRAY_COUNT(GRegionalTrees);
	inline constexpr int32 FirstRegionalGround = NumSpecies + NumRegionalTrees;
	inline constexpr int32 NumStreamedSpecies = FirstRegionalGround + UE_ARRAY_COUNT(GRegionalGround);

	inline const FSpecies& StreamedSpecies(int32 Index)
	{
		if (Index < NumSpecies) return GSpecies[Index];
		if (Index < FirstRegionalGround) return GRegionalTrees[Index - NumSpecies].Species;
		return GRegionalGround[Index - FirstRegionalGround];
	}

	/** Species that have an asset path; the rest are documented gaps. */
	inline int32 CountBound()
	{
		int32 N = 0;
		for (int32 i = 0; i < NumSpecies; ++i)
		{
			if (GSpecies[i].AssetPath[0] != 0)
			{
				++N;
			}
		}
		return N;
	}

	/** Species index range for a zone, for contiguous scatter loops. */
	inline void ZoneRange(EZone Zone, int32& OutFirst, int32& OutCount)
	{
		OutFirst = 0;
		OutCount = 0;
		for (int32 i = 0; i < NumSpecies; ++i)
		{
			if (GSpecies[i].Zone == Zone)
			{
				if (OutCount == 0)
				{
					OutFirst = i;
				}
				++OutCount;
			}
		}
	}

	/** Human-readable zone name, for logs and the HUD. */
	inline const TCHAR* ZoneName(EZone Zone)
	{
		switch (Zone)
		{
		case EZone::EvergladesMarsh: return TEXT("EVERGLADES MARSH");
		case EZone::BigCypressSwamp: return TEXT("BIG CYPRESS SWAMP");
		case EZone::PineFlatwoods:   return TEXT("PINE FLATWOODS");
		case EZone::HardwoodHammock: return TEXT("HARDWOOD HAMMOCK");
		case EZone::MangroveCoast:   return TEXT("MANGROVE COAST");
		case EZone::AtlanticBeach:   return TEXT("ATLANTIC BEACH");
		case EZone::GulfBeach:       return TEXT("GULF BEACH");
		case EZone::FloridaKeys:     return TEXT("FLORIDA KEYS");
		case EZone::LakeShore:       return TEXT("LAKE OKEECHOBEE SHORE");
		case EZone::CanalVerge:      return TEXT("CANAL VERGE");
		default:                     return TEXT("UNKNOWN");
		}
	}
}
