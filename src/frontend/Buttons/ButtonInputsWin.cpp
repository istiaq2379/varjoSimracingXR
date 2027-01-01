// ButtonInputsWin: DirectInput 8 and GetAsyncKeyState, all on the thread that made it (M8c).
#include "ButtonInputsWin.h"

#include "WinUtil.h"

#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <wrl/client.h>

#include <cstdio>

namespace srxr::frontend::buttons {

namespace {

// DIJOYSTATE2 is what c_dfDIJoystick2 fills.
static_assert(sizeof(DIJOYSTATE2::rgbButtons) == kMaxButtons, "one byte per button");

std::string failed(const char* what, HRESULT hr)
{
    char text[120];
    std::snprintf(text, sizeof(text), "%s failed (0x%08lX)", what, static_cast<unsigned long>(hr));
    return text;
}

class DirectInputController final : public Controller {
public:
    explicit DirectInputController(Microsoft::WRL::ComPtr<IDirectInputDevice8W> device) : device_(std::move(device)) {}
    ~DirectInputController() override { device_->Unacquire(); }

    bool read(ButtonStates& states, std::string& error) override
    {
        HRESULT hr = device_->Poll();
        if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED) {
            hr = device_->Acquire();
            if (SUCCEEDED(hr)) {
                device_->Poll();  // the state below says whether it worked
            }
        }
        DIJOYSTATE2 state{};
        hr = device_->GetDeviceState(sizeof(state), &state);
        if (FAILED(hr)) {
            error = failed("reading it", hr);
            return false;
        }
        for (std::size_t i = 0; i < kMaxButtons; ++i) {
            states[i] = (state.rgbButtons[i] & 0x80) != 0;
        }
        return true;
    }

private:
    Microsoft::WRL::ComPtr<IDirectInputDevice8W> device_;
};

class WindowsButtonInputs final : public ButtonInputs {
public:
    WindowsButtonInputs(HWND hwnd, Microsoft::WRL::ComPtr<IDirectInput8W> input) : hwnd_(hwnd), input_(std::move(input)) {}

    std::vector<std::string> list(std::string& error) override
    {
        ids_.clear();
        names_.clear();
        const HRESULT hr = input_->EnumDevices(DI8DEVCLASS_GAMECTRL, &WindowsButtonInputs::found, this, DIEDFL_ATTACHEDONLY);
        if (FAILED(hr)) {
            error = failed("listing the game controllers", hr);
        }
        return names_;
    }

    std::unique_ptr<Controller> open(std::size_t index, std::string& error) override
    {
        if (index >= ids_.size()) {
            error = "no such device";
            return nullptr;
        }
        Microsoft::WRL::ComPtr<IDirectInputDevice8W> device;
        HRESULT hr = input_->CreateDevice(ids_[index], device.GetAddressOf(), nullptr);
        if (FAILED(hr)) {
            error = failed("opening it", hr);
            return nullptr;
        }
        hr = device->SetDataFormat(&c_dfDIJoystick2);
        if (FAILED(hr)) {
            error = failed("reading its buttons", hr);
            return nullptr;
        }
        hr = device->SetCooperativeLevel(hwnd_, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE);
        if (FAILED(hr)) {
            error = failed("sharing it with the game", hr);
            return nullptr;
        }
        return std::make_unique<DirectInputController>(std::move(device));
    }

    bool keyDown(std::uint32_t virtualKey) override { return win::isKeyDown(virtualKey); }

    std::string frontProcess() override
    {
        // The name is looked up when another window comes to the front, not at every look.
        const HWND front = GetForegroundWindow();
        if (front != front_ || name_.empty()) {
            DWORD pid = 0;
            if (front != nullptr) {
                GetWindowThreadProcessId(front, &pid);
            }
            front_ = front;
            name_ = pid != 0 ? win::processExeName(pid) : std::string();
        }
        return name_;
    }

    void wait(int ms) override { Sleep(static_cast<DWORD>(ms)); }

private:
    static BOOL CALLBACK found(const DIDEVICEINSTANCEW* instance, void* self)
    {
        auto* inputs = static_cast<WindowsButtonInputs*>(self);
        inputs->ids_.push_back(instance->guidInstance);
        inputs->names_.push_back(win::narrow(instance->tszInstanceName));
        return DIENUM_CONTINUE;
    }

    HWND hwnd_;
    Microsoft::WRL::ComPtr<IDirectInput8W> input_;
    std::vector<GUID> ids_;
    std::vector<std::string> names_;
    HWND front_ = nullptr;
    std::string name_;
};

}  // namespace

std::unique_ptr<ButtonInputs> makeWindowsButtonInputs(void* hwnd, std::string& error)
{
    Microsoft::WRL::ComPtr<IDirectInput8W> input;
    const HRESULT hr = DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
                                          reinterpret_cast<void**>(input.GetAddressOf()), nullptr);
    if (FAILED(hr)) {
        error = failed("starting DirectInput", hr);
        return nullptr;
    }
    return std::make_unique<WindowsButtonInputs>(static_cast<HWND>(hwnd), std::move(input));
}

}  // namespace srxr::frontend::buttons
