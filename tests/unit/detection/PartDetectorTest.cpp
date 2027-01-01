// UT-48 PartDetector (M7b; SR-20), written from PartDetector.h and the test's row in
// docs/v-model: the model's input, its output read back, and the search in a picture with a
// fake model, without one, and with one that fails.

#include <gtest/gtest.h>

#include "PartDetector.h"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace
{
using namespace srxr::detection;

ColourPicture filled(int width, int height, uint8_t shade, uint8_t alpha = 255)
{
    ColourPicture p;
    p.width = width;
    p.height = height;
    for (int i = 0; i < width * height; ++i) p.rgba.insert(p.rgba.end(), {shade, shade, shade, alpha});
    return p;
}

void paint(ColourPicture& p, int left, int top, int right, int bottom, uint8_t shade)
{
    for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
            for (std::size_t c = 0; c < 3; ++c) p.rgba[4 * static_cast<std::size_t>(y * p.width + x) + c] = shade;
        }
    }
}

// A carpet: no plain background anywhere.
ColourPicture busy(int width, int height)
{
    ColourPicture p = filled(width, height, 0);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) paint(p, x, y, x + 1, y + 1, static_cast<uint8_t>((x / 3 * 67 + y / 3 * 131) % 251));
    }
    return p;
}

float rawScore(float share) { return std::log(share / (1.0f - share)); }

struct Guess {
    PixelRect box;  // pixels
    float wheel, buttonBox;
    float nothing = 0.01f;
};

PartModelOutput outputOf(const std::vector<Guess>& guesses, float width, float height)
{
    PartModelOutput o;
    o.classes = 3;
    for (const Guess& g : guesses) {
        o.boxes.insert(o.boxes.end(), {(g.box.left + g.box.right) / 2 / width, (g.box.top + g.box.bottom) / 2 / height,
                                          (g.box.right - g.box.left) / width, (g.box.bottom - g.box.top) / height});
        o.scores.insert(o.scores.end(), {rawScore(g.wheel), rawScore(g.buttonBox), rawScore(g.nothing)});
    }
    return o;
}

PartModel fake(const PartModelOutput& output)
{
    PartModel m;
    m.size = {32, 32};
    m.run = [output](const std::vector<float>& input, PartModelOutput& out, std::string&) {
        EXPECT_EQ(3u * 32u * 32u, input.size());
        out = output;
        return true;
    };
    return m;
}

PictureFindLimits limits() { return {0.5f, 0.1f, {40, 0.02, 100}}; }

void expectBox(const PixelRect& want, const PixelRect& got, float within)
{
    EXPECT_NEAR(want.left, got.left, within);
    EXPECT_NEAR(want.top, got.top, within);
    EXPECT_NEAR(want.right, got.right, within);
    EXPECT_NEAR(want.bottom, got.bottom, within);
}
}  // namespace

TEST(PartDetector, UT48_TheInputIsThePictureStretchedAndNormalised)
{
    ColourPicture p = filled(8, 4, 0);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 8; ++x) {
            p.rgba[4 * static_cast<std::size_t>(y * 8 + x)] = static_cast<uint8_t>(x * 30);      // red across
            p.rgba[4 * static_cast<std::size_t>(y * 8 + x) + 1] = static_cast<uint8_t>(y * 60);  // green down
            p.rgba[4 * static_cast<std::size_t>(y * 8 + x) + 2] = 255;
        }
    }
    const std::vector<float> in = partModelInput(p, {4, 4});
    ASSERT_EQ(3u * 16u, in.size());
    for (std::size_t y = 0; y < 4; ++y) {
        for (std::size_t x = 0; x < 4; ++x) {
            const float red = (static_cast<float>(x) * 2 + 0.5f) * 30 / 255, green = static_cast<float>(y) * 60 / 255;
            EXPECT_NEAR((red - 0.485f) / 0.229f, in[y * 4 + x], 1e-4);
            EXPECT_NEAR((green - 0.456f) / 0.224f, in[16 + y * 4 + x], 1e-4);
            EXPECT_NEAR((1.0f - 0.406f) / 0.225f, in[32 + y * 4 + x], 1e-4);
        }
    }
    // Larger than the picture: the edge's own colour goes on. Clear pixels are grey.
    EXPECT_NEAR((0.0f - 0.485f) / 0.229f, partModelInput(p, {64, 64})[0], 1e-4);
    EXPECT_NEAR((0.5f - 0.485f) / 0.229f, partModelInput(filled(4, 4, 200, 0), {2, 2})[0], 1e-4);
    EXPECT_TRUE(partModelInput(ColourPicture{}, {4, 4}).empty());
    EXPECT_TRUE(partModelInput(p, {0, 4}).empty());
}

