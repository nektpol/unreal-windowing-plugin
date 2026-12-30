// Developed by Neko Creative Technologies

#include "Lifecycle/WpWindowLifetimeService.h"

#include "Docking/WpDockGroup.h"
#include "Lifecycle/WpWindowRecord.h"
#include "Lifecycle/WpWindowRuntimeEntry.h"
#include "Misc/ScopeExit.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SNullWidget.h"
#include "WpDockLayoutPanel.h"
#include "WpDockWorkspace.h"
#include "WpWindowingSubsystem.h"

namespace
{
    struct FPreparedHost
    {
        TUniquePtr<FWpNativeWindowHost> Window;
        TSharedPtr<bool> Closed;
        bool bMaximize = false;

        bool IsReady() const
        {
            return Window && !*Closed && Window->IsTracked() && Window->HasNativeHandle();
        }
    };

    struct FPreparedPanel
    {
        FWpWindowRuntimeEntry* Entry = nullptr;
        TSharedPtr<SBox> Slot;
        FWpDockFrame Frame;
        FPreparedHost Host;
        FGuid GroupId;
        TOptional<bool> DockCollapsed;
    };

    struct FPreparedGroup
    {
        TSharedPtr<FWpDockGroup> Group;
        FPreparedHost Host;
    };

    FWpWindowResult RestoreResult(EWpWindowResultCode Code, const TCHAR* Message = TEXT(""))
    {
        FWpWindowResult Result;
        Result.Code = Code;
        Result.Message = Message;
        return Result;
    }

    FWpPlacementSnapshot ToPlacement(const FWpLayoutFloatingPlacement& Saved)
    {
        return {FIntRect(Saved.NormalMin, Saved.NormalMax), FIntRect(Saved.WorkAreaMin, Saved.WorkAreaMax),
            Saved.MonitorId, Saved.Dpi, Saved.bMaximized};
    }

    bool NeedsWorkspace(const FWpWorkspaceLayoutSnapshot& Snapshot)
    {
        return Snapshot.bHasDockLayoutPanel ||
            Snapshot.Groups.ContainsByPredicate([](const FWpLayoutGroup& Group) { return !Group.bFloating; });
    }

    bool SupportsSlateDepth(const TArray<FWpLayoutSplitNode>& Nodes)
    {
        // Each split adds several widgets to Slate's recursive layout and paint passes.
        constexpr int32 MaxSplitDepth = 64;
        TArray<int32> Depths;
        Depths.Reserve(Nodes.Num());
        for (const FWpLayoutSplitNode& Node : Nodes)
        {
            const int32 Depth = Node.ParentIndex == INDEX_NONE ? 1 : Depths[Node.ParentIndex] + 1;
            if (Depth > MaxSplitDepth)
            {
                return false;
            }
            Depths.Add(Depth);
        }
        return true;
    }

    void ClearPreparedSlot(UNativeWidgetHost* Slot)
    {
        if (IsValid(Slot))
        {
            Slot->SetContent(SNullWidget::NullWidget);
            Slot->RemoveFromParent();
        }
    }
}

FWpWindowResult FWpWindowLifetimeService::CheckWorkspaceLayoutDestination(
    const FGuid& SessionId, const FWpWorkspaceLayoutSnapshot& Snapshot) const
{
    check(IsInGameThread());
    if (bShuttingDown || IsEngineExitRequested())
    {
        return RestoreResult(EWpWindowResultCode::ShuttingDown);
    }
    if (bMovingDockPresentation || OperationDepth != 0)
    {
        return RestoreResult(EWpWindowResultCode::PresentationTransferInProgress,
            TEXT("Apply the layout after the current window operation finishes."));
    }

    const bool bNeedsWorkspace = NeedsWorkspace(Snapshot);
    const UWpDockWorkspace* Workspace = bNeedsWorkspace ? FindDockWorkspace(SessionId) : nullptr;
    if ((bNeedsWorkspace && !Workspace) ||
        (Snapshot.bHasDockLayoutPanel && !Workspace->FindDockLayoutPanel()))
    {
        return RestoreResult(EWpWindowResultCode::DockWorkspaceUnavailable,
            TEXT("Register the workspace required by the saved layout."));
    }
    for (const FWpLayoutGroup& Saved : Snapshot.Groups)
    {
        if (!SupportsSlateDepth(Saved.Nodes))
        {
            return RestoreResult(EWpWindowResultCode::InvalidState, TEXT("The workspace split tree is too deep."));
        }
    }
    return RestoreResult(EWpWindowResultCode::Success);
}

