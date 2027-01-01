// WheelReader: reads the steering wheel and shares its angle with the layer (M7; SR-03,
// SR-14, IF-03, IF-14; UT-42). Owner: frontend-dev.
//
// Portable C++17. The device is behind WheelDevice: DirectInput in WheelDeviceWin.h, a fake
// in the tests. The launcher only listens, so the game keeps the wheel and its force feedback.
//
//  - WheelReader does one step at a time: find the wheel, read it, publish the angle. A
//    wheel that isn't there or stops answering is looked for again every kRetryNs, and the
//    layer keeps the last angle meanwhile.
//  - WheelThread runs those steps every poll_ms on a thread of its own, so a slow or
//    dragged window never holds the masks up.
//  - WheelSettingsStore holds input.json and the steering range of calibration.json.
#pragma once

#include "FileAccess.h"
#include "InputConfig.h"
#include "RimCalibration.h"
#include "WheelAxis.h"
#include "WheelShare.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace srxr::frontend::wheelinput {

struct FoundDevice {
    std::string name;  // as Windows shows it, UTF-8
    bool steeringWheel = false;  // what the device says it is
};

// The device input.json asks for: the one of that name, else the first steering wheel.
// Nothing found: -1, and error says what is there instead.
int chooseDevice(const std::vector<FoundDevice>& found, const std::optional<std::string>& wanted, std::string& error);

// One thread at a time. Must not throw.
class WheelDevice {
public:
    virtual ~WheelDevice() = default;
    virtual std::vector<FoundDevice> list(std::string& error) = 0;  // the attached game controllers
    // Opens the one at this index of the last list, for reading one axis.
    virtual bool open(std::size_t index, config::WheelAxisName axis, detection::WheelAxis& range, std::string& error) = 0;
    // True for a source that knows the angle itself: read then gives millionths of a radian,
    // positive to the right, and input.json's device and axis and the steering range don't count.
    virtual bool givesAngle() const { return false; }
    virtual bool read(long& raw, std::string& error) = 0;
    virtual void close() = 0;
    virtual void wait(int ms) = 0;  // sleeps about that long
};

struct WheelSettings {
    config::InputConfig input;
    double rangeDeg = 0.0;  // lock to lock
};
bool operator==(const WheelSettings& a, const WheelSettings& b);

struct WheelStatus {
    std::vector<FoundDevice> found;  // at the last look
    std::string device;              // being read; empty: none
    double angleDeg = 0.0;           // the last one, positive to the right
    std::string error;               // why no wheel is read
    std::string shareError;          // the wheel is read, but games can't get the angle
};

class WheelReader {
public:
    static constexpr std::int64_t kRetryNs = 2000000000;  // fixed mechanics: a look lists every controller

    WheelReader(WheelDevice& device, wheel::WheelShareWriter& writer) : device_(device), writer_(writer) {}
    ~WheelReader() { device_.close(); }
    WheelReader(const WheelReader&) = delete;
    WheelReader& operator=(const WheelReader&) = delete;

    // Another device or axis is opened at the next step.
    void use(const WheelSettings& settings);
    void step(std::int64_t steadyNs);
    const WheelStatus& status() const { return status_; }

private:
    void open();

    WheelDevice& device_;
    wheel::WheelShareWriter& writer_;
    WheelSettings settings_;
    detection::WheelAxis range_;
    bool open_ = false;
    std::optional<std::int64_t> lastTryNs_;
    WheelStatus status_;
};

class WheelThread {
public:
    struct Parts {
        std::unique_ptr<WheelDevice> device;
        std::unique_ptr<wheel::WheelShareOs> share;
        // What the game says about the car, asked every kCarPeriodNs; may be empty (M12, SR-05).
        std::function<std::optional<wheel::CarState>()> car;
    };
    static constexpr std::int64_t kCarPeriodNs = 200000000;  // fixed mechanics: the masks take longer to widen
    // make is called on the thread; without a device the thread ends and status says why.
    WheelThread(const WheelSettings& settings, std::function<Parts(std::string& error)> make);
    ~WheelThread();
    WheelThread(const WheelThread&) = delete;
    WheelThread& operator=(const WheelThread&) = delete;

    void use(const WheelSettings& settings);
    WheelStatus status() const;

private:
    void run(const std::function<Parts(std::string& error)>& make);

    mutable std::mutex mutex_;  // the two below
    WheelSettings settings_;
    WheelStatus status_;
    std::atomic<bool> stop_{false};
    std::thread thread_;  // last
};

// input.json and calibration.json as the launcher uses them. UI thread only.
class WheelSettingsStore {
public:
    WheelSettingsStore(const std::filesystem::path& folder, ReplaceFileFn replace, config::FileReader reader = config::readFileFromDisk);

    void refresh();  // reads both files again
    const config::InputConfig& input() const { return input_; }
    const config::CalibrationConfig& calibration() const { return calibration_; }
    // For the rig's fitted wheel; no wheel: the default.
    double rangeDeg(const std::string& rig, const std::string& wheel) const { return calibration_.rotationRangeDeg(rig, wheel); }
    const std::string& error() const { return error_; }  // of the last refresh; what was good before stays in use

    // Each reads the files again first, so a change made outside the launcher isn't lost, and
    // refuses to replace a file that can't be read or breaks its schema. False with the cause.
    bool saveInput(const config::InputConfig& input, std::string& error);
    // calibration.json after edit, which returns whether it changed anything.
    bool editCalibration(const std::function<bool(config::CalibrationConfig&)>& edit, std::string& error);
    // Into the wheel's own entry, or the file's default for a wheel that was never calibrated.
    bool saveRange(const std::string& rig, const std::string& wheel, double degrees, std::string& error);

private:
    std::string readInput();        // why input.json can't be used; empty: it can, or there is none
    std::string readCalibration();  // the same for calibration.json
    bool write(const char* name, const std::string& text, std::string& error);

    config::FileRead::Status lastRead_ = config::FileRead::Status::Missing;  // of the loader's reader
    config::ConfigLoader loader_;
    ReplaceFileFn replace_;
    config::InputConfig input_;
    config::CalibrationConfig calibration_;
    std::string error_;
};

}  // namespace srxr::frontend::wheelinput
