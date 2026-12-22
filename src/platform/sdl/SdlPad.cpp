// openTIT - Keyboard and SDL game controllers as the engine's pads.
//
// Pad port 0 always exists: it is the first controller and the keyboard
// together. Further controllers take the ports after it.
//
// Keyboard: WASD left stick, IJKL right stick, arrow keys d-pad, Space
// cross, E square, Q triangle, C circle, Left Shift R1, Left Ctrl L1, 1 L2,
// 3 R2, F L3, G R3, Return start, Backspace select.
#if defined(OPENTIT_HAS_SDL)

#include "ape/input/PadDevice.h"
#include "platform/Platform.h"
#include "platform/sdl/SdlBackends.h"

#include <array>
#include <mutex>

namespace plat::sdl {

namespace {

using namespace ape::input;

constexpr uint32_t kRumbleMs = 200;   // the engine renews the request every frame
constexpr int kTriggerThreshold = 0x2000;

// A digital button of the pad: the bit in one of the two button words and
// the pressure value that goes with it (null for the ones without).
struct PadButton {
    uint16_t PadRawData::*word;
    uint16_t bit;
    uint16_t PadRawData::*pressure;
};

const PadButton kUp = { &PadRawData::digital1, kPadCtrl_Up, &PadRawData::pressUp };
const PadButton kDown = { &PadRawData::digital1, kPadCtrl_Down, &PadRawData::pressDown };
const PadButton kLeft = { &PadRawData::digital1, kPadCtrl_Left, &PadRawData::pressLeft };
const PadButton kRight = { &PadRawData::digital1, kPadCtrl_Right, &PadRawData::pressRight };
const PadButton kStart = { &PadRawData::digital1, kPadCtrl_Start, nullptr };
const PadButton kSelect = { &PadRawData::digital1, kPadCtrl_Select, nullptr };
const PadButton kL3 = { &PadRawData::digital1, kPadCtrl_L3, nullptr };
const PadButton kR3 = { &PadRawData::digital1, kPadCtrl_R3, nullptr };
const PadButton kTriangle = { &PadRawData::digital2, kPadCtrl_Triangle, &PadRawData::pressTriangle };
const PadButton kCircle = { &PadRawData::digital2, kPadCtrl_Circle, &PadRawData::pressCircle };
const PadButton kCross = { &PadRawData::digital2, kPadCtrl_Cross, &PadRawData::pressCross };
const PadButton kSquare = { &PadRawData::digital2, kPadCtrl_Square, &PadRawData::pressSquare };
const PadButton kL1 = { &PadRawData::digital2, kPadCtrl_L1, &PadRawData::pressL1 };
const PadButton kR1 = { &PadRawData::digital2, kPadCtrl_R1, &PadRawData::pressR1 };
const PadButton kL2 = { &PadRawData::digital2, kPadCtrl_L2, &PadRawData::pressL2 };
const PadButton kR2 = { &PadRawData::digital2, kPadCtrl_R2, &PadRawData::pressR2 };

struct KeyBinding {
    SDL_Scancode key;
    const PadButton* button;
};
const KeyBinding kKeys[] = {
    { SDL_SCANCODE_UP, &kUp },          { SDL_SCANCODE_DOWN, &kDown },
    { SDL_SCANCODE_LEFT, &kLeft },      { SDL_SCANCODE_RIGHT, &kRight },
    { SDL_SCANCODE_RETURN, &kStart },   { SDL_SCANCODE_BACKSPACE, &kSelect },
    { SDL_SCANCODE_F, &kL3 },           { SDL_SCANCODE_G, &kR3 },
    { SDL_SCANCODE_Q, &kTriangle },     { SDL_SCANCODE_C, &kCircle },
    { SDL_SCANCODE_SPACE, &kCross },    { SDL_SCANCODE_E, &kSquare },
    { SDL_SCANCODE_LCTRL, &kL1 },       { SDL_SCANCODE_LSHIFT, &kR1 },
    { SDL_SCANCODE_1, &kL2 },           { SDL_SCANCODE_3, &kR2 },
};

struct ControllerBinding {
    SDL_GameControllerButton button;
    const PadButton* pad;
};
const ControllerBinding kControllerButtons[] = {
    { SDL_CONTROLLER_BUTTON_DPAD_UP, &kUp },
    { SDL_CONTROLLER_BUTTON_DPAD_DOWN, &kDown },
    { SDL_CONTROLLER_BUTTON_DPAD_LEFT, &kLeft },
    { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, &kRight },
    { SDL_CONTROLLER_BUTTON_START, &kStart },
    { SDL_CONTROLLER_BUTTON_BACK, &kSelect },
    { SDL_CONTROLLER_BUTTON_LEFTSTICK, &kL3 },
    { SDL_CONTROLLER_BUTTON_RIGHTSTICK, &kR3 },
    { SDL_CONTROLLER_BUTTON_Y, &kTriangle },
    { SDL_CONTROLLER_BUTTON_B, &kCircle },
    { SDL_CONTROLLER_BUTTON_A, &kCross },
    { SDL_CONTROLLER_BUTTON_X, &kSquare },
    { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, &kL1 },
    { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, &kR1 },
};

void Press(PadRawData& data, const PadButton& button, uint16_t pressure = 0xFF)
{
    data.*button.word = uint16_t(data.*button.word | button.bit);
    if (button.pressure)
        data.*button.pressure = pressure;
}

uint16_t StickFromAxis(int value)   // -32768..32767 to 0..255
{
    return uint16_t((value + 32768) >> 8);
}

class SdlPads final : public PadBackend {
public:
    ~SdlPads() override
    {
        for (SDL_GameController* controller : m_controllers)
            if (controller)
                SDL_GameControllerClose(controller);
    }

