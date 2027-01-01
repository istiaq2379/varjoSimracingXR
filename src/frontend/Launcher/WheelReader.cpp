// WheelReader: the steering wheel's angle for the layer (M7; SR-03, UT-42).
#include "WheelReader.h"

#include "RigKinematics.h"

#include <chrono>
#include <exception>
#include <utility>

namespace srxr::frontend::wheelinput {

namespace {

std::int64_t steadyNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

}  // namespace

int chooseDevice(const std::vector<FoundDevice>& found, const std::optional<std::string>& wanted, std::string& error)
{
    for (std::size_t i = 0; i < found.size(); ++i) {
        if (wanted ? found[i].name == *wanted : found[i].steeringWheel) {
            return static_cast<int>(i);
        }
    }
    error = wanted ? "\"" + *wanted + "\" isn't connected" : std::string("no steering wheel found");
    for (std::size_t i = 0; i < found.size(); ++i) {
        error += (i == 0 ? "; connected: " : ", ") + found[i].name;
    }
    return -1;
}

bool operator==(const WheelSettings& a, const WheelSettings& b)
{
    return a.input == b.input && a.rangeDeg == b.rangeDeg;
}

// ---- One step ----------------------------------------------------------------------------

void WheelReader::use(const WheelSettings& settings)
{
    if (settings.input.device != settings_.input.device || settings.input.axis != settings_.input.axis) {
        device_.close();
        open_ = false;
        status_.device.clear();
        lastTryNs_.reset();
    }
    settings_ = settings;
}

void WheelReader::open()
{
    status_.error.clear();
    status_.found = device_.list(status_.error);
    if (!status_.error.empty()) {
        return;
    }
    const bool any = device_.givesAngle() && !status_.found.empty();
    const int index = any ? 0 : chooseDevice(status_.found, settings_.input.device, status_.error);
    if (index < 0) {
        return;
    }
    const std::string& name = status_.found[static_cast<std::size_t>(index)].name;
    if (!device_.open(static_cast<std::size_t>(index), settings_.input.axis, range_, status_.error)) {
        status_.error = name + ": " + status_.error;
        return;
    }
    if (!device_.givesAngle() && !detection::isUsable(range_)) {
        status_.error = name + " gives no range for axis " + config::toString(settings_.input.axis);
        device_.close();
        return;
    }
    open_ = true;
    status_.device = name;
}

void WheelReader::step(std::int64_t nowNs)
{
    if (!open_ || !writer_.started()) {
        if (lastTryNs_ && nowNs - *lastTryNs_ < kRetryNs) {
            if (!open_) {
                return;
            }
        } else {
            lastTryNs_ = nowNs;
            if (!writer_.started()) {
                wheel::PanelError error;
                status_.shareError = writer_.start(error) ? "" : error.text;
            }
            if (!open_) {
                open();
            }
        }
    }
    if (!open_) {
        return;
    }
    long raw = 0;
    std::string error;
    if (!device_.read(raw, error)) {
        device_.close();
        open_ = false;
        status_.error = status_.device + " stopped answering: " + error;
        status_.device.clear();
        lastTryNs_ = nowNs;
        return;
    }
    const double sign = settings_.input.invert ? -1.0 : 1.0;
    const double angleRad = device_.givesAngle() ? sign * 1.0e-6 * static_cast<double>(raw)
                                                 : detection::steeringAngle(sign * detection::normalisedAxis(range_, raw), settings_.rangeDeg);
    status_.angleDeg = angleRad * 180.0 / detection::kPi;
    writer_.publish(static_cast<float>(angleRad), nowNs);
}

// ---- The thread --------------------------------------------------------------------------

WheelThread::WheelThread(const WheelSettings& settings, std::function<Parts(std::string& error)> make) : settings_(settings)
{
    thread_ = std::thread([this, make = std::move(make)] {
        try {
            run(make);
        } catch (const std::exception& e) {
            std::lock_guard<std::mutex> lock(mutex_);
            status_ = WheelStatus{};
            status_.error = std::string("reading the wheel stopped: ") + e.what();
        }
    });
}

WheelThread::~WheelThread()
{
    stop_ = true;
    thread_.join();
}

void WheelThread::use(const WheelSettings& settings)
{
    std::lock_guard<std::mutex> lock(mutex_);
    settings_ = settings;
}

WheelStatus WheelThread::status() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

void WheelThread::run(const std::function<Parts(std::string& error)>& make)
{
    std::string error;
    const Parts parts = make(error);
    if (!parts.device || !parts.share) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_.error = error;
        return;
    }
    wheel::WheelShareWriter writer(*parts.share);
    WheelReader reader(*parts.device, writer);
    std::optional<std::int64_t> lastCarNs;
    while (!stop_) {
        int pollMs = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            reader.use(settings_);
            pollMs = settings_.input.pollMs;
        }
        const std::int64_t now = steadyNs();
        reader.step(now);
        if (parts.car && (!lastCarNs || now - *lastCarNs >= kCarPeriodNs)) {
            lastCarNs = now;
            if (const std::optional<wheel::CarState> car = parts.car()) {
                writer.publishCar(*car, now);
            }
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            status_ = reader.status();
        }
        parts.device->wait(pollMs > 0 ? pollMs : 1);
    }
}

