using UnrealBuildTool;
using System.Collections.Generic;

public class VVEditorTarget : TargetRules
{
	public VVEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("VV");
	}
}
