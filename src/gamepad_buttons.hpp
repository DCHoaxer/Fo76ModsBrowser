#pragma once

#include <Windows.h>
#include <Xinput.h>

#include <cstdint>

namespace fallout76::modBrowser {

// The pad buttons that ModBrowser.swf receives through onGamepadButton().
struct PadButtons final {
    bool leftShoulder{};
    bool rightShoulder{};
    bool leftTrigger{};
    bool rightTrigger{};
    // The X face button, which toggles the filters in the window.
    bool x{};
    // The Y face button, which endorses the mod in the details view.
    bool y{};

    friend bool operator==(const PadButtons&, const PadButtons&) = default;
};

// Trigger values run from 0 to 255; a trigger counts as pressed from this value.
inline constexpr std::uint8_t kTriggerThreshold = 128;

// Calls to PadReader::read() between searches of the XInput slots that have no pad.
inline constexpr std::uint32_t kPadSearchCalls = 120;

// The buttons that are down in current and were up in previous.
[[nodiscard]] PadButtons pressedSince(const PadButtons& previous, const PadButtons& current) noexcept;

[[nodiscard]] PadButtons buttonsFromGamepad(const XINPUT_GAMEPAD& pad) noexcept;

using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

// XInputGetState of the XInput DLL the game has loaded (xinput1_4, xinput1_3 or xinput9_1_0), or of
// xinput1_4.dll loaded here; null when none has it. The plugin then adds no XInput import.
[[nodiscard]] XInputGetStateFn findXInputGetState() noexcept;

// Reads the pads in all XInput slots and combines their buttons. Under Steam Input more than one slot
// can report a pad (a virtual one next to the real one), so the first connected slot is not always the
// pad in the user's hands. XInputGetState is slow for an empty slot, so the slots without a pad are
// searched only every kPadSearchCalls calls of read(), and at once when the last pad goes away.
class PadReader final {
public:
    explicit PadReader(XInputGetStateFn getState) noexcept : getState_(getState) {}

    // Returns false when no pad is connected.
    [[nodiscard]] bool read(PadButtons& buttons) noexcept;
    [[nodiscard]] bool isConnected() const noexcept { return connectedSlots_ != 0; }
    // Bit n is set when slot n has a pad.
    [[nodiscard]] std::uint32_t connectedSlots() const noexcept { return connectedSlots_; }

private:
    XInputGetStateFn getState_;
    std::uint32_t connectedSlots_{};
    std::uint32_t searchWait_{};
};

// The ActionScript names of the buttons: "LShoulder", "RShoulder", "LTrigger",
// "RTrigger", "XButton" and "YButton".
inline constexpr char kLeftShoulderName[] = "LShoulder";
inline constexpr char kRightShoulderName[] = "RShoulder";
inline constexpr char kLeftTriggerName[] = "LTrigger";
inline constexpr char kRightTriggerName[] = "RTrigger";
inline constexpr char kXButtonName[] = "XButton";
inline constexpr char kYButtonName[] = "YButton";

}
