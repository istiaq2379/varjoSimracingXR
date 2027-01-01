// UT-43 RigProfiles (M8b; UR-08, SR-14, IF-06), written from RigProfiles.h: rigs, wheels, button
// boxes and masks added, copied, renamed, swapped and removed; every result is a rig.json the
// layer accepts; and calibration.json follows.

#include <gtest/gtest.h>

#include "EmbeddedConfig.h"
#include "RigMaskEditor.h"
#include "RigProfiles.h"

#include <algorithm>

namespace cfg = srxr::config;
namespace rm = srxr::frontend::rigmask;
using namespace srxr::frontend::profiles;
using cfg::MaskOwner;
using cfg::MaskShape;

namespace
{
class RigProfilesTest : public ::testing::Test
{
protected:
    cfg::RigConfig rig;
    rm::RigFileChecker checker;

    void SetUp() override
    {
        std::string error;
        ASSERT_TRUE(cfg::rigFromJson(cfg::json::parse(cfg::embeddedDefault("rig.json")).value, rig, error)) << error;
    }

    // Done, and the layer takes the file.
    void expectDone(const Change& change, const std::string& id)
    {
        EXPECT_EQ("", change.error);
        EXPECT_EQ(id, change.id);
        const rm::Serialised text = rm::serialiseRig(rig, checker);
        EXPECT_TRUE(text.ok) << text.error;
    }
    void expectRefused(const Change& change, const cfg::RigConfig& before)
    {
        EXPECT_FALSE(change.ok());
        EXPECT_TRUE(rig == before);
    }
    const cfg::RigProfile& active() const { return *rig.activeRigProfile(); }
};

TEST_F(RigProfilesTest, UT43_IdsComeFromTheName)
{
    EXPECT_EQ("gt_wheel", makeId("GT wheel", {}, "wheel"));
    EXPECT_EQ("formula_2026", makeId("  Formula (2026)! ", {}, "wheel"));
    EXPECT_EQ("gt_wheel_3", makeId("GT wheel", {"gt_wheel", "gt_wheel_2"}, "wheel"));
    EXPECT_EQ("wheel", makeId("\xE8\xBD\xAE", {}, "wheel"));
    EXPECT_EQ("wheel_2", makeId("---", {"wheel"}, "wheel"));
    const std::string longId = makeId(std::string(200, 'a'), {std::string(64, 'a')}, "wheel");
    EXPECT_EQ(64u, longId.size());
    EXPECT_EQ("_2", longId.substr(62));
}

TEST_F(RigProfilesTest, UT43_ANewRigIsTheBuiltInOneAndActive)
{
    rig.rigs[0].masks.clear();
    expectDone(addRig(rig, "Motion rig", std::nullopt), "motion_rig");
    EXPECT_EQ("motion_rig", rig.activeRig);
    EXPECT_EQ("Motion rig", active().name);
    EXPECT_EQ(3u, active().masks.size());
    expectDone(useRig(rig, "rig_a"), "rig_a");
    EXPECT_TRUE(active().masks.empty());
}

TEST_F(RigProfilesTest, UT43_ACopiedRigIsItsOwn)
{
    rig.rigs[0].wheels[0].masks[0].majorRadiusM = 0.17;
    expectDone(addRig(rig, "Rig A", "rig_a"), "rig_a_2");
    EXPECT_EQ(0.17, active().wheels[0].masks[0].majorRadiusM);
    rig.rigs[1].wheels[0].masks[0].majorRadiusM = 0.14;
    EXPECT_EQ(0.17, rig.rigs[0].wheels[0].masks[0].majorRadiusM);
}

TEST_F(RigProfilesTest, UT43_WheelsAreAddedSwappedAndRemoved)
{
    expectDone(addDevice(rig, Device::Wheel, "GT", std::nullopt), "gt");
    EXPECT_EQ("gt", *active().activeWheel);
    EXPECT_TRUE(active().wheels[1].masks[0].enabled);
    expectDone(useNextDevice(rig, Device::Wheel), "wheel_1");
    expectDone(useNextDevice(rig, Device::Wheel), "gt");
    expectDone(renameDevice(rig, Device::Wheel, "gt", "GT3 wheel"), "gt");
    EXPECT_EQ("GT3 wheel", active().wheels[1].name);
    expectDone(removeDevice(rig, Device::Wheel, "gt"), "");
    EXPECT_FALSE(active().activeWheel.has_value());
    expectDone(useNextDevice(rig, Device::Wheel), "wheel_1");
    expectDone(useDevice(rig, Device::Wheel, std::nullopt), "");
    EXPECT_FALSE(active().activeWheel.has_value());
    EXPECT_EQ("box_1", *active().activeButtonBox);
}

TEST_F(RigProfilesTest, UT43_AWheelIsCopiedFromAnotherRig)
{
    rig.rigs[0].wheels[0].masks[0].positionM = {0.01, -0.2, -0.5};
    expectDone(addRig(rig, "B", std::nullopt), "b");
    expectDone(addDevice(rig, Device::Wheel, "Same wheel", DeviceRef{"rig_a", "wheel_1"}), "same_wheel");
    EXPECT_EQ("b", rig.activeRig);
    EXPECT_TRUE(active().wheels.back().masks[0].positionM == rig.rigs[0].wheels[0].masks[0].positionM);
}

TEST_F(RigProfilesTest, UT43_OwnMasksOfEveryShape)
{
    expectDone(addMask(rig, MaskOwner::Rig, "Drink holder", MaskShape::Cylinder), "drink_holder");
    expectDone(addMask(rig, MaskOwner::Wheel, "Display", MaskShape::Box), "display");
    expectDone(addMask(rig, MaskOwner::ButtonBox, "Dial", MaskShape::Torus), "dial");
    const std::vector<cfg::ActiveMask> drawn = cfg::activeMasks(rig).masks;
    for (const char* id : {"drink_holder", "display", "dial"}) {
        EXPECT_TRUE(std::any_of(drawn.begin(), drawn.end(), [&](const cfg::ActiveMask& m) { return m.id == id; })) << id;
    }
    expectDone(renameMask(rig, MaskOwner::Rig, "drink_holder", "Phone"), "drink_holder");
    EXPECT_EQ("Phone", active().masks.back().name);
    expectDone(removeMask(rig, MaskOwner::Rig, "drink_holder"), "");
    EXPECT_EQ(3u, active().masks.size());
}

TEST_F(RigProfilesTest, UT43_AMaskIsSwitchedByItsId)
{
    const bool before = active().wheels[0].masks[0].enabled;
    expectDone(toggleMask(rig, active().wheels[0].masks[0].id), active().wheels[0].masks[0].id);
    EXPECT_EQ(!before, active().wheels[0].masks[0].enabled);
    rig.rigs[0].activeWheel.reset();
    const cfg::RigConfig none = rig;
    expectRefused(toggleMask(rig, rig.rigs[0].wheels[0].masks[0].id), none);
}

TEST_F(RigProfilesTest, UT43_WhatCantBeDoneChangesNothing)
{
    const cfg::RigConfig before = rig;
    expectRefused(addRig(rig, "  ", std::nullopt), before);
    expectRefused(addRig(rig, std::string(129, 'x'), std::nullopt), before);
    expectRefused(addRig(rig, "B", "nowhere"), before);
    expectRefused(useRig(rig, "nowhere"), before);
    expectRefused(removeRig(rig, "rig_a"), before);
    expectRefused(addDevice(rig, Device::Wheel, "B", DeviceRef{"rig_a", "nowhere"}), before);
    expectRefused(useDevice(rig, Device::ButtonBox, std::string("nowhere")), before);
    expectRefused(renameMask(rig, MaskOwner::Rig, "test_box", ""), before);
    expectRefused(removeMask(rig, MaskOwner::Rig, "nowhere"), before);
    rig.rigs[0].activeWheel.reset();
    const cfg::RigConfig none = rig;
    expectRefused(addMask(rig, MaskOwner::Wheel, "Display", MaskShape::Box), none);
}

TEST_F(RigProfilesTest, UT43_TheListsStayWithinTheSchema)
{
    for (int i = 0; i < 100; ++i) {
        addRig(rig, "r", std::nullopt);
        addDevice(rig, Device::Wheel, "w", std::nullopt);
        addMask(rig, MaskOwner::Rig, "m", MaskShape::Box);
    }
    EXPECT_EQ(16u, rig.rigs.size());
    EXPECT_EQ(32u, active().wheels.size());
    EXPECT_EQ(64u, active().masks.size());
    const rm::Serialised text = rm::serialiseRig(rig, checker);
    EXPECT_TRUE(text.ok) << text.error;
}

TEST_F(RigProfilesTest, UT43_TheCalibrationFollows)
{
    cfg::CalibrationConfig calibration;
    cfg::WheelRecord record;
    record.rig = "rig_a";
    record.wheel = "wheel_1";
    record.rimRadiusM = 0.16;
    cfg::WheelRecord strange = record;
    strange.wheel = "never_there";
    cfg::WheelRecord old = record;  // of a wheel that had the new one's id long ago
    old.wheel = "gt";
    old.rimRadiusM = 0.12;
    calibration.wheels = {record, strange, old};

    cfg::RigConfig before = rig;
    const DeviceRef from{"rig_a", "wheel_1"};
    addDevice(rig, Device::Wheel, "GT", from);
    EXPECT_TRUE(followRigs(calibration, before, rig, wheelCopies(before, rig, std::nullopt, from)));
    ASSERT_NE(nullptr, calibration.find("rig_a", "gt"));
    EXPECT_EQ(0.16, calibration.find("rig_a", "gt")->rimRadiusM);

    before = rig;
    addRig(rig, "B", "rig_a");
    EXPECT_TRUE(followRigs(calibration, before, rig, wheelCopies(before, rig, std::string("rig_a"), std::nullopt)));
    EXPECT_NE(nullptr, calibration.find("b", "wheel_1"));
    EXPECT_NE(nullptr, calibration.find("b", "gt"));

    before = rig;
    removeRig(rig, "b");
    EXPECT_TRUE(followRigs(calibration, before, rig, {}));
    EXPECT_EQ(nullptr, calibration.find("b", "wheel_1"));
    EXPECT_NE(nullptr, calibration.find("rig_a", "never_there"));

    before = rig;
    renameDevice(rig, Device::Wheel, "gt", "GT3");
    EXPECT_FALSE(followRigs(calibration, before, rig, {}));
}

TEST_F(RigProfilesTest, UT43_TheEditorTakesAProfileChangeAsOneEdit)
{
    rm::RigMaskEditor editor(rm::embeddedRigLimits().limits);
    editor.load(rig);
    cfg::RigConfig next = editor.config();
    const Change added = addMask(next, MaskOwner::Rig, "Phone", MaskShape::Box);
    EXPECT_TRUE(editor.replace(next, std::pair{MaskOwner::Rig, added.id}));
    ASSERT_NE(nullptr, editor.selectedMask());
    EXPECT_EQ("phone", editor.selectedMask()->id);
    EXPECT_FALSE(editor.replace(next));  // nothing new

    for (cfg::MaskConfig& mask : next.rigs[0].wheels[0].masks) mask.enabled = true;
    for (int i = 0; i < 60; ++i) {  // more than the layer can draw
        addMask(next, MaskOwner::Wheel, "ring", MaskShape::Torus);
        next.rigs[0].wheels[0].masks.back().majorSegments = 256;
        next.rigs[0].wheels[0].masks.back().minorSegments = 64;
    }
    const cfg::RigConfig before = editor.config();
    EXPECT_FALSE(editor.replace(next));
    EXPECT_TRUE(editor.config() == before);
    EXPECT_FALSE(editor.notices().empty());
}

}  // namespace

