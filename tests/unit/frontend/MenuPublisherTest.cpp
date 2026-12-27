// UT-39, when the headset menu's picture is drawn and what the layer is told about it
// (src/frontend/HeadsetMenu/MenuPublisher.h; SR-19, SR-11, IF-12). Written from that header,
// PanelShare.h and the README, not from the .cpp file. The shared memory is a block in the
// test, read with the layer's own PanelShareReader; the picture only counts.
//
// Not covered: the real texture and drawing (MenuPictureWin, IT-18).

#include <gtest/gtest.h>

#include "MenuPublisher.h"
#include "PanelShare.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

using namespace srxr::frontend::menu;
using srxr::panel::PanelError;
using srxr::panel::PanelProcess;
using srxr::panel::PanelShareBlock;
using srxr::panel::PanelShareReader;
using srxr::panel::PanelShareStatus;
using srxr::panel::PanelShareWriter;

namespace
{
constexpr std::uint64_t kAdapter = 0x0000000100000abcull;

struct World {
    PanelShareBlock block{};
    bool exists = false;
    std::vector<PanelProcess> running;
};

class FakeOs : public srxr::panel::PanelShareOs
{
public:
    FakeOs(World& w, PanelProcess self) : m_world(w), m_self(self) { w.running.push_back(self); }
    PanelShareBlock* createBlock(PanelError&) noexcept override
    {
        m_world.exists = true;
        return &m_world.block;
    }
    const PanelShareBlock* openBlock(PanelError&) noexcept override { return m_world.exists ? &m_world.block : nullptr; }
    void closeBlock() noexcept override {}
    PanelProcess currentProcess() noexcept override { return m_self; }
    bool watchProcess(const PanelProcess& p, PanelError&) noexcept override
    {
        m_watched = p;
        return runs(p);
    }
    bool watchedProcessRunning() noexcept override { return runs(m_watched); }
    void stopWatching() noexcept override { m_watched = {}; }

private:
    bool runs(const PanelProcess& p) const { return std::find(m_world.running.begin(), m_world.running.end(), p) != m_world.running.end(); }
    World& m_world;
    PanelProcess m_self, m_watched;
};

struct CountingPicture : MenuPicture {
    struct Made {
        std::uint32_t id, width, height;
    };
    std::vector<Made> creates;
    std::vector<MenuView> draws;       // each draw that was asked for
    int failCreates = 0;               // the next so many fail
    std::vector<DrawResult> answers;   // the next draws'; then Drawn
    const World* world = nullptr;
    bool drawnWhileOpenOnAnotherTexture = false;

    bool create(std::uint32_t id, std::uint32_t width, std::uint32_t height, std::uint64_t& luid, std::string& error) override
    {
        creates.push_back({id, width, height});
        if (failCreates > 0) {
            --failCreates;
            error = "UT-39 no texture";
            return false;
        }
        luid = kAdapter;
        return true;
    }
    DrawResult draw(const MenuView& view, std::string& error) override
    {
        draws.push_back(view);
        if (answers.empty()) return DrawResult::Drawn;
        const DrawResult result = answers.front();
        answers.erase(answers.begin());
        if (result == DrawResult::Failed) error = "UT-39 the texture is gone";
        return result;
    }
};

MenuView viewOf(const std::string& text)
{
    MenuView view;
    view.message.text = text;
    return view;
}

class MenuPublisherTest : public ::testing::Test
{
protected:
    static MenuSettings settings()
    {
        MenuSettings s;
        s.distanceMeters = 1.5;
        s.belowEyeMeters = -0.25;
        s.widthMeters = 0.75;
        s.pictureWidthPixels = 800;
        s.pictureHeightPixels = 600;
        return s;
    }

    World world;
    FakeOs launcherOs{world, {100, 1}};
    FakeOs gameOs{world, {300, 3}};
    PanelShareWriter writer{launcherOs};
    CountingPicture picture;
    MenuPublisher publisher{writer, picture, settings()};
    PanelShareReader reader{gameOs, 0};
    std::int64_t now = 0;
    std::string error;

    srxr::panel::PanelState read()
    {
        EXPECT_EQ(PanelShareStatus::Ready, reader.read(++now)) << reader.error();
        return reader.state();
    }
    std::uint32_t publishes() const { return world.block.sequence.load() / 2; }
    void startOk() { ASSERT_TRUE(publisher.start(error)) << error; }
};
}  // namespace

