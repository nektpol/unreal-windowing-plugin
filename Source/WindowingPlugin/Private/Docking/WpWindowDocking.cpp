// Developed by Neko Creative Technologies

#include "Lifecycle/WpWindowLifetimeService.h"

#include "Docking/WpDockGroup.h"
#include "WpDockWorkspace.h"
#include "WpWindowingSubsystem.h"
#include "Lifecycle/WpWindowRecord.h"
#include "Lifecycle/WpWindowRuntimeEntry.h"
#include "Templates/UnrealTemplate.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "WpDockLayoutPanel.h"
#include "Docking/WpDockPanelDropTarget.h"
#include "Layout/WpWorkspaceGeometry.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Docking/WpUndockDragOperation.h"
#include "GenericPlatform/GenericWindow.h"

namespace
{
    FWpWindowResult DockResult(EWpWindowResultCode Code, const TCHAR* Message = TEXT(""))
    {
        FWpWindowResult Result;
        Result.Code = Code;
        Result.Message = Message;
        return Result;
    }

    bool IsHorizontal(EWpDockSide Side)
    {
        return Side == EWpDockSide::Top || Side == EWpDockSide::Bottom;
    }

    void ClearSlot(UNativeWidgetHost* Slot)
    {
        if (IsValid(Slot))
        {
            Slot->SetContent(SNullWidget::NullWidget);
            Slot->RemoveFromParent();
        }
    }

    void* FindNativeWindowForWidget(const TSharedPtr<const SWidget>& Widget)
    {
        if (!Widget || !FSlateApplication::IsInitialized())
        {
            return nullptr;
        }
        const auto Window = FSlateApplication::Get().FindWidgetWindow(Widget.ToSharedRef());
        const auto Native = Window ? Window->GetNativeWindow() : nullptr;
        return Native ? Native->GetOSWindowHandle() : nullptr;
    }
}

FWpWindowResult FWpWindowLifetimeService::RegisterDockWorkspace(
    const FGuid& SessionId, UWpDockWorkspace* Workspace)
{
    if (bShuttingDown || IsEngineExitRequested())
    {
        return DockResult(EWpWindowResultCode::ShuttingDown);
    }
    if (!IsValid(Workspace) || !Workspace->IsInViewport())
    {
        return DockResult(EWpWindowResultCode::DockWorkspaceUnavailable, TEXT("Add the workspace to the viewport first."));
    }
    if (const auto* Existing = DockWorkspaces.Find(SessionId))
    {
        if (Existing->IsValid() && Existing->Get() != Workspace)
        {
            return DockResult(EWpWindowResultCode::InvalidState, TEXT("Unregister the existing workspace first."));
        }
    }
    DockWorkspaces.Add(SessionId, Workspace);
    return DockResult(EWpWindowResultCode::Success);
}

FWpWindowResult FWpWindowLifetimeService::UnregisterDockWorkspace(
    const FGuid& SessionId, UWpDockWorkspace* Workspace)
{
    const auto* Existing = DockWorkspaces.Find(SessionId);
    if (Existing && Existing->Get() == Workspace)
    {
        DockWorkspaces.Remove(SessionId);
        TGuardValue<int32> Operation(OperationDepth, OperationDepth + 1);
        for (const auto& Pair : DockGroups)
        {
            FWpDockGroup& Group = *Pair.Value;
            if (Group.SessionId == SessionId && !Group.Host)
            {
                CloseGroupChildren(Group, EWpWindowCloseReason::HostRequest);
            }
        }
    }
    return DockResult(EWpWindowResultCode::Success);
}

UWpDockWorkspace* FWpWindowLifetimeService::FindDockWorkspace(const FGuid& SessionId) const
{
    const auto* Found = DockWorkspaces.Find(SessionId);
    UWpDockWorkspace* Workspace = Found ? Found->Get() : nullptr;
    return Workspace && Workspace->IsInViewport() ? Workspace : nullptr;
}

FWpDockGroup* FWpWindowLifetimeService::FindEdgeGroup(const FGuid& SessionId, EWpDockSide Side) const
{
    for (const auto& Pair : DockGroups)
    {
        FWpDockGroup& Group = *Pair.Value;
        if (Group.SessionId == SessionId && Group.Side == Side && !Group.Host)
        {
            return &Group;
        }
    }
    return nullptr;
}

FWpDockGroup* FWpWindowLifetimeService::FindPanelDropGroup(
    const FGuid& SessionId, FWpWindowHandle Source, const FWpDockPanelTarget& Target, FVector2D Screen) const
{
    if (bMovingDockPresentation || bShuttingDown || IsEngineExitRequested() ||
        SessionId != Target.SessionId || Source.Id == Target.Handle.Id)
    {
        return nullptr;
    }

    const auto* SourceEntry = FindPublished(SessionId, Source);
    const auto* TargetEntry = FindPublished(SessionId, Target.Handle);
    const auto TargetSlot = Target.ContentSlot.Pin();
    if (!SourceEntry || SourceEntry->Record->State != EWpWindowState::Open ||
        SourceEntry->DockGroupId.IsValid() || !SourceEntry->Host ||
        !SourceEntry->RetainedContent || !SourceEntry->FloatingContentSlot ||
        !TargetEntry || TargetEntry->Record->State != EWpWindowState::Open ||
        !TargetSlot || TargetEntry->DockContentSlot.Get() != TargetSlot.Get() ||
        !TargetEntry->DockFrame.Body || TargetEntry->DockFrame.IsCollapsed())
    {
        return nullptr;
    }

    const auto* Found = DockGroups.Find(TargetEntry->DockGroupId);
    FWpDockGroup* Group = Found ? Found->Get() : nullptr;
    if (!Group || Group->SessionId != SessionId || !CanMoveGroup(*Group) ||
        !Group->Content || !Group->Content->ContainsPanel(Target.Handle.Id) ||
        !Group->Frame.Body || Group->Frame.IsCollapsed())
    {
        return nullptr;
    }

    if (!Group->Host)
    {
        const UWpDockWorkspace* Workspace = FindDockWorkspace(SessionId);
        const auto* Slot = Group->Slot.Get();
        const UPanelWidget* Edge = Slot ? Slot->GetParent() : nullptr;
        const auto* Layout = Edge ? Cast<UWpDockLayoutPanel>(Edge->GetParent()) : nullptr;
        if (!Workspace || !Layout || !Workspace->UsesDockLayoutPanel(*Layout))
        {
            return nullptr;
        }

        const FGeometry& Geometry = Layout->GetCachedGeometry();
        if (WpWorkspaceLayout::FindDropEdge(
            Geometry.AbsoluteToLocal(Screen), Geometry.GetLocalSize()).IsSet())
        {
            return nullptr;
        }
    }
    return Group;
}

bool FWpWindowLifetimeService::IsIndividualDropPanelReady(
    const FWpWindowRuntimeEntry* Entry, const SWidget* ExpectedSlot) const
{
    return Entry && Entry->Record->State == EWpWindowState::Open &&
        !Entry->DockGroupId.IsValid() && Entry->RetainedContent && Entry->FloatingContentSlot &&
        (!ExpectedSlot || Entry->FloatingContentSlot.Get() == ExpectedSlot) &&
        Entry->Host && Entry->Host->IsTracked() && Entry->Host->HasNativeHandle();
}