// The footwell (M17, UR-11): two masks, added once and switched on.
TEST_F(RigProfilesTest, UT43_TheFootwellComesOnInAnyRig)
{
    rig.rigs[0].masks.resize(1);  // a rig.json from before M17
    const std::size_t drawn = cfg::activeMasks(rig).masks.size();
    expectDone(addFootwell(rig), "legs");
    ASSERT_EQ(3u, active().masks.size());
    EXPECT_EQ("pedals", active().masks[2].id);
    EXPECT_EQ(drawn + 2, cfg::activeMasks(rig).masks.size());
    rig.rigs[0].masks[1].enabled = false;
    rig.rigs[0].masks[1].positionM[1] = -0.5;
    expectDone(addFootwell(rig), "legs");
    EXPECT_EQ(3u, active().masks.size()) << "not added twice";
    EXPECT_TRUE(active().masks[1].enabled);
    EXPECT_EQ(-0.5, active().masks[1].positionM[1]) << "where the person put it";
}

// ---- Export and import (M18) ----

TEST_F(RigProfilesTest, UT43_AnExportedWheelThatWasDeletedComesBackTheSame)
{
    cfg::CalibrationConfig calibration;
    cfg::WheelRecord record;
    record.rig = active().id;
    record.wheel = active().wheels[0].id;
    record.rimRadiusM = 0.16;
    calibration.wheels.push_back(record);
    rig.rigs[0].wheels[0].masks[0].majorRadiusM = 0.17;
    const cfg::DeviceConfig wheel = active().wheels[0];
    const cfg::DeviceFile file = *cfg::deviceOf(rig, calibration, MaskOwner::Wheel, active().id, wheel.id);

    rig.rigs[0].wheels.clear();
    rig.rigs[0].activeWheel.reset();
    calibration.wheels.clear();
    expectDone(importDevice(rig, file), wheel.id);
    ASSERT_EQ(1u, active().wheels.size());
    EXPECT_TRUE(wheel == active().wheels[0]);
    EXPECT_EQ(wheel.id, active().activeWheel);
    EXPECT_TRUE(importRecord(calibration, file, active().id, wheel.id));
    ASSERT_EQ(1u, calibration.wheels.size());
    EXPECT_TRUE(record == calibration.wheels[0]);
}

