// IracingAngle: the steering angle and the car's state from iRacing's telemetry (M10, M12;
// SR-03, SR-05, IF-07; UT-19, UT-42).
#include "IracingAngle.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace srxr::frontend::wheelinput {

namespace {

// Where things are in iRacing's block, in bytes. Its numbers are 32-bit, its yes and no a byte.
constexpr std::size_t kStatus = 4, kVariables = 24, kVariableList = 28, kBuffers = 32, kBufferBytes = 36, kBufferList = 48;
constexpr std::size_t kBufferEntry = 16, kMaxBuffers = 4;       // each: tick, offset, 8 unused
constexpr std::size_t kVariableEntry = 144, kNameAt = 16, kNameBytes = 32;  // each starts: type, offset
constexpr std::int32_t kConnected = 1, kBoolType = 1, kFloatType = 4, kMaxVariables = 4096;

struct Wanted {
    const char* name;
    std::int32_t type;
    std::int64_t inBuffer = -1;  // found there; -1: iRacing has no such number
    unsigned char value[4] = {};
    std::size_t bytes() const { return type == kFloatType ? 4 : 1; }
    float number() const
    {
        float f = 0.0f;
        std::memcpy(&f, value, sizeof(f));
        return f;
    }
};

enum class Read { Ok, NotRunning, Torn };

// Fills each wanted value it finds, all from the same, newest complete sample. iRacing writes
// while this reads, so every number is copied out once and then checked.
Read readSample(const unsigned char* block, std::size_t size, Wanted* wanted, std::size_t count)
{
    const auto fits = [size](std::int64_t at, std::size_t bytes) {
        return at >= 0 && static_cast<std::uint64_t>(at) <= size && bytes <= size - static_cast<std::size_t>(at);
    };
    const auto number = [&](std::int64_t at) {
        std::int32_t value = 0;
        if (fits(at, sizeof(value))) {
            std::memcpy(&value, block + at, sizeof(value));
        }
        return value;
    };
    if (block == nullptr || !fits(0, kBufferList + kMaxBuffers * kBufferEntry) || (number(kStatus) & kConnected) == 0) {
        return Read::NotRunning;
    }
    const std::int32_t variables = number(kVariables), list = number(kVariableList), buffers = number(kBuffers), bufferBytes = number(kBufferBytes);
    for (std::int32_t i = 0; i < variables && i < kMaxVariables; ++i) {
        const std::int64_t entry = list + static_cast<std::int64_t>(kVariableEntry) * i;
        if (!fits(entry, kVariableEntry)) {
            break;
        }
        for (std::size_t w = 0; w < count; ++w) {
            if (wanted[w].inBuffer < 0 && number(entry) == wanted[w].type &&
                std::strncmp(reinterpret_cast<const char*>(block + entry + kNameAt), wanted[w].name, kNameBytes) == 0) {
                const std::int64_t at = number(entry + 4);
                wanted[w].inBuffer = at >= 0 && at + static_cast<std::int64_t>(wanted[w].bytes()) <= bufferBytes ? at : -1;
            }
        }
    }
    // The newest of its buffers; again when iRacing wrote over it meanwhile.
    for (int attempt = 0; attempt < 3; ++attempt) {
        std::int64_t newest = -1;
        std::int32_t tick = 0;
        for (std::int32_t b = 0; b < buffers && b < static_cast<std::int32_t>(kMaxBuffers); ++b) {
            const std::int64_t entry = static_cast<std::int64_t>(kBufferList + kBufferEntry * static_cast<std::size_t>(b));
            if (newest < 0 || number(entry) > tick) {
                newest = entry;
                tick = number(entry);
            }
        }
        if (newest < 0) {
            break;
        }
        const std::int64_t buffer = number(newest + 4);
        bool good = true;
        for (std::size_t w = 0; w < count; ++w) {
            if (wanted[w].inBuffer < 0) {
                continue;
            }
            const std::int64_t at = buffer + wanted[w].inBuffer;
            if (!fits(at, wanted[w].bytes())) {
                return Read::Torn;
            }
            std::memcpy(wanted[w].value, block + at, wanted[w].bytes());
            good &= wanted[w].type != kFloatType || std::isfinite(wanted[w].number());
        }
        if (good && number(newest) == tick) {
            return Read::Ok;
        }
    }
    return Read::Torn;
}

}  // namespace

bool readIracingAngle(const unsigned char* block, std::size_t size, double& angleRad, std::string& error)
{
    Wanted angle{"SteeringWheelAngle", kFloatType};
    const Read read = readSample(block, size, &angle, 1);
    if (read == Read::NotRunning) {
        error = "iRacing isn't running";
    } else if (angle.inBuffer < 0) {
        error = "iRacing's telemetry has no steering angle";
    } else if (read == Read::Torn) {
        error = "iRacing's telemetry can't be read";
    } else {
        angleRad = -static_cast<double>(angle.number());  // iRacing counts to the left
        return true;
    }
    return false;
}

std::optional<wheel::CarState> readIracingCar(const unsigned char* block, std::size_t size)
{
    Wanted car[] = {{"Speed", kFloatType}, {"OnPitRoad", kBoolType}};
    if (readSample(block, size, car, 2) != Read::Ok || car[0].inBuffer < 0) {
        return std::nullopt;
    }
    return wheel::CarState{std::fabs(car[0].number()), car[1].inBuffer >= 0 && car[1].value[0] != 0};
}

}  // namespace srxr::frontend::wheelinput