FWpWindowRuntimeEntry* FWpWindowLifetimeService::FindIndividualDropTarget(
    const FGuid& SessionId, FWpWindowHandle Source, const FWpDockPanelTarget& Target) const
{
    if (bMovingDockPresentation || bShuttingDown || IsEngineExitRequested() ||
        SessionId != Target.SessionId || Source.Id == Target.Handle.Id)
    {
        return nullptr;
    }

    auto* TargetEntry = FindPublished(SessionId, Target.Handle);
    const auto TargetSlot = Target.ContentSlot.Pin();
    if (!TargetSlot || !IsIndividualDropPanelReady(TargetEntry, TargetSlot.Get()) ||
        !IsIndividualDropPanelReady(FindPublished(SessionId, Source)))
    {
        return nullptr;
    }
    return TargetEntry;
}

bool FWpWindowLifetimeService::CanDropBesidePanel(
    const FGuid& SessionId, FWpWindowHandle Source, const FWpDockPanelTarget& Target, FVector2D Screen) const
{
    return FindPanelDropGroup(SessionId, Source, Target, Screen) != nullptr ||
        FindIndividualDropTarget(SessionId, Source, Target) != nullptr;
}

FWpWindowResult FWpWindowLifetimeService::DockPanelBeside(
    const FGuid& SessionId, FWpWindowHandle Source, const FWpDockPanelTarget& Target,
    FVector2D Screen, EWpDockSide Side)
{
    auto* Group = FindPanelDropGroup(SessionId, Source, Target, Screen);
    if (!Group)
    {
        return GroupFloatingPanels(SessionId, Source, Target, Side);
    }
    auto* Entry = FindPublished(SessionId, Source);
    if (!Entry)
    {
        return DockResult(EWpWindowResultCode::InvalidState);
    }

    const bool bHorizontalDrop = Side == EWpDockSide::Left || Side == EWpDockSide::Right;
    const bool bInsertBefore = Side == EWpDockSide::Left || Side == EWpDockSide::Top;
    {
        TGuardValue<bool> Transfer(bMovingDockPresentation, true);
        TGuardValue<int32> Operation(OperationDepth, OperationDepth + 1);
        const bool bCollapsed = !Group->Host && Entry->bDockCollapsed;
        const auto Slot = SNew(SBox);
        FWpDockFrame Frame = BuildPanelFrame(SessionId, Source, Slot, false);
        if (!Group->Content->InsertPanelBeside(Target.Handle.Id, Source.Id, Frame.Root.ToSharedRef(),
            bCollapsed, bHorizontalDrop, bInsertBefore))
        {
            return DockResult(EWpWindowResultCode::DockAttachmentFailed);
        }

        CommitFloatingPanelAttachment(*Entry, *Group, Slot, MoveTemp(Frame), bCollapsed);
    }
    EmitPresentationChanged(SessionId, Source.Id);
    return DockResult(EWpWindowResultCode::Success);
}

FWpWindowResult FWpWindowLifetimeService::GroupFloatingPanels(
    const FGuid& SessionId, FWpWindowHandle Source, const FWpDockPanelTarget& Target, EWpDockSide Side)
{
    auto* SourceEntry = FindPublished(SessionId, Source);
    auto* TargetEntry = FindIndividualDropTarget(SessionId, Source, Target);
    if (!SourceEntry || !TargetEntry)
    {
        return DockResult(EWpWindowResultCode::InvalidState);
    }

    FWpPlacementSnapshot TargetPlacement = TargetEntry->Placement;
    if (!WpPlacement::Capture(TargetEntry->Host->GetNativeHandle(), TargetPlacement))
    {
        return DockResult(EWpWindowResultCode::NativeCreationFailed,
            TEXT("The target window's current placement could not be read."));
    }
    TargetPlacement.bMaximized = false;

    const TSharedPtr<SBox> OriginalSourceSlot = SourceEntry->FloatingContentSlot;
    const TSharedPtr<SBox> OriginalTargetSlot = TargetEntry->FloatingContentSlot;
    const auto OriginalsReady = [&]
    {
        return !bShuttingDown && !IsEngineExitRequested() &&
            IsIndividualDropPanelReady(SourceEntry, OriginalSourceSlot.Get()) &&
            IsIndividualDropPanelReady(TargetEntry, OriginalTargetSlot.Get());
    };

    TGuardValue<bool> Transfer(bMovingDockPresentation, true);
    TGuardValue<int32> Operation(OperationDepth, OperationDepth + 1);
    const bool bHorizontal = Side == EWpDockSide::Left || Side == EWpDockSide::Right;
    const bool bSourceFirst = Side == EWpDockSide::Left || Side == EWpDockSide::Top;
    const auto Group = MakeShared<FWpDockGroup>();
    Group->SessionId = SessionId;
    Group->bHasDockSide = false;
    const FText& TargetTitle = TargetEntry->CreateOptions.Title;
    Group->Title = TargetTitle.IsEmpty()
        ? INVTEXT("Floating Group")
        : FText::Format(NSLOCTEXT("WindowingPlugin", "FloatingGroupTitle", "{0} Group"), TargetTitle);
    Group->Content = SNew(SWpGroupSplit).Horizontal(bHorizontal);
    const auto Scroll = SNew(SScrollBox)
        .Orientation(bHorizontal ? Orient_Horizontal : Orient_Vertical)
        .ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
        + SScrollBox::Slot().FillContentSize(1.f)
        [
            Group->Content.ToSharedRef()
        ];
    Group->Frame = BuildGroupFrame(SessionId, Group->Id, Scroll);

    const auto SourceSlot = SNew(SBox);
    const auto TargetSlot = SNew(SBox);
    FWpDockFrame SourceFrame = BuildPanelFrame(SessionId, Source, SourceSlot, false);
    FWpDockFrame TargetFrame = BuildPanelFrame(SessionId, Target.Handle, TargetSlot, false);
    if (bSourceFirst)
    {
        Group->Content->AddPanel(Source.Id, SourceFrame.Root.ToSharedRef(), false);
        Group->Content->AddPanel(Target.Handle.Id, TargetFrame.Root.ToSharedRef(), false);
    }
    else
    {
        Group->Content->AddPanel(Target.Handle.Id, TargetFrame.Root.ToSharedRef(), false);
        Group->Content->AddPanel(Source.Id, SourceFrame.Root.ToSharedRef(), false);
    }

    const auto Closed = MakeShared<bool>(false);
    auto Candidate = MakeUnique<FWpNativeWindowHost>();
    FWpWindowCreateOptions Options = TargetEntry->CreateOptions;
    Options.Title = Group->Title;
    Candidate->Construct(Options, Group->Frame.Root.ToSharedRef(),
        MakeTransferCloseCallback(Group->Id, true, Closed), TargetEntry->Record->SessionOwner.Get());
    if (!Candidate->RegisterWindow() || *Closed || !OriginalsReady() ||
        !WpPlacement::Restore(Candidate->GetNativeHandle(), TargetPlacement, Options.MinimumClientSize) ||
        *Closed || !OriginalsReady() || !Candidate->ShowWindow() || *Closed || !OriginalsReady())
    {
        RetireDockHost(MoveTemp(Candidate), *Closed);
        return DockResult(EWpWindowResultCode::NativeCreationFailed);
    }

    Group->Host = MoveTemp(Candidate);
    DockGroups.Add(Group->Id, Group);
    TArray<TUniquePtr<FWpNativeWindowHost>> FormerHosts;
    FormerHosts.Reserve(2);
    if (bSourceFirst)
    {
        CommitFloatingPanelAttachment(*SourceEntry, Group.Get(), SourceSlot, MoveTemp(SourceFrame), false, &FormerHosts);
        CommitFloatingPanelAttachment(*TargetEntry, Group.Get(), TargetSlot, MoveTemp(TargetFrame), false, &FormerHosts);
    }
    else
    {
        CommitFloatingPanelAttachment(*TargetEntry, Group.Get(), TargetSlot, MoveTemp(TargetFrame), false, &FormerHosts);
        CommitFloatingPanelAttachment(*SourceEntry, Group.Get(), SourceSlot, MoveTemp(SourceFrame), false, &FormerHosts);
    }
    for (auto& FormerHost : FormerHosts)
    {
        RetireDockHost(MoveTemp(FormerHost));
    }
    EmitPresentationChanged(SessionId, Source.Id);
    EmitPresentationChanged(SessionId, Target.Handle.Id);
    return DockResult(EWpWindowResultCode::Success);
}