TEST_F(RigProfilesTest, UT43_AnImportNextToTheSameOneGetsItsOwnId)
{
    for (const MaskOwner kind : {MaskOwner::Wheel, MaskOwner::ButtonBox}) {
        const bool isWheel = kind == MaskOwner::Wheel;
        const auto list = [&]() -> const std::vector<cfg::DeviceConfig>& { return isWheel ? active().wheels : active().buttonBoxes; };
        const cfg::DeviceConfig first = list()[0];
        cfg::DeviceFile file = *cfg::deviceOf(rig, {}, kind, active().id, first.id);
        const Change change = importDevice(rig, file);
        expectDone(change, change.id);
        EXPECT_NE(first.id, change.id);
        ASSERT_EQ(2u, list().size());
        EXPECT_TRUE(first == list()[0]);
        EXPECT_TRUE(first.masks == list()[1].masks);
        EXPECT_EQ(change.id, isWheel ? active().activeWheel : active().activeButtonBox);

        cfg::CalibrationConfig calibration;
        EXPECT_FALSE(importRecord(calibration, file, active().id, change.id)) << "it was never measured";
        file.record.emplace();
        EXPECT_TRUE(importRecord(calibration, file, "rig_b", change.id));
        EXPECT_NE(nullptr, calibration.find("rig_b", change.id)) << "the record follows the new id";
    }
}

