// Clean Nevada V4 Basin & Range Flora Table (ZERO tropical palms, ZERO floating cliff shells!)
// Index 0: High-Alpine Mountain Conifer (>2500m Biome 5 ONLY)
VV_NV_SPEC("nv_sierrapine", "Great Basin Bristlecone Pine", "Pinus longaeva", CanopyTree, PineFlatwoods,
	TEXT("/Game/VV/Foliage/PH/pine_sapling_medium/pine_sapling_medium/StaticMeshes/pine_sapling_medium.pine_sapling_medium"),
	460.f, 220.f, 0.85f, 1.55f, false, 0.f)

// Index 1..4: Full 360-deg 3D Woody Great Basin Sagebrush & Rabbitbrush Shrubs
VV_NV_SPEC("nv_othonna_d", "Great Basin Big Sagebrush", "Artemisia tridentata", Shrub, PineFlatwoods,
	TEXT("/Game/VV/Nevada/PH/othonna_cerarioides/othonna_cerarioides_1k/StaticMeshes/othonna_cerarioides_d.othonna_cerarioides_d"),
	82.f, 65.f, 0.55f, 0.95f, false, 0.f)
VV_NV_SPEC("nv_othonna_e", "Rubber Rabbitbrush", "Ericameria nauseosa", Shrub, PineFlatwoods,
	TEXT("/Game/VV/Nevada/PH/othonna_cerarioides/othonna_cerarioides_1k/StaticMeshes/othonna_cerarioides_e.othonna_cerarioides_e"),
	72.f, 56.f, 0.55f, 0.98f, false, 0.f)
VV_NV_SPEC("nv_othonna_f", "Shadscale Saltbush", "Atriplex confertifolia", Shrub, PineFlatwoods,
	TEXT("/Game/VV/Nevada/PH/othonna_cerarioides/othonna_cerarioides_1k/StaticMeshes/othonna_cerarioides_f.othonna_cerarioides_f"),
	58.f, 46.f, 0.65f, 1.15f, false, 0.f)
VV_NV_SPEC("nv_othonna_g", "Low Desert Greasewood", "Sarcobatus vermiculatus", Shrub, PineFlatwoods,
	TEXT("/Game/VV/Nevada/PH/othonna_cerarioides/othonna_cerarioides_1k/StaticMeshes/othonna_cerarioides_g.othonna_cerarioides_g"),
	46.f, 48.f, 0.75f, 1.30f, false, 0.f)

// Index 5..6: Low Weathered Desert Field Stones (kept >= 20m clear of every road!)
VV_NV_SPEC("nv_stone_a", "Desert Quartzite Stone A", "Lithos", Ground, PineFlatwoods,
	TEXT("/Game/VV/Nevada/PH/namaqualand_boulders_01/namaqualand_boulders_01_1k/StaticMeshes/namaqualand_rocks_01_a.namaqualand_rocks_01_a"),
	25.f, 55.f, 0.75f, 1.45f, false, 0.f)
VV_NV_SPEC("nv_stone_b", "Desert Basalt Stone B", "Lithos", Ground, PineFlatwoods,
	TEXT("/Game/VV/Nevada/PH/namaqualand_boulders_01/namaqualand_boulders_01_1k/StaticMeshes/namaqualand_rocks_01_b.namaqualand_rocks_01_b"),
	21.f, 58.f, 0.75f, 1.45f, false, 0.f)

// Index 7..9: Deeply-Embedded Steep High-Mountain 3D Cliff Outcrops & Crags (NEVER in flat valleys or near roads!)
VV_NV_SPEC("nv_mtn_cliff_a", "Sierra Granite Cliff Outcrop A", "Rupes", Ground, PineFlatwoods,
	TEXT("/Game/VV/Nevada/PH/namaqualand_cliff_01/namaqualand_cliff_01_1k/StaticMeshes/namaqualand_cliff_01.namaqualand_cliff_01"),
	496.f, 828.f, 0.90f, 1.55f, false, 0.f)
VV_NV_SPEC("nv_mtn_cliff_b", "Great Basin Escarpment Cliff B", "Rupes", Ground, PineFlatwoods,
	TEXT("/Game/VV/Nevada/PH/namaqualand_cliff_02/namaqualand_cliff_02_1k/StaticMeshes/namaqualand_cliff_02.namaqualand_cliff_02"),
	718.f, 2023.f, 0.75f, 1.35f, false, 0.f)
VV_NV_SPEC("nv_mtn_crag_c", "Basalt Ridge Crag C", "Rupes", Ground, PineFlatwoods,
	TEXT("/Game/VV/Nevada/PH/rock_face_01/rock_face_01_1k/StaticMeshes/rock_face_01.rock_face_01"),
	356.f, 495.f, 0.95f, 1.65f, false, 0.f)
