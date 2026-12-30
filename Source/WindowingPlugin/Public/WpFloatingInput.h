// Developed by Neko Creative Technologies

#pragma once

#include "Delegates/Delegate.h"
#include "Engine/EngineBaseTypes.h"

struct FKeyEvent;
class SWidget;
class UGameInstance;

DECLARE_DELEGATE_RetVal_FourParams(bool, FWpFloatingKeyHandler,
    UGameInstance&, const SWidget&, const FKeyEvent&, EInputEvent);

namespace WpFloatingInput
{
    WINDOWINGPLUGIN_API FWpFloatingKeyHandler& OnUnhandledKey();
}