TEST_F(RigProfilesTest, UT43_AFullRigTakesNoImport)
{
    const cfg::DeviceFile file = *cfg::deviceOf(rig, {}, MaskOwner::Wheel, active().id, active().wheels[0].id);
    while (importDevice(rig, file).ok()) {
        ASSERT_LT(active().wheels.size(), 100u);
    }
    const cfg::RigConfig before = rig;
    expectRefused(importDevice(rig, file), before);
}

TEST_F(RigProfilesTest, UT43_TheFittedWheelGoesBothWays)
{
    const std::string first = active().wheels[0].id;
    ASSERT_TRUE(addDevice(rig, Device::Wheel, "B", std::nullopt).ok());
    ASSERT_TRUE(addDevice(rig, Device::Wheel, "C", std::nullopt).ok());
    EXPECT_EQ("b", useNextDevice(rig, Device::Wheel, -1).id);
    EXPECT_EQ(first, useNextDevice(rig, Device::Wheel, -1).id);
    EXPECT_EQ("c", useNextDevice(rig, Device::Wheel, -1).id);
    EXPECT_EQ(first, useNextDevice(rig, Device::Wheel).id);
    ASSERT_TRUE(useDevice(rig, Device::Wheel, std::nullopt).ok());
    EXPECT_EQ("c", useNextDevice(rig, Device::Wheel, -1).id);
    ASSERT_TRUE(useDevice(rig, Device::Wheel, std::nullopt).ok());
    EXPECT_EQ(first, useNextDevice(rig, Device::Wheel, 1).id);
}
