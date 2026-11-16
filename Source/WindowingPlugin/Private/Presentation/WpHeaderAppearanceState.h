// Developed by Neko Creative Technologies

#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Font.h"
#include "Fonts/SlateFontInfo.h"
#include "Layout/Children.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SWidget.h"
#include "WpHeaderAppearance.h"
#include "WpWindowTypes.h"

class FWpHeaderAppearanceState final
{
public:
    const FWpHeaderAppearance& Get() const
    {
        return Current;
    }

    FSlateFontInfo GetTitleFont() const
    {
        if (const UFont* Font = ResolvedTitleFont.Get())
        {
            return FSlateFontInfo(Font, Current.TitleSize);
        }
        return FCoreStyle::GetDefaultFontStyle("Regular", Current.TitleSize);
    }

    void RegisterHeader(const TSharedRef<SWidget>& Header)
    {
        HeaderWidgets.RemoveAllSwap([](const TWeakPtr<SWidget>& Weak) { return !Weak.IsValid(); });
        HeaderWidgets.Add(Header);
    }

    const FButtonStyle& GetButtonStyle()
    {
        if (!ButtonStyle.IsSet())
        {
            DefaultButtonStyle = FAppStyle::Get().GetWidgetStyle<FComboButtonStyle>("ComboButton").ButtonStyle;
            DefaultButtonStyle.SetNormalPadding(FMargin(0.f)).SetPressedPadding(FMargin(0.f));
            ButtonStyle.Emplace(DefaultButtonStyle);
            RefreshButtonColors();
        }
        return ButtonStyle.GetValue();
    }

    FWpWindowResult Apply(const FWpHeaderAppearance& Proposed)
    {
        FWpWindowResult Result;
        Result.Code = EWpWindowResultCode::InvalidState;
        if (!IsInRange(Proposed.TitleSize, 8.f, 72.f) ||
            !IsInRange(Proposed.IconSize, 8.f, 48.f) ||
            !IsInRange(Proposed.ButtonSize, 16.f, 96.f) ||
            Proposed.IconSize > Proposed.ButtonSize - 4.f ||
            !IsInRange(Proposed.MinimumHeight, 16.f, 128.f) ||
            !IsInRange(Proposed.HorizontalPadding, 0.f, 32.f) ||
            !IsInRange(Proposed.VerticalPadding, 0.f, 24.f) ||
            !IsInRange(Proposed.ButtonGap, 0.f, 24.f))
        {
            Result.Message = TEXT("Header sizes are out of range. Leave at least four units between icon and button sizes.");
            return Result;
        }
        if (!IsColorValid(Proposed.BarColor) || Proposed.BarColor.A != 1.f ||
            !IsColorValid(Proposed.TitleColor) || !IsColorValid(Proposed.IconColor))
        {
            Result.Message = TEXT("Use color channels between zero and one and an opaque bar background.");
            return Result;
        }

        if (!IsColorValid(Proposed.ButtonNormalColor) ||
            !IsColorValid(Proposed.ButtonHoveredColor) ||
            !IsColorValid(Proposed.ButtonPressedColor))
        {
            Result.Message = TEXT("Use button color channels between zero and one.");
            return Result;
        }

        UFont* LoadedFont = nullptr;
        if (!Proposed.TitleFont.IsNull())
        {
            LoadedFont = Proposed.TitleFont.LoadSynchronous();
            if (!IsValid(LoadedFont) || LoadedFont->FontCacheType != EFontCacheType::Runtime)
            {
                Result.Message = TEXT("The title font must be a loadable Runtime Font asset.");
                return Result;
            }
        }

        ResolvedTitleFont.Reset(LoadedFont);
        Current = Proposed;
        if (ButtonStyle.IsSet())
        {
            RefreshButtonColors();
        }
        HeaderWidgets.RemoveAllSwap([](const TWeakPtr<SWidget>& Weak) { return !Weak.IsValid(); });
        for (const auto& Weak : HeaderWidgets)
        {
            if (const auto Header = Weak.Pin())
            {
                Header->Invalidate(EInvalidateWidgetReason::Layout);
                InvalidateHeaderPaint(*Header);
            }
        }
        Result.Code = EWpWindowResultCode::Success;
        return Result;
    }

private:
    void RefreshButtonColors()
    {
        FButtonStyle& Style = ButtonStyle.GetValue();
        if (!Current.bOverrideButtonColors)
        {
            Style.SetNormal(DefaultButtonStyle.Normal)
                .SetHovered(DefaultButtonStyle.Hovered)
                .SetPressed(DefaultButtonStyle.Pressed);
            return;
        }

        constexpr float CornerRadius = 4.f;
        constexpr float OutlineWidth = 1.f;
        const FLinearColor Outline(0.13f, 0.13f, 0.13f, 1.f);
        Style.SetNormal(FSlateRoundedBoxBrush(Current.ButtonNormalColor, CornerRadius, Outline, OutlineWidth))
            .SetHovered(FSlateRoundedBoxBrush(Current.ButtonHoveredColor, CornerRadius, Outline, OutlineWidth))
            .SetPressed(FSlateRoundedBoxBrush(Current.ButtonPressedColor, CornerRadius, Outline, OutlineWidth));
    }

    static void InvalidateHeaderPaint(SWidget& Widget)
    {
        Widget.Invalidate(EInvalidateWidgetReason::Paint);
        FChildren* Children = Widget.GetChildren();
        for (int32 Index = 0; Index < Children->Num(); ++Index)
        {
            InvalidateHeaderPaint(Children->GetChildAt(Index).Get());
        }
    }

    static bool IsInRange(float Value, float Minimum, float Maximum)
    {
        return FMath::IsFinite(Value) && Value >= Minimum && Value <= Maximum;
    }

    static bool IsColorValid(const FLinearColor& Color)
    {
        return IsInRange(Color.R, 0.f, 1.f) && IsInRange(Color.G, 0.f, 1.f) &&
            IsInRange(Color.B, 0.f, 1.f) && IsInRange(Color.A, 0.f, 1.f);
    }

    FWpHeaderAppearance Current;
    TStrongObjectPtr<UFont> ResolvedTitleFont;
    TArray<TWeakPtr<SWidget>> HeaderWidgets;
    FButtonStyle DefaultButtonStyle;
    TOptional<FButtonStyle> ButtonStyle;
};
