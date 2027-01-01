// UT-50 BodyOutline: the camera picture as the model takes it; the model's answer as an outline;
// no person, nonsense and far too much; a late, stopped or failed model gives the boxes back.
// Written from BodyOutline.h. Made-up pictures only.

#include <gtest/gtest.h>

#include "BodyOutline.h"

#include <limits>

namespace
{
using namespace srxr::detection;
using Use = BodyOutlineFeed::Use;

constexpr std::size_t kAnswer = kBodyModelEyes * kBodyModelPixels;
constexpr std::int64_t kMs = 1'000'000;

BodyOutlineLimits limits() { return {0.5f, 0.8f, 50 * kMs}; }
}  // namespace

TEST(BodyOutline, UT50_ThePictureIsStretchedAsInTraining)
{
    // Twice the model's size, with unused bytes at the end of each row: every input pixel is
    // the mean of four.
    const int width = 2 * kBodyModelWidth, height = 2 * kBodyModelHeight;
    const std::size_t rowBytes = 3 * static_cast<std::size_t>(width) + 5;
    std::vector<std::uint8_t> rgb(rowBytes * static_cast<std::size_t>(height), 255);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            std::uint8_t* p = &rgb[static_cast<std::size_t>(y) * rowBytes + 3 * static_cast<std::size_t>(x)];
            p[0] = static_cast<std::uint8_t>(x % 2 == 0 ? 0 : 200);
            p[1] = static_cast<std::uint8_t>(y / 4);
            p[2] = 51;
        }
    }
    std::vector<float> input(kBodyModelPlanes * kBodyModelPixels);
    ASSERT_TRUE(bodyModelInput({rgb.data(), width, height, rowBytes}, input.data()));
    for (const std::size_t at : {std::size_t{0}, kBodyModelPixels / 2 + 7, kBodyModelPixels - 1}) {
        const float row = static_cast<float>(at / static_cast<std::size_t>(kBodyModelWidth) / 2);
        EXPECT_NEAR((100.0f / 255.0f - 0.485f) / 0.229f, input[at], 1e-4f);
        EXPECT_NEAR((row / 255.0f - 0.456f) / 0.224f, input[kBodyModelPixels + at], 1e-4f);
        EXPECT_NEAR((0.2f - 0.406f) / 0.225f, input[2 * kBodyModelPixels + at], 1e-4f);
    }
    EXPECT_TRUE(bodyModelInput({rgb.data(), 1, 1, 3}, input.data()));
    EXPECT_FALSE(bodyModelInput({nullptr, width, height, rowBytes}, input.data()));
    EXPECT_FALSE(bodyModelInput({rgb.data(), width, height, 3}, input.data()));
    EXPECT_FALSE(bodyModelInput({rgb.data(), 0, height, rowBytes}, input.data()));
}

TEST(BodyOutline, UT50_TheAnswerBecomesAnOutlineWithASoftEdge)
{
    std::vector<float> shares(kAnswer, 0.1f);
    std::vector<std::uint8_t> mask;
    EXPECT_EQ(BodyAnswer::Nobody, bodyOutline(shares.data(), limits(), mask));
    shares[5] = 1.0f;
    shares[6] = 0.75f;
    shares[7] = 0.625f;
    shares[8] = 0.49f;
    shares[kBodyModelPixels + 9] = 0.9f;  // the other eye
    ASSERT_EQ(BodyAnswer::Outline, bodyOutline(shares.data(), limits(), mask));
    ASSERT_EQ(kAnswer, mask.size());
    EXPECT_EQ(255, mask[5]);
    EXPECT_EQ(255, mask[6]);
    EXPECT_NEAR(128, mask[7], 1);
    EXPECT_EQ(0, mask[8]);
    EXPECT_EQ(0, mask[4]);
    EXPECT_EQ(255, mask[kBodyModelPixels + 9]);
}

TEST(BodyOutline, UT50_NonsenseAndFarTooMuchAreRefused)
{
    std::vector<std::uint8_t> mask;
    for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -0.1f, 1.5f}) {
        std::vector<float> shares(kAnswer, 0.0f);
        shares[kAnswer - 1] = bad;
        EXPECT_EQ(BodyAnswer::Unusable, bodyOutline(shares.data(), limits(), mask)) << bad;
    }
    std::vector<float> shares(kAnswer, 0.0f);
    std::fill(shares.begin() + kBodyModelPixels, shares.end(), 1.0f);  // one eye all "you"
    EXPECT_EQ(BodyAnswer::Unusable, bodyOutline(shares.data(), limits(), mask));
    EXPECT_EQ(BodyAnswer::Unusable, bodyOutline(nullptr, limits(), mask));
    EXPECT_EQ(BodyAnswer::Unusable, bodyOutline(shares.data(), BodyOutlineLimits{}, mask));
}

TEST(BodyOutline, UT50_ALateOrStoppedModelGivesTheBoxesBack)
{
    BodyOutlineFeed feed;
    std::vector<std::uint8_t> mask;
    std::int64_t taken = 0;
    const std::int64_t age = limits().maxAgeNs;
    EXPECT_EQ(Use::Boxes, feed.take(0, age, mask, taken)) << "nothing yet";

    std::vector<std::uint8_t> made(4, 7);
    feed.publish(BodyAnswer::Outline, 100 * kMs, made);
    EXPECT_EQ(Use::Outline, feed.take(110 * kMs, age, mask, taken));
    EXPECT_EQ(std::vector<std::uint8_t>(4, 7), mask);
    EXPECT_EQ(100 * kMs, taken);
    EXPECT_EQ(Use::Outline, feed.take(150 * kMs, age, mask, taken));
    EXPECT_EQ(Use::Boxes, feed.take(151 * kMs, age, mask, taken)) << "too old";

    made.assign(4, 8);
    feed.publish(BodyAnswer::Outline, 90 * kMs, made);  // older than the last
    feed.publish(BodyAnswer::Unusable, 140 * kMs, made);
    EXPECT_EQ(Use::Outline, feed.take(150 * kMs, age, mask, taken));
    EXPECT_EQ(7, mask[0]);

    feed.publish(BodyAnswer::Nobody, 145 * kMs, made);
    EXPECT_EQ(Use::Nobody, feed.take(150 * kMs, age, mask, taken));
    feed.stop();
    EXPECT_EQ(Use::Boxes, feed.take(150 * kMs, age, mask, taken));
    made.assign(4, 9);
    feed.publish(BodyAnswer::Outline, 10 * kMs, made);  // started again, with a clock of its own
    EXPECT_EQ(Use::Outline, feed.take(20 * kMs, age, mask, taken));
    EXPECT_EQ(9, mask[0]);
}
