// Developed by Neko Creative Technologies

#if WITH_DEV_AUTOMATION_TESTS

#include "Layout/Children.h"
#include "Lifecycle/WpWindowLifetimeService.h"
#include "Misc/AutomationTest.h"
#include "Presentation/WpDockHeader.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWpHeaderAppearanceTest, "WindowingPlugin.M61.LiveHeaderAppearance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWpHeaderAppearanceTest::RunTest(const FString&)
{
	FWpWindowLifetimeService Service;
	const FGuid Session = FGuid::NewGuid();
	const auto Appearance = Service.GetHeaderAppearanceState(Session);
	const auto OtherAppearance = Service.GetHeaderAppearanceState(FGuid::NewGuid());
	const auto BuildFrame = [](const TSharedRef<FWpHeaderAppearanceState>& State)
	{
		return WpBuildDockFrame(State, INVTEXT("Test"), SNew(SBox), {}, {},
			[] { return TArray<FWpDockMenuAction>{}; });
	};

	const auto Frame = BuildFrame(Appearance);
	const auto OtherFrame = BuildFrame(OtherAppearance);
	const auto Header = Frame.Root->GetChildren()->GetChildAt(0);
	const auto Border = StaticCastSharedRef<SBorder>(Header->GetChildren()->GetChildAt(0));
	const auto Title = StaticCastSharedRef<STextBlock>(
		Border->GetChildren()->GetChildAt(0)->GetChildren()->GetChildAt(0));
	const auto MeasureHeader = [](const FWpDockFrame& InFrame)
	{
		InFrame.Root->SlatePrepass(1.f);
		return InFrame.Root->GetChildren()->GetChildAt(0)->GetDesiredSize().Y;
	};
	TestEqual(TEXT("Default header height"), MeasureHeader(Frame), 26.f);

	FWpHeaderAppearance Profile;
	Profile.MinimumHeight = 64.f;
	Profile.ButtonSize = 40.f;
	Profile.TitleSize = 18.f;
	Profile.TitleColor = FLinearColor::Yellow;
	Profile.BarColor = FLinearColor::Blue;
	TestTrue(TEXT("Apply valid appearance"), Appearance->Apply(Profile).IsSuccess());
	TestEqual(TEXT("Existing frame uses the new header height"), MeasureHeader(Frame), 64.f);
	TestEqual(TEXT("Existing frame uses the new button width"), Frame.Toggle->GetParentWidget()->GetDesiredSize().X, 40.f);
	TestEqual(TEXT("Existing frame uses the new title size"), Title->GetFont().Size, 18.f);
	TestEqual(TEXT("Existing frame uses the new title color"),
		Title->GetColorAndOpacity().GetSpecifiedColor(), Profile.TitleColor);
	TestEqual(TEXT("Existing frame uses the new bar color"),
		Border->GetBorderBackgroundColor().GetSpecifiedColor(), Profile.BarColor);
	TestEqual(TEXT("Another session retains its default height"), MeasureHeader(OtherFrame), 26.f);
	TestEqual(TEXT("New frame inherits the session appearance"), MeasureHeader(BuildFrame(Appearance)), 64.f);

	FWpHeaderAppearance Invalid = Profile;
	Invalid.MinimumHeight = 80.f;
	Invalid.BarColor.A = 0.5f;
	TestFalse(TEXT("Reject translucent background"), Appearance->Apply(Invalid).IsSuccess());
	Invalid = Profile;
	Invalid.ButtonSize = 16.f;
	TestFalse(TEXT("Reject an icon that exceeds the button interior"), Appearance->Apply(Invalid).IsSuccess());
	TestEqual(TEXT("Rejected changes keep the previously applied header height"), MeasureHeader(Frame), 64.f);
	TestEqual(TEXT("Rejected changes keep the previously applied background"),
		Border->GetBorderBackgroundColor().GetSpecifiedColor(), Profile.BarColor);

	TestTrue(TEXT("Apply default appearance"), Appearance->Apply(FWpHeaderAppearance{}).IsSuccess());
	TestEqual(TEXT("Reset updates the same header"), MeasureHeader(Frame), 26.f);
	Service.BeginSessionShutdown(Session);
	TestTrue(TEXT("Session shutdown releases the active profile"),
		Service.GetHeaderAppearanceState(Session) != Appearance);
	Service.Shutdown();
	return true;
}

#endif
