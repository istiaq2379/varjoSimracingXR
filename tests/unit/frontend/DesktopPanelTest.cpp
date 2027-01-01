// UT-45, the Windows desktop as a panel in the headset (src/frontend/HeadsetMenu/DesktopPanel.h;
// M12b, SR-19, SR-14, IF-12). Written from that header and PanelShare.h. The shared memory is a
// block in the test, read with the layer's own PanelShareReader; the picture only answers.
//
// Not covered: capturing and drawing (DesktopPictureWin, IT-21).

#include <gtest/gtest.h>

#include "DesktopPanel.h"
#include "PanelShare.h"

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace srxr::frontend::menu;
namespace panel = srxr::panel;

namespace
{
panel::PanelShareBlock gBlock;

class Os : public panel::PanelShareOs
{
public:
    panel::PanelShareBlock* createBlock(panel::PanelError&) noexcept override { return &gBlock; }
    const panel::PanelShareBlock* openBlock(panel::PanelError&) noexcept override { return &gBlock; }
    void closeBlock() noexcept override {}
    panel::PanelProcess currentProcess() noexcept override { return {100, 1}; }
    bool watchProcess(const panel::PanelProcess&, panel::PanelError&) noexcept override { return true; }
    bool watchedProcessRunning() noexcept override { return true; }
    void stopWatching() noexcept override {}
};

struct FakePicture : DesktopPicture {
    PixelSize desktop{2560, 1440};
    bool canOpen = true, canCreate = true, captures = false;
    int opens = 0, draws = 0;
    std::vector<PixelSize> creates;
    std::vector<std::uint32_t> ids;
    Result answer = Result::Drawn;

    bool open(std::uint32_t, PixelSize& size, std::string& error) override
    {
        ++opens;
        size = desktop;
        captures = canOpen;
        if (!canOpen) error = "UT-45 no monitor";
        return canOpen;
    }
    void close() override { captures = false; }
    bool create(std::uint32_t id, PixelSize size, std::uint64_t& luid, std::string& error) override
    {
        luid = 7;
        creates.push_back(size);
        ids.push_back(id);
        if (!canCreate) error = "UT-45 no texture";
        return canCreate;
    }
    Result draw(std::string& error) override
    {
        ++draws;
        if (answer == Result::Failed) error = "UT-45 the texture is gone";
        return answer;
    }
};

class DesktopPublisherTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        gBlock.magic = gBlock.version = gBlock.size = gBlock.sequence = gBlock.launcherPid = 0;
        gBlock.flags = gBlock.openCount = gBlock.textureId = gBlock.pictureNumber = 0;
    }
    panel::PanelContent read()
    {
        EXPECT_EQ(panel::PanelShareStatus::Ready, reader.read(++now)) << reader.error();
        return reader.state().content;
    }
    Os launcherOs, gameOs;
    panel::PanelShareWriter writer{launcherOs};
    panel::PanelShareReader reader{gameOs, 0};
    FakePicture picture;
    DesktopPublisher desktop{writer, picture, DesktopSettings{}};
    std::int64_t now = 0;
    std::string error;
};
}  // namespace

TEST_F(DesktopPublisherTest, UT45_OnDrawsAtItsPaceAndOffCapturesNothing)
{
    EXPECT_TRUE(desktop.update(0, false, error));
    EXPECT_EQ(0, picture.opens) << "nothing is captured until it is asked for";
    ASSERT_TRUE(desktop.turnOn(error)) << error;
    ASSERT_TRUE(desktop.update(1000, false, error)) << error;
    const panel::PanelContent first = read();
    EXPECT_TRUE(first.open);
    EXPECT_EQ(2048u, first.widthPixels);
    EXPECT_EQ(1152u, first.heightPixels);
    EXPECT_EQ(1.4f, first.widthM);
    EXPECT_GE(first.textureId, DesktopPublisher::kFirstTextureId) << "never one of the menu's";

    for (int ms = 1000; ms < 2000; ms += 5) ASSERT_TRUE(desktop.update(ms, false, error));
    EXPECT_LE(picture.draws, 31);
    EXPECT_GE(picture.draws, 25);
    EXPECT_NE(first.pictureNumber, read().pictureNumber);

    picture.answer = DesktopPicture::Result::Same;
    const std::uint32_t sequence = gBlock.sequence;
    for (int ms = 2000; ms < 3000; ms += 5) ASSERT_TRUE(desktop.update(ms, false, error));
    EXPECT_EQ(sequence, gBlock.sequence.load()) << "a still desktop costs the layer nothing";

    desktop.turnOff();
    EXPECT_FALSE(read().open);
    EXPECT_FALSE(picture.captures);
    const int draws = picture.draws;
    desktop.update(4000, false, error);
    EXPECT_EQ(draws, picture.draws);
}

