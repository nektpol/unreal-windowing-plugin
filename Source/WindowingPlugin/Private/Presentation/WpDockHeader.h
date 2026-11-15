// Developed by Neko Creative Technologies

#pragma once

#include "Brushes/SlateColorBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformMisc.h"
#include "Misc/Paths.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Docking/WpDockDragOperation.h"
#include "Fonts/CompositeFont.h"
#include "Presentation/WpHeaderAppearanceState.h"

struct FWpDockMenuAction
{
    FText Label;
    FSimpleDelegate Execute;
};

inline FReply WpRunDockAction(FSimpleDelegate Action)
{
    Action.ExecuteIfBound();
    return FReply::Handled();
}

inline TSharedRef<SWidget> WpBuildDockMenu(const TArray<FWpDockMenuAction>& Actions)
{
    const TSharedRef<SVerticalBox> Menu = SNew(SVerticalBox);
    for (const FWpDockMenuAction& Action : Actions)
    {
        Menu->AddSlot().AutoHeight()
        [
            SNew(SButton).Text(Action.Label)
            .OnClicked_Lambda([Execute = Action.Execute]
            {
                FSlateApplication::Get().DismissAllMenus();
                return WpRunDockAction(Execute);
            })
        ];
    }
    return Menu;
}

struct FWpDockFrame
{
    TSharedPtr<SVerticalBox> Root;
    TSharedPtr<SBox> Body;
    TSharedPtr<SButton> Toggle;

    bool IsCollapsed() const
    {
        return Body->GetVisibility() == EVisibility::Collapsed;
    }

    void SetCollapsed(bool bCollapsed) const
    {
        if (bCollapsed && (Body->HasKeyboardFocus() || Body->HasFocusedDescendants()))
        {
            FSlateApplication::Get().SetKeyboardFocus(Toggle, EFocusCause::SetDirectly);
        }
        Body->SetVisibility(bCollapsed ? EVisibility::Collapsed : EVisibility::Visible);
    }
};

