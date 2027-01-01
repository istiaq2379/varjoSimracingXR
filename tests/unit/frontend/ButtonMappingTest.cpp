// UT-37 ButtonMapping (M8c; SR-18, IF-11), written from ButtonMapping.h and input.schema.json:
// what is mapped, what counts as a press, and that one input never has two actions.

#include <gtest/gtest.h>

#include "ButtonMapping.h"
#include "EmbeddedConfig.h"

#include <chrono>
#include <map>
#include <set>

namespace
{
using namespace srxr::frontend::buttons;
namespace cfg = srxr::config;
namespace recenter = srxr::frontend::recenter;
using cfg::Binding;
using cfg::InputAction;

constexpr std::uint32_t kCtrl = 0x11, kF5 = 0x74, kF6 = 0x75;

Binding key(InputAction action, const std::string& text) { return {action, {}, text, {}, 0}; }
Binding button(InputAction action, const std::string& device, int number) { return {action, {}, {}, device, number}; }

struct FakeInputs final : ButtonInputs {
    struct State {
        ButtonStates buttons;
        bool answers = true;
    };
    std::vector<std::string> connected{"Wheel", "Box"};
    std::map<std::string, State> states;
    std::set<std::uint32_t> keys;
    std::string front = "IRACINGSIM64DX11.EXE";
    int lists = 0, keyLooks = 0;
    std::vector<std::string> opened;
    bool opens = true;

    struct FakeController final : Controller {
        explicit FakeController(State& s) : state(s) {}
        State& state;
        bool read(ButtonStates& out, std::string& error) override
        {
            out = state.buttons;
            if (!state.answers) error = "unplugged";
            return state.answers;
        }
    };
    std::vector<std::string> list(std::string&) override
    {
        ++lists;
        return connected;
    }
    std::unique_ptr<Controller> open(std::size_t index, std::string& error) override
    {
        if (!opens) {
            error = "busy";
            return nullptr;
        }
        const std::string name = distinctNames(connected).at(index);
        opened.push_back(name);
        return std::make_unique<FakeController>(states[name]);
    }
    bool keyDown(std::uint32_t vk) override
    {
        ++keyLooks;
        return keys.count(vk) != 0;
    }
    std::string frontProcess() override { return front; }
    void wait(int ms) override { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
};

class ButtonMappingTest : public ::testing::Test
{
protected:
    FakeInputs inputs;
    ButtonListener listener{inputs};
    std::int64_t now = 0;