TEST_F(MenuPublisherTest, UT39_StartAnnouncesTheTextureWithTheMenuClosed)
{
    startOk();
    const auto state = read();
    EXPECT_FALSE(state.content.open);
    EXPECT_EQ(1u, state.content.textureId);
    EXPECT_EQ(0u, state.content.pictureNumber);
    EXPECT_EQ(800u, state.content.widthPixels);
    EXPECT_EQ(600u, state.content.heightPixels);
    EXPECT_EQ(1.5f, state.content.distanceM);
    EXPECT_EQ(-0.25f, state.content.belowEyeM);
    EXPECT_EQ(0.75f, state.content.widthM);
    EXPECT_EQ(kAdapter, state.content.adapterLuid);
    ASSERT_EQ(1u, picture.creates.size());
    EXPECT_EQ(1u, picture.creates[0].id);
    EXPECT_EQ(800u, picture.creates[0].width);
    EXPECT_EQ(600u, picture.creates[0].height);
    EXPECT_TRUE(picture.draws.empty());
}

TEST_F(MenuPublisherTest, UT39_TheFirstPictureAndTheOpeningArePublishedTogether)
{
    startOk();
    const std::uint32_t before = publishes();
    ASSERT_TRUE(publisher.show(viewOf("a"), error)) << error;
    EXPECT_EQ(before + 1, publishes());
    const auto state = read();
    EXPECT_TRUE(state.content.open);
    EXPECT_EQ(1u, state.content.pictureNumber);
    EXPECT_EQ(1u, state.content.textureId);
    EXPECT_EQ(1u, picture.creates.size());
    ASSERT_EQ(1u, picture.draws.size());
    EXPECT_TRUE(viewOf("a") == picture.draws[0]);
}

TEST_F(MenuPublisherTest, UT39_OnlyAChangedViewIsDrawn)
{
    startOk();
    for (int i = 0; i < 5; ++i) ASSERT_TRUE(publisher.show(viewOf("a"), error));
    EXPECT_EQ(1u, picture.draws.size());
    EXPECT_EQ(1u, read().content.pictureNumber);
    ASSERT_TRUE(publisher.show(viewOf("b"), error));
    EXPECT_EQ(2u, picture.draws.size());
    const auto state = read();
    EXPECT_EQ(2u, state.content.pictureNumber);
    EXPECT_EQ(1u, state.openCount);
}

TEST_F(MenuPublisherTest, UT39_ABusyPictureIsDrawnAtTheNextCall)
{
    startOk();
    picture.answers = {MenuPicture::DrawResult::Busy};
    ASSERT_TRUE(publisher.show(viewOf("a"), error)) << error;
    EXPECT_FALSE(read().content.open) << "never open without its first picture";
    ASSERT_TRUE(publisher.show(viewOf("a"), error));
    EXPECT_TRUE(read().content.open);
    EXPECT_EQ(1u, read().content.pictureNumber);

    picture.answers = {MenuPicture::DrawResult::Busy, MenuPicture::DrawResult::Busy};
    for (int i = 0; i < 2; ++i) {
        ASSERT_TRUE(publisher.show(viewOf("b"), error));
        EXPECT_TRUE(read().content.open);
        EXPECT_EQ(1u, read().content.pictureNumber) << "the last picture stays";
    }
    ASSERT_TRUE(publisher.show(viewOf("b"), error));
    EXPECT_EQ(2u, read().content.pictureNumber);
    EXPECT_TRUE(viewOf("b") == picture.draws.back());
    EXPECT_EQ(1u, picture.creates.size());
}

TEST_F(MenuPublisherTest, UT39_AFailedTextureIsReplacedOnceUnderANewId)
{
    startOk();
    ASSERT_TRUE(publisher.show(viewOf("a"), error));
    picture.answers = {MenuPicture::DrawResult::Failed};
    ASSERT_TRUE(publisher.show(viewOf("b"), error)) << error;
    const auto state = read();
    EXPECT_TRUE(state.content.open);
    EXPECT_EQ(2u, state.content.textureId);
    EXPECT_GT(state.content.pictureNumber, 1u);
    ASSERT_EQ(2u, picture.creates.size());
    EXPECT_EQ(2u, picture.creates[1].id);
    EXPECT_TRUE(viewOf("b") == picture.draws.back());
    EXPECT_EQ(1u, state.openCount) << "still the same opening";
}