void FWpWindowLifetimeService::CommitFloatingPanelAttachment(
    FWpWindowRuntimeEntry& Entry, FWpDockGroup& Group, const TSharedRef<SBox>& Slot,
    FWpDockFrame&& Frame, bool bCollapsed, TArray<TUniquePtr<FWpNativeWindowHost>>* RetireAfterCommit)
{
    if (Entry.PlacementId.IsSet())
    {
        CapturePlacement(Entry);
    }
    else
    {
        Entry.bHasPlacement |= WpPlacement::Capture(Entry.Host->GetNativeHandle(), Entry.Placement);
    }
    Entry.FloatingContentSlot->SetContent(SNullWidget::NullWidget);
    Entry.Host->SetContent(SNullWidget::NullWidget);
    Entry.FloatingFrame = {};
    Entry.FloatingContentSlot.Reset();

    Entry.DockContentSlot = Slot;
    Entry.DockFrame = MoveTemp(Frame);
    Entry.DockGroupId = Group.Id;
    Group.Children.Add(Entry.Record->WindowId);
    Slot->SetContent(Entry.RetainedContent.ToSharedRef());
    ApplyDockPanelCollapse(Entry, bCollapsed);
    if (RetireAfterCommit)
    {
        RetireAfterCommit->Add(MoveTemp(Entry.Host));
    }
    else
    {
        RetireDockHost(MoveTemp(Entry.Host));
    }
}

FWpWindowPresentation FWpWindowLifetimeService::GetWindowPresentation(
    const FGuid& SessionId, FWpWindowHandle Handle) const
{
    const FWpWindowRuntimeEntry* Entry = FindPublished(SessionId, Handle);
    FWpWindowPresentation Presentation;
    if (!Entry || Entry->Record->State != EWpWindowState::Open)
    {
        return Presentation;
    }
    Presentation.bIsValid = true;
    const FWpDockFrame& Frame = Entry->DockGroupId.IsValid() ? Entry->DockFrame : Entry->FloatingFrame;
    Presentation.bCollapsed = Frame.Body && Frame.IsCollapsed();
    if (const auto* Group = DockGroups.Find(Entry->DockGroupId))
    {
        Presentation.Mode = (*Group)->Host ? EWpWindowPresentationMode::InFloatingGroup
            : EWpWindowPresentationMode::Docked;
        Presentation.bHasDockSide = (*Group)->bHasDockSide;
        if (Presentation.bHasDockSide)
        {
            Presentation.Side = (*Group)->Side;
        }
        Presentation.GroupId = (*Group)->Id;
    }
    return Presentation;
}


void FWpWindowLifetimeService::EmitPresentationChanged(const FGuid& SessionId, FGuid Id)
{
    FWpWindowHandle Handle;
    Handle.Id = Id;
    const FWpWindowPresentation Snapshot = GetWindowPresentation(SessionId, Handle);
    const FWpWindowRuntimeEntry* Entry = Snapshot.bIsValid ? FindPublished(SessionId, Handle) : nullptr;
    if (UWpWindowingSubsystem* Sink = Entry ? Entry->EventSink.Get() : nullptr)
    {
        Sink->NotifyPresentationChanged(Handle, Snapshot);
    }
}

FOnWindowClosed FWpWindowLifetimeService::MakeTransferCloseCallback(
    FGuid Id, bool bGroup, TSharedPtr<bool> CandidateClosed)
{
    const TWeakPtr<FCallbackTarget> WeakTarget = CallbackTarget;
    return FOnWindowClosed::CreateLambda(
        [WeakTarget, Id, bGroup, CandidateClosed](const TSharedRef<SWindow>& Window)
        {
            if (CandidateClosed)
            {
                *CandidateClosed = true;
            }
            const TSharedPtr<FCallbackTarget> Target = WeakTarget.Pin();
            if (!Target || !Target->Service)
            {
                return;
            }
            if (bGroup)
            {
                Target->Service->OnGroupNativePreClose(Id, Window.Get());
            }
            else
            {
                Target->Service->OnNativePreClose(Id, Window.Get());
            }
        });
}

void FWpWindowLifetimeService::RetireDockHost(TUniquePtr<FWpNativeWindowHost> Host, bool bCloseObserved)
{
    if (!Host)
    {
        return;
    }
    Host->SetContent(SNullWidget::NullWidget);
    FWpNativeWindowHost* Retiring = Host.Get();
    RetiringDockHosts.Add(MoveTemp(Host));
    if (!bCloseObserved && Retiring->IsTracked())
    {
        Retiring->RequestDestroy();
    }
}

void FWpWindowLifetimeService::DrainDockHosts()
{
    for (int32 Index = RetiringDockHosts.Num() - 1; Index >= 0; --Index)
    {
        FWpNativeWindowHost& Host = *RetiringDockHosts[Index];
        if (!Host.IsTracked() && !Host.HasNativeHandle())
        {
            Host.ReleaseResources();
            RetiringDockHosts.RemoveAtSwap(Index);
        }
    }
}

void FWpWindowLifetimeService::CloseGroupChildren(FWpDockGroup& Group, EWpWindowCloseReason Reason)
{
    for (const FGuid& Id : Group.Children)
    {
        if (const auto* Entry = Entries.Find(Id))
        {
            CloseEntry(*(*Entry), Reason);
        }
    }
}

void FWpWindowLifetimeService::OnGroupNativePreClose(FGuid Id, const SWindow& Window)
{
    check(IsInGameThread());
    if (const auto* Found = DockGroups.Find(Id))
    {
        FWpDockGroup& Group = *(*Found);
        if (Group.Host && Group.Host->IsSlateWindow(&Window))
        {
            Group.bNativeClosing = true;
            CloseGroupChildren(Group, EWpWindowCloseReason::UserOrPlatform);
        }
    }
}

