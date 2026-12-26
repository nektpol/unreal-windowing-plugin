// Developed by Neko Creative Technologies

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "Layout/WpWorkspaceLayoutPresets.h"

#include "Dom/JsonObject.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWpWorkspaceLayoutPresetsTest, "WindowingPlugin.M73.WorkspaceLayoutPresets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWpWorkspaceLayoutPresetsTest::RunTest(const FString&)
{
    using namespace WpWorkspaceLayoutPresets;
    IPlatformFile& Files = FPlatformFileManager::Get().GetPlatformFile();
    const FString Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectIntermediateDir(),
        TEXT("WindowingPluginTests"), FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".json")));
    ON_SCOPE_EXIT
    {
        Files.DeleteFile(*Path);
        Files.DeleteFile(*(Path + TEXT(".lock")));
    };

    TArray<FString> Names{TEXT("Old")};
    TestTrue(TEXT("A missing preset file lists no names"), List(Path, Names).IsSuccess() && Names.IsEmpty());
    FWpWorkspaceLayoutSnapshot Loaded;
    TestTrue(TEXT("Read reports a missing preset"), Read(Path, TEXT("Editing"), Loaded).Code == EWpWindowResultCode::NotFound);

    FWpWorkspaceLayoutSnapshot Snapshot;
    Snapshot.bHasDockLayoutPanel = true;
    Snapshot.PreferredSideWidths = FVector2D(404.5, 120.0);
    Snapshot.PreferredRowHeights = FVector2D(22.5, 191.0);
    Snapshot.bTopOwnsRightCorner = true;

    auto& Docked = Snapshot.Groups.AddDefaulted_GetRef();
    Docked.Title = INVTEXT("Tools");
    Docked.bHasDockSide = true;
    Docked.Side = EWpDockSide::Top;
    Docked.bCollapsed = true;
    Docked.Nodes = {
        {INDEX_NONE, NAME_None, true, 1.0},
        {0, NAME_None, false, 1.5},
        {1, FName(TEXT("Panel.A")), false, 0.0, true},
        {1, FName(TEXT("Panel.B")), false, 2.0},
        {0, FName(TEXT("Panel.C")), false, 0.5},
    };
    FWpLayoutFloatingPlacement Placement;
    Placement.NormalMin = FIntPoint(-1700, 40);
    Placement.NormalMax = FIntPoint(-1000, 590);
    Placement.WorkAreaMin = FIntPoint(-1920, 30);
    Placement.WorkAreaMax = FIntPoint(0, 1080);
    Placement.MonitorId = TEXT("DISPLAY2");
    Placement.Dpi = 144;
    Placement.bMaximized = true;

    auto& FloatingGroup = Snapshot.Groups.AddDefaulted_GetRef();
    FloatingGroup.Title = INVTEXT("Notes");
    FloatingGroup.bFloating = true;
    FloatingGroup.Nodes = {{INDEX_NONE, NAME_None, false, 1.0}, {0, FName(TEXT("Panel.D")), false, 1.0}};
    FloatingGroup.Placement = Placement;
    Snapshot.FloatingPanels.Add({FName(TEXT("Panel.E")), Placement});

    if (!TestTrue(TEXT("Write a workspace with nested splits and floating windows"),
            Save(Path, TEXT("  Review  "), Snapshot).IsSuccess()) ||
        !TestTrue(TEXT("Write another preset without replacing the first"), Save(Path, TEXT("Editing"), {}).IsSuccess()) ||
        !TestTrue(TEXT("Read the first preset by a different case"), Read(Path, TEXT("review"), Loaded).IsSuccess()))
    {
        return false;
    }

    TestTrue(TEXT("List returns both names sorted"), List(Path, Names).IsSuccess() &&
        Names == TArray<FString>{TEXT("Editing"), TEXT("Review")});
    TestTrue(TEXT("Capture preferences survive JSON round trip"),
        Loaded.bHasDockLayoutPanel && Loaded.bTopOwnsRightCorner &&
        Loaded.PreferredSideWidths == Snapshot.PreferredSideWidths &&
        Loaded.PreferredRowHeights == Snapshot.PreferredRowHeights);
    if (TestEqual(TEXT("Both groups survive JSON round trip"), Loaded.Groups.Num(), 2))
    {
        const auto& Group = Loaded.Groups[0];
        TestTrue(TEXT("Dock state survives JSON round trip"), Group.Title.ToString() == TEXT("Tools") &&
            Group.Side == EWpDockSide::Top && Group.bHasDockSide && Group.bCollapsed && !Group.bFloating);
        TestTrue(TEXT("Ordered split nodes preserve parentage, weight and collapse"),
            Group.Nodes.Num() == 5 && Group.Nodes[0].bHorizontal &&
            Group.Nodes[1].ParentIndex == 0 && !Group.Nodes[1].bHorizontal &&
            Group.Nodes[1].Weight == 1.5 && Group.Nodes[2].ParentIndex == 1 &&
            Group.Nodes[2].LayoutKey == FName(TEXT("Panel.A")) && Group.Nodes[2].bCollapsed &&
            Group.Nodes[2].Weight == 0.0 &&
            Group.Nodes[4].ParentIndex == 0 && Group.Nodes[4].LayoutKey == FName(TEXT("Panel.C")));
        TestTrue(TEXT("Floating group placement survives JSON round trip"),
            Loaded.Groups[1].bFloating && !Loaded.Groups[1].bHasDockSide &&
            Loaded.Groups[1].Placement.NormalMin == Placement.NormalMin);
    }
    TestTrue(TEXT("Individual floating placement survives JSON round trip"), Loaded.FloatingPanels.Num() == 1 &&
        Loaded.FloatingPanels[0].LayoutKey == FName(TEXT("Panel.E")) &&
        Loaded.FloatingPanels[0].Placement.NormalMax == Placement.NormalMax &&
        Loaded.FloatingPanels[0].Placement.WorkAreaMin == Placement.WorkAreaMin &&
        Loaded.FloatingPanels[0].Placement.WorkAreaMax == Placement.WorkAreaMax &&
        Loaded.FloatingPanels[0].Placement.MonitorId == Placement.MonitorId &&
        Loaded.FloatingPanels[0].Placement.Dpi == Placement.Dpi && Loaded.FloatingPanels[0].Placement.bMaximized);

    Snapshot.PreferredRowHeights.X = 310.0;
    TestTrue(TEXT("Replace an existing preset through a case variant"), Save(Path, TEXT("REVIEW"), Snapshot).IsSuccess());
    TestTrue(TEXT("Updating keeps the original display name and its neighbor"), List(Path, Names).IsSuccess() &&
        Names == TArray<FString>{TEXT("Editing"), TEXT("Review")});
    TestTrue(TEXT("Read finds the replacement snapshot"), Read(Path, TEXT("Review"), Loaded).IsSuccess() &&
        Loaded.PreferredRowHeights.X == 310.0);

    FWpWorkspaceLayoutSnapshot Invalid = Snapshot;
    Invalid.FloatingPanels[0].LayoutKey = FName(TEXT("panel.a"));
    TestTrue(TEXT("Reject a duplicate key across groups and floating panels"),
        Save(Path, TEXT("Review"), Invalid).Code == EWpWindowResultCode::InvalidState);
    Invalid = Snapshot;
    Invalid.Groups[0].Nodes[4].ParentIndex = 3;
    TestTrue(TEXT("Reject a panel used as a split parent"),
        Save(Path, TEXT("Review"), Invalid).Code == EWpWindowResultCode::InvalidState);
    TestTrue(TEXT("Invalid saves preserve the previous layout"), Read(Path, TEXT("Review"), Loaded).IsSuccess() &&
        Loaded.PreferredRowHeights.X == 310.0);

    FString Before;
    TSharedPtr<FJsonObject> Root;
    if (!TestTrue(TEXT("Read the valid file for corruption checks"), FFileHelper::LoadFileToString(Before, *Path) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Before), Root) && Root.IsValid()))
    {
        return false;
    }
    const auto SaveFixture = [&](FString& Text)
    {
        Text.Reset();
        return FJsonSerializer::Serialize(Root.ToSharedRef(), TJsonWriterFactory<>::Create(&Text)) &&
            FFileHelper::SaveStringToFile(Text, *Path);
    };

    const auto& Presets = Root->GetArrayField(TEXT("presets"));
    const auto FirstSnapshot = Presets[0]->AsObject()->GetObjectField(TEXT("snapshot"));
    const auto FirstGroup = FirstSnapshot->GetArrayField(TEXT("groups"))[0]->AsObject();
    const auto FirstPanelNode = FirstGroup->GetArrayField(TEXT("nodes"))[2]->AsObject();
    FirstPanelNode->SetNumberField(TEXT("parentIndex"), 1.25);
    FString Fixture;
    if (!TestTrue(TEXT("Write a fractional parent index"), SaveFixture(Fixture)))
    {
        return false;
    }
    TestTrue(TEXT("Invalid JSON field types or values fail the read and clear output"),
        Read(Path, TEXT("Review"), Loaded).Code == EWpWindowResultCode::InvalidState && Loaded.Groups.IsEmpty());

    FirstPanelNode->SetNumberField(TEXT("parentIndex"), 1);
    Root->SetNumberField(TEXT("schemaVersion"), 2);
    if (!TestTrue(TEXT("Write a file from a future schema"), SaveFixture(Fixture)))
    {
        return false;
    }
    TestTrue(TEXT("Unknown versions fail listing and clear output"),
        List(Path, Names).Code == EWpWindowResultCode::InvalidState && Names.IsEmpty());
    TestTrue(TEXT("A save refuses to overwrite an unsupported file"),
        Save(Path, TEXT("New"), Snapshot).Code == EWpWindowResultCode::InvalidState);
    FString After;
    TestTrue(TEXT("An unsupported file remains intact"), FFileHelper::LoadFileToString(After, *Path) && After == Fixture);
    return true;
}

#endif
