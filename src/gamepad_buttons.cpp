#include "gamepad_buttons.hpp"

#include <algorithm>
#include <initializer_list>

namespace fallout76::modBrowser {

PadButtons pressedSince(const PadButtons& previous, const PadButtons& current) noexcept
{
    return {
        .leftShoulder = current.leftShoulder && !previous.leftShoulder,
        .rightShoulder = current.rightShoulder && !previous.rightShoulder,
        .leftTrigger = current.leftTrigger && !previous.leftTrigger,
        .rightTrigger = current.rightTrigger && !previous.rightTrigger,
        .x = current.x && !previous.x,
        .y = current.y && !previous.y,
    };
}

PadButtons buttonsFromGamepad(const XINPUT_GAMEPAD& pad) noexcept
{
    return {
        .leftShoulder = (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0,
        .rightShoulder = (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0,
        .leftTrigger = pad.bLeftTrigger >= kTriggerThreshold,
        .rightTrigger = pad.bRightTrigger >= kTriggerThreshold,
        .x = (pad.wButtons & XINPUT_GAMEPAD_X) != 0,
        .y = (pad.wButtons & XINPUT_GAMEPAD_Y) != 0,
    };
}

XInputGetStateFn findXInputGetState() noexcept
{
    for (const wchar_t* name : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"}) {
        if (const HMODULE module = GetModuleHandleW(name); module != nullptr)
            return reinterpret_cast<XInputGetStateFn>(GetProcAddress(module, "XInputGetState"));
    }
    const HMODULE module = LoadLibraryW(L"xinput1_4.dll");
    if (module == nullptr)
        return nullptr;
    return reinterpret_cast<XInputGetStateFn>(GetProcAddress(module, "XInputGetState"));
}

bool PadReader::read(PadButtons& buttons) noexcept
{
    if (getState_ == nullptr)
        return false;
    WORD pressed = 0;
    BYTE leftTrigger = 0;
    BYTE rightTrigger = 0;
    const auto readSlot = [&](DWORD index) {
        XINPUT_STATE state{};
        if (getState_(index, &state) != ERROR_SUCCESS)
            return false;
        pressed |= state.Gamepad.wButtons;
        leftTrigger = std::max(leftTrigger, state.Gamepad.bLeftTrigger);
        rightTrigger = std::max(rightTrigger, state.Gamepad.bRightTrigger);
        return true;
    };

    for (DWORD index = 0; index < XUSER_MAX_COUNT; ++index) {
        const std::uint32_t bit = 1u << index;
        if ((connectedSlots_ & bit) != 0 && !readSlot(index)) {
            connectedSlots_ &= ~bit;
            if (connectedSlots_ == 0)
                searchWait_ = 0;
        }
    }
    if (searchWait_ > 0) {
        --searchWait_;
    } else {
        searchWait_ = kPadSearchCalls;
        for (DWORD index = 0; index < XUSER_MAX_COUNT; ++index) {
            const std::uint32_t bit = 1u << index;
            if ((connectedSlots_ & bit) == 0 && readSlot(index))
                connectedSlots_ |= bit;
        }
    }
    if (connectedSlots_ == 0)
        return false;
    XINPUT_GAMEPAD combined{};
    combined.wButtons = pressed;
    combined.bLeftTrigger = leftTrigger;
    combined.bRightTrigger = rightTrigger;
    buttons = buttonsFromGamepad(combined);
    return true;
}

}