TEST(PartDetector, UT48_TheOutputGivesEachPartOnceBestFirst)
{
    std::string error;
    const PixelRect wheel{100, 50, 300, 250}, box{350, 200, 450, 260}, second{20, 300, 90, 340};
    const std::vector<PicturePart> parts = partsFromOutput(
        outputOf({{box, 0.02f, 0.7f}, {{104, 52, 303, 255}, 0.8f, 0.1f}, {wheel, 0.9f, 0.6f}, {second, 0.1f, 0.55f}, {{0, 0, 50, 50}, 0.4f, 0.49f}, {{10, 10, 40, 40}, 0.1f, 0.1f, 0.99f}}, 640, 480),
        640, 480, 0.5f, error);
    EXPECT_EQ("", error);
    ASSERT_EQ(3u, parts.size()) << "the wheel once, and both button boxes";
    EXPECT_EQ(PartKind::Wheel, parts[0].kind);
    EXPECT_NEAR(0.9f, parts[0].score, 1e-4);
    EXPECT_TRUE(parts[0].byModel);
    expectBox(wheel, parts[0].box, 0.01f);
    EXPECT_EQ(PartKind::ButtonBox, parts[1].kind);
    expectBox(box, parts[1].box, 0.01f);
    expectBox(second, parts[2].box, 0.01f);
}

TEST(PartDetector, UT48_ABadOutputIsRefusedOrLeftOut)
{
    std::string error;
    PartModelOutput coco = outputOf({{{0, 0, 10, 10}, 0.9f, 0.1f}}, 100, 100);
    coco.classes = 91;  // the untrained model knows other things
    EXPECT_TRUE(partsFromOutput(coco, 100, 100, 0.5f, error).empty());
    EXPECT_FALSE(error.empty());
    EXPECT_TRUE(partsFromOutput(PartModelOutput{}, 100, 100, 0.5f, error).empty());
    EXPECT_FALSE(error.empty());

    PartModelOutput odd = outputOf({{{0, 0, 10, 10}, 0.9f, 0.1f}, {{200, 200, 210, 210}, 0.9f, 0.1f}, {{-50, -50, 50, 50}, 0.9f, 0.1f}}, 100, 100);
    odd.boxes[0] = std::numeric_limits<float>::quiet_NaN();
    const std::vector<PicturePart> parts = partsFromOutput(odd, 100, 100, 0.5f, error);
    EXPECT_EQ("", error);
    ASSERT_EQ(1u, parts.size()) << "not a number, and outside the picture";
    expectBox({0, 0, 50, 50}, parts[0].box, 0.01f);
}

TEST(PartDetector, UT48_TheModelsBoxIsTightenedToThePartsEdgeWhenThatShows)
{
    ColourPicture p = filled(400, 300, 230);
    paint(p, 120, 80, 280, 180, 40);
    const PartModel model = fake(outputOf({{{112, 74, 290, 189}, 0.1f, 0.9f}}, 400, 300));
    PictureFind find = findInPicture(p, model, PartKind::Wheel, limits());
    ASSERT_EQ(1u, find.parts.size()) << find.note;
    EXPECT_EQ(PartKind::ButtonBox, find.parts[0].kind) << "the model says what it is";
    EXPECT_TRUE(find.parts[0].outlined);
    expectBox({120, 80, 280, 180}, find.parts[0].box, 1.5f);
    EXPECT_NEAR(0.15, heightFromWidth(find.parts[0], 0.24), 0.004);
    EXPECT_EQ("", find.note);

    // On a carpet there is no edge to follow: the model's own box.
    p = busy(400, 300);
    paint(p, 120, 80, 280, 180, 40);
    find = findInPicture(p, model, PartKind::Wheel, limits());
    ASSERT_EQ(1u, find.parts.size());
    EXPECT_FALSE(find.parts[0].outlined);
    expectBox({112, 74, 290, 189}, find.parts[0].box, 0.01f);
}

TEST(PartDetector, UT48_WithoutAnAnswerFromTheModelTheOutlineSearchTakesOver)
{
    ColourPicture p = filled(400, 300, 230);
    paint(p, 120, 80, 280, 180, 40);
    PartModel broken = fake({});
    broken.run = [](const std::vector<float>&, PartModelOutput&, std::string& why) {
        why = "The model can't be run.";
        return false;
    };
    const std::vector<std::pair<PartModel, std::string>> cases = {
        {PartModel{}, "no trained model"}, {broken, "can't be run"}, {fake(outputOf({{{0, 0, 50, 50}, 0.1f, 0.1f}}, 400, 300)), "neither"}, {fake({}), "tools/part-detector"}};
    for (const auto& [model, why] : cases) {
        const PictureFind find = findInPicture(p, model, PartKind::ButtonBox, limits());
        ASSERT_EQ(1u, find.parts.size()) << find.note;
        EXPECT_EQ(PartKind::ButtonBox, find.parts[0].kind);
        EXPECT_FALSE(find.parts[0].byModel);
        expectBox({120, 80, 280, 180}, find.parts[0].box, 1.5f);
        EXPECT_NE(std::string::npos, find.note.find(why)) << find.note;

        const PictureFind none = findInPicture(busy(400, 300), model, PartKind::Wheel, limits());
        EXPECT_TRUE(none.parts.empty());
        EXPECT_NE(std::string::npos, none.note.find("background isn't plain")) << none.note;
    }
    EXPECT_FALSE(findInPicture(ColourPicture{}, PartModel{}, PartKind::Wheel, limits()).note.empty());
}