// ---- The files -----------------------------------------------------------------------------

WheelSettingsStore::WheelSettingsStore(const std::filesystem::path& folder, ReplaceFileFn replace, config::FileReader reader)
    : loader_(folder,
              [this, reader = std::move(reader)](const std::filesystem::path& file) {
                  config::FileRead read = reader(file);
                  lastRead_ = read.status;
                  return read;
              }),
      replace_(std::move(replace))
{
    refresh();
}

std::string WheelSettingsStore::readInput()
{
    config::InputLoad load = config::loadInputConfig(loader_);
    if (load.ok) {
        input_ = std::move(load.config);
    }
    return load.load.accepted || lastRead_ == config::FileRead::Status::Missing ? std::string() : load.load.error;
}

std::string WheelSettingsStore::readCalibration()
{
    config::CalibrationLoad load = config::loadCalibration(loader_);
    if (load.ok) {
        calibration_ = std::move(load.config);
    }
    return load.load.accepted || lastRead_ == config::FileRead::Status::Missing ? std::string() : load.load.error;
}

void WheelSettingsStore::refresh()
{
    const std::string input = readInput(), calibration = readCalibration();
    error_ = input + (input.empty() || calibration.empty() ? "" : "\n") + calibration;
}

bool WheelSettingsStore::write(const char* name, const std::string& text, std::string& error)
{
    const config::LoadResult checked = loader_.check(name, text);
    if (!checked.accepted) {
        error = checked.error;
        return false;
    }
    return writeFileAtomic(loader_.folder() / name, text, replace_, error);
}

bool WheelSettingsStore::saveInput(const config::InputConfig& input, std::string& error)
{
    error = readInput();
    if (!error.empty() || !write(config::kInputFileName, config::inputToJson(input), error)) {
        return false;
    }
    input_ = input;
    return true;
}

bool WheelSettingsStore::editCalibration(const std::function<bool(config::CalibrationConfig&)>& edit, std::string& error)
{
    error = readCalibration();
    if (!error.empty()) {
        return false;
    }
    config::CalibrationConfig next = calibration_;
    if (!edit(next)) {
        return true;
    }
    if (!write(config::kCalibrationFileName, config::calibrationToJson(next), error)) {
        return false;
    }
    calibration_ = std::move(next);
    return true;
}

bool WheelSettingsStore::saveRange(const std::string& rig, const std::string& wheel, double degrees, std::string& error)
{
    return editCalibration(
        [&](config::CalibrationConfig& next) {
            bool found = false;
            for (config::WheelRecord& record : next.wheels) {
                if (record.rig == rig && record.wheel == wheel) {
                    record.rotationRangeDeg = degrees;
                    found = true;
                }
            }
            if (!found) {
                next.defaultRotationRangeDeg = degrees;
            }
            return true;
        },
        error);
}

}  // namespace srxr::frontend::wheelinput
