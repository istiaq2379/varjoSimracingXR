// UT-40 OutlineFinder (M7b; SR-20, IF-13), written from OutlineFinder.h and the test's row in
// docs/v-model: the outline from a test picture, found within 10 mm in made-up camera
// pictures at known places, and reported as not found in pictures without the part.

#include <gtest/gtest.h>

#include "OutlineFinder.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <string>

namespace
{
using namespace srxr::detection;
using Shape = std::function<bool(float x, float y)>;  // metres from the middle, y up

bool inRoundedRect(float x, float y, float halfW, float halfH, float r)
{
    const float dx = std::max(std::fabs(x) - (halfW - r), 0.0f), dy = std::max(std::fabs(y) - (halfH - r), 0.0f);
    return std::fabs(x) <= halfW && std::fabs(y) <= halfH && dx * dx + dy * dy <= r * r;
}

// A GT wheel: 300 mm wide, flat below and above, with a grip's opening on each side.
bool gtWheel(float x, float y)
{
    const bool outer = x * x + y * y <= 0.15f * 0.15f && y > -0.10f && y < 0.115f;
    return outer && !inRoundedRect(std::fabs(x) - 0.085f, y - 0.02f, 0.025f, 0.055f, 0.02f);
}
bool roundWheel(float x, float y)
{
    const float r = std::hypot(x, y);
    return r <= 0.16f && (r >= 0.128f || std::fabs(y) < 0.02f);
}
bool buttonBox(float x, float y) { return inRoundedRect(x, y, 0.11f, 0.07f, 0.01f); }

constexpr float kGtHeight = 0.215f;

// The shape seen from straight ahead, its bounding rectangle's middle in the picture's middle.
ColourPicture pictureOf(const Shape& shape, float middleY, int width, int height, float pixelM, bool cutOut)
{
    ColourPicture p;
    p.width = width;
    p.height = height;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const bool part = shape((static_cast<float>(x) + 0.5f - 0.5f * width) * pixelM, -(static_cast<float>(y) + 0.5f - 0.5f * height) * pixelM + middleY);
            const int noise = (x * 7 + y * 13) % 5;
            const uint8_t shade = static_cast<uint8_t>(part ? 40 + noise * 3 : 235 + noise);
            for (int c = 0; c < 3; ++c) p.rgba.push_back(cutOut ? 128 : shade);
            p.rgba.push_back(cutOut && !part ? 0 : 255);
        }
    }
    return p;
}

OutlineLimits outlineLimits() { return {40, 0.02, 200}; }

FindLimits findLimits()
{
    FindLimits l;
    l.edgeContrast = 6.0f;
    l.searchPx = 24.0f;
    l.matchPx = 1.5f;
    l.minMatchedShare = 0.8f;
    l.maxErrorM = 0.01f;
    return l;
}

// Each eye's picture of a cluttered cockpit, with the part (or none) at a pose.
struct Scene {
    Shape shape;       // empty: no part
    Pose part;
    int partGrey = 45;
    unsigned seed = 1;
    float noise = 3.0f;
};

Pose headPose() { return {fromAxisAngle({1, 0, 0}, -0.45f), {0.02f, 0.05f, 0.03f}}; }

