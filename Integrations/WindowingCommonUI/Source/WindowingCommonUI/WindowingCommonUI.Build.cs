using UnrealBuildTool;

public class WindowingCommonUI : ModuleRules
{
    public WindowingCommonUI(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "Core", "CoreUObject", "Engine", "UMG", "Slate", "SlateCore", "CommonUI", "WindowingPlugin"
        });
    }
}
