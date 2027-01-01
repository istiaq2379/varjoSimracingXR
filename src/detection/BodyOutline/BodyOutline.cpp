#include "BodyOutline.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace srxr::detection
{
namespace
{
// What the model's pictures were normalised with in training (ImageNet's mean and spread).
constexpr std::array<float, kBodyModelPlanes> kMean = {0.485f, 0.456f, 0.406f};
constexpr std::array<float, kBodyModelPlanes> kSpread = {0.229f, 0.224f, 0.225f};

// Between the four nearest pixels, pixel middles on pixel middles, as in training.
struct Place {
    int first = 0;
    int second = 0;
    float between = 0.0f;
};
Place place(int at, int to, int from)
{
    const float p = std::clamp((static_cast<float>(at) + 0.5f) * static_cast<float>(from) / static_cast<float>(to) - 0.5f, 0.0f, static_cast<float>(from - 1));
    const int first = static_cast<int>(p);
    return {first, std::min(first + 1, from - 1), p - static_cast<float>(first)};
}
}  // namespace

bool bodyModelInput(const CameraPicture& picture, float* input)
{
    if (input == nullptr || picture.rgb == nullptr || picture.width <= 0 || picture.height <= 0 ||
        picture.rowBytes < kBodyModelPlanes * static_cast<std::size_t>(picture.width)) {
        return false;
    }
    std::array<Place, kBodyModelWidth> across;
    for (int x = 0; x < kBodyModelWidth; ++x) {
        across[static_cast<std::size_t>(x)] = place(x, kBodyModelWidth, picture.width);
    }
    std::size_t at = 0;
    for (int y = 0; y < kBodyModelHeight; ++y) {
        const Place down = place(y, kBodyModelHeight, picture.height);
        const std::uint8_t* const above = picture.rgb + static_cast<std::size_t>(down.first) * picture.rowBytes;
        const std::uint8_t* const below = picture.rgb + static_cast<std::size_t>(down.second) * picture.rowBytes;
        for (const Place& p : across) {
            const std::size_t left = kBodyModelPlanes * static_cast<std::size_t>(p.first), right = kBodyModelPlanes * static_cast<std::size_t>(p.second);
            for (std::size_t c = 0; c < kBodyModelPlanes; ++c) {
                const float top = static_cast<float>(above[left + c]) * (1.0f - p.between) + static_cast<float>(above[right + c]) * p.between;
                const float bottom = static_cast<float>(below[left + c]) * (1.0f - p.between) + static_cast<float>(below[right + c]) * p.between;
                const float value = (top * (1.0f - down.between) + bottom * down.between) / 255.0f;
                input[c * kBodyModelPixels + at] = (value - kMean[c]) / kSpread[c];
            }
            ++at;
        }
    }
    return true;
}

BodyAnswer bodyOutline(const float* shares, const BodyOutlineLimits& limits, std::vector<std::uint8_t>& mask)
{
    if (shares == nullptr || !(limits.minShare > 0.0f && limits.minShare < 1.0f)) {
        return BodyAnswer::Unusable;
    }
    mask.resize(kBodyModelEyes * kBodyModelPixels);
    const float rise = 255.0f / ((1.0f - limits.minShare) / 2.0f);
    bool anywhere = false;
    for (std::size_t eye = 0; eye < kBodyModelEyes; ++eye) {
        std::size_t covered = 0;
        for (std::size_t i = eye * kBodyModelPixels; i < (eye + 1) * kBodyModelPixels; ++i) {
            const float share = shares[i];
            if (!(share >= 0.0f && share <= 1.0f)) {  // not a number, too
                return BodyAnswer::Unusable;
            }
            const float over = share - limits.minShare;
            covered += over >= 0.0f ? 1u : 0u;
            mask[i] = over <= 0.0f ? std::uint8_t{0} : static_cast<std::uint8_t>(std::min(over * rise + 0.5f, 255.0f));
        }
        if (static_cast<float>(covered) > limits.mostOfPicture * static_cast<float>(kBodyModelPixels)) {
            return BodyAnswer::Unusable;
        }
        anywhere = anywhere || covered > 0;
    }
    return anywhere ? BodyAnswer::Outline : BodyAnswer::Nobody;
}

void BodyOutlineFeed::publish(BodyAnswer answer, std::int64_t takenNs, std::vector<std::uint8_t>& mask)
{
    if (answer == BodyAnswer::Unusable) {
        return;
    }
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (m_answer != BodyAnswer::Unusable && takenNs <= m_takenNs) {
        return;
    }
    m_answer = answer;
    m_takenNs = takenNs;
    m_mask.swap(mask);
}

void BodyOutlineFeed::stop()
{
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_answer = BodyAnswer::Unusable;
}

BodyOutlineFeed::Use BodyOutlineFeed::take(std::int64_t nowNs, std::int64_t maxAgeNs, std::vector<std::uint8_t>& mask, std::int64_t& takenNs)
{
    {
        const std::unique_lock<std::mutex> lock(m_mutex, std::try_to_lock);
        if (lock.owns_lock()) {
            if (m_answer == BodyAnswer::Outline && m_takenNs != takenNs) {
                mask = m_mask;  // a copy into a buffer that has its size
                takenNs = m_takenNs;
            }
            m_lastAnswer = m_answer;
            m_lastTakenNs = m_takenNs;
        }
    }
    if (m_lastAnswer == BodyAnswer::Unusable || nowNs - m_lastTakenNs > maxAgeNs) {
        return Use::Boxes;
    }
    return m_lastAnswer == BodyAnswer::Outline ? Use::Outline : Use::Nobody;
}
}  // namespace srxr::detection