void FWpWindowLifetimeService::RemoveGroupMember(FWpWindowRuntimeEntry& Entry)
{
    if (auto* Found = DockGroups.Find(Entry.DockGroupId))
    {
        const TSharedPtr<FWpDockGroup> Group = *Found;
        if (Entry.DockContentSlot)
        {
            Entry.DockContentSlot->SetContent(SNullWidget::NullWidget);
            Group->Content->RemovePanel(Entry.Record->WindowId);
        }
        Group->Children.Remove(Entry.Record->WindowId);
        if (Group->Children.IsEmpty())
        {
            DockGroups.Remove(Group->Id);
            ClearSlot(Group->Slot.Get());
            RetireDockHost(MoveTemp(Group->Host), Group->bNativeClosing);
        }
    }
    Entry.DockFrame = {};
    Entry.DockContentSlot.Reset();
    Entry.DockGroupId.Invalidate();
}

FWpWindowResult FWpWindowLifetimeService::DockWindow(
    const FGuid& SessionId, FWpWindowHandle Handle, EWpDockSide Side)
{
    if (bMovingDockPresentation)
    {
        return DockResult(EWpWindowResultCode::PresentationTransferInProgress);
    }
    FWpWindowRuntimeEntry* Entry = FindPublished(SessionId, Handle);
    if (!Entry)
    {
        return DockResult(EWpWindowResultCode::NotFound);
    }
    if (Entry->Record->State != EWpWindowState::Open || bShuttingDown)
    {
        return DockResult(EWpWindowResultCode::InvalidState);
    }
    if (const auto* Group = DockGroups.Find(Entry->DockGroupId))
    {
        return DockResult(!(*Group)->Host && (*Group)->Side == Side
            ? EWpWindowResultCode::Success : EWpWindowResultCode::InvalidState);
    }
    UWpDockWorkspace* Workspace = FindDockWorkspace(SessionId);
    if (!Workspace)
    {
        return DockResult(EWpWindowResultCode::DockWorkspaceUnavailable);
    }
    if (!Entry->Host || !Entry->RetainedContent || !Entry->FloatingContentSlot)
    {
        return DockResult(EWpWindowResultCode::InvalidState);
    }

    {
        TGuardValue<bool> Transfer(bMovingDockPresentation, true);
        TGuardValue<int32> Operation(OperationDepth, OperationDepth + 1);
        FWpDockGroup* Group = FindEdgeGroup(SessionId, Side);
        if (!Group)
        {
            const TSharedRef<FWpDockGroup> NewGroup = MakeShared<FWpDockGroup>();
            NewGroup->SessionId = SessionId;
            NewGroup->Side = Side;
            NewGroup->Title = FText::Format(NSLOCTEXT("WindowingPlugin", "DockTitle", "{0} Docker"),
                StaticEnum<EWpDockSide>()->GetDisplayNameTextByValue(static_cast<int64>(Side)));
            const bool bHorizontal = IsHorizontal(Side);
            NewGroup->Content = SNew(SWpGroupSplit).Horizontal(bHorizontal);
            const auto Scroll = SNew(SScrollBox)
                .Orientation(bHorizontal ? Orient_Horizontal : Orient_Vertical)
                .ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
                + SScrollBox::Slot().FillContentSize(1.f)
                [
                    NewGroup->Content.ToSharedRef()
                ];
            NewGroup->Frame = BuildGroupFrame(SessionId, NewGroup->Id, Scroll);

            UNativeWidgetHost* Slot = Workspace->AddDockSlot(Side);
            if (!Slot || FindDockWorkspace(SessionId) != Workspace ||
                Entry->Record->State != EWpWindowState::Open)
            {
                ClearSlot(Slot);
                return DockResult(EWpWindowResultCode::DockAttachmentFailed);
            }
            NewGroup->Slot = Slot;
            Slot->SetContent(NewGroup->Frame.Root.ToSharedRef());
            DockGroups.Add(NewGroup->Id, NewGroup);
            Group = &NewGroup.Get();
        }
        else if (!Group->Slot.IsValid())
        {
            return DockResult(EWpWindowResultCode::DockAttachmentFailed);
        }

        const auto Slot = SNew(SBox);
        FWpDockFrame Frame = BuildPanelFrame(SessionId, Handle, Slot, false);
        Group->Content->AddPanel(Handle.Id, Frame.Root.ToSharedRef(), Entry->bDockCollapsed);
        CommitFloatingPanelAttachment(*Entry, *Group, Slot, MoveTemp(Frame), Entry->bDockCollapsed);
    }
    EmitPresentationChanged(SessionId, Handle.Id);
    return DockResult(EWpWindowResultCode::Success);
}

FWpWindowResult FWpWindowLifetimeService::SetWindowCollapsed(
    const FGuid& SessionId, FWpWindowHandle Handle, bool bCollapsed)
{
    if (bMovingDockPresentation)
    {
        return DockResult(EWpWindowResultCode::PresentationTransferInProgress);
    }
    FWpWindowRuntimeEntry* Entry = FindPublished(SessionId, Handle);
    if (!Entry)
    {
        return DockResult(EWpWindowResultCode::NotFound);
    }
    const auto* Group = DockGroups.Find(Entry->DockGroupId);
    if (bShuttingDown || Entry->Record->State != EWpWindowState::Open ||
        !Group || (*Group)->Host || !Entry->DockFrame.Body)
    {
        return DockResult(EWpWindowResultCode::InvalidState);
    }
    if (Entry->bDockCollapsed != bCollapsed)
    {
        TGuardValue<int32> Operation(OperationDepth, OperationDepth + 1);
        TGuardValue<bool> Transfer(bMovingDockPresentation, true);
        Entry->bDockCollapsed = bCollapsed;
        ApplyDockPanelCollapse(*Entry, bCollapsed);
        EmitPresentationChanged(SessionId, Handle.Id);
    }
    return DockResult(EWpWindowResultCode::Success);
}

bool FWpWindowLifetimeService::CanMoveGroup(const FWpDockGroup& Group) const
{
    if (bShuttingDown || Group.bNativeClosing || Group.Children.IsEmpty())
    {
        return false;
    }
    for (const FGuid& Id : Group.Children)
    {
        const auto* Entry = Entries.Find(Id);
        if (!Entry || (*Entry)->Record->State != EWpWindowState::Open)
        {
            return false;
        }
    }
    return true;
}

FWpWindowResult FWpWindowLifetimeService::UndockGroup(const FGuid& SessionId, FGuid GroupId)
{
    return MoveGroup(SessionId, GroupId, true);
}

FWpWindowResult FWpWindowLifetimeService::DockGroup(const FGuid& SessionId, FGuid GroupId)
{
    return MoveGroup(SessionId, GroupId, false);
}