std::vector<CameraPicture> photograph(const Scene& scene, int eyes = 2)
{
    std::vector<CameraPicture> out;
    std::mt19937 random(scene.seed);
    std::normal_distribution<float> noise(0.0f, scene.noise);
    std::uniform_real_distribution<float> any(0.0f, 1.0f);
    struct Thing {
        float x, y, halfW, halfH, cs, sn, grey;
    };
    std::vector<Thing> things;  // on a wall 0.35 m behind the part
    for (int i = 0; i < 40; ++i) {
        Thing t;
        t.x = any(random) * 2.4f - 1.2f;
        t.y = any(random) * 2.0f - 1.0f;
        t.halfW = 0.02f + 0.12f * any(random);
        t.halfH = 0.02f + 0.12f * any(random);
        const float turn = any(random) * 3.0f;
        t.cs = std::cos(turn);
        t.sn = std::sin(turn);
        t.grey = 70 + 170 * any(random);
        things.push_back(t);
    }
    const Pose wall = compose(headPose(), Pose{identityQuat(), {0, 0, -1.0f}});
    for (int eye = 0; eye < eyes; ++eye) {
        CameraPicture c;
        c.width = 640;
        c.height = 480;
        c.fx = c.fy = 420.0f;
        c.cx = 318.0f;
        c.cy = 243.0f;
        c.cameraInRig = compose(headPose(), Pose{identityQuat(), {eyes == 1 ? 0.0f : eye == 0 ? -0.032f : 0.032f, 0, 0}});
        const auto hit = [&](const Pose& plane, Vec3 direction, float& x, float& y) {
            const Pose toPlane = compose(inverse(plane), c.cameraInRig);
            const Vec3 d = rotate(toPlane.orientation, direction);
            const float t = -toPlane.position.z / d.z;
            x = toPlane.position.x + t * d.x;
            y = toPlane.position.y + t * d.y;
            return t > 0.0f;
        };
        for (int row = 0; row < c.height; ++row) {
            for (int column = 0; column < c.width; ++column) {
                float sum = 0.0f;
                for (int s = 0; s < 4; ++s) {
                    const float u = static_cast<float>(column) + (s % 2 == 0 ? -0.25f : 0.25f), v = static_cast<float>(row) + (s < 2 ? -0.25f : 0.25f);
                    const Vec3 direction{(u - c.cx) / c.fx, -(v - c.cy) / c.fy, -1.0f};
                    float x = 0.0f, y = 0.0f;
                    if (scene.shape && hit(scene.part, direction, x, y) && scene.shape(x, y)) {
                        // Buttons on it, as real parts have.
                        const bool button = std::hypot(std::fabs(x) - 0.045f, std::fabs(y) - 0.03f) < 0.009f;
                        sum += button ? 150.0f : static_cast<float>(scene.partGrey);
                        continue;
                    }
                    hit(wall, direction, x, y);
                    float grey = 120.0f + 25.0f * y;
                    for (const Thing& t : things) {
                        const float dx = x - t.x, dy = y - t.y;
                        if (std::fabs(dx) > 0.2f || std::fabs(dy) > 0.2f) continue;
                        if (std::fabs(t.cs * dx + t.sn * dy) < t.halfW && std::fabs(t.cs * dy - t.sn * dx) < t.halfH) grey = t.grey;
                    }
                    sum += grey;
                }
                c.grey.push_back(static_cast<uint8_t>(std::clamp(sum / 4 + noise(random), 0.0f, 255.0f)));
            }
        }
        out.push_back(std::move(c));
    }
    return out;
}

// About where a wheel is: 0.6 m in front of the eyes, tilted back.
Pose usual() { return {fromAxisAngle({1, 0, 0}, -0.35f), {0.0f, -0.24f, -0.5f}}; }

PartSearch searchAround(const Pose& start)
{
    PartSearch s;
    s.start = start;
    s.positionM = 0.09f;
    s.angleRad = 0.25f;
    s.positionStepM = 0.03f;
    s.angleStepRad = 0.125f;
    return s;
}

// The farthest a point of the part's true edge is from where the answer puts it.
float errorM(const PartOutline& outline, const Pose& truth, const Pose& found)
{
    float worst = 0.0f;
    for (const PartOutline::Point& p : outline.points) worst = std::max(worst, length(transformPoint(truth, {p.x, p.y, 0}) - transformPoint(found, {p.x, p.y, 0})));
    return worst;
}

Shape around(const Shape& shape, float middleY)
{
    return [=](float x, float y) { return shape(x, y + middleY); };
}

PartOutline outlineOf(const Shape& shape, float middleY, double widthM)
{
    std::string error;
    const std::optional<PartOutline> o = outlineFromPicture(pictureOf(shape, middleY, 500, 420, 0.0008f, true), widthM, outlineLimits(), error);
    EXPECT_TRUE(o.has_value()) << error;
    return o.value_or(PartOutline{});
}
}  // namespace

TEST(OutlineFromPicture, UT40_TheOutlineIsThePartsEdgeAtItsRealSize)
{
    for (const bool cutOut : {true, false}) {
        SCOPED_TRACE(cutOut);
        std::string error;
        const std::optional<PartOutline> o = outlineFromPicture(pictureOf(gtWheel, 0.0075f, 500, 420, 0.0008f, cutOut), 0.3, outlineLimits(), error);
        ASSERT_TRUE(o.has_value()) << error;
        EXPECT_EQ(200u, o->points.size());
        EXPECT_NEAR(kGtHeight, o->heightM, 0.002f);
        for (const PartOutline::Point& p : o->points) {
            EXPECT_TRUE(gtWheel(p.x - 0.003f * p.normalX, p.y - 0.003f * p.normalY + 0.0075f)) << p.x << " " << p.y << ": just inside";
            EXPECT_FALSE(gtWheel(p.x + 0.003f * p.normalX, p.y + 0.003f * p.normalY + 0.0075f)) << p.x << " " << p.y << ": just outside";
            EXPECT_NEAR(1.0f, std::hypot(p.normalX, p.normalY), 1e-4f);
        }
    }
}