FWpWindowResult FWpWindowLifetimeService::ApplyWorkspaceLayout(
    const FGuid& SessionId, UWpWindowingSubsystem& Sink, const FWpWorkspaceLayoutSnapshot& Snapshot)
{
    const FWpWindowResult Destination = CheckWorkspaceLayoutDestination(SessionId, Snapshot);
    if (!Destination.IsSuccess())
    {
        return Destination;
    }
    const bool bNeedsWorkspace = NeedsWorkspace(Snapshot);
    TStrongObjectPtr<UWpDockWorkspace> Workspace(bNeedsWorkspace ? FindDockWorkspace(SessionId) : nullptr);
    UWpDockLayoutPanel* Layout = Snapshot.bHasDockLayoutPanel ? Workspace->FindDockLayoutPanel() : nullptr;

    TMap<FName, FPreparedPanel> Panels;
    TSet<FGuid> MovingIds;
    const auto AddPanel = [&](FName Key)
    {
        const FWpWindowHandle Handle = FindWindowByLayoutKey(SessionId, Key);
        FWpWindowRuntimeEntry* Entry = FindPublished(SessionId, Handle);
        if (!Entry || !Entry->RetainedContent || (Entry->DockGroupId.IsValid()
            ? !Entry->DockContentSlot : !Entry->Host || !Entry->FloatingContentSlot))
        {
            return false;
        }
        FPreparedPanel& Panel = Panels.Add(Key);
        Panel.Entry = Entry;
        MovingIds.Add(Handle.Id);
        return true;
    };
    for (const FWpLayoutFloatingPanel& Panel : Snapshot.FloatingPanels)
    {
        if (!AddPanel(Panel.LayoutKey))
        {
            return RestoreResult(EWpWindowResultCode::InvalidState, TEXT("A saved floating panel is unavailable."));
        }
    }

    TArray<FPreparedGroup> LeftoverGroups;
    for (const FWpLayoutGroup& Saved : Snapshot.Groups)
    {
        for (const FWpLayoutSplitNode& Node : Saved.Nodes)
        {
            if (!Node.LayoutKey.IsNone() && !AddPanel(Node.LayoutKey))
            {
                return RestoreResult(EWpWindowResultCode::InvalidState, TEXT("A saved group panel is unavailable."));
            }
        }
    }
    for (const FWpLayoutGroup& Saved : Snapshot.Groups)
    {
        if (Saved.bFloating)
        {
            continue;
        }
        FWpDockGroup* Existing = FindEdgeGroup(SessionId, Saved.Side);
        if (Existing && Existing->Children.ContainsByPredicate(
            [&MovingIds](const FGuid& Id) { return !MovingIds.Contains(Id); }))
        {
            if (!Existing->Slot.IsValid() || !CanMoveGroup(*Existing))
            {
                return RestoreResult(EWpWindowResultCode::InvalidState, TEXT("A dock edge is busy."));
            }
            LeftoverGroups.AddDefaulted_GetRef().Group = DockGroups.FindChecked(Existing->Id);
        }
    }

    TGuardValue<bool> Transfer(bMovingDockPresentation, true);
    TGuardValue<int32> Operation(OperationDepth, OperationDepth + 1);
    TArray<FPreparedGroup> NewGroups;
    const auto RetirePrepared = [this](FPreparedHost& Host)
    {
        RetireDockHost(MoveTemp(Host.Window), Host.Closed && *Host.Closed);
    };
    bool bCommitted = false;
    ON_SCOPE_EXIT
    {
        if (!bCommitted)
        {
            for (auto& Pair : Panels)
            {
                RetirePrepared(Pair.Value.Host);
            }
            for (FPreparedGroup& Prepared : NewGroups)
            {
                ClearPreparedSlot(Prepared.Group->Slot.Get());
                RetirePrepared(Prepared.Host);
            }
            for (FPreparedGroup& Prepared : LeftoverGroups)
            {
                RetirePrepared(Prepared.Host);
            }
        }
    };

    const auto PrepareNative = [&](FPreparedHost& Host, FGuid Id, bool bGroup,
        const FWpWindowCreateOptions& Options, const FWpLayoutFloatingPlacement* Saved)
    {
        Host.Closed = MakeShared<bool>(false);
        Host.Window = MakeUnique<FWpNativeWindowHost>();
        Host.Window->Construct(Options, SNullWidget::NullWidget,
            MakeTransferCloseCallback(Id, bGroup, Host.Closed), Sink.GetGameInstance());
        if (!Host.Window->RegisterWindow() || !Host.IsReady())
        {
            return false;
        }
        if (Saved)
        {
            Host.bMaximize = Saved->bMaximized;
            return WpPlacement::Restore(Host.Window->GetNativeHandle(), ToPlacement(*Saved), Options.MinimumClientSize);
        }
        return true;
    };
    const auto NativeFailed = []
    {
        return RestoreResult(EWpWindowResultCode::NativeCreationFailed,
            TEXT("Could not prepare every destination window. The layout was not applied."));
    };

    for (FPreparedGroup& Prepared : LeftoverGroups)
    {
        FWpWindowCreateOptions Options;
        Options.Title = Prepared.Group->Title;
        if (!PrepareNative(Prepared.Host, Prepared.Group->Id, true, Options, nullptr))
        {
            return NativeFailed();
        }
    }
    for (const FWpLayoutFloatingPanel& Saved : Snapshot.FloatingPanels)
    {
        FPreparedPanel& Panel = Panels.FindChecked(Saved.LayoutKey);
        FWpWindowHandle Handle{Panel.Entry->Record->WindowId};
        Panel.Slot = SNew(SBox);
        Panel.Frame = BuildPanelFrame(SessionId, Handle, Panel.Slot.ToSharedRef(), true);
        if (!PrepareNative(Panel.Host, Handle.Id, false, Panel.Entry->CreateOptions, &Saved.Placement))
        {
            return NativeFailed();
        }
    }
    for (const FWpLayoutGroup& Saved : Snapshot.Groups)
    {
        FPreparedGroup& Prepared = NewGroups.AddDefaulted_GetRef();
        Prepared.Group = MakeShared<FWpDockGroup>();
        FWpDockGroup& Group = *Prepared.Group;
        Group.SessionId = SessionId;
        Group.Title = Saved.Title;
        Group.Side = Saved.Side;
        Group.bHasDockSide = Saved.bHasDockSide;

        TArray<TSharedPtr<SWpGroupSplit>> Splits;
        Splits.SetNum(Saved.Nodes.Num());
        const bool bHorizontal = Saved.Nodes[0].bHorizontal;
        Splits[0] = SNew(SWpGroupSplit).Horizontal(bHorizontal);
        Group.Content = Splits[0];
        for (int32 Index = 1; Index < Saved.Nodes.Num(); ++Index)
        {
            const FWpLayoutSplitNode& Node = Saved.Nodes[Index];
            const TSharedPtr<SWpGroupSplit>& Parent = Splits[Node.ParentIndex];
            if (Node.LayoutKey.IsNone())
            {
                const auto Branch = SNew(SWpGroupSplit).Horizontal(Node.bHorizontal);
                Splits[Index] = Branch;
                Parent->AddBranch(Branch, Node.Weight);
                continue;
            }

            FPreparedPanel& Panel = Panels.FindChecked(Node.LayoutKey);
            const FWpWindowHandle Handle{Panel.Entry->Record->WindowId};
            Panel.GroupId = Group.Id;
            if (!Saved.bFloating)
            {
                Panel.DockCollapsed = Node.bCollapsed;
            }
            Panel.Slot = SNew(SBox);
            Panel.Frame = BuildPanelFrame(SessionId, Handle, Panel.Slot.ToSharedRef(), false);
            Panel.Frame.SetCollapsed(Node.bCollapsed);
            Parent->AddPanel(Handle.Id, Panel.Frame.Root.ToSharedRef(), Node.bCollapsed, Node.Weight);
            Group.Children.Add(Handle.Id);
        }

        const auto Scroll = SNew(SScrollBox)
            .Orientation(bHorizontal ? Orient_Horizontal : Orient_Vertical)
            .ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
            + SScrollBox::Slot().FillContentSize(1.f)[Group.Content.ToSharedRef()];
        Group.Frame = BuildGroupFrame(SessionId, Group.Id, Scroll);
        Group.Frame.SetCollapsed(Saved.bCollapsed && !(Saved.bFloating && Saved.Placement.bMaximized));

        if (Saved.bFloating)
        {
            FWpWindowCreateOptions Options;
            Options.Title = Group.Title;
            if (!PrepareNative(Prepared.Host, Group.Id, true, Options, &Saved.Placement))
            {
                return NativeFailed();
            }
        }
        else
        {
            Group.Slot = Workspace->AddDockSlot(Saved.Side);
            if (!Group.Slot.IsValid())
            {
                return RestoreResult(EWpWindowResultCode::DockAttachmentFailed, TEXT("Could not prepare a dock slot."));
            }
        }
    }

    const auto ShowNative = [](FPreparedHost& Host)
    {
        if (!Host.Window)
        {
            return true;
        }
        if (!Host.IsReady() || !Host.Window->ShowWindow() || !Host.IsReady())
        {
            return false;
        }
        if (Host.bMaximize)
        {
            Host.Window->MaximizeWindow();
        }
        return Host.IsReady();
    };

    for (auto& Pair : Panels)
    {
        if (!ShowNative(Pair.Value.Host))
        {
            return NativeFailed();
        }
    }
    for (FPreparedGroup& Group : NewGroups)
    {
        if (!ShowNative(Group.Host))
        {
            return NativeFailed();
        }
    }
    for (FPreparedGroup& Group : LeftoverGroups)
    {
        if (!ShowNative(Group.Host))
        {
            return NativeFailed();
        }
    }

    // Showing a native window can dispatch callbacks. Recheck all endpoints before releasing any live content.
    if (bShuttingDown || IsEngineExitRequested() || Sink.bDeinitializing || Sink.SessionId != SessionId ||
        (bNeedsWorkspace && (FindDockWorkspace(SessionId) != Workspace.Get() ||
            (Snapshot.bHasDockLayoutPanel && Workspace->FindDockLayoutPanel() != Layout))))
    {
        return RestoreResult(EWpWindowResultCode::InvalidState, TEXT("The workspace changed during layout preparation."));
    }
    for (const auto& Pair : Panels)
    {
        const FPreparedPanel& Panel = Pair.Value;
        const auto& Entry = *Panel.Entry;
        if (Entry.Record->State != EWpWindowState::Open || (Panel.Host.Window && !Panel.Host.IsReady()))
        {
            return NativeFailed();
        }
        if (Entry.DockGroupId.IsValid())
        {
            const auto* Found = DockGroups.Find(Entry.DockGroupId);
            if (!Found || !CanMoveGroup(*(*Found)))
            {
                return RestoreResult(EWpWindowResultCode::InvalidState, TEXT("A source group is closing."));
            }
        }
    }
    for (const FPreparedGroup& Prepared : NewGroups)
    {
        if (Prepared.Host.Window ? !Prepared.Host.IsReady() : !Prepared.Group->Slot.IsValid())
        {
            return NativeFailed();
        }
    }
    for (const FPreparedGroup& Prepared : LeftoverGroups)
    {
        if (!Prepared.Host.IsReady() || !Prepared.Group->Slot.IsValid() || !CanMoveGroup(*Prepared.Group))
        {
            return NativeFailed();
        }
    }

    TArray<TUniquePtr<FWpNativeWindowHost>> FormerHosts;
    TSet<FGuid> Changed;
    for (auto& Pair : Panels)
    {
        FPreparedPanel& Panel = Pair.Value;
        FWpWindowRuntimeEntry& Entry = *Panel.Entry;
        if (Entry.DockGroupId.IsValid())
        {
            RemoveGroupMember(Entry);
        }
        else
        {
            Entry.bHasPlacement |= WpPlacement::CaptureLayout(Entry.Host->GetNativeHandle(), Entry.Placement);
            Entry.FloatingContentSlot->SetContent(SNullWidget::NullWidget);
            Entry.FloatingContentSlot.Reset();
            Entry.FloatingFrame = {};
            FormerHosts.Add(MoveTemp(Entry.Host));
        }

        Panel.Slot->SetContent(Entry.RetainedContent.ToSharedRef());
        if (Panel.GroupId.IsValid())
        {
            Entry.DockGroupId = Panel.GroupId;
            Entry.DockContentSlot = MoveTemp(Panel.Slot);
            Entry.DockFrame = MoveTemp(Panel.Frame);
            Entry.bDockCollapsed = Panel.DockCollapsed.Get(Entry.bDockCollapsed);
        }
        else
        {
            Entry.FloatingContentSlot = MoveTemp(Panel.Slot);
            Entry.FloatingFrame = MoveTemp(Panel.Frame);
            Entry.Host = MoveTemp(Panel.Host.Window);
            Entry.Host->SetContent(Entry.FloatingFrame.Root.ToSharedRef());
            Entry.bHasPlacement |= WpPlacement::CaptureLayout(Entry.Host->GetNativeHandle(), Entry.Placement);
            CapturePlacement(Entry);
        }
        Changed.Add(Entry.Record->WindowId);
    }

    for (FPreparedGroup& Prepared : LeftoverGroups)
    {
        FWpDockGroup& Group = *Prepared.Group;
        ClearPreparedSlot(Group.Slot.Get());
        Group.Slot.Reset();
        Group.Host = MoveTemp(Prepared.Host.Window);
        Group.Host->SetContent(Group.Frame.Root.ToSharedRef());
        for (const FGuid& Child : Group.Children)
        {
            ApplyDockPanelCollapse(*Entries.FindChecked(Child), false);
            Changed.Add(Child);
        }
    }
    for (FPreparedGroup& Prepared : NewGroups)
    {
        FWpDockGroup& Group = *Prepared.Group;
        if (Prepared.Host.Window)
        {
            Group.Host = MoveTemp(Prepared.Host.Window);
            Group.Host->SetContent(Group.Frame.Root.ToSharedRef());
        }
        else
        {
            Group.Slot->SetContent(Group.Frame.Root.ToSharedRef());
        }
        DockGroups.Add(Group.Id, Prepared.Group);
    }
    if (Snapshot.bHasDockLayoutPanel)
    {
        Layout->SetPreferredDockSizes(Snapshot.PreferredSideWidths, Snapshot.PreferredRowHeights);
        Layout->SetTopOwnsRightCorner(Snapshot.bTopOwnsRightCorner);
    }
    bCommitted = true;
    for (auto& Host : FormerHosts)
    {
        RetireDockHost(MoveTemp(Host));
    }
    for (const FGuid& Id : Changed)
    {
        EmitPresentationChanged(SessionId, Id);
    }
    return RestoreResult(EWpWindowResultCode::Success);
}
