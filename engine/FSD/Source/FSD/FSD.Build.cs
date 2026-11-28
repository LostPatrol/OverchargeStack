// Provide the editor commandlet and the small set of stock FSD types its graphs call.
using UnrealBuildTool;

public class FSD : ModuleRules
{
    // Build the authoring tools without adding a shipping dependency.
    public FSD(ReadOnlyTargetRules target) : base(target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "UMG", "SlateCore", "UnrealEd", "BlueprintGraph", "KismetCompiler", "UMGEditor"
        });
    }
}