TEST(OutlineFromPicture, UT40_APictureThatCantBeUsedIsRefused)
{
    std::string error;
    const auto refused = [&](const ColourPicture& p, const char* why, double widthM = 0.3) {
        error.clear();
        EXPECT_FALSE(outlineFromPicture(p, widthM, outlineLimits(), error).has_value());
        EXPECT_NE(std::string::npos, error.find(why)) << error;
    };
    const ColourPicture good = pictureOf(gtWheel, 0.0f, 500, 420, 0.0008f, false);
    refused(ColourPicture{}, "empty");
    ColourPicture torn = good;
    torn.rgba.pop_back();
    refused(torn, "empty");
    refused(good, "width", 0.0);
    refused(pictureOf([](float, float) { return false; }, 0, 200, 200, 0.001f, false), "No part");
    refused(pictureOf([](float, float) { return false; }, 0, 200, 200, 0.001f, true), "No part");
    refused(pictureOf([](float x, float) { return x > 0.0f; }, 0, 200, 200, 0.001f, true), "edge");
    refused(pictureOf([](float x, float y) { return std::fabs(x) > 0.02f && inRoundedRect(x, y, 0.08f, 0.05f, 0.01f); }, 0, 200, 200, 0.001f, true), "more than one");
    ColourPicture busy = good;
    for (std::size_t i = 0; i < busy.rgba.size(); i += 4) busy.rgba[i] = static_cast<uint8_t>((i / 4) * 37 % 256);
    refused(busy, "plain");
}

namespace
{
struct Case {
    const char* name;
    Shape shape;
    float middleY;
    double widthM;
};

void expectFoundWithinTenMillimetres(const Case& c)
{
    const Pose offsets[] = {
        {identityQuat(), {0, 0, 0}},
        {fromAxisAngle({0, 1, 0}, 0.15f), {0.06f, -0.04f, 0.05f}},
        {fromAxisAngle(Vec3{0.6f, 0, 0.8f}, -0.17f), {-0.07f, 0.05f, -0.06f}},
    };
    const PartOutline outline = outlineOf(c.shape, c.middleY, c.widthM);
    unsigned seed = 1;
    for (const Pose& offset : offsets) {
        Scene scene;
        scene.shape = around(c.shape, c.middleY);
        scene.part = {offset.orientation * usual().orientation, usual().position + offset.position};
        scene.seed = seed++;
        std::string error;
        const std::optional<FoundPart> found = findPart(outline, photograph(scene), searchAround(usual()), findLimits(), error);
        ASSERT_TRUE(found.has_value()) << c.name << " " << scene.seed << ": " << error;
        const float off = errorM(outline, scene.part, found->partInRig);
        std::printf("UT-40 %s, place %u: %.1f mm, %.0f %% matched, %.2f px\n", c.name, scene.seed, 1000 * off, 100 * found->matchedShare, found->meanErrorPx);
        EXPECT_LE(off, 0.010f) << c.name << " " << scene.seed;
    }
}
}  // namespace

TEST(FindPart, UT40_AWheelIsFoundWithinTenMillimetres) { expectFoundWithinTenMillimetres({"GT wheel", gtWheel, 0.0075f, 0.3}); }
TEST(FindPart, UT40_AButtonBoxIsFoundWithinTenMillimetres) { expectFoundWithinTenMillimetres({"button box", buttonBox, 0.0f, 0.22}); }

TEST(FindPart, UT40_APictureWithoutThePartIsNotFound)
{
    const PartOutline wheel = outlineOf(gtWheel, 0.0075f, 0.3);
    const PartOutline box = outlineOf(buttonBox, 0.0f, 0.22);
    for (unsigned seed = 1; seed <= 3; ++seed) {
        Scene scene;
        scene.seed = seed;
        const std::vector<CameraPicture> empty = photograph(scene);
        std::string error;
        EXPECT_FALSE(findPart(wheel, empty, searchAround(usual()), findLimits(), error).has_value()) << seed;
        EXPECT_NE(std::string::npos, error.find("wasn't found")) << error;
        EXPECT_FALSE(findPart(box, empty, searchAround(usual()), findLimits(), error).has_value()) << seed;
    }
}

