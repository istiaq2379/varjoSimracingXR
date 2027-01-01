// IracingAngle: the steering angle from iRacing's telemetry (M10; SR-03, IF-07; UT-19).
#include "IracingAngle.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace srxr::frontend::wheelinput {

namespace {

// Where things are in iRacing's block, in bytes. All numbers in it are 32-bit.
constexpr std::size_t kStatus = 4, kVariables = 24, kVariableList = 28, kBuffers = 32, kBufferBytes = 36, kBufferList = 48;
constexpr std::size_t kBufferEntry = 16, kMaxBuffers = 4;       // each: tick, offset, 8 unused
constexpr std::size_t kVariableEntry = 144, kNameAt = 16, kNameBytes = 32;  // each starts: type, offset
constexpr std::int32_t kConnected = 1, kFloatType = 4, kMaxVariables = 4096;
constexpr char kSteering[] = "SteeringWheelAngle";

}  // namespace

bool readIracingAngle(const unsigned char* block, std::size_t size, double& angleRad, std::string& error)
{
    const auto fits = [size](std::int64_t at, std::size_t bytes) {
        return at >= 0 && static_cast<std::uint64_t>(at) <= size && bytes <= size - static_cast<std::size_t>(at);
    };
    // iRacing writes while this reads, so every number is copied out once and then checked.
    const auto number = [&](std::int64_t at) {
        std::int32_t value = 0;
        if (fits(at, sizeof(value))) {
            std::memcpy(&value, block + at, sizeof(value));
        }
        return value;
    };
    if (block == nullptr || !fits(0, kBufferList + kMaxBuffers * kBufferEntry) || (number(kStatus) & kConnected) == 0) {
        error = "iRacing isn't running";
        return false;
    }
    const std::int32_t variables = number(kVariables), list = number(kVariableList), buffers = number(kBuffers), bufferBytes = number(kBufferBytes);
    std::int64_t inBuffer = -1;
    for (std::int32_t i = 0; i < variables && i < kMaxVariables; ++i) {
        const std::int64_t entry = list + static_cast<std::int64_t>(kVariableEntry) * i;
        if (!fits(entry, kVariableEntry)) {
            break;
        }
        if (std::strncmp(reinterpret_cast<const char*>(block + entry + kNameAt), kSteering, kNameBytes) == 0) {
            inBuffer = number(entry) == kFloatType ? number(entry + 4) : -1;
            break;
        }
    }
    if (inBuffer < 0 || inBuffer + static_cast<std::int64_t>(sizeof(float)) > bufferBytes) {
        error = "iRacing's telemetry has no steering angle";
        return false;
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
        const std::int64_t at = newest < 0 ? -1 : number(newest + 4) + inBuffer;
        float left = 0.0f;
        if (!fits(at, sizeof(left))) {
            break;
        }
        std::memcpy(&left, block + at, sizeof(left));
        if (number(newest) == tick && std::isfinite(left)) {
            angleRad = -static_cast<double>(left);  // iRacing counts to the left
            return true;
        }
    }
    error = "iRacing's telemetry can't be read";
    return false;
}

}  // namespace srxr::frontend::wheelinput
