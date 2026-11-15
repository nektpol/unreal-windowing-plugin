// Developed by Neko Creative Technologies

#pragma once

#include "Engine/Font.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/CoreStyle.h"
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
        HeaderWidgets.RemoveAllSwap([](const TWeakPtr<SWidget>& Weak) { return !Weak.IsValid(); });
        for (const auto& Weak : HeaderWidgets)
        {
            if (const auto Header = Weak.Pin())
            {
                Header->Invalidate(EInvalidateWidgetReason::Layout);
            }
        }
        Result.Code = EWpWindowResultCode::Success;
        return Result;
    }

private:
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
};