FWpWindowResult FWpWindowLifetimeService::MoveGroup(
    const FGuid& SessionId, FGuid GroupId, bool bFloat, TOptional<EWpDockSide> RequestedSide)
{
    if (bMovingDockPresentation)
    {
        return DockResult(EWpWindowResultCode::PresentationTransferInProgress);
    }
    const auto* Found = DockGroups.Find(GroupId);
    if (!Found || (*Found)->SessionId != SessionId)
    {
        return DockResult(EWpWindowResultCode::NotFound);
    }
    FWpDockGroup& Group = *(*Found);
    if (!CanMoveGroup(Group))
    {
        return DockResult(EWpWindowResultCode::InvalidState);
    }
    if (bFloat == Group.Host.IsValid())
    {
        return DockResult(EWpWindowResultCode::Success);
    }
    UWpDockWorkspace* Workspace = FindDockWorkspace(SessionId);
    if (!Workspace || (bFloat && !Group.Slot.IsValid()))
    {
        return DockResult(EWpWindowResultCode::DockWorkspaceUnavailable);
    }
    if (!bFloat && !RequestedSide.IsSet() && !Group.bHasDockSide)
    {
        return DockResult(EWpWindowResultCode::InvalidState, TEXT("Choose a dock edge for this group."));
    }
    const EWpDockSide Side = RequestedSide.Get(Group.Side);
    if (!bFloat && FindEdgeGroup(SessionId, Side))
    {
        return DockResult(EWpWindowResultCode::DockEdgeOccupied);
    }

    TGuardValue<bool> Transfer(bMovingDockPresentation, true);
    TGuardValue<int32> Operation(OperationDepth, OperationDepth + 1);
    Group.Content->CancelResize();
    if (bFloat)
    {
        const TSharedRef<bool> Closed = MakeShared<bool>(false);
        TUniquePtr<FWpNativeWindowHost> Candidate = MakeUnique<FWpNativeWindowHost>();
        FWpWindowCreateOptions Options;
        Options.Title = Group.Title;
        Candidate->Construct(Options, SNullWidget::NullWidget, MakeTransferCloseCallback(GroupId, true, Closed),
            Entries.FindChecked(Group.Children[0])->Record->SessionOwner.Get());
        if (!Candidate->RegisterWindow() || *Closed || !CanMoveGroup(Group) || !Group.Slot.IsValid())
        {
            RetireDockHost(MoveTemp(Candidate), *Closed);
            return DockResult(EWpWindowResultCode::NativeCreationFailed);
        }
        Group.Slot->SetContent(SNullWidget::NullWidget);
        Candidate->SetContent(Group.Frame.Root.ToSharedRef());
        if (!Candidate->ShowWindow() || *Closed || !CanMoveGroup(Group) ||
            FindDockWorkspace(SessionId) != Workspace)
        {
            RetireDockHost(MoveTemp(Candidate), *Closed);
            if (UNativeWidgetHost* Slot = Group.Slot.Get())
            {
                Slot->SetContent(Group.Frame.Root.ToSharedRef());
            }
            return DockResult(EWpWindowResultCode::NativeCreationFailed);
        }
        Group.Host = MoveTemp(Candidate);
        ClearSlot(Group.Slot.Get());
        Group.Slot.Reset();
    }
    else
    {
        UNativeWidgetHost* Slot = Workspace->AddDockSlot(Side);
        if (!Slot || !CanMoveGroup(Group) || FindDockWorkspace(SessionId) != Workspace ||
            FindEdgeGroup(SessionId, Side))
        {
            ClearSlot(Slot);
            return DockResult(EWpWindowResultCode::DockAttachmentFailed);
        }
        Group.Host->SetContent(SNullWidget::NullWidget);
        Slot->SetContent(Group.Frame.Root.ToSharedRef());
        Group.Slot = Slot;
        Group.Side = Side;
        Group.bHasDockSide = true;
        RetireDockHost(MoveTemp(Group.Host));
    }

    for (const FGuid& Child : Group.Children)
    {
        if (auto* ChildEntry = Entries.Find(Child))
        {
            ApplyDockPanelCollapse(*(*ChildEntry), !bFloat && (*ChildEntry)->bDockCollapsed);
        }
    }

    // Keep transfers blocked until every member has received the committed presentation.
    for (const FGuid& Child : Group.Children)
    {
        EmitPresentationChanged(SessionId, Child);
    }
    return DockResult(EWpWindowResultCode::Success);
}

bool FWpWindowLifetimeService::IsUndockDragCurrent(
    const FGuid& SessionId, FWpWindowHandle Handle, FGuid GroupId,
    const SWidget* OriginalSlot, void* CaptureWindow) const
{
    if (!OriginalSlot || !CaptureWindow || WpUndockDrop::GetCaptureWindow() != CaptureWindow ||
        bShuttingDown || bMovingDockPresentation || IsEngineExitRequested())
    {
        return false;
    }

    const auto* Entry = FindPublished(SessionId, Handle);
    const auto* Found = DockGroups.Find(GroupId);
    if (!Entry || Entry->Record->State != EWpWindowState::Open || Entry->DockGroupId != GroupId ||
        Entry->DockContentSlot.Get() != OriginalSlot || !Entry->RetainedContent ||
        !Found || (*Found)->SessionId != SessionId || !CanMoveGroup(*(*Found)))
    {
        return false;
    }
    return FindNativeWindowForWidget((*Found)->Frame.Root) == CaptureWindow;
}

TOptional<FWpPlacementSnapshot> FWpWindowLifetimeService::ResolveUndockDrop(
    const FWpWindowRuntimeEntry& Entry, FVector2D Screen) const
{
    void* const UnderPointer = WpUndockDrop::GetRootWindowAt(Screen);
    const auto* Group = DockGroups.Find(Entry.DockGroupId);
    if (!UnderPointer || !Group || !(*Group)->Frame.Root ||
        (*Group)->Frame.Root->GetTickSpaceGeometry().IsUnderLocation(Screen))
    {
        return {};
    }

    if (!WpUndockDrop::IsDesktopSurface(UnderPointer))
    {
        const auto* Workspace = FindDockWorkspace(Entry.Record->SessionId);
        const auto* Layout = Workspace ? Workspace->FindDockLayoutPanel() : nullptr;
        if (!Layout || FindNativeWindowForWidget(Layout->GetCachedWidget()) != UnderPointer ||
            !Layout->IsPointInCenter(Screen))
        {
            return {};
        }
    }

    for (const FWpPlacementMonitor& Monitor : WpPlacement::ReadMonitors())
    {
        if (const auto Placement = WpUndockDrop::MakePlacement(Screen, Monitor,
            Entry.bHasPlacement ? &Entry.Placement : nullptr, Entry.CreateOptions.InitialClientSize))
        {
            return Placement;
        }
    }
    return {};
}

