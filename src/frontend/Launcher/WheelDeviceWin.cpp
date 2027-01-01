// WheelDeviceWin: DirectInput 8, all on the thread that made it (M7, SR-03).
#include "WheelDeviceWin.h"

#include "WinUtil.h"

#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdio>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace srxr::frontend::wheelinput {

namespace {

// The one value that is read: DirectInput scales the axis to this range.
struct AxisData {
    LONG value;
};
constexpr LONG kAxisEnd = 100000;

const GUID& axisGuid(config::WheelAxisName axis)
{
    switch (axis) {
    case config::WheelAxisName::X: return GUID_XAxis;
    case config::WheelAxisName::Y: return GUID_YAxis;
    case config::WheelAxisName::Z: return GUID_ZAxis;
    case config::WheelAxisName::Rx: return GUID_RxAxis;
    case config::WheelAxisName::Ry: return GUID_RyAxis;
    case config::WheelAxisName::Rz: return GUID_RzAxis;
    }
    return GUID_XAxis;
}

std::string failed(const char* what, HRESULT hr)
{
    char text[120];
    std::snprintf(text, sizeof(text), "%s failed (0x%08lX)", what, static_cast<unsigned long>(hr));
    return text;
}

class DirectInputWheel final : public WheelDevice {
public:
    DirectInputWheel(HWND hwnd, Microsoft::WRL::ComPtr<IDirectInput8W> input) : hwnd_(hwnd), input_(std::move(input))
    {
        // A plain Sleep lasts up to 16 ms.
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }
    ~DirectInputWheel() override
    {
        close();
        if (timer_ != nullptr) {
            CloseHandle(timer_);
        }
    }

    std::vector<FoundDevice> list(std::string& error) override
    {
        ids_.clear();
        names_.clear();
        const HRESULT hr = input_->EnumDevices(DI8DEVCLASS_GAMECTRL, &DirectInputWheel::found, this, DIEDFL_ATTACHEDONLY);
        if (FAILED(hr)) {
            error = failed("listing the game controllers", hr);
        }
        return names_;
    }

    bool open(std::size_t index, config::WheelAxisName axis, detection::WheelAxis& range, std::string& error) override
    {
        close();
        if (index >= ids_.size()) {
            error = "no such device";
            return false;
        }
        HRESULT hr = input_->CreateDevice(ids_[index], device_.GetAddressOf(), nullptr);
        if (FAILED(hr)) {
            error = failed("opening it", hr);
            return false;
        }
        DIOBJECTDATAFORMAT object{&axisGuid(axis), offsetof(AxisData, value), DIDFT_AXIS | DIDFT_ANYINSTANCE, 0};
        const DIDATAFORMAT format{sizeof(DIDATAFORMAT), sizeof(DIOBJECTDATAFORMAT), DIDF_ABSAXIS, sizeof(AxisData), 1, &object};
        hr = device_->SetDataFormat(&format);
        if (FAILED(hr)) {
            error = std::string("it has no axis ") + config::toString(axis) + " (" + failed("SetDataFormat", hr) + ")";
            close();
            return false;
        }
        hr = device_->SetCooperativeLevel(hwnd_, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE);
        if (FAILED(hr)) {
            error = failed("sharing it with the game", hr);
            close();
            return false;
        }
        DIPROPRANGE ends{};
        ends.diph = {sizeof(DIPROPRANGE), sizeof(DIPROPHEADER), offsetof(AxisData, value), DIPH_BYOFFSET};
        ends.lMin = -kAxisEnd;
        ends.lMax = kAxisEnd;
        hr = device_->SetProperty(DIPROP_RANGE, &ends.diph);
        if (FAILED(hr)) {
            error = failed("setting the axis range", hr);
            close();
            return false;
        }
        DIPROPDWORD none{};
        none.diph = {sizeof(DIPROPDWORD), sizeof(DIPROPHEADER), offsetof(AxisData, value), DIPH_BYOFFSET};
        none.dwData = 0;
        device_->SetProperty(DIPROP_DEADZONE, &none.diph);  // none is the default; a wheel that refuses has none
        range = {-kAxisEnd, 0, kAxisEnd};
        return true;
    }

    bool read(long& raw, std::string& error) override
    {
        if (!device_) {
            error = "not open";
            return false;
        }
        AxisData data{};
        HRESULT hr = device_->Poll();
        if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED) {
            hr = device_->Acquire();
            if (SUCCEEDED(hr)) {
                device_->Poll();  // the state below says whether it worked
            }
        }
        hr = device_->GetDeviceState(sizeof(data), &data);
        if (FAILED(hr)) {
            error = failed("reading it", hr);
            return false;
        }
        raw = data.value;
        return true;
    }

    void close() override
    {
        if (device_) {
            device_->Unacquire();
            device_.Reset();
        }
    }

    void wait(int ms) override
    {
        LARGE_INTEGER due{};
        due.QuadPart = -10000LL * ms;
        if (timer_ == nullptr || !SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) {
            Sleep(static_cast<DWORD>(ms));
            return;
        }
        WaitForSingleObject(timer_, INFINITE);
    }

private:
    static BOOL CALLBACK found(const DIDEVICEINSTANCEW* instance, void* self)
    {
        auto* wheel = static_cast<DirectInputWheel*>(self);
        wheel->ids_.push_back(instance->guidInstance);
        wheel->names_.push_back({win::narrow(instance->tszInstanceName), GET_DIDEVICE_TYPE(instance->dwDevType) == DI8DEVTYPE_DRIVING});
        return DIENUM_CONTINUE;
    }

    HWND hwnd_;
    Microsoft::WRL::ComPtr<IDirectInput8W> input_;
    Microsoft::WRL::ComPtr<IDirectInputDevice8W> device_;
    std::vector<GUID> ids_;
    std::vector<FoundDevice> names_;
    HANDLE timer_ = nullptr;
};

}  // namespace

std::unique_ptr<WheelDevice> makeDirectInputWheel(void* hwnd, std::string& error)
{
    Microsoft::WRL::ComPtr<IDirectInput8W> input;
    const HRESULT hr = DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
                                          reinterpret_cast<void**>(input.GetAddressOf()), nullptr);
    if (FAILED(hr)) {
        error = failed("starting DirectInput", hr);
        return nullptr;
    }
    return std::make_unique<DirectInputWheel>(static_cast<HWND>(hwnd), std::move(input));
}

}  // namespace srxr::frontend::wheelinput
