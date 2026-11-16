// Developed by Neko Creative Technologies

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Presentation/WpDockHeader.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWpHeaderButtonColorsTest, "WindowingPlugin.M62.HeaderButtonColors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWpHeaderButtonColorsTest::RunTest(const FString&)
{
	const auto Appearance = MakeShared<FWpHeaderAppearanceState>();
	const auto Frame = WpBuildDockFrame(Appearance, INVTEXT("Test"), SNew(SBox), {}, {},
		[] { return TArray<FWpDockMenuAction>{}; });
	const FButtonStyle& Style = Appearance->GetButtonStyle();
	const FSlateBrush* const NormalBrush = Frame.Toggle->GetBorderImage();
	const FSlateColor DefaultTint = Style.Normal.TintColor;
	TestTrue(TEXT("Existing control uses the session style"), NormalBrush == &Style.Normal);

	FWpHeaderAppearance Profile;
	Profile.bOverrideButtonColors = true;
	Profile.ButtonNormalColor = FLinearColor::Blue;
	Profile.ButtonHoveredColor = FLinearColor::Green;
	Profile.ButtonPressedColor = FLinearColor::Red;
	TestTrue(TEXT("Apply three distinct button colors"), Appearance->Apply(Profile).IsSuccess());
	TestTrue(TEXT("The existing control retains its normal brush address"),
		Frame.Toggle->GetBorderImage() == NormalBrush);
	TestEqual(TEXT("Normal fill"), Style.Normal.TintColor.GetSpecifiedColor(), Profile.ButtonNormalColor);
	TestEqual(TEXT("Hover fill"), Style.Hovered.TintColor.GetSpecifiedColor(), Profile.ButtonHoveredColor);
	TestEqual(TEXT("Pressed fill"), Style.Pressed.TintColor.GetSpecifiedColor(), Profile.ButtonPressedColor);

	const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(26, 26), FSlateLayoutTransform());
	const FVector2D Cursor(12, 12);
	const FPointerEvent Click(0, Cursor, Cursor, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton,
		0.f, FModifierKeysState());
	const FPointerEvent Release(0, Cursor, Cursor, {}, EKeys::LeftMouseButton, 0.f, FModifierKeysState());

	Frame.Toggle->OnMouseEnter(Geometry, Click);
	TestTrue(TEXT("Hover selects the hover brush"), Frame.Toggle->GetBorderImage() == &Style.Hovered);
	Frame.Toggle->OnMouseButtonDown(Geometry, Click);
	TestTrue(TEXT("Mouse down selects the pressed brush"), Frame.Toggle->GetBorderImage() == &Style.Pressed);
	Frame.Toggle->OnMouseButtonUp(Geometry, Release);
	TestTrue(TEXT("Release over the control restores the hover brush"), Frame.Toggle->GetBorderImage() == &Style.Hovered);
	Frame.Toggle->OnMouseLeave(Release);
	TestTrue(TEXT("Leaving the control restores the normal brush"), Frame.Toggle->GetBorderImage() == NormalBrush);

	FWpHeaderAppearance Invalid = Profile;
	Invalid.ButtonNormalColor = FLinearColor::White;
	Invalid.ButtonPressedColor.R = 2.f;
	TestFalse(TEXT("Reject invalid color"), Appearance->Apply(Invalid).IsSuccess());
	TestEqual(TEXT("Invalid profile leaves old fill intact"),
		Style.Normal.TintColor.GetSpecifiedColor(), Profile.ButtonNormalColor);

	TestTrue(TEXT("Reset appearance"), Appearance->Apply(FWpHeaderAppearance{}).IsSuccess());
	TestTrue(TEXT("Reset restores the original tint"), Style.Normal.TintColor == DefaultTint);
	TestTrue(TEXT("Reset keeps the original brush address"), Frame.Toggle->GetBorderImage() == NormalBrush);

	const auto FutureAppearance = MakeShared<FWpHeaderAppearanceState>();
	TestTrue(TEXT("Set button colors before the first frame"), FutureAppearance->Apply(Profile).IsSuccess());
	TestEqual(TEXT("First frame inherits the configured button colors"),
		FutureAppearance->GetButtonStyle().Normal.TintColor.GetSpecifiedColor(), Profile.ButtonNormalColor);
	return true;
}

#endif