TEST(FindPart, UT40_AnotherPartOrOneFarAwayIsNotFound)
{
    const PartOutline wheel = outlineOf(gtWheel, 0.0075f, 0.3);
    const PartOutline box = outlineOf(buttonBox, 0.0f, 0.22);
    // Another part where this one should be.
    Scene other;
    other.shape = buttonBox;
    other.part = usual();
    std::string error;
    EXPECT_FALSE(findPart(wheel, photograph(other), searchAround(usual()), findLimits(), error).has_value());
    // The part, but far outside the searched area.
    other.part.position.x += 0.35f;
    EXPECT_FALSE(findPart(box, photograph(other), searchAround(usual()), findLimits(), error).has_value());
}

TEST(FindPart, UT40_ARoundWheelsTurnDoesntMatter)
{
    const PartOutline outline = outlineOf(roundWheel, 0.0f, 0.32);
    Scene scene;
    scene.shape = roundWheel;
    scene.part = {fromAxisAngle({0, 1, 0}, 0.1f) * usual().orientation, usual().position + Vec3{0.03f, 0.02f, -0.03f}};
    std::string error;
    const std::optional<FoundPart> found = findPart(outline, photograph(scene), searchAround(usual()), findLimits(), error);
    ASSERT_TRUE(found.has_value()) << error;
    EXPECT_LE(length(found->partInRig.position - scene.part.position), 0.01f);
    const float tilt = std::acos(std::min(1.0f, dot(rotate(found->partInRig.orientation, {0, 0, 1}), rotate(scene.part.orientation, {0, 0, 1}))));
    EXPECT_LE(tilt * 0.16f, 0.01f) << "the rim's edge moves by this much";

    // The mask: a ring on the rim.
    const std::optional<Torus> ring = ringMask(outline, *found, 0.016f, 0.01f, error);
    ASSERT_TRUE(ring.has_value()) << error;
    EXPECT_NEAR(0.144f, ring->majorRadius, 0.002f);
    EXPECT_GT(dot(rotate(ring->pose.orientation, {0, 1, 0}), rotate(found->partInRig.orientation, {0, 0, 1})), 0.999f);
    EXPECT_FALSE(boxMask(outline, *found, 0.05f, 0.01f, error).has_value());
    EXPECT_NE(std::string::npos, error.find("box doesn't fit"));
}

TEST(FindPart, UT40_ABoxMaskCoversTheButtonBox)
{
    const PartOutline outline = outlineOf(buttonBox, 0.0f, 0.22);
    FoundPart found;
    found.partInRig = usual();
    std::string error;
    const std::optional<Box> box = boxMask(outline, found, 0.06f, 0.01f, error);
    ASSERT_TRUE(box.has_value()) << error;
    EXPECT_NEAR(0.11f, box->halfExtents.x, 0.001f);
    EXPECT_NEAR(0.07f, box->halfExtents.y, 0.001f);
    EXPECT_NEAR(0.03f, box->halfExtents.z, 1e-6f);
    const Vec3 front = transformPoint(box->pose, {0, 0, box->halfExtents.z});
    EXPECT_LE(length(front - usual().position), 1e-5f) << "its front is the part's front";
    EXPECT_FALSE(ringMask(outline, found, 0.01f, 0.01f, error).has_value());
    EXPECT_FALSE(boxMask(outline, found, 0.0f, 0.01f, error).has_value());
}

TEST(FindPart, UT40_UnusableInputIsRefused)
{
    const PartOutline outline = outlineOf(buttonBox, 0.0f, 0.22);
    Scene scene;
    scene.shape = buttonBox;
    scene.part = usual();
    const std::vector<CameraPicture> good = photograph(scene, 1);
    std::string error;
    EXPECT_FALSE(findPart(PartOutline{}, good, searchAround(usual()), findLimits(), error).has_value());
    EXPECT_FALSE(findPart(outline, {}, searchAround(usual()), findLimits(), error).has_value());
    std::vector<CameraPicture> torn = good;
    torn[0].grey.pop_back();
    EXPECT_FALSE(findPart(outline, torn, searchAround(usual()), findLimits(), error).has_value());
    EXPECT_FALSE(findPart(outline, good, PartSearch{}, findLimits(), error).has_value());
    EXPECT_FALSE(findPart(outline, good, searchAround(usual()), FindLimits{}, error).has_value());
    EXPECT_FALSE(error.empty());
}
