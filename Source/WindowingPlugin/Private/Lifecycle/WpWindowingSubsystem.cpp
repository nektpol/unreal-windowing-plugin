// Developed by Neko Creative Technologies

#include "WpWindowingSubsystem.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "WindowingPlugin.h"
#include "Lifecycle/WpWindowLifetimeService.h"
#include "Layout/WpWorkspaceLayoutPresets.h"
#include "WpDockWorkspace.h"
#include "Presentation/WpHeaderAppearanceState.h"
#include "Presentation/WpHeaderAppearanceStorage.h"
#include "Templates/UnrealTemplate.h"

static FWpWindowLifetimeService* WpGetWindowLifetimeService()
{
	FWindowingPluginModule* Module =
		FModuleManager::GetModulePtr<FWindowingPluginModule>(TEXT("WindowingPlugin"));
	return Module ? Module->GetWindowLifetimeService() : nullptr;
}

namespace WpWindowingSubsystemPrivate
{
	FWpWindowResult MakeResult(EWpWindowResultCode Code, const TCHAR* Message)
	{
		FWpWindowResult Result;
		Result.Code = Code;
		Result.Message = Message;
		return Result;
	}

	FWpWindowResult WrongThread()
	{
		return MakeResult(EWpWindowResultCode::WrongThread,TEXT("Windowing operations must be called on the game thread."));
	}

	FWpWindowResult Unavailable()
	{
		return MakeResult(EWpWindowResultCode::ShuttingDown,TEXT("The WindowingPlugin lifetime service is unavailable or shutting down."));
	}
}

void UWpWindowingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	SessionId = FGuid::NewGuid();
	bDeinitializing = false;
	LastReportedFocus = {};
}

void UWpWindowingSubsystem::Deinitialize()
{
	// Mark inactive before requesting closure: callbacks must not broadcast into
	// a deinitializing GameInstance. A late native close is owned by the service.
	bDeinitializing = true;

	if (IsInGameThread() && SessionId.IsValid())
	{
		if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
		{
			Service->BeginSessionShutdown(SessionId);
		}
	}

	SessionId.Invalidate();
	Super::Deinitialize();
}

FWpHeaderAppearance UWpWindowingSubsystem::GetHeaderAppearance() const
{
	if (!IsInGameThread() || bDeinitializing || !SessionId.IsValid() || IsEngineExitRequested())
	{
		return {};
	}
	if (auto* Service = WpGetWindowLifetimeService())
	{
		return Service->GetHeaderAppearanceState(SessionId)->Get();
	}
	return {};
}

FWpWindowResult UWpWindowingSubsystem::SetHeaderAppearance(const FWpHeaderAppearance& Appearance)
{
	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}
	if (bDeinitializing || !SessionId.IsValid() || IsEngineExitRequested())
	{
		return WpWindowingSubsystemPrivate::Unavailable();
	}
	if (auto* Service = WpGetWindowLifetimeService())
	{
		return Service->GetHeaderAppearanceState(SessionId)->Apply(Appearance);
	}
	return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowResult UWpWindowingSubsystem::ResetHeaderAppearance()
{
	return SetHeaderAppearance(FWpHeaderAppearance{});
}

FWpWindowResult UWpWindowingSubsystem::SaveHeaderAppearance()
{
	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}
	if (bDeinitializing || !SessionId.IsValid() || IsEngineExitRequested())
	{
		return WpWindowingSubsystemPrivate::Unavailable();
	}
	if (auto* Service = WpGetWindowLifetimeService())
	{
		const auto State = Service->GetHeaderAppearanceState(SessionId);
		return WpHeaderAppearanceStorage::Save(WpHeaderAppearanceStorage::DefaultPath(), State->Get());
	}
	return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowResult UWpWindowingSubsystem::LoadHeaderAppearance()
{
	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}
	if (bDeinitializing || !SessionId.IsValid() || IsEngineExitRequested() || !WpGetWindowLifetimeService())
	{
		return WpWindowingSubsystemPrivate::Unavailable();
	}

	FWpHeaderAppearance Profile;
	const FWpWindowResult Loaded = WpHeaderAppearanceStorage::Load(WpHeaderAppearanceStorage::DefaultPath(), Profile);
	if (Loaded.Code == EWpWindowResultCode::NotFound)
	{
		FWpWindowResult Result = ResetHeaderAppearance();
		if (Result.IsSuccess())
		{
			Result.Message = TEXT("No saved header appearance. Applied defaults.");
		}
		return Result;
	}
	if (!Loaded.IsSuccess())
	{
		return Loaded;
	}

	return SetHeaderAppearance(Profile);
}