TEST_F(MenuPublisherTest, UT39_ASecondFailureClosesTheMenuWithTheCause)
{
    startOk();
    ASSERT_TRUE(publisher.show(viewOf("a"), error));
    picture.answers = {MenuPicture::DrawResult::Failed, MenuPicture::DrawResult::Failed};
    error.clear();
    EXPECT_FALSE(publisher.show(viewOf("b"), error));
    EXPECT_NE(std::string::npos, error.find("UT-39 the texture is gone")) << error;
    EXPECT_FALSE(read().content.open);
    EXPECT_EQ(2u, picture.creates.size());

    // It works again: the next opening uses another new id, never one given before.
    error.clear();
    ASSERT_TRUE(publisher.show(viewOf("b"), error)) << error;
    EXPECT_TRUE(read().content.open);
    for (std::size_t i = 1; i < picture.creates.size(); ++i) EXPECT_GT(picture.creates[i].id, picture.creates[i - 1].id);
    EXPECT_EQ(picture.creates.back().id, read().content.textureId);
}

TEST_F(MenuPublisherTest, UT39_NoTextureAtTheStartIsTriedAgainAtTheFirstOpening)
{
    picture.failCreates = 1;
    EXPECT_FALSE(publisher.start(error));
    EXPECT_NE(std::string::npos, error.find("UT-39 no texture")) << error;
    auto state = read();  // the layer knows the launcher all the same
    EXPECT_FALSE(state.content.open);
    EXPECT_EQ(0u, state.content.pictureNumber);

    error.clear();
    ASSERT_TRUE(publisher.show(viewOf("a"), error)) << error;
    state = read();
    EXPECT_TRUE(state.content.open);
    EXPECT_EQ(2u, state.content.textureId);
    EXPECT_EQ(1u, picture.draws.size());
}

TEST_F(MenuPublisherTest, UT39_WithoutATextureTheMenuStaysClosed)
{
    picture.failCreates = 3;
    EXPECT_FALSE(publisher.start(error));
    for (int i = 0; i < 2; ++i) {
        error.clear();
        EXPECT_FALSE(publisher.show(viewOf("a"), error));
        EXPECT_FALSE(error.empty());
        EXPECT_FALSE(read().content.open);
    }
    EXPECT_TRUE(picture.draws.empty());
}

TEST_F(MenuPublisherTest, UT39_HidingKeepsTheTextureForTheNextOpening)
{
    startOk();
    ASSERT_TRUE(publisher.show(viewOf("a"), error));
    publisher.hide();
    EXPECT_FALSE(read().content.open);
    EXPECT_EQ(1u, read().content.textureId);
    ASSERT_TRUE(publisher.show(viewOf("b"), error)) << error;
    const auto state = read();
    EXPECT_TRUE(state.content.open);
    EXPECT_EQ(1u, state.content.textureId);
    EXPECT_EQ(2u, state.openCount);
    EXPECT_EQ(1u, picture.creates.size());
    EXPECT_TRUE(viewOf("b") == picture.draws.back());

    publisher.stop();
    EXPECT_NE(PanelShareStatus::Ready, reader.read(++now)) << "no launcher any more";
}

TEST_F(MenuPublisherTest, UT39_WhileAnotherLauncherHasTheBlockTheMenuStaysClosed)
{
    FakeOs otherOs{world, {200, 2}};
    PanelShareWriter other{otherOs};
    PanelError why;
    ASSERT_TRUE(other.start(why));
    srxr::panel::PanelContent content;
    content.widthPixels = 1024;
    content.heightPixels = 768;
    content.distanceM = 1.0f;
    content.widthM = 1.0f;
    ASSERT_TRUE(other.publish(content, why)) << why.text;

    EXPECT_FALSE(publisher.start(error));
    EXPECT_FALSE(error.empty());
    error.clear();
    EXPECT_FALSE(publisher.show(viewOf("a"), error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(200u, read().launcher.pid) << "the other one's block is untouched";
    EXPECT_FALSE(read().content.open);

    other.stop();
    world.running.erase(std::remove(world.running.begin(), world.running.end(), PanelProcess{200, 2}), world.running.end());
    ASSERT_TRUE(publisher.show(viewOf("a"), error)) << error;
    EXPECT_EQ(100u, read().launcher.pid);
    EXPECT_TRUE(read().content.open);
}
