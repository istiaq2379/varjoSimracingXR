#include "MaskFormats.h"

#include <cmath>
#include <cstring>

namespace srxr::mask
{
namespace
{
// DXGI_FORMAT values (dxgiformat.h).
enum : int64_t {
    kR32G32B32A32_TYPELESS = 1,
    kR32G32B32A32_FLOAT = 2,
    kR16G16B16A16_TYPELESS = 9,
    kR16G16B16A16_FLOAT = 10,
    kR16G16B16A16_UNORM = 11,
    kR10G10B10A2_TYPELESS = 23,
    kR10G10B10A2_UNORM = 24,
    kR8G8B8A8_TYPELESS = 27,
    kR8G8B8A8_UNORM = 28,
    kR8G8B8A8_UNORM_SRGB = 29,
    kB8G8R8A8_UNORM = 87,
    kB8G8R8A8_TYPELESS = 90,
    kB8G8R8A8_UNORM_SRGB = 91,
};

// The TYPELESS family of a supported typed format, or 0.
int64_t familyOf(int64_t typed)
{
    switch (typed) {
    case kR32G32B32A32_FLOAT:
        return kR32G32B32A32_TYPELESS;
    case kR16G16B16A16_FLOAT:
    case kR16G16B16A16_UNORM:
        return kR16G16B16A16_TYPELESS;
    case kR10G10B10A2_UNORM:
        return kR10G10B10A2_TYPELESS;
    case kR8G8B8A8_UNORM:
    case kR8G8B8A8_UNORM_SRGB:
        return kR8G8B8A8_TYPELESS;
    case kB8G8R8A8_UNORM:
    case kB8G8R8A8_UNORM_SRGB:
        return kB8G8R8A8_TYPELESS;
    default:
        return 0;
    }
}

// A typed format for a TYPELESS family, or 0 when the family isn't supported.
int64_t defaultTypedFor(int64_t typeless)
{
    switch (typeless) {
    case kR32G32B32A32_TYPELESS:
        return kR32G32B32A32_FLOAT;
    case kR16G16B16A16_TYPELESS:
        return kR16G16B16A16_FLOAT;
    case kR10G10B10A2_TYPELESS:
        return kR10G10B10A2_UNORM;
    case kR8G8B8A8_TYPELESS:
        return kR8G8B8A8_UNORM;
    case kB8G8R8A8_TYPELESS:
        return kB8G8R8A8_UNORM;
    default:
        return 0;
    }
}
float linearFromSrgb(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }

float floatFromHalf(uint16_t half)
{
    const int exponent = (half >> 10) & 31;
    const float fraction = static_cast<float>(half & 1023) / 1024.0f;
    const float size = exponent == 0 ? std::ldexp(fraction, -14) : exponent == 31 ? (fraction == 0.0f ? INFINITY : NAN) : std::ldexp(1.0f + fraction, exponent - 15);
    return (half & 0x8000) != 0 ? -size : size;
}
}  // namespace

bool isSupportedTypedFormat(int64_t format) { return familyOf(format) != 0; }

int64_t renderTargetFormatFor(int64_t swapchainFormat, int64_t textureFormat)
{
    if (isSupportedTypedFormat(textureFormat)) {
        return textureFormat;
    }
    if (defaultTypedFor(textureFormat) == 0) {
        return 0;  // neither a supported typed format nor a supported TYPELESS family
    }
    if (isSupportedTypedFormat(swapchainFormat) && familyOf(swapchainFormat) == textureFormat) {
        return swapchainFormat;
    }
    return defaultTypedFor(textureFormat);
}

uint32_t texelBytes(int64_t format)
{
    switch (familyOf(format)) {
    case kR32G32B32A32_TYPELESS:
        return 16;
    case kR16G16B16A16_TYPELESS:
        return 8;
    case 0:
        return 0;
    default:
        return 4;
    }
}

bool linearColour(int64_t format, const void* texel, float rgb[3])
{
    uint8_t b[4];
    uint16_t h[4];
    switch (format) {
    case kR32G32B32A32_FLOAT:
        std::memcpy(rgb, texel, 3 * sizeof(float));
        break;
    case kR16G16B16A16_FLOAT:
    case kR16G16B16A16_UNORM:
        std::memcpy(h, texel, sizeof(h));
        for (int c = 0; c < 3; ++c) {
            rgb[c] = format == kR16G16B16A16_FLOAT ? floatFromHalf(h[c]) : static_cast<float>(h[c]) / 65535.0f;
        }
        break;
    case kR10G10B10A2_UNORM: {
        uint32_t all;
        std::memcpy(&all, texel, sizeof(all));
        for (int c = 0; c < 3; ++c) {
            rgb[c] = static_cast<float>((all >> (10 * c)) & 1023u) / 1023.0f;
        }
        break;
    }
    case kR8G8B8A8_UNORM:
    case kR8G8B8A8_UNORM_SRGB:
    case kB8G8R8A8_UNORM:
    case kB8G8R8A8_UNORM_SRGB: {
        std::memcpy(b, texel, sizeof(b));
        const bool blueFirst = format == kB8G8R8A8_UNORM || format == kB8G8R8A8_UNORM_SRGB;
        const bool srgb = format == kR8G8B8A8_UNORM_SRGB || format == kB8G8R8A8_UNORM_SRGB;
        for (int c = 0; c < 3; ++c) {
            const float v = static_cast<float>(b[blueFirst ? 2 - c : c]) / 255.0f;
            rgb[c] = srgb ? linearFromSrgb(v) : v;
        }
        break;
    }
    default:
        return false;
    }
    for (int c = 0; c < 3; ++c) {
        if (!std::isfinite(rgb[c])) {
            return false;
        }
        rgb[c] = rgb[c] > 0.0f ? rgb[c] : 0.0f;
    }
    return true;
}
}  // namespace srxr::mask