    ListenSettings settings(const std::vector<Binding>& actions, bool learn = false)
    {
        const Mapping mapping = makeMapping(actions, {});
        EXPECT_TRUE(mapping.problems.empty());
        return {mapping.inputs, {"iRacingSim64DX11.exe"}, 5, learn};
    }
    // The actions of one look, as "recenter cabin".
    std::string look()
    {
        now += 5000000;
        std::string text;
        for (const Binding& b : listener.step(now)) text += (text.empty() ? "" : " ") + std::string(cfg::toString(b.action));
        return text;
    }
};

TEST_F(ButtonMappingTest, UT37_AButtonTriggersItsActionOncePerPress)
{
    listener.use(settings({button(InputAction::Recenter, "Wheel", 7), button(InputAction::Cabin, "Box", 7)}));
    EXPECT_EQ("", look());
    inputs.states["Wheel"].buttons.set(6);
    EXPECT_EQ("recenter", look());
    EXPECT_EQ("", look());  // held
    inputs.states["Wheel"].buttons.reset();
    EXPECT_EQ("", look());
    inputs.states["Wheel"].buttons.set(6);
    inputs.states["Box"].buttons.set(6);
    EXPECT_EQ("recenter cabin", look());
    inputs.states["Wheel"].buttons.set(5);  // not mapped
    EXPECT_EQ("", look());
}

TEST_F(ButtonMappingTest, UT37_ASwitchThatIsAlreadyOnIsNotAPress)
{
    inputs.states["Box"].buttons.set(0);
    listener.use(settings({button(InputAction::AllMasks, "Box", 1)}));
    EXPECT_EQ("", look());
    EXPECT_EQ("", look());
}

TEST_F(ButtonMappingTest, UT37_KeysNeedExactlyTheirModifiersAndAGameInFront)
{
    listener.use(settings({key(InputAction::Cabin, "F5"), key(InputAction::Wheel, "Ctrl+F5"), key(InputAction::Outline, "F6")}));
    EXPECT_EQ("", look());
    inputs.keys = {kF5};
    EXPECT_EQ("cabin", look());
    inputs.keys = {};
    look();
    inputs.keys = {kCtrl, kF5};
    EXPECT_EQ("wheel", look());
    inputs.keys = {kF5};  // Ctrl let go first
    EXPECT_EQ("", look());

    inputs.keys = {};
    look();
    inputs.front = "notepad.exe";
    inputs.keyLooks = 0;
    look();
    inputs.keys = {kF6};
    EXPECT_EQ("", look());
    EXPECT_EQ(0, inputs.keyLooks);  // other programs' keys aren't even looked at
    inputs.front = "iRacingSim64DX11.exe";
    EXPECT_EQ("", look());  // still down from before
    inputs.keys = {};
    look();
    inputs.keys = {kF6};
    EXPECT_EQ("outline", look());
}

TEST_F(ButtonMappingTest, UT37_OneInputNeverHasTwoActions)
{
    recenter::Hotkey home;
    std::string error;
    ASSERT_TRUE(recenter::parseHotkey("Ctrl+Alt+Home", home, error));
    const Mapping mapping = makeMapping({key(InputAction::Cabin, "alt+ctrl+home"), key(InputAction::Cabin, "Ctrl+F5"), key(InputAction::Wheel, "ctrl + f5"),
                                         button(InputAction::Cabin, "Wheel", 1), button(InputAction::Wheel, "Wheel", 1), key(InputAction::Wheel, "Foo")},
                                        {{home, "the recenter key"}});
    ASSERT_EQ(2u, mapping.inputs.size());
    ASSERT_EQ(4u, mapping.problems.size());
    EXPECT_NE(std::string::npos, mapping.problems[0].find("the recenter key")) << mapping.problems[0];
    EXPECT_NE(std::string::npos, mapping.problems[1].find("cabin")) << mapping.problems[1];
    EXPECT_NE(std::string::npos, mapping.problems[2].find("button 1 of Wheel")) << mapping.problems[2];
    EXPECT_NE(std::string::npos, mapping.problems[3].find("Foo")) << mapping.problems[3];
}

TEST_F(ButtonMappingTest, UT37_AChangedMappingWorksAtOnce)
{
    listener.use(settings({button(InputAction::Cabin, "Wheel", 1)}));
    look();
    listener.use(settings({button(InputAction::Wheel, "Wheel", 1)}));
    look();
    inputs.states["Wheel"].buttons.set(0);
    EXPECT_EQ("wheel", look());
    listener.use(settings({}));
    inputs.states["Wheel"].buttons.reset();
    look();
    inputs.states["Wheel"].buttons.set(0);
    EXPECT_EQ("", look());
}

TEST_F(ButtonMappingTest, UT37_OnlyMappedControllersAreOpened)
{
    listener.use(settings({button(InputAction::Cabin, "Box", 1)}));
    look();
    look();
    EXPECT_EQ(std::vector<std::string>{"Box"}, inputs.opened);
    EXPECT_EQ(1, inputs.lists);
}

TEST_F(ButtonMappingTest, UT37_AnUnpluggedControllerComesBack)
{
    listener.use(settings({button(InputAction::Cabin, "Box", 1), button(InputAction::Wheel, "Box", 2)}));
    inputs.connected = {"Wheel"};
    look();
    ASSERT_EQ(1u, listener.status().missing.size());
    EXPECT_EQ("Box: not connected", listener.status().missing[0]);
    inputs.connected = {"Wheel", "Box"};
    look();
    EXPECT_EQ(1, inputs.lists);  // not at every look
    now += ButtonListener::kRetryNs;
    look();
    look();
    EXPECT_TRUE(listener.status().missing.empty());

    inputs.states["Box"].answers = false;
    look();
    ASSERT_EQ(1u, listener.status().missing.size());
    EXPECT_EQ("Box: unplugged", listener.status().missing[0]);
    inputs.states["Box"].answers = true;
    inputs.states["Box"].buttons.set(0);
    now += ButtonListener::kRetryNs;
    EXPECT_EQ("", look());  // down when it came back
    inputs.states["Box"].buttons.set(1);
    EXPECT_EQ("wheel", look());
}

TEST_F(ButtonMappingTest, UT37_ABusyControllerIsNamed)
{
    inputs.opens = false;
    listener.use(settings({button(InputAction::Cabin, "Box", 1)}));
    look();
    ASSERT_EQ(1u, listener.status().missing.size());
    EXPECT_EQ("Box: busy", listener.status().missing[0]);
}

TEST_F(ButtonMappingTest, UT37_TwoControllersOfOneName)
{
    EXPECT_EQ((std::vector<std::string>{"Box", "Wheel", "Box #2", "Box #3"}), distinctNames({"Box", "Wheel", "Box", "Box"}));
    inputs.connected = {"Box", "Box"};
    listener.use(settings({button(InputAction::Cabin, "Box", 1), button(InputAction::Wheel, "Box #2", 1)}));
    look();
    inputs.states["Box #2"].buttons.set(0);
    EXPECT_EQ("wheel", look());
}

TEST_F(ButtonMappingTest, UT37_TheOneLeftOfTwoWithOneNameActsOnce)
{
    inputs.connected = {"Box", "Box"};
    listener.use(settings({button(InputAction::Cabin, "Box", 1), button(InputAction::Wheel, "Box #2", 1)}));
    look();
    // The first is unplugged: Windows now lists the second as "Box".
    inputs.states["Box"].answers = false;
    look();
    inputs.connected = {"Box"};
    inputs.states["Box"].answers = true;
    now += ButtonListener::kRetryNs;
    look();
    inputs.states["Box #2"].buttons.set(0);  // as it was opened before
    EXPECT_EQ("", look());
    inputs.states["Box"].buttons.set(0);
    EXPECT_EQ("cabin", look());
}

TEST_F(ButtonMappingTest, UT37_LearningReportsTheButtonAndDoesNothingElse)
{
    const std::vector<Binding> actions{button(InputAction::Cabin, "Wheel", 1)};
    listener.use(settings(actions, true));
    inputs.states["Box"].buttons.set(3);  // a switch that is on
    look();
    EXPECT_FALSE(listener.takeLearned().has_value());
    inputs.states["Wheel"].buttons.set(0);
    EXPECT_EQ("", look());
    const std::optional<LearnedButton> learned = listener.takeLearned();
    ASSERT_TRUE(learned.has_value());
    EXPECT_EQ("Wheel", learned->device);
    EXPECT_EQ(1, learned->button);
    EXPECT_FALSE(listener.takeLearned().has_value());
    listener.use(settings(actions));
    EXPECT_EQ("", look());  // still held
}

TEST_F(ButtonMappingTest, UT37_LearningAKeyOnlyWhenAskedFor)
{
    ListenSettings learn = settings({key(InputAction::Cabin, "F6")}, true);
    inputs.front = "SimRacingXR_Launcher.exe";
    listener.use(learn);
    look();
    inputs.keys = {kF5};
    EXPECT_EQ("", look());
    EXPECT_FALSE(listener.takeLearned().has_value()) << "a button is asked for, not a key";

    learn.learnKeys = true;
    listener.use(learn);
    look();
    EXPECT_FALSE(listener.takeLearned().has_value()) << "F5 was down before";
    inputs.keys = {};
    look();
    inputs.keys = {kCtrl};
    look();
    EXPECT_FALSE(listener.takeLearned().has_value()) << "Ctrl alone isn't a key";
    inputs.keys = {kCtrl, kF6};
    EXPECT_EQ("", look());
    const std::optional<LearnedButton> learned = listener.takeLearned();
    ASSERT_TRUE(learned.has_value());
    EXPECT_EQ("Ctrl+F6", learned->key);
    EXPECT_EQ("", learned->device);
    look();
    EXPECT_FALSE(listener.takeLearned().has_value()) << "still held";
    inputs.keys = {0x20};
    look();
    EXPECT_FALSE(listener.takeLearned().has_value()) << "Space works the launcher's window";
    inputs.states["Box"].buttons.set(4);
    look();
    EXPECT_EQ(5, listener.takeLearned().value_or(LearnedButton{}).button);
}

TEST_F(ButtonMappingTest, UT37_SettingAndRemovingTheInputsOfOneAction)
{
    Binding gloves = button(InputAction::Mask, "Box", 2);
    gloves.mask = "gloves";
    Binding rim = gloves;
    rim.mask = "rim";
    std::vector<Binding> actions{key(InputAction::Cabin, "F5"), gloves};
    std::string error;
    EXPECT_FALSE(addInput(actions, rim, {}, error));
    EXPECT_NE(std::string::npos, error.find("already used for mask gloves")) << error;
    EXPECT_FALSE(addInput(actions, gloves, {}, error)) << "the same again";
    EXPECT_FALSE(addInput(actions, key(InputAction::Desktop, "F6"), {{{0, kF6}, "the recenter key"}}, error));
    EXPECT_NE(std::string::npos, error.find("the recenter key")) << error;
    EXPECT_EQ(2u, actions.size());

    gloves.device.clear();
    gloves.button = 0;
    gloves.key = "F6";
    EXPECT_TRUE(addInput(actions, gloves, {}, error)) << error;
    EXPECT_EQ("button 2 of Box, F6", inputsText(actions, InputAction::Mask, "gloves"));
    EXPECT_EQ("", inputsText(actions, InputAction::Mask, "rim"));
    EXPECT_EQ(0u, removeInputs(actions, InputAction::Mask, "rim"));
    EXPECT_EQ(2u, removeInputs(actions, InputAction::Mask, "gloves"));
    EXPECT_EQ((std::vector<Binding>{key(InputAction::Cabin, "F5")}), actions);
}

TEST_F(ButtonMappingTest, UT37_TheThreadHandsPressesOver)
{
    std::atomic<int> notified{0};
    std::atomic<bool> down{false};
    struct Pressing final : ButtonInputs {
        std::atomic<bool>& down;
        explicit Pressing(std::atomic<bool>& d) : down(d) {}
        struct One final : Controller {
            std::atomic<bool>& down;
            explicit One(std::atomic<bool>& d) : down(d) {}
            bool read(ButtonStates& out, std::string&) override
            {
                out[0] = down.load();
                return true;
            }
        };
        std::vector<std::string> list(std::string&) override { return {"Box"}; }
        std::unique_ptr<Controller> open(std::size_t, std::string&) override { return std::make_unique<One>(down); }
        bool keyDown(std::uint32_t) override { return false; }
        std::string frontProcess() override { return {}; }
        void wait(int ms) override { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
    };
    ButtonThread thread(settings({button(InputAction::Cabin, "Box", 1)}),
                        [&](std::string&) { return std::make_unique<Pressing>(down); }, [&] { ++notified; });
    const auto until = [](const auto& done) {
        for (int i = 0; i < 2000 && !done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return done();
    };
    ASSERT_TRUE(until([&] { return !thread.status().controllers.empty(); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(30));  // the first look has passed
    down = true;
    ASSERT_TRUE(until([&] { return notified > 0; }));
    EXPECT_EQ(1u, thread.take().size());
    EXPECT_TRUE(thread.take().empty());

    ButtonThread broken(settings({}), [](std::string& error) { error = "no DirectInput"; return std::unique_ptr<ButtonInputs>(); }, [] {});
    EXPECT_TRUE(until([&] { return broken.status().error == "no DirectInput"; }));
}

// The buttons that light masks (M17; UR-08, SR-01, IF-05).
TEST_F(ButtonMappingTest, UT37_AHeldButtonLightsItsMask)
{
    ListenSettings lights = settings({button(InputAction::Cabin, "Wheel", 3)});
    lights.lights = {{"Box", 4}, {"Box", 5}, {"Wheel", 3}};
    listener.use(lights);
    EXPECT_EQ("", look());
    EXPECT_EQ((std::vector<std::string>{"Wheel", "Box"}), inputs.opened) << "opened for a light too";
    const auto key = [](const char* device, int number) { return srxr::wheel::buttonKey(device, number); };
    using Pressed = srxr::wheel::PressedButtons;
    EXPECT_EQ(Pressed{}, listener.lit());
    inputs.states["Box"].buttons.set(4);
    inputs.states["Wheel"].buttons.set(2);
    EXPECT_EQ("cabin", look()) << "the same button may do something as well";
    EXPECT_EQ((Pressed{key("Box", 5), key("Wheel", 3)}), listener.lit());
    inputs.states["Box"].buttons.reset();
    look();
    EXPECT_EQ((Pressed{key("Box", 5), key("Wheel", 3)}), listener.lit()) << "a tap is long enough to see";
    now += ButtonListener::kShortestLightNs;
    look();
    EXPECT_EQ(Pressed{key("Wheel", 3)}, listener.lit());
    inputs.states["Wheel"].answers = false;  // unplugged while held
    look();
    EXPECT_EQ(Pressed{}, listener.lit());
    lights.lights.clear();
    listener.use(lights);
    look();
    EXPECT_EQ(Pressed{}, listener.lit());
}

TEST_F(ButtonMappingTest, UT37_LightButtonsAreThoseOfTheMasksInUse)
{
    cfg::RigConfig rig;
    std::string error;
    ASSERT_TRUE(cfg::rigFromJson(cfg::json::parse(cfg::embeddedDefault("rig.json")).value, rig, error)) << error;
    EXPECT_TRUE(lightButtons(rig).empty());
    cfg::MaskConfig& box = rig.rigs[0].buttonBoxes[0].masks[0];
    box.button = cfg::MaskButton{"Box", 4};
    EXPECT_TRUE(lightButtons(rig).empty()) << "the mask is off";
    box.enabled = true;
    rig.rigs[0].activeButtonBox = rig.rigs[0].buttonBoxes[0].id;
    rig.rigs[0].masks[0].button = box.button;
    EXPECT_EQ(std::vector<cfg::MaskButton>{*box.button}, lightButtons(rig)) << "once";
}

TEST_F(ButtonMappingTest, UT37_InputJsonKeepsTheActions)
{
    cfg::InputConfig config;
    std::string error;
    ASSERT_TRUE(cfg::inputFromJson(cfg::json::parse(cfg::embeddedDefault("input.json")).value, config, error)) << error;
    EXPECT_TRUE(config.actions.empty());
    config.actions = {key(InputAction::Recenter, "Ctrl+F5"), button(InputAction::NextWheel, "Box", 128), {InputAction::Mask, "phone", {}, "Box", 2}};
    cfg::ConfigLoader loader(std::filesystem::temp_directory_path() / "srxr_ut37",
                             [&](const std::filesystem::path&) { return cfg::FileRead{cfg::FileRead::Status::Ok, cfg::inputToJson(config), {}}; });
    const cfg::InputLoad load = cfg::loadInputConfig(loader);
    ASSERT_TRUE(load.load.accepted) << load.load.error;
    EXPECT_TRUE(load.config == config);
}

TEST_F(ButtonMappingTest, UT37_InputJsonRefusesWhatCantBeMeant)
{
    const auto errorOf = [](const std::string& actions) {
        std::string text(cfg::embeddedDefault("input.json"));
        text.insert(text.rfind('}'), ", \"actions\": " + actions);
        cfg::ConfigLoader loader(std::filesystem::temp_directory_path() / "srxr_ut37",
                                 [&](const std::filesystem::path&) { return cfg::FileRead{cfg::FileRead::Status::Ok, text, {}}; });
        const cfg::InputLoad load = cfg::loadInputConfig(loader);
        return load.load.accepted ? std::string() : load.load.error;
    };
    EXPECT_EQ("", errorOf(R"([{"action": "cabin", "key": "F5"}])"));
    EXPECT_NE(std::string::npos, errorOf(R"([{"action": "cabin", "key": "F5"}, {"action": "wheel", "key": "F5"}])").find("already used"));
    for (const char* bad : {R"([{"action": "jump", "key": "F5"}])", R"([{"action": "cabin"}])", R"([{"action": "cabin", "device": "Box"}])",
                            R"([{"action": "cabin", "key": "F5", "device": "Box", "button": 1}])", R"([{"action": "mask", "key": "F5"}])",
                            R"([{"action": "cabin", "mask": "phone", "key": "F5"}])", R"([{"action": "cabin", "device": "Box", "button": 0}])",
                            R"([{"action": "cabin", "device": "Box", "button": 129}])"}) {
        EXPECT_NE("", errorOf(bad)) << bad;
    }
}

}  // namespace
