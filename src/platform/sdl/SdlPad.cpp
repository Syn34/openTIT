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
#include "platform/Window.h"
#include "platform/sdl/SdlBackends.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>

namespace plat::sdl {

namespace {

using namespace ape::input;

constexpr uint32_t kRumbleMs = 200;   // the engine renews the request every frame
constexpr int kTriggerThreshold = 0x2000;

// A press shorter than a frame is still seen once by the game, unless
// nobody asked for this long (the game was loading).
constexpr uint32_t kMissedPressMs = 1000;

// A digital button of the pad: the bit in one of the two button words and
// the pressure value that goes with it (null for the ones without).
struct PadButton {
    uint16_t PadRawData::*word;
    uint16_t bit;
    uint16_t PadRawData::*pressure;
};

const PadButton kButtons[] = {
    { &PadRawData::digital1, kPadCtrl_Up, &PadRawData::pressUp },
    { &PadRawData::digital1, kPadCtrl_Down, &PadRawData::pressDown },
    { &PadRawData::digital1, kPadCtrl_Left, &PadRawData::pressLeft },
    { &PadRawData::digital1, kPadCtrl_Right, &PadRawData::pressRight },
    { &PadRawData::digital1, kPadCtrl_Start, nullptr },
    { &PadRawData::digital1, kPadCtrl_Select, nullptr },
    { &PadRawData::digital1, kPadCtrl_L3, nullptr },
    { &PadRawData::digital1, kPadCtrl_R3, nullptr },
    { &PadRawData::digital2, kPadCtrl_Triangle, &PadRawData::pressTriangle },
    { &PadRawData::digital2, kPadCtrl_Circle, &PadRawData::pressCircle },
    { &PadRawData::digital2, kPadCtrl_Cross, &PadRawData::pressCross },
    { &PadRawData::digital2, kPadCtrl_Square, &PadRawData::pressSquare },
    { &PadRawData::digital2, kPadCtrl_L1, &PadRawData::pressL1 },
    { &PadRawData::digital2, kPadCtrl_R1, &PadRawData::pressR1 },
    { &PadRawData::digital2, kPadCtrl_L2, &PadRawData::pressL2 },
    { &PadRawData::digital2, kPadCtrl_R2, &PadRawData::pressR2 },
};
constexpr size_t kButtonCount = sizeof(kButtons) / sizeof(kButtons[0]);
const PadButton& kUp = kButtons[0];
const PadButton& kDown = kButtons[1];
const PadButton& kLeft = kButtons[2];
const PadButton& kRight = kButtons[3];
const PadButton& kStart = kButtons[4];
const PadButton& kSelect = kButtons[5];
const PadButton& kL3 = kButtons[6];
const PadButton& kR3 = kButtons[7];
const PadButton& kTriangle = kButtons[8];
const PadButton& kCircle = kButtons[9];
const PadButton& kCross = kButtons[10];
const PadButton& kSquare = kButtons[11];
const PadButton& kL1 = kButtons[12];
const PadButton& kR1 = kButtons[13];
const PadButton& kL2 = kButtons[14];
const PadButton& kR2 = kButtons[15];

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

// The pad's motion sensors: 10 bits around 512, this many steps per g and per 90 degrees a second.
constexpr float kSensorPerG = 113.0f;
constexpr float kSensorPerQuarterTurn = 123.0f;

std::atomic<bool> g_useMotion{true};

bool HasMotion(SDL_GameController* controller)
{
    return controller && SDL_GameControllerHasSensor(controller, SDL_SENSOR_ACCEL);
}

uint16_t SensorFromSteps(float steps) { return uint16_t(std::clamp(int(std::lround(512.0f + steps)), 0, 1023)); }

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
            p.setting = m_settings[port] & kPadSetting_PressMode;
            p.capability = kPadCap_PS3Conformity | kPadCap_PressMode | kPadCap_HpAnalogStick;
            if (m_controllers[port])
                p.capability |= kPadCap_Actuator;
            if (HasMotion(m_controllers[port])) {
                if (g_useMotion)
                    p.setting |= m_settings[port] & kPadSetting_SensorMode;
                p.capability |= kPadCap_SensorMode;
            }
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
        AddMissedPresses(port, data);
        return true;
    }