inline FSlateFontInfo WpDockSymbolFont(float Size)
{
#if PLATFORM_WINDOWS
    static const TSharedPtr<const FCompositeFont> SymbolFont = []
        () -> TSharedPtr<const FCompositeFont>
    {
        const FString Path = FPaths::Combine(
            FPlatformMisc::GetEnvironmentVariable(TEXT("WINDIR")), TEXT("Fonts/seguisym.ttf"));
        if (!FPaths::FileExists(Path))
        {
            return nullptr;
        }
        return MakeShared<FCompositeFont>(FName(TEXT("WpSymbols")), Path,
            EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
    }();
    if (SymbolFont)
    {
        return FSlateFontInfo(SymbolFont, Size);
    }
#endif
    return FCoreStyle::GetDefaultFontStyle("Regular", Size);
}

inline FWpDockFrame WpBuildDockFrame(
    const TSharedRef<FWpHeaderAppearanceState>& Appearance,
    TAttribute<FText> Title, const TSharedRef<SWidget>& Content,
    FSimpleDelegate Close, FSimpleDelegate Toggle,
    TFunction<TArray<FWpDockMenuAction>()> GetActions,
    TFunction<FReply()> BeginDockDrag = {})
{
    // Each paint covers the native back buffer before blending the glyph edges.
    static const FSlateColorBrush HeaderBackground(FLinearColor::White);
    // The wrapper sets the button size. Reserve its interior for the glyph.
    static const FButtonStyle HeaderButtonStyle = []
    {
        FButtonStyle Style = FAppStyle::Get().GetWidgetStyle<FComboButtonStyle>("ComboButton").ButtonStyle;
        Style.SetNormalPadding(FMargin(0.f)).SetPressedPadding(FMargin(0.f));
        return Style;
    }();

    const auto MakeIcon = [Appearance](TAttribute<FText> Glyph) -> TSharedRef<SWidget>
    {
        return SNew(SScaleBox)
            .Stretch(EStretch::ScaleToFit)
            .StretchDirection(EStretchDirection::DownOnly)
            .HAlign(HAlign_Center)
            .VAlign(VAlign_Center)
            [
                SNew(STextBlock)
                .Text(MoveTemp(Glyph))
                .Font_Lambda([Appearance] { return WpDockSymbolFont(Appearance->Get().IconSize); })
                .ColorAndOpacity_Lambda([Appearance] { return FSlateColor(Appearance->Get().IconColor); })
            ];
    };
    const auto SizeControl = [Appearance](const TSharedRef<SWidget>& Control, bool bFollowingGap)
        -> TSharedRef<SWidget>
    {
        return SNew(SBox)
            .Padding_Lambda([Appearance, bFollowingGap]
            {
                return FMargin(0.f, 0.f, bFollowingGap ? Appearance->Get().ButtonGap : 0.f, 0.f);
            })
            [
                SNew(SBox)
                .WidthOverride_Lambda([Appearance] { return FOptionalSize(Appearance->Get().ButtonSize); })
                .HeightOverride_Lambda([Appearance] { return FOptionalSize(Appearance->Get().ButtonSize); })
                [Control]
            ];
    };

    const auto TitleText = SNew(STextBlock)
        .Text(Title)
        .SimpleTextMode(true)
        .Font_Lambda([Appearance] { return Appearance->GetTitleFont(); })
        .ColorAndOpacity_Lambda([Appearance] { return FSlateColor(Appearance->Get().TitleColor); })
        .ShadowOffset(FVector2D::ZeroVector)
        .ShadowColorAndOpacity(FLinearColor::Transparent);
    TitleText->SetPixelSnapping(EWidgetPixelSnapping::SnapToPixel);
    TSharedRef<SWidget> HeaderTitle = TitleText;
    if (BeginDockDrag)
    {
        HeaderTitle = SNew(SWpDockDragTitle)
            .BeginDrag(MoveTemp(BeginDockDrag))
            [TitleText];
    }

    FWpDockFrame Frame;
    Frame.Body = SNew(SBox)[Content];
    const TWeakPtr<SBox> WeakBody = Frame.Body;
    const auto SettingsControl = SNew(SComboButton)
        .ButtonStyle(&HeaderButtonStyle)
        .HasDownArrow(false)
        .ContentPadding(FMargin(2.f))
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        .ToolTipText(INVTEXT("Settings"))
        .OnGetMenuContent_Lambda([Actions = MoveTemp(GetActions)]
        {
            return WpBuildDockMenu(Actions());
        })
        .ButtonContent()
        [
            MakeIcon(INVTEXT("\u2699"))
        ];

    SAssignNew(Frame.Toggle, SButton)
        .ButtonStyle(&HeaderButtonStyle)
        .ContentPadding(FMargin(2.f))
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        .ToolTipText_Lambda([WeakBody]
        {
            const auto Body = WeakBody.Pin();
            return Body && Body->GetVisibility() == EVisibility::Collapsed
                ? INVTEXT("Expand") : INVTEXT("Collapse");
        })
        .OnClicked_Lambda([Toggle] { return WpRunDockAction(Toggle); })
        [
            MakeIcon(TAttribute<FText>::CreateLambda([WeakBody]
            {
                const auto Body = WeakBody.Pin();
                return Body && Body->GetVisibility() == EVisibility::Collapsed
                    ? INVTEXT("\U0001F5D6") : INVTEXT("\U0001F5D5");
            }))
        ];

    const auto CloseControl = SNew(SButton)
        .ButtonStyle(&HeaderButtonStyle)
        .ContentPadding(FMargin(2.f))
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        .ToolTipText(INVTEXT("Close"))
        .OnClicked_Lambda([Close] { return WpRunDockAction(Close); })
        [
            MakeIcon(INVTEXT("\U0001F5D9"))
        ];

    const auto Header = SNew(SBox)
        .MinDesiredHeight_Lambda([Appearance] { return FOptionalSize(Appearance->Get().MinimumHeight); })
        [
            SNew(SBorder)
            .BorderImage(&HeaderBackground)
            .BorderBackgroundColor_Lambda([Appearance] { return FSlateColor(Appearance->Get().BarColor); })
            .Padding_Lambda([Appearance]
            {
                const auto& Profile = Appearance->Get();
                return FMargin(Profile.HorizontalPadding, Profile.VerticalPadding);
            })
            .VAlign(VAlign_Center)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[HeaderTitle]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SizeControl(SettingsControl, true)]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SizeControl(Frame.Toggle.ToSharedRef(), true)]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SizeControl(CloseControl, false)]
            ]
        ];

    Appearance->RegisterHeader(Header);
    SAssignNew(Frame.Root, SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()[Header]
        + SVerticalBox::Slot().FillHeight(1.f)[Frame.Body.ToSharedRef()];
    return Frame;
}