FWpDockFrame FWpWindowLifetimeService::BuildPanelFrame(
    const FGuid& SessionId, FWpWindowHandle Handle,
    const TSharedRef<SWidget>& Content, bool bIndividualHost)
{
    const TWeakPtr<FCallbackTarget> WeakTarget = CallbackTarget;
    const auto GetService = [WeakTarget]() -> FWpWindowLifetimeService*
    {
        const auto Target = WeakTarget.Pin();
        return Target ? Target->Service : nullptr;
    };

    const auto Title = TAttribute<FText>::CreateLambda([GetService, SessionId, Handle]
    {
        const auto* Service = GetService();
        const auto* Found = Service ? Service->Entries.Find(Handle.Id) : nullptr;
        return Found && (*Found)->Record->SessionId == SessionId
            ? (*Found)->CreateOptions.Title : FText::GetEmpty();
    });

    const FWpDockPanelTarget DropTarget{SessionId, Handle, TWeakPtr<SWidget>(Content)};
    const TSharedRef<SWidget> FrameContent = SNew(SWpDockPanelDropTarget)
        .Target(DropTarget)
        [
            Content
        ];

    TFunction<FReply()> BeginDockDrag;
    if (bIndividualHost)
    {
        const TWeakPtr<SWidget> WeakFloatingSlot = Content;
        const auto IsCurrentFloatingSource = [SessionId, Handle, WeakFloatingSlot](
            FWpWindowLifetimeService* Service)
        {
            const auto Slot = WeakFloatingSlot.Pin();
            const auto* Entry = Service ? Service->FindPublished(SessionId, Handle) : nullptr;
            return Slot && Entry && Entry->Record->State == EWpWindowState::Open &&
                !Entry->DockGroupId.IsValid() && Entry->Host && Entry->RetainedContent &&
                Entry->FloatingContentSlot.Get() == Slot.Get() &&
                !Service->bShuttingDown && !Service->bMovingDockPresentation && !IsEngineExitRequested();
        };

        const auto CanDock = [GetService, IsCurrentFloatingSource, SessionId](
            const UWpDockLayoutPanel& Layout)
        {
            auto* Service = GetService();
            if (!IsCurrentFloatingSource(Service))
            {
                return false;
            }
            const auto* Workspace = Service->FindDockWorkspace(SessionId);
            return Workspace && Workspace->UsesDockLayoutPanel(Layout);
        };

        BeginDockDrag = [GetService, IsCurrentFloatingSource, CanDock, SessionId, Handle, Title]
        {
            auto* Service = GetService();
            if (!IsCurrentFloatingSource(Service))
            {
                return FReply::Unhandled();
            }

            return FReply::Handled().BeginDragDrop(FWpDockDragOperation::New(Title.Get(), CanDock,
                [GetService, CanDock, SessionId, Handle](const UWpDockLayoutPanel& Layout, EWpDockSide Side)
                {
                    auto* Current = GetService();
                    return Current && CanDock(Layout) && Current->DockWindow(SessionId, Handle, Side).IsSuccess();
                },
                [GetService, IsCurrentFloatingSource, SessionId, Handle](
                    const FWpDockPanelTarget& Target, FVector2D Screen)
                {
                    auto* Current = GetService();
                    return IsCurrentFloatingSource(Current) &&
                        Current->CanDropBesidePanel(SessionId, Handle, Target, Screen);
                },
                [GetService, IsCurrentFloatingSource, SessionId, Handle](
                    const FWpDockPanelTarget& Target, FVector2D Screen, EWpDockSide Side)
                {
                    auto* Current = GetService();
                    return IsCurrentFloatingSource(Current) &&
                        Current->DockPanelBeside(SessionId, Handle, Target, Screen, Side).IsSuccess();
                }));
        };
    }

    else
    {
        const TWeakPtr<SWidget> WeakSlot = Content;
        BeginDockDrag = [GetService, SessionId, Handle, Title, WeakSlot]
        {
            auto* Service = GetService();
            const auto Slot = WeakSlot.Pin();
            const auto* Entry = Service ? Service->FindPublished(SessionId, Handle) : nullptr;
            if (!Entry || !Entry->DockGroupId.IsValid())
            {
                return FReply::Unhandled();
            }

            const FGuid GroupId = Entry->DockGroupId;
            void* const Capture = WpUndockDrop::GetCaptureWindow();
            if (!Service->IsUndockDragCurrent(SessionId, Handle, GroupId, Slot.Get(), Capture))
            {
                return FReply::Unhandled();
            }

            const auto IsCurrent = [GetService, SessionId, Handle, GroupId, Capture, WeakSlot]
            {
                auto* Current = GetService();
                const auto CurrentSlot = WeakSlot.Pin();
                return Current && Current->IsUndockDragCurrent(
                    SessionId, Handle, GroupId, CurrentSlot.Get(), Capture);
            };
            return FReply::Handled().BeginDragDrop(FWpUndockDragOperation::New(Title.Get(),
                [GetService, SessionId, Handle, IsCurrent](FVector2D Screen)
                {
                    auto* Current = GetService();
                    const auto* CurrentEntry = Current && IsCurrent()
                        ? Current->FindPublished(SessionId, Handle) : nullptr;
                    return CurrentEntry ? Current->ResolveUndockDrop(*CurrentEntry, Screen)
                        : TOptional<FWpPlacementSnapshot>{};
                },
                [GetService, SessionId, Handle, IsCurrent](const FWpPlacementSnapshot& Placement)
                {
                    if (auto* Current = GetService(); Current && IsCurrent())
                    {
                        Current->UndockWindow(SessionId, Handle, TOptional<FWpPlacementSnapshot>(Placement));
                    }
                },
                IsCurrent));
        };
    }

    FWpDockFrame Frame = WpBuildDockFrame(GetHeaderAppearanceState(SessionId), Title, FrameContent,
        FSimpleDelegate::CreateLambda([GetService, SessionId, Handle]
        {
            if (auto* Service = GetService())
            {
                Service->RequestClose(SessionId, Handle);
            }
        }),
        FSimpleDelegate::CreateLambda([GetService, SessionId, Handle, bIndividualHost]
        {
            auto* Service = GetService();
            auto* Entry = Service ? Service->FindPublished(SessionId, Handle) : nullptr;
            if (!Entry || Service->bShuttingDown || Service->bMovingDockPresentation ||
                Entry->Record->State != EWpWindowState::Open)
            {
                return;
            }

            if (!bIndividualHost && Entry->DockFrame.Body)
            {
                const auto* Group = Service->DockGroups.Find(Entry->DockGroupId);
                if (Group && (*Group)->Host)
                {
                    TGuardValue<int32> Operation(Service->OperationDepth, Service->OperationDepth + 1);
                    TGuardValue<bool> Transfer(Service->bMovingDockPresentation, true);
                    Service->ApplyDockPanelCollapse(*Entry, !Entry->DockFrame.IsCollapsed());
                    Service->EmitPresentationChanged(SessionId, Handle.Id);
                }
                else
                {
                    Service->SetWindowCollapsed(SessionId, Handle, !Entry->bDockCollapsed);
                }
            }
        }),
        [GetService, SessionId, Handle, bIndividualHost]
        {
            TArray<FWpDockMenuAction> Actions;
            auto* Service = GetService();
            const auto Presentation = Service
                ? Service->GetWindowPresentation(SessionId, Handle) : FWpWindowPresentation{};
            if (!Presentation.bIsValid)
            {
                return Actions;
            }

            if (!bIndividualHost && Presentation.GroupId.IsValid())
            {
                Actions.Add({INVTEXT("Undock Panel"),
                    FSimpleDelegate::CreateLambda([GetService, SessionId, Handle]
                    {
                        if (auto* Current = GetService())
                        {
                            Current->UndockWindow(SessionId, Handle);
                        }
                    })});
            }
            else if (bIndividualHost && Presentation.Mode == EWpWindowPresentationMode::Floating &&
                Service->FindDockWorkspace(SessionId))
            {
                for (const auto Side : {EWpDockSide::Left, EWpDockSide::Right,
                    EWpDockSide::Top, EWpDockSide::Bottom})
                {
                    const FText SideName = StaticEnum<EWpDockSide>()->GetDisplayNameTextByValue(
                        static_cast<int64>(Side));
                    Actions.Add({FText::Format(INVTEXT("Dock {0}"), SideName),
                        FSimpleDelegate::CreateLambda([GetService, SessionId, Handle, Side]
                        {
                            if (auto* Current = GetService())
                            {
                                Current->DockWindow(SessionId, Handle, Side);
                            }
                        })});
                }
            }
            return Actions;
        }, MoveTemp(BeginDockDrag));
    Frame.Toggle->SetEnabled(!bIndividualHost);
    return Frame;
}

