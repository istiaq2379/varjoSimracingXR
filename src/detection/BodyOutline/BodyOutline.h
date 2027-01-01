#pragma once

// BodyOutline: you, cut out along your real outline, from the headset's camera pictures
// (M22, for M17b; SR-22, SR-24, UT-50).
//
// Skeleton: nothing in SimRacingXR uses it yet, no camera is opened and no model is shipped.
// Our own model is trained with tools/body-model. Running it, and getting the camera pictures,
// is the caller's; this file prepares the model's input, judges its answer and hands the
// newest outline to the thread that draws. Plain C++17; nothing here allocates per picture
// once the buffers have their size.

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace srxr::detection
{
// The model's size for one eye. It takes both eyes in one call.
constexpr int kBodyModelWidth = 416;
constexpr int kBodyModelHeight = 320;
constexpr std::size_t kBodyModelPixels = static_cast<std::size_t>(kBodyModelWidth) * static_cast<std::size_t>(kBodyModelHeight);
constexpr std::size_t kBodyModelPlanes = 3;
constexpr std::size_t kBodyModelEyes = 2;

// One eye's camera picture: rows from the top, red, green, blue.
struct CameraPicture {
    const std::uint8_t* rgb = nullptr;
    int width = 0;
    int height = 0;
    std::size_t rowBytes = 0;
};

// The picture as the model takes it, stretched to its size: kBodyModelPlanes x kBodyModelPixels
// floats at input. False, with input unchanged, for a picture that isn't usable.
bool bodyModelInput(const CameraPicture& picture, float* input);

struct BodyOutlineLimits {
    float minShare = 0.0f;          // from this share of "you" on, a pixel is you; 0 to 1
    float mostOfPicture = 0.0f;     // an outline that covers more is a mistake; 0 to 1
    std::int64_t maxAgeNs = 0;      // an older outline isn't used
};

enum class BodyAnswer {
    Outline,  // you are in at least one eye's picture
    Nobody,   // in neither
    Unusable  // not numbers, or far too much of the picture
};

// Turns the model's answer (kBodyModelEyes x kBodyModelPixels shares) into how much of the real
// world shows at each pixel, 0 to 255: nothing below minShare, then rising to all of it at 1 -
// (1 - minShare) / 2. Unusable leaves mask in an unknown state.
BodyAnswer bodyOutline(const float* shares, const BodyOutlineLimits& limits, std::vector<std::uint8_t>& mask);

// From the thread that runs the model to the one that draws. The drawing thread never waits:
// when it can't have a fresh outline, it is told so and the fixed boxes are used.
class BodyOutlineFeed {
public:
    // takenNs: when the camera took the picture. mask is swapped with an old buffer. An Unusable
    // answer, or a picture older than the last, takes nothing.
    void publish(BodyAnswer answer, std::int64_t takenNs, std::vector<std::uint8_t>& mask);
    // The model or the camera stopped: no outline until the next publish.
    void stop();

    enum class Use {
        Outline,  // mask and takenNs are the newest outline
        Nobody,   // you aren't in view: cut nothing
        Boxes     // none, or too old
    };
    // mask and takenNs are in and out: pass the same ones each time, and they are only written
    // when there is a newer outline. takenNs starts at 0.
    Use take(std::int64_t nowNs, std::int64_t maxAgeNs, std::vector<std::uint8_t>& mask, std::int64_t& takenNs);

private:
    std::mutex m_mutex;  // the three below
    std::vector<std::uint8_t> m_mask;
    std::int64_t m_takenNs = 0;
    BodyAnswer m_answer = BodyAnswer::Unusable;
    // The drawing thread's own, for a moment when the lock is taken.
    BodyAnswer m_lastAnswer = BodyAnswer::Unusable;
    std::int64_t m_lastTakenNs = 0;
};
}  // namespace srxr::detection