    // A key or button went down (from the window's events).
    void NotePress(int port, const PadButton& button)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_pressed[port][size_t(&button - kButtons)] = SDL_GetTicks() | 1u;
    }

    void NoteControllerPress(SDL_JoystickID id, uint8_t sdlButton)
    {
        int port = -1;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            for (int i = 0; i < kMaxPadPorts; ++i)
                if (m_controllers[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(m_controllers[i])) == id)
                    port = i;
        }
        if (port < 0)
            return;
        for (const ControllerBinding& b : kControllerButtons)
            if (b.button == sdlButton)
                NotePress(port, *b.pad);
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
            if (slot) {
                bool motion = HasMotion(slot) && SDL_GameControllerSetSensorEnabled(slot, SDL_SENSOR_ACCEL, SDL_TRUE) == 0;
                if (SDL_GameControllerHasSensor(slot, SDL_SENSOR_GYRO))
                    SDL_GameControllerSetSensorEnabled(slot, SDL_SENSOR_GYRO, SDL_TRUE);
                Log(LogLevel::Info, "Controller connected: %s (%s)\n", SDL_GameControllerName(slot),
                    motion ? "with motion sensors" : "no motion sensors: the left stick tilts");
            }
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
    void AddMissedPresses(int port, PadRawData& data)
    {
        const uint32_t now = SDL_GetTicks();
        for (size_t i = 0; i < kButtonCount; ++i) {
            uint32_t& pressed = m_pressed[port][i];
            if (pressed && now - pressed < kMissedPressMs && !(data.*kButtons[i].word & kButtons[i].bit))
                Press(data, kButtons[i]);
            pressed = 0;
        }
    }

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
        ReadMotion(controller, data);
    }

    // NOTE: the signs are not checked with a real pad. Held level, SDL reads +1 g on y (it measures the push
    // of the hands) and the PS3 pad -1 g (399); x and z are taken as turned round in the same way. That makes
    // x grow when the pad's right side goes down and z when its near side goes down, the way the games use
    // them (the fishing game puts them in the place of the left stick's x and y). If tilting works the wrong
    // way round, turn the sign of that axis here. No game of Sly 4 reads the turn rate (sensorG).
    static void ReadMotion(SDL_GameController* controller, PadRawData& data)
    {
        float accel[3] = {};
        if (SDL_GameControllerIsSensorEnabled(controller, SDL_SENSOR_ACCEL)
            && SDL_GameControllerGetSensorData(controller, SDL_SENSOR_ACCEL, accel, 3) == 0) {
            constexpr float kSteps = -kSensorPerG / SDL_STANDARD_GRAVITY;
            data.sensorX = SensorFromSteps(accel[0] * kSteps);
            data.sensorY = SensorFromSteps(accel[1] * kSteps);
            data.sensorZ = SensorFromSteps(accel[2] * kSteps);
        }
        float gyro[3] = {};
        if (SDL_GameControllerIsSensorEnabled(controller, SDL_SENSOR_GYRO)
            && SDL_GameControllerGetSensorData(controller, SDL_SENSOR_GYRO, gyro, 3) == 0)
            data.sensorG = SensorFromSteps(gyro[1] * -kSensorPerQuarterTurn / 1.5707964f);
    }

    static void ReadKeyboard(PadRawData& data)
    {
        const uint8_t* keys = SDL_GetKeyboardState(nullptr);
        const bool typing = AcceptsTyping();
        for (const KeyBinding& b : kKeys) {
            // While a number is typed these keys are part of it.
            const bool typed = b.key == SDL_SCANCODE_1 || b.key == SDL_SCANCODE_3 ||
                               b.key == SDL_SCANCODE_RETURN || b.key == SDL_SCANCODE_BACKSPACE;
            if (keys[b.key] && !(typing && typed))
                Press(data, *b.button);
        }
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
    uint32_t m_pressed[kMaxPadPorts][kButtonCount]{};   // when, 0 = seen or not pressed
};

SdlPads* g_pads = nullptr;

} // namespace

void InstallPads()
{
    // Over Bluetooth a PS4 or PS5 pad only shakes and reports its motion in its full mode. (It stays in it until
    // it is switched off; the environment variable of the same name keeps it out.)
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE, "1", SDL_HINT_DEFAULT);
    SDL_SetHintWithPriority(SDL_HINT_JOYSTICK_HIDAPI_PS5_RUMBLE, "1", SDL_HINT_DEFAULT);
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
    else if (event.type == SDL_CONTROLLERBUTTONDOWN)
        g_pads->NoteControllerPress(event.cbutton.which, event.cbutton.button);
    else if (event.type == SDL_KEYDOWN && !event.key.repeat)
        for (const KeyBinding& b : kKeys)
            if (b.key == event.key.keysym.scancode)
                g_pads->NotePress(0, *b.button);
}

} // namespace plat::sdl

void plat::UseMotionSensors(bool use)
{
    sdl::g_useMotion = use;
}


#endif