void FWpWindowLifetimeService::ApplyDockPanelCollapse(
    FWpWindowRuntimeEntry& Entry, bool bCollapsed)
{
    Entry.DockFrame.SetCollapsed(bCollapsed);
    if (const auto* Group = DockGroups.Find(Entry.DockGroupId))
    {
        (*Group)->Content->SetPanelCollapsed(Entry.Record->WindowId, bCollapsed);
    }
}

FWpWindowResult FWpWindowLifetimeService::UndockWindow(
    const FGuid& SessionId, FWpWindowHandle Handle, TOptional<FWpPlacementSnapshot> DropPlacement)
{
    if (bMovingDockPresentation)
    {
        return DockResult(EWpWindowResultCode::PresentationTransferInProgress);
    }
    FWpWindowRuntimeEntry* Entry = FindPublished(SessionId, Handle);
    if (!Entry)
    {
        return DockResult(EWpWindowResultCode::NotFound);
    }
    if (Entry->Record->State != EWpWindowState::Open || bShuttingDown)
    {
        return DockResult(EWpWindowResultCode::InvalidState);
    }
    if (!Entry->DockGroupId.IsValid())
    {
        return DockResult(DropPlacement.IsSet() ? EWpWindowResultCode::InvalidState : EWpWindowResultCode::Success);
    }
    if (!Entry->DockContentSlot || !Entry->RetainedContent)
    {
        return DockResult(EWpWindowResultCode::InvalidState);
    }

    {
        TGuardValue<bool> Transfer(bMovingDockPresentation, true);
        TGuardValue<int32> Operation(OperationDepth, OperationDepth + 1);
        const FGuid GroupId = Entry->DockGroupId;
        const TSharedPtr<SBox> OriginalSlot = Entry->DockContentSlot;
        const auto OriginalIsReady = [&]
        {
            const auto* Group = DockGroups.Find(GroupId);
            return !bShuttingDown && !IsEngineExitRequested() && Group && !(*Group)->bNativeClosing &&
                Entry->Record->State == EWpWindowState::Open && Entry->DockGroupId == GroupId &&
                Entry->DockContentSlot == OriginalSlot;
        };

        const TSharedRef<bool> Closed = MakeShared<bool>(false);
        auto Candidate = MakeUnique<FWpNativeWindowHost>();
        const auto FloatingSlot = SNew(SBox);
        FWpDockFrame FloatingFrame = BuildPanelFrame(SessionId, Handle, FloatingSlot, true);
        Candidate->Construct(Entry->CreateOptions, FloatingFrame.Root.ToSharedRef(),
            MakeTransferCloseCallback(Handle.Id, false, Closed), Entry->Record->SessionOwner.Get());
        if (!Candidate->RegisterWindow() || *Closed || !OriginalIsReady())
        {
            RetireDockHost(MoveTemp(Candidate), *Closed);
            return DockResult(EWpWindowResultCode::NativeCreationFailed);
        }

        const FWpPlacementSnapshot* Placement = DropPlacement.IsSet() ? &DropPlacement.GetValue()
            : (Entry->bHasPlacement ? &Entry->Placement : nullptr);
        const bool bRestored = Placement && WpPlacement::Restore(
            Candidate->GetNativeHandle(), *Placement, Entry->PlacementMinimumClientSize);
        if ((DropPlacement.IsSet() && !bRestored) || *Closed || !OriginalIsReady() || !Candidate->ShowWindow())
        {
            RetireDockHost(MoveTemp(Candidate), *Closed);
            return DockResult(EWpWindowResultCode::NativeCreationFailed);
        }
        if (*Closed || !OriginalIsReady())
        {
            RetireDockHost(MoveTemp(Candidate), *Closed);
            return DockResult(EWpWindowResultCode::NativeCreationFailed);
        }
        if (!DropPlacement.IsSet() && bRestored && Placement->bMaximized)
        {
            Candidate->MaximizeWindow();
        }
        if (*Closed || !OriginalIsReady())
        {
            RetireDockHost(MoveTemp(Candidate), *Closed);
            return DockResult(EWpWindowResultCode::NativeCreationFailed);
        }

        OriginalSlot->SetContent(SNullWidget::NullWidget);
        FloatingSlot->SetContent(Entry->RetainedContent.ToSharedRef());
        Entry->Host = MoveTemp(Candidate);
        Entry->FloatingContentSlot = FloatingSlot;
        Entry->FloatingFrame = MoveTemp(FloatingFrame);
        Entry->Record->bNativeCloseObserved = false;
        Entry->Record->bNativeDestroyRequested = false;
        RemoveGroupMember(*Entry);
        CapturePlacement(*Entry);
    }
    EmitPresentationChanged(SessionId, Handle.Id);
    return DockResult(EWpWindowResultCode::Success);
}

