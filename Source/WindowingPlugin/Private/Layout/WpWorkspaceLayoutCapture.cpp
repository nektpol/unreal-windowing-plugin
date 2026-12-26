// Developed by Neko Creative Technologies

#include "Lifecycle/WpWindowLifetimeService.h"

#include "Docking/WpDockGroup.h"
#include "Lifecycle/WpWindowRecord.h"
#include "Lifecycle/WpWindowRuntimeEntry.h"
#include "WpDockLayoutPanel.h"
#include "WpDockWorkspace.h"
#include "WpWorkspaceLayoutSnapshot.h"

namespace
{
    FWpWindowResult LayoutResult(EWpWindowResultCode Code, const TCHAR* Message = TEXT(""))
    {
        FWpWindowResult Result;
        Result.Code = Code;
        Result.Message = Message;
        return Result;
    }

    bool ReadFloatingPlacement(const FWpNativeWindowHost& Host, FWpLayoutFloatingPlacement& Out)
    {
        FWpPlacementSnapshot Placement;
        if (!WpPlacement::CaptureLayout(Host.GetNativeHandle(), Placement))
        {
            return false;
        }
        Out = {Placement.Normal.Min, Placement.Normal.Max, Placement.WorkArea.Min,
            Placement.WorkArea.Max, MoveTemp(Placement.MonitorId), Placement.Dpi, Placement.bMaximized};
        return true;
    }

    FName FirstPanelKey(const FWpLayoutGroup& Group)
    {
        for (const FWpLayoutSplitNode& Node : Group.Nodes)
        {
            if (!Node.LayoutKey.IsNone())
            {
                return Node.LayoutKey;
            }
        }
        return NAME_None;
    }
}

FWpWindowResult FWpWindowLifetimeService::CaptureWorkspaceLayout(
    const FGuid& SessionId, FWpWorkspaceLayoutSnapshot& OutSnapshot) const
{
    check(IsInGameThread());
    if (bShuttingDown)
    {
        return LayoutResult(EWpWindowResultCode::ShuttingDown);
    }
    if (bMovingDockPresentation)
    {
        return LayoutResult(EWpWindowResultCode::PresentationTransferInProgress,
            TEXT("Capture the workspace after the presentation transfer finishes."));
    }

    FWpWorkspaceLayoutSnapshot Snapshot;
    const UWpDockWorkspace* Workspace = FindDockWorkspace(SessionId);
    if (const auto* Layout = Workspace ? Workspace->FindDockLayoutPanel() : nullptr)
    {
        Snapshot.bHasDockLayoutPanel = true;
        Layout->GetPreferredDockSizes(Snapshot.PreferredSideWidths, Snapshot.PreferredRowHeights);
        Snapshot.bTopOwnsRightCorner = Layout->DoesTopOwnRightCorner();
    }

    TMap<FGuid, FName> GroupPanelKeys;
    for (const auto& Pair : Entries)
    {
        const FWpWindowRuntimeEntry& Entry = *Pair.Value;
        const UWpWindowRecord& Record = *Entry.Record;
        const FName Key = Entry.CreateOptions.LayoutKey;
        if (Record.SessionId != SessionId || Record.State != EWpWindowState::Open ||
            !Record.bOpenedEventEmitted || Key.IsNone())
        {
            continue;
        }
        if (Entry.DockGroupId.IsValid())
        {
            GroupPanelKeys.Add(Pair.Key, Key);
            continue;
        }

        FWpLayoutFloatingPanel& Panel = Snapshot.FloatingPanels.AddDefaulted_GetRef();
        Panel.LayoutKey = Key;
        if (!Entry.Host || !ReadFloatingPlacement(*Entry.Host, Panel.Placement))
        {
            return LayoutResult(EWpWindowResultCode::InvalidState,
                TEXT("Could not read the bounds of a floating layout panel."));
        }
    }

    for (const auto& Pair : DockGroups)
    {
        const FWpDockGroup& Group = *Pair.Value;
        if (Group.SessionId != SessionId || Group.bNativeClosing)
        {
            continue;
        }
        FWpLayoutGroup Captured;
        Group.Content->CaptureLayout(GroupPanelKeys, Captured.Nodes);
        if (Captured.Nodes.IsEmpty())
        {
            continue;
        }

        Captured.Title = Group.Title;
        Captured.bCollapsed = Group.Frame.IsCollapsed();
        Captured.bHasDockSide = Group.bHasDockSide;
        Captured.Side = Group.Side;
        Captured.bFloating = Group.Host.IsValid();
        if (Group.Host && !ReadFloatingPlacement(*Group.Host, Captured.Placement))
        {
            return LayoutResult(EWpWindowResultCode::InvalidState,
                TEXT("Could not read the bounds of a floating layout group."));
        }
        Snapshot.Groups.Add(MoveTemp(Captured));
    }

    Snapshot.Groups.Sort([](const FWpLayoutGroup& A, const FWpLayoutGroup& B)
    {
        if (A.bFloating != B.bFloating)
        {
            return !A.bFloating;
        }
        return A.bFloating ? FirstPanelKey(A).LexicalLess(FirstPanelKey(B)) : A.Side < B.Side;
    });
    Snapshot.FloatingPanels.Sort([](const FWpLayoutFloatingPanel& A, const FWpLayoutFloatingPanel& B)
    {
        return A.LayoutKey.LexicalLess(B.LayoutKey);
    });
    OutSnapshot = MoveTemp(Snapshot);
    return LayoutResult(EWpWindowResultCode::Success);
}
