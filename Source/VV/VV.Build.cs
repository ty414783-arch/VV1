using UnrealBuildTool;

public class VV : ModuleRules
{
	public VV(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// New code lives in subdirectories (Flora/, World/, Water/, Render/) so that no file
		// grows past the 400-line ceiling in Docs/CODE-STANDARD.md. UBT compiles every .cpp
		// under the module automatically; these are only the include roots.
		PublicIncludePaths.AddRange(new string[]
		{
			ModuleDirectory,
			System.IO.Path.Combine(ModuleDirectory, "Nevada"),
			System.IO.Path.Combine(ModuleDirectory, "Flora"),
			System.IO.Path.Combine(ModuleDirectory, "World"),
			System.IO.Path.Combine(ModuleDirectory, "Water"),
			System.IO.Path.Combine(ModuleDirectory, "Render"),
		});

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"ChaosVehicles",
			"DynamicWind",
			"AudioMotorSim",
			"AudioMotorSimStandardComponents",
			"MetasoundEngine",
			"ProceduralMeshComponent",
			"Soundscape",
			"Water",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore",
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"DynamicWindEditor",
				"Json",
				"JsonUtilities",
			});
		}
	}
}