TEST_F(DesktopPublisherTest, UT45_TheMenuCoversItAndItComesBack)
{
    ASSERT_TRUE(desktop.turnOn(error));
    desktop.update(0, false, error);
    const panel::PanelContent ours = read();
    picture.answer = DesktopPicture::Result::Same;

    panel::PanelContent menu = ours;  // the menu's publisher takes the panel
    menu.textureId = 1;
    menu.pictureNumber = 1;
    panel::PanelError why;
    ASSERT_TRUE(writer.publish(menu, why));
    desktop.update(1000, true, error);
    EXPECT_EQ(1u, read().textureId);
    menu.open = false;
    ASSERT_TRUE(writer.publish(menu, why));
    desktop.update(2000, false, error);
    EXPECT_TRUE(read().open);
    EXPECT_EQ(ours.textureId, read().textureId) << "a desktop that didn't change comes back too";

    ASSERT_TRUE(writer.publish(menu, why));
    desktop.update(3000, true, error);
    const std::uint32_t sequence = gBlock.sequence;
    desktop.turnOff();
    EXPECT_EQ(sequence, gBlock.sequence.load()) << "the block is the menu's now";
}

TEST_F(DesktopPublisherTest, UT45_AnOldDesktopIsNeverShownAgain)
{
    ASSERT_TRUE(desktop.turnOn(error));
    desktop.update(0, false, error);
    desktop.turnOff();
    picture.answer = DesktopPicture::Result::Same;  // no frame has come yet
    ASSERT_TRUE(desktop.turnOn(error));
    desktop.update(1000, false, error);
    EXPECT_FALSE(read().open);
    picture.answer = DesktopPicture::Result::Drawn;
    desktop.update(1010, false, error);
    EXPECT_TRUE(read().open);
    EXPECT_EQ(1u, picture.creates.size()) << "the texture is used again";
}

TEST_F(DesktopPublisherTest, UT45_ALostCaptureIsOpenedAgainInItsNewSize)
{
    ASSERT_TRUE(desktop.turnOn(error));
    desktop.update(0, false, error);
    picture.answer = DesktopPicture::Result::Lost;
    picture.canOpen = false;  // the lock screen
    EXPECT_TRUE(desktop.update(1000, false, error));
    picture.answer = DesktopPicture::Result::Drawn;
    for (int ms = 1005; ms < 4000; ms += 5) ASSERT_TRUE(desktop.update(ms, false, error));
    EXPECT_LE(picture.opens, 8);
    EXPECT_TRUE(read().open) << "the last picture stays";
    picture.canOpen = true;
    picture.desktop = {1080, 1920};
    for (int ms = 4000; ms < 5000; ms += 5) ASSERT_TRUE(desktop.update(ms, false, error));
    EXPECT_EQ(1080u, read().widthPixels);
    EXPECT_EQ(1920u, read().heightPixels);
    ASSERT_EQ(2u, picture.ids.size());
    EXPECT_NE(picture.ids[0], picture.ids[1]);
}

TEST_F(DesktopPublisherTest, UT45_FailuresSayWhyAndTurnItOff)
{
    picture.canOpen = false;
    EXPECT_FALSE(desktop.turnOn(error));
    EXPECT_EQ("UT-45 no monitor", error);
    EXPECT_FALSE(desktop.isOn());

    picture.canOpen = true;
    ASSERT_TRUE(desktop.turnOn(error));
    desktop.update(0, false, error);
    picture.answer = DesktopPicture::Result::Failed;
    EXPECT_FALSE(desktop.update(1000, false, error));
    EXPECT_EQ("UT-45 the texture is gone", error);
    EXPECT_EQ(2u, picture.creates.size()) << "a new texture was tried once";
    EXPECT_FALSE(desktop.isOn());
    EXPECT_FALSE(picture.captures);
    EXPECT_FALSE(read().open);

    picture.answer = DesktopPicture::Result::Drawn;
    picture.canCreate = false;
    ASSERT_TRUE(desktop.turnOn(error));
    EXPECT_FALSE(desktop.update(2000, false, error));
    EXPECT_EQ("UT-45 no texture", error);
}

TEST(DesktopPictureSize, UT45_KeepsTheShapeWithinThePanelsLimits)
{
    EXPECT_EQ((PixelSize{1920, 1080}), panelPictureSize({1920, 1080}, 2048));
    EXPECT_EQ((PixelSize{2048, 1152}), panelPictureSize({3840, 2160}, 2048));
    EXPECT_EQ((PixelSize{1152, 2048}), panelPictureSize({2160, 3840}, 2048));
    EXPECT_EQ((PixelSize{1024, 288}), panelPictureSize({5120, 1440}, 1024));
    EXPECT_EQ((PixelSize{1024, 256}), panelPictureSize({7680, 1440}, 1024));
    EXPECT_EQ((PixelSize{0, 0}), panelPictureSize({0, 1080}, 2048));
}

