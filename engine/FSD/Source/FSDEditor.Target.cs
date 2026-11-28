// Build the authoring commandlet for Unreal Engine 4.27.2.
using UnrealBuildTool;

public class FSDEditorTarget : TargetRules
{
    // Keep the source module in the editor build only.
    public FSDEditorTarget(TargetInfo target) : base(target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.V2;
        ExtraModuleNames.Add("FSD");
    }
}
