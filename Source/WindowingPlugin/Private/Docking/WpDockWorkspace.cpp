// Developed by Neko Creative Technologies


#include "WpDockWorkspace.h"

#include "Components/VerticalBox.h"
#include "Components/HorizontalBox.h"
#include "Components/PanelWidget.h"
#include "Components/NativeWidgetHost.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/VerticalBoxSlot.h"
#include "WpDockLayoutPanel.h"

UNativeWidgetHost* UWpDockWorkspace::AddDockSlot(EWpDockSide Side)
{
	UPanelWidget* Stack = nullptr;
	switch (Side)
	{
	case EWpDockSide::Left:   Stack = LeftDock.Get(); break;
	case EWpDockSide::Right:  Stack = RightDock.Get(); break;
	case EWpDockSide::Top:    Stack = TopDock.Get(); break;
	case EWpDockSide::Bottom: Stack = BottomDock.Get(); break;
	}
	if (!IsValid(Stack))
	{
		return nullptr;
	}

	UNativeWidgetHost* DockHost = NewObject<UNativeWidgetHost>(this);
	UPanelSlot* HostSlot = Stack->AddChild(DockHost);
	if (auto* RowSlot = Cast<UHorizontalBoxSlot>(HostSlot))
	{
		RowSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	else if (auto* ColumnSlot = Cast<UVerticalBoxSlot>(HostSlot))
	{
		ColumnSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
	return HostSlot ? DockHost : nullptr;
}

bool UWpDockWorkspace::UsesDockLayoutPanel(const UWpDockLayoutPanel& Layout) const
{
	return IsValid(LeftDock.Get()) && LeftDock->GetParent() == &Layout &&
		IsValid(RightDock.Get()) && RightDock->GetParent() == &Layout &&
		IsValid(TopDock.Get()) && TopDock->GetParent() == &Layout &&
		IsValid(BottomDock.Get()) && BottomDock->GetParent() == &Layout;
}

UWpDockLayoutPanel* UWpDockWorkspace::FindDockLayoutPanel()
{
	return const_cast<UWpDockLayoutPanel*>(static_cast<const UWpDockWorkspace*>(this)->FindDockLayoutPanel());
}

const UWpDockLayoutPanel* UWpDockWorkspace::FindDockLayoutPanel() const
{
	const auto* Layout = LeftDock ? Cast<UWpDockLayoutPanel>(LeftDock->GetParent()) : nullptr;
	return Layout && UsesDockLayoutPanel(*Layout) ? Layout : nullptr;
}