FWpDockFrame FWpWindowLifetimeService::BuildGroupFrame(
    const FGuid& SessionId, FGuid GroupId, const TSharedRef<SWidget>& Content)
{
    const TWeakPtr<FCallbackTarget> WeakTarget = CallbackTarget;
    const auto WithGroup = [WeakTarget, SessionId, GroupId](
        TFunctionRef<void(FWpWindowLifetimeService&, FWpDockGroup&)> Action)
    {
        const auto Target = WeakTarget.Pin();
        auto* Service = Target ? Target->Service : nullptr;
        const auto* Found = Service ? Service->DockGroups.Find(GroupId) : nullptr;
        if (Found && (*Found)->SessionId == SessionId)
        {
            const auto Group = *Found;
            Action(*Service, *Group);
        }
    };

    const auto ResolveTopLayout = [SessionId](FWpWindowLifetimeService& Service, const FWpDockGroup& Group)
        -> UWpDockLayoutPanel*
    {
        if (Service.bMovingDockPresentation || Group.Host || Group.Side != EWpDockSide::Top ||
            !Service.CanMoveGroup(Group) || Service.FindEdgeGroup(SessionId, EWpDockSide::Top) != &Group ||
            !Service.FindDockWorkspace(SessionId))
        {
            return nullptr;
        }
        auto* Slot = Group.Slot.Get();
        auto* Edge = Slot ? Slot->GetParent() : nullptr;
        return Edge ? Cast<UWpDockLayoutPanel>(Edge->GetParent()) : nullptr;
    };

    FWpDockFrame Frame = WpBuildDockFrame(GetHeaderAppearanceState(SessionId), TAttribute<FText>::CreateLambda([WithGroup]
        {
            FText Title;
            WithGroup([&](auto&, const auto& Group) { Title = Group.Title; });
            return Title;
        }), Content,
        FSimpleDelegate::CreateLambda([WithGroup]
        {
            WithGroup([](auto& Service, auto& Group)
            {
                if (!Service.bMovingDockPresentation && Service.CanMoveGroup(Group))
                {
                    TGuardValue<int32> Operation(Service.OperationDepth, Service.OperationDepth + 1);
                    Service.CloseGroupChildren(Group, EWpWindowCloseReason::HostRequest);
                }
            });
        }),
        FSimpleDelegate::CreateLambda([WithGroup]
        {
            WithGroup([](auto& Service, auto& Group)
            {
                if (!Service.bMovingDockPresentation && Service.CanMoveGroup(Group) &&
                    (!Group.Host || !Group.Host->IsMaximized()))
                {
                    TGuardValue<int32> Operation(Service.OperationDepth, Service.OperationDepth + 1);
                    TGuardValue<bool> Transfer(Service.bMovingDockPresentation, true);
                    Group.Content->CancelResize();
                    Group.Frame.SetCollapsed(!Group.Frame.IsCollapsed());
                }
            });
        }),
        [WithGroup, ResolveTopLayout, SessionId, GroupId]
        {
            TArray<FWpDockMenuAction> Actions;
            WithGroup([&](auto& Service, const auto& Group)
            {
                const bool bFloat = !Group.Host.IsValid();
                if (bFloat || (Group.bHasDockSide && Service.FindDockWorkspace(SessionId)))
                {
                    Actions.Add({bFloat ? INVTEXT("Float Group") : INVTEXT("Return Group"),
                        FSimpleDelegate::CreateLambda([WithGroup, SessionId, GroupId, bFloat]
                        {
                            WithGroup([&](auto& Current, auto&)
                            {
                                Current.MoveGroup(SessionId, GroupId, bFloat);
                            });
                        })});
                }
                else if (Service.FindDockWorkspace(SessionId))
                {
                    for (const auto Side : {EWpDockSide::Left, EWpDockSide::Right, EWpDockSide::Top, EWpDockSide::Bottom})
                    {
                        if (Service.FindEdgeGroup(SessionId, Side))
                        {
                            continue;
                        }

                        const FText SideName = StaticEnum<EWpDockSide>()->GetDisplayNameTextByValue(
                            static_cast<int64>(Side));
                        Actions.Add({FText::Format(
                            NSLOCTEXT("WindowingPlugin", "DockGroupToSide", "Dock Group {0}"), SideName),
                            FSimpleDelegate::CreateLambda([WithGroup, SessionId, GroupId, Side]
                            {
                                WithGroup([&](auto& Current, auto&)
                                {
                                    Current.MoveGroup(SessionId, GroupId, false, TOptional<EWpDockSide>(Side));
                                });
                            })});
                    }
                }
                if (const auto* Layout = ResolveTopLayout(Service, Group))
                {
                    const bool bExpand = !Layout->DoesTopOwnRightCorner();
                    Actions.Add({bExpand ? INVTEXT("Expand Right") : INVTEXT("Restore Right Corner"),
                        FSimpleDelegate::CreateLambda([WithGroup, ResolveTopLayout, bExpand]
                        {
                            WithGroup([&](auto& Current, const auto& CurrentGroup)
                            {
                                if (auto* CurrentLayout = ResolveTopLayout(Current, CurrentGroup))
                                {
                                    CurrentLayout->SetTopOwnsRightCorner(bExpand);
                                }
                            });
                        })});
                }
                Actions.Add({INVTEXT("Rename"),
                    FSimpleDelegate::CreateLambda([WithGroup, SessionId, GroupId]
                    {
                        WithGroup([&](auto& Current, auto&)
                        {
                            Current.ShowGroupRename(SessionId, GroupId);
                        });
                    })});
            });
            return Actions;
        });
    Frame.Toggle->SetEnabled(TAttribute<bool>::CreateLambda([WithGroup]
    {
        bool bCanCollapse = false;
        WithGroup([&](auto&, const auto& Group)
        {
            bCanCollapse = !Group.Host || !Group.Host->IsMaximized();
        });
        return bCanCollapse;
    }));
    return Frame;
}

void FWpWindowLifetimeService::ShowGroupRename(const FGuid& SessionId, FGuid GroupId)
{
    const auto* Found = DockGroups.Find(GroupId);
    if (bMovingDockPresentation || !Found || (*Found)->SessionId != SessionId ||
        !CanMoveGroup(*(*Found)))
    {
        return;
    }

    const auto Dialog = SNew(SWindow)
        .Title(INVTEXT("Rename Dock Group"))
        .ClientSize(FVector2D(320, 52))
        .SupportsMaximize(false)
        .SupportsMinimize(false);
    const TWeakPtr<SWindow> WeakDialog = Dialog;
    const TWeakPtr<FCallbackTarget> WeakTarget = CallbackTarget;
    const auto TextBox = SNew(SEditableTextBox)
        .Text((*Found)->Title)
        .SelectAllTextWhenFocused(true)
        .OnTextCommitted_Lambda([WeakDialog, WeakTarget, SessionId, GroupId](
            const FText& Value, ETextCommit::Type Commit)
        {
            const auto Target = WeakTarget.Pin();
            if (Commit == ETextCommit::OnEnter && Target && Target->Service &&
                Target->Service->RenameDockGroup(SessionId, GroupId, Value).IsSuccess())
            {
                if (const auto Window = WeakDialog.Pin())
                {
                    Window->RequestDestroyWindow();
                }
            }
        });
    Dialog->SetContent(TextBox);
    Dialog->SetWidgetToFocusOnActivate(TextBox);
    FSlateApplication::Get().AddWindow(Dialog);
}

FWpWindowResult FWpWindowLifetimeService::RenameDockGroup(const FGuid& SessionId, FGuid GroupId, const FText& Title)
{
    if (bMovingDockPresentation)
    {
        return DockResult(EWpWindowResultCode::PresentationTransferInProgress);
    }
    const auto* Found = DockGroups.Find(GroupId);
    if (!Found || (*Found)->SessionId != SessionId)
    {
        return DockResult(EWpWindowResultCode::NotFound);
    }
    FWpDockGroup& Group = *(*Found);
    const FString Name = Title.ToString().TrimStartAndEnd();
    if (!CanMoveGroup(Group) || Name.IsEmpty())
    {
        return DockResult(EWpWindowResultCode::InvalidState);
    }
    TGuardValue<int32> Operation(OperationDepth, OperationDepth + 1);
    Group.Title = FText::FromString(Name);
    if (Group.Host)
    {
        Group.Host->SetTitle(Group.Title);
    }
    return DockResult(EWpWindowResultCode::Success);
}

FWpWindowResult FWpWindowLifetimeService::NestAdjacentDockPanels(
    const FGuid& SessionId, FWpWindowHandle First, FWpWindowHandle Second)
{
    if (bMovingDockPresentation)
    {
        return DockResult(EWpWindowResultCode::PresentationTransferInProgress);
    }
    const auto* A = FindPublished(SessionId, First);
    const auto* B = FindPublished(SessionId, Second);
    if (!A || !B)
    {
        return DockResult(EWpWindowResultCode::NotFound);
    }
    const auto* Group = DockGroups.Find(A->DockGroupId);
    if (!Group || A->DockGroupId != B->DockGroupId || !CanMoveGroup(*(*Group)))
    {
        return DockResult(EWpWindowResultCode::InvalidState);
    }

    TGuardValue<int32> Operation(OperationDepth, OperationDepth + 1);
    TGuardValue<bool> Transfer(bMovingDockPresentation, true);
    return (*Group)->Content->NestAdjacent(First.Id, Second.Id)
        ? DockResult(EWpWindowResultCode::Success)
        : DockResult(EWpWindowResultCode::InvalidState, TEXT("Choose two adjacent panels in the same split."));
}