    bool GetInfo(PadInfo& info) override
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        info = PadInfo();
        for (int port = 0; port < kMaxPadPorts; ++port) {
            if (port != 0 && !m_controllers[port])
                continue;
            PadPortInfo& p = info.ports[port];
            p.status = kPadStatus_Connected;
            p.setting = m_settings[port] & kPadSetting_PressMode;   // no motion sensors
            p.capability = kPadCap_PS3Conformity | kPadCap_PressMode | kPadCap_HpAnalogStick;
            if (m_controllers[port])
                p.capability |= kPadCap_Actuator;
            ++info.nowConnect;
        }
        return true;
    }

    bool GetData(int port, PadRawData& data) override
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (port < 0 || port >= kMaxPadPorts || (port != 0 && !m_controllers[port]))
            return false;
        data = PadRawData();
        data.length = 24;   // a full sample
        if (m_controllers[port])
            ReadController(m_controllers[port], data);
        if (port == 0)
            ReadKeyboard(data);
        return true;
    }

    void SetPortSetting(int port, uint32_t setting) override
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (port >= 0 && port < kMaxPadPorts)
            m_settings[port] = setting;
    }

    void SetActuator(int port, const PadActuator& actuator) override
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (port < 0 || port >= kMaxPadPorts || !m_controllers[port])
            return;
        // SDL's low frequency motor is the pad's large one.
        SDL_GameControllerRumble(m_controllers[port], uint16_t(actuator.largeMotor * 0x101),
                                 actuator.smallMotor ? 0xFFFF : 0, kRumbleMs);
    }

    void Connect(int deviceIndex)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (SDL_GameController*& slot : m_controllers) {
            if (slot)
                continue;
            slot = SDL_GameControllerOpen(deviceIndex);
            if (slot)
                Log(LogLevel::Info, "Controller connected: %s\n", SDL_GameControllerName(slot));
            return;
        }
    }

    void Disconnect(SDL_JoystickID id)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (SDL_GameController*& slot : m_controllers) {
            if (!slot || SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(slot)) != id)
                continue;
            SDL_GameControllerClose(slot);
            slot = nullptr;
        }
    }

private:
    static void ReadController(SDL_GameController* controller, PadRawData& data)
    {
        for (const ControllerBinding& b : kControllerButtons)
            if (SDL_GameControllerGetButton(controller, b.button))
                Press(data, *b.pad);
        const auto axis = [controller](SDL_GameControllerAxis a) { return int(SDL_GameControllerGetAxis(controller, a)); };
        data.leftStickX = StickFromAxis(axis(SDL_CONTROLLER_AXIS_LEFTX));
        data.leftStickY = StickFromAxis(axis(SDL_CONTROLLER_AXIS_LEFTY));
        data.rightStickX = StickFromAxis(axis(SDL_CONTROLLER_AXIS_RIGHTX));
        data.rightStickY = StickFromAxis(axis(SDL_CONTROLLER_AXIS_RIGHTY));
        const int left = axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT);
        const int right = axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
        if (left > kTriggerThreshold)
            Press(data, kL2, uint16_t(left >> 7));
        if (right > kTriggerThreshold)
            Press(data, kR2, uint16_t(right >> 7));
    }

    static void ReadKeyboard(PadRawData& data)
    {
        const uint8_t* keys = SDL_GetKeyboardState(nullptr);
        for (const KeyBinding& b : kKeys)
            if (keys[b.key])
                Press(data, *b.button);
        // Keys move a stick all the way; both or neither leave the controller's value.
        const auto stick = [keys](uint16_t& value, SDL_Scancode low, SDL_Scancode high) {
            if (keys[low] != keys[high])
                value = keys[low] ? 0 : 0xFF;
        };
        stick(data.leftStickX, SDL_SCANCODE_A, SDL_SCANCODE_D);
        stick(data.leftStickY, SDL_SCANCODE_W, SDL_SCANCODE_S);
        stick(data.rightStickX, SDL_SCANCODE_J, SDL_SCANCODE_L);
        stick(data.rightStickY, SDL_SCANCODE_I, SDL_SCANCODE_K);
    }

    std::mutex m_mutex;
    std::array<SDL_GameController*, kMaxPadPorts> m_controllers{};
    std::array<uint32_t, kMaxPadPorts> m_settings{};
};

SdlPads* g_pads = nullptr;

} // namespace

void InstallPads()
{
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0)
        Log(LogLevel::Warning, "No game controllers: %s\n", SDL_GetError());
    g_pads = new SdlPads();
    SetPadBackend(g_pads);
    // Controllers present now are reported as "added" events as well.
}

void RemovePads()
{
    SetPadBackend(nullptr);
    delete g_pads;
    g_pads = nullptr;
}

void HandlePadEvent(const SDL_Event& event)
{
    if (!g_pads)
        return;
    if (event.type == SDL_CONTROLLERDEVICEADDED)
        g_pads->Connect(event.cdevice.which);
    else if (event.type == SDL_CONTROLLERDEVICEREMOVED)
        g_pads->Disconnect(event.cdevice.which);
}

} // namespace plat::sdl

#endif