FWpWindowResult UWpWindowingSubsystem::OpenWidgetWindow(TSubclassOf<UUserWidget> WidgetClass, const FWpWindowCreateOptions& Options,
	APlayerController* OwningPlayer, FWpWindowHandle& OutHandle)
{
	// On every failure, callers get an invalid handle. The service publishes
	// a valid handle only after native registration succeeds.
	OutHandle = FWpWindowHandle{};

	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}

	if (bDeinitializing || !SessionId.IsValid())
	{
		return WpWindowingSubsystemPrivate::Unavailable();
	}

	UGameInstance* const GameInstance = GetGameInstance();
	if (!IsValid(GameInstance))
	{
		return WpWindowingSubsystemPrivate::MakeResult(
			EWpWindowResultCode::InvalidOwningContext,
			TEXT("The windowing subsystem has no valid GameInstance."));
	}

	// The null-controller case is valid: the service creates the widget using
	// the GameInstance. A non-null controller must belong to the same session.
	if (OwningPlayer != nullptr &&
		(!IsValid(OwningPlayer) || OwningPlayer->GetGameInstance() != GameInstance))
	{
		return WpWindowingSubsystemPrivate::MakeResult(
			EWpWindowResultCode::InvalidOwningContext,
			TEXT("OwningPlayer must belong to this subsystem's GameInstance."));
	}

	if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
	{
		return Service->CreateWindow(
			SessionId,
			GameInstance,
			this,
			WidgetClass,
			Options,
			OwningPlayer,
			OutHandle);
	}

	return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowResult UWpWindowingSubsystem::RequestCloseWindow(FWpWindowHandle Handle)
{
	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}
	if (!bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
	{
		if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
		{
			return Service->RequestClose(SessionId, Handle);
		}
	}
	return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowResult UWpWindowingSubsystem::SetWindowTitle(FWpWindowHandle Handle, FText NewTitle)
{
	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}
	if (!bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
	{
		if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
		{
			return Service->SetTitle(SessionId, Handle, NewTitle);
		}
	}
	return WpWindowingSubsystemPrivate::Unavailable();
}

EWpWindowState UWpWindowingSubsystem::GetWindowState(FWpWindowHandle Handle) const
{
	if (IsInGameThread() && !bDeinitializing && SessionId.IsValid())
	{
		if (const FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
		{
			return Service->GetState(SessionId, Handle);
		}
	}
	return EWpWindowState::Invalid;
}

bool UWpWindowingSubsystem::IsWindowOpen(FWpWindowHandle Handle) const
{
	return GetWindowState(Handle) == EWpWindowState::Open;
}

void UWpWindowingSubsystem::NotifyOpened(FWpWindowHandle Handle)
{
	if (!bDeinitializing && SessionId.IsValid())
	{
		OnWindowOpened.Broadcast(Handle);
	}
}

void UWpWindowingSubsystem::NotifyClosed(const FWpWindowClosedEvent& Event)
{
	if (!bDeinitializing && SessionId.IsValid())
	{
		OnWindowClosed.Broadcast(Event);
	}
}

FWpWindowFocusSnapshot UWpWindowingSubsystem::GetWindowFocus() const
{
	if (IsInGameThread() && !bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
	{
		if (const FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
		{
			return Service->GetWindowFocus(SessionId);
		}
	}
	return {};
}

void UWpWindowingSubsystem::NotifyFocusChanged(const FWpWindowFocusSnapshot& Current)
{
	if (bDeinitializing || IsEngineExitRequested() ||
		(LastReportedFocus.ActiveWindow.Id == Current.ActiveWindow.Id &&
			LastReportedFocus.bHasKeyboardFocus == Current.bHasKeyboardFocus))
	{
		return;
	}

	const FWpWindowFocusSnapshot Previous = LastReportedFocus;
	LastReportedFocus = Current;
	OnWindowFocusChanged.Broadcast(Previous, Current);
}

FWpWindowResult UWpWindowingSubsystem::RegisterDockWorkspace(UWpDockWorkspace* Workspace)
{
    if (!IsInGameThread())
    {
        return WpWindowingSubsystemPrivate::WrongThread();
    }
    if (bDeinitializing || !SessionId.IsValid() || IsEngineExitRequested())
    {
        return WpWindowingSubsystemPrivate::Unavailable();
    }
    if (!IsValid(Workspace) || Workspace->GetGameInstance() != GetGameInstance())
    {
        return WpWindowingSubsystemPrivate::MakeResult(
            EWpWindowResultCode::InvalidOwningContext,
            TEXT("The dock workspace must belong to this GameInstance."));
    }
    if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
    {
        return Service->RegisterDockWorkspace(SessionId, Workspace);
    }
    return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowResult UWpWindowingSubsystem::UnregisterDockWorkspace(UWpDockWorkspace* Workspace)
{
    if (!IsInGameThread())
    {
        return WpWindowingSubsystemPrivate::WrongThread();
    }
    if (bDeinitializing || !SessionId.IsValid() || IsEngineExitRequested())
    {
        return WpWindowingSubsystemPrivate::Unavailable();
    }
    if (!Workspace)
    {
        return WpWindowingSubsystemPrivate::MakeResult(
            EWpWindowResultCode::DockWorkspaceUnavailable, TEXT("A dock workspace is required."));
    }
    if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
    {
        return Service->UnregisterDockWorkspace(SessionId, Workspace);
    }
    return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowResult UWpWindowingSubsystem::DockWindow(FWpWindowHandle Handle, EWpDockSide Side)
{
    if (!IsInGameThread())
    {
        return WpWindowingSubsystemPrivate::WrongThread();
    }
    if (!bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
    {
        if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
        {
            return Service->DockWindow(SessionId, Handle, Side);
        }
    }
    return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowResult UWpWindowingSubsystem::UndockWindow(FWpWindowHandle Handle)
{
    if (!IsInGameThread())
    {
        return WpWindowingSubsystemPrivate::WrongThread();
    }
    if (!bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
    {
        if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
        {
            return Service->UndockWindow(SessionId, Handle);
        }
    }
    return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowPresentation UWpWindowingSubsystem::GetWindowPresentation(FWpWindowHandle Handle) const
{
    if (IsInGameThread() && !bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
    {
        if (const FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
        {
            return Service->GetWindowPresentation(SessionId, Handle);
        }
    }
    return {};
}

void UWpWindowingSubsystem::NotifyPresentationChanged(
    FWpWindowHandle Handle, const FWpWindowPresentation& Presentation)
{
    if (!bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
    {
        OnWindowPresentationChanged.Broadcast(Handle, Presentation);
    }
}

FWpWindowResult UWpWindowingSubsystem::UndockGroup(FGuid GroupId)
{
    if (!IsInGameThread())
    {
        return WpWindowingSubsystemPrivate::WrongThread();
    }
    if (!bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
    {
        if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
        {
            return Service->UndockGroup(SessionId, GroupId);
        }
    }
    return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowResult UWpWindowingSubsystem::DockGroup(FGuid GroupId)
{
    if (!IsInGameThread())
    {
        return WpWindowingSubsystemPrivate::WrongThread();
    }
    if (!bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
    {
        if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
        {
            return Service->DockGroup(SessionId, GroupId);
        }
    }
    return WpWindowingSubsystemPrivate::Unavailable();
}

UUserWidget* UWpWindowingSubsystem::GetWidgetFromHandle(FWpWindowHandle Handle) const
{
	if (IsInGameThread() && !bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
	{
		if (const FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
		{
			return Service->GetWidgetFromHandle(SessionId, Handle);
		}
	}
	return nullptr;
}

FWpWindowHandle UWpWindowingSubsystem::FindWindowByLayoutKey(FName LayoutKey) const
{
	if (IsInGameThread() && !bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
	{
		if (const FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
		{
			return Service->FindWindowByLayoutKey(SessionId, LayoutKey);
		}
	}
	return {};
}

FName UWpWindowingSubsystem::GetWindowLayoutKey(FWpWindowHandle Handle) const
{
	if (IsInGameThread() && !bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
	{
		if (const FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
		{
			return Service->GetWindowLayoutKey(SessionId, Handle);
		}
	}
	return NAME_None;
}

FWpWindowResult UWpWindowingSubsystem::CaptureWorkspaceLayout(FWpWorkspaceLayoutSnapshot& OutSnapshot) const
{
	OutSnapshot = {};
	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}
	if (!bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
	{
		if (const FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
		{
			return Service->CaptureWorkspaceLayout(SessionId, OutSnapshot);
		}
	}
	return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowResult UWpWindowingSubsystem::SaveWorkspaceLayoutPreset(const FString& Name) const
{
	FWpWorkspaceLayoutSnapshot Snapshot;
	const FWpWindowResult Result = CaptureWorkspaceLayout(Snapshot);
	return Result.IsSuccess()
		? WpWorkspaceLayoutPresets::Save(WpWorkspaceLayoutPresets::DefaultPath(), Name, Snapshot)
		: Result;
}

FWpWindowResult UWpWindowingSubsystem::ListWorkspaceLayoutPresets(TArray<FString>& OutNames) const
{
	OutNames.Reset();
	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}
	if (bDeinitializing || !SessionId.IsValid() || IsEngineExitRequested())
	{
		return WpWindowingSubsystemPrivate::Unavailable();
	}
	return WpWorkspaceLayoutPresets::List(WpWorkspaceLayoutPresets::DefaultPath(), OutNames);
}

FWpWindowResult UWpWindowingSubsystem::ReadWorkspaceLayoutPreset(
	const FString& Name, FWpWorkspaceLayoutSnapshot& OutSnapshot) const
{
	OutSnapshot = {};
	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}
	if (bDeinitializing || !SessionId.IsValid() || IsEngineExitRequested())
	{
		return WpWindowingSubsystemPrivate::Unavailable();
	}
	return WpWorkspaceLayoutPresets::Read(WpWorkspaceLayoutPresets::DefaultPath(), Name, OutSnapshot);
}

FWpWindowResult UWpWindowingSubsystem::ApplyWorkspaceLayoutPreset(
	const FString& Name, TArray<FName>& OutMissingKeys)
{
	OutMissingKeys.Reset();
	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}
	if (bApplyingWorkspaceLayout)
	{
		return WpWindowingSubsystemPrivate::MakeResult(EWpWindowResultCode::PresentationTransferInProgress,
			TEXT("A workspace layout is already being applied."));
	}

	FWpWorkspaceLayoutSnapshot Snapshot;
	const FWpWindowResult Loaded = ReadWorkspaceLayoutPreset(Name, Snapshot);
	if (!Loaded.IsSuccess())
	{
		return Loaded;
	}

	const FWpWindowLifetimeService* CurrentService = WpGetWindowLifetimeService();
	if (!CurrentService)
	{
		return WpWindowingSubsystemPrivate::Unavailable();
	}
	const FWpWindowResult Destination = CurrentService->CheckWorkspaceLayoutDestination(SessionId, Snapshot);
	if (!Destination.IsSuccess())
	{
		return Destination;
	}

	TGuardValue<bool> Applying(bApplyingWorkspaceLayout, true);
	const FGuid RequestSession = SessionId;
	TArray<FName> Keys;
	for (const FWpLayoutGroup& Group : Snapshot.Groups)
	{
		for (const FWpLayoutSplitNode& Node : Group.Nodes)
		{
			if (!Node.LayoutKey.IsNone())
			{
				Keys.Add(Node.LayoutKey);
			}
		}
	}
	for (const FWpLayoutFloatingPanel& Panel : Snapshot.FloatingPanels)
	{
		Keys.Add(Panel.LayoutKey);
	}
	for (const FName Key : Keys)
	{
		if (!FindWindowByLayoutKey(Key).IsValid())
		{
			OnLayoutPanelRequested.Broadcast(Key);
			if (bDeinitializing || SessionId != RequestSession || IsEngineExitRequested())
			{
				return WpWindowingSubsystemPrivate::Unavailable();
			}
		}
	}
	for (const FName Key : Keys)
	{
		if (!FindWindowByLayoutKey(Key).IsValid())
		{
			OutMissingKeys.Add(Key);
		}
	}
	if (!OutMissingKeys.IsEmpty())
	{
		return WpWindowingSubsystemPrivate::MakeResult(EWpWindowResultCode::NotFound,
			TEXT("Some layout panels are missing. Open them with their layout keys and retry."));
	}
	if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
	{
		return Service->ApplyWorkspaceLayout(RequestSession, *this, Snapshot);
	}
	return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowResult UWpWindowingSubsystem::OpenWidgetWindowWithWidget(
	TSubclassOf<UUserWidget> WidgetClass, const FWpWindowCreateOptions& Options,
	APlayerController* OwningPlayer, FWpWindowHandle& OutHandle, UUserWidget*& OutWidget)
{
	OutWidget = nullptr;
	const FWpWindowResult Result = OpenWidgetWindow(WidgetClass, Options, OwningPlayer, OutHandle);
	if (Result.IsSuccess())
	{
		OutWidget = GetWidgetFromHandle(OutHandle);
	}
	return Result;
}

FWpWindowResult UWpWindowingSubsystem::SetWindowCollapsed(
	FWpWindowHandle Handle, bool bCollapsed)
{
	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}
	if (!bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
	{
		if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
		{
			return Service->SetWindowCollapsed(SessionId, Handle, bCollapsed);
		}
	}
	return WpWindowingSubsystemPrivate::Unavailable();
}

FWpWindowResult UWpWindowingSubsystem::NestAdjacentDockPanels(
	FWpWindowHandle First, FWpWindowHandle Second)
{
	if (!IsInGameThread())
	{
		return WpWindowingSubsystemPrivate::WrongThread();
	}
	if (!bDeinitializing && SessionId.IsValid() && !IsEngineExitRequested())
	{
		if (FWpWindowLifetimeService* Service = WpGetWindowLifetimeService())
		{
			return Service->NestAdjacentDockPanels(SessionId, First, Second);
		}
	}
	return WpWindowingSubsystemPrivate::Unavailable();
}