TEST(DesktopPictureSize, UT45_ATurnedMonitorIsShownUpright)
{
    using Corner = std::array<float, 2>;
    EXPECT_EQ((Corner{0, 0}), cornersOf(0)[0]);
    // Turned a quarter clockwise, the captured picture's bottom left is the desktop's top left.
    EXPECT_EQ((Corner{0, 1}), cornersOf(1)[0]);
    EXPECT_EQ((Corner{0, 0}), cornersOf(1)[1]);
    EXPECT_EQ((Corner{1, 1}), cornersOf(2)[0]);
    EXPECT_EQ((Corner{1, 0}), cornersOf(3)[0]);
}

TEST(DesktopPointer, UT45_EveryKindOfPointer)
{
    const auto pixel = [](const PointerPicture& p, std::uint32_t x, std::uint32_t y) {
        const std::uint8_t* c = &p.rgba[(y * p.size.width + x) * 4];
        return std::vector<int>{c[0], c[1], c[2], c[3]};
    };
    using Rgba = std::vector<int>;
    const Rgba none{0, 0, 0, 0}, black{0, 0, 0, 255}, white{255, 255, 255, 255};

    // 4 x 1: black, white, nothing, inverts. AND 0011, XOR 0101.
    const PointerPicture mono = pointerPicture(PointerKind::Monochrome, 4, 2, 2, {0x30, 0, 0x50, 0});
    ASSERT_EQ((PixelSize{4, 1}), mono.size);
    EXPECT_EQ(black, pixel(mono, 0, 0));
    EXPECT_EQ(white, pixel(mono, 1, 0));
    EXPECT_EQ(black, pixel(mono, 2, 0)) << "the edge beside a pixel that inverts";
    EXPECT_EQ(white, pixel(mono, 3, 0));

    const PointerPicture color = pointerPicture(PointerKind::Color, 1, 1, 4, {1, 2, 3, 128});
    EXPECT_EQ((Rgba{3, 2, 1, 128}), pixel(color, 0, 0));

    const PointerPicture masked =
        pointerPicture(PointerKind::MaskedColor, 4, 1, 16, {1, 2, 3, 0, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255, 255});
    EXPECT_EQ((Rgba{3, 2, 1, 255}), pixel(masked, 0, 0));
    EXPECT_EQ(none, pixel(masked, 1, 0));
    EXPECT_EQ(black, pixel(masked, 2, 0));
    EXPECT_EQ(white, pixel(masked, 3, 0));

    EXPECT_TRUE(pointerPicture(PointerKind::Color, 2, 2, 8, std::vector<std::uint8_t>(15)).rgba.empty());
    EXPECT_TRUE(pointerPicture(PointerKind::Color, 2, 2, 7, std::vector<std::uint8_t>(99)).rgba.empty());
    EXPECT_TRUE(pointerPicture(PointerKind::Color, 0xffffffffu, 1, 0xffffffffu, {}).rgba.empty());
    EXPECT_TRUE(pointerPicture(PointerKind::Monochrome, 8, 1, 1, {0}).rgba.empty());
}

TEST(DesktopConfigFile, UT45_TheSectionAndItsMistakes)
{
    std::ifstream file(SRXR_UT39_REPO_ROOT "/config/launcher.json");
    const std::string shipped((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const DesktopConfig config = parseDesktopConfig(shipped);
    EXPECT_FALSE(config.sectionMissing);
    EXPECT_TRUE(config.problems.empty());
    const DesktopSettings builtIn;
    EXPECT_EQ(builtIn.widthMeters, config.settings.widthMeters);
    EXPECT_EQ(builtIn.framesPerSecond, config.settings.framesPerSecond);

    EXPECT_TRUE(parseDesktopConfig("{}").sectionMissing);
    EXPECT_EQ(1u, parseDesktopConfig("{").problems.size());
    EXPECT_EQ(1u, parseDesktopConfig(R"({"desktopPanel": 3})").problems.size());
    const DesktopConfig bad =
        parseDesktopConfig(R"({"desktopPanel": {"monitor": 2, "framesPerSecond": 0, "widthMeters": "x", "pictureWidthPixels": 300.5, "size": 1}})");
    EXPECT_EQ(2u, bad.settings.monitor);
    EXPECT_EQ(builtIn.framesPerSecond, bad.settings.framesPerSecond);
    ASSERT_EQ(4u, bad.problems.size());
    EXPECT_NE(std::string::npos, bad.problems[0].find("desktopPanel.size"));
}
