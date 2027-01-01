// UT-22 (M18; SR-14, SR-19, IF-06, IF-08): every property of every schema gets a control, a
// change in the form is one the file's checks accept, and it is saved only when they do. Written
// from SettingsForm.h, SettingsStore.h and SettingsPicker.h. Real files in a temporary folder.
//
// Not covered: how the window draws the fields (LauncherApp), the headset (IT-14).

#include <gtest/gtest.h>

#include "EmbeddedConfig.h"
#include "JsonSchema.h"
#include "RigConfig.h"
#include "SettingsPicker.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace cfg = srxr::config;
namespace json = srxr::config::json;
namespace fs = std::filesystem;
using namespace srxr::frontend::editor;
using json::Value;
using srxr::frontend::menu::MenuLine;
using srxr::frontend::menu::MenuMessage;

namespace
{
class SettingsEditorTest : public ::testing::Test
{
protected:
    fs::path folder;
    std::string failReplace;
    std::unique_ptr<SettingsStore> store;

    void SetUp() override
    {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        folder = fs::temp_directory_path() / "srxr-ut22" / info->name();
        fs::remove_all(folder);
        fs::create_directories(folder);
        store = std::make_unique<SettingsStore>(folder, [this](const fs::path& from, const fs::path& to, std::string& error) {
            if (!failReplace.empty()) {
                error = failReplace;
                return false;
            }
            std::error_code ec;
            fs::rename(from, to, ec);
            return !ec;
        });
        ASSERT_EQ("", store->error());
    }
    void TearDown() override
    {
        store.reset();
        std::error_code ec;
        fs::remove_all(folder, ec);
    }

    void write(const std::string& name, const std::string& text) const { std::ofstream(folder / name, std::ios::binary) << text; }
    std::string read(const std::string& name) const
    {
        std::ostringstream text;
        text << std::ifstream(folder / name, std::ios::binary).rdbuf();
        return text.str();
    }
    Value schema(const std::string& name) const { return store->schema(name); }
    static Value defaults(const std::string& name) { return json::parse(cfg::embeddedDefault(name)).value; }
    static std::string schemaError(const std::string& name, const Value& document)
    {
        json::Schema s;
        std::string error;
        EXPECT_TRUE(s.load(cfg::embeddedSchema(name), error)) << error;
        std::vector<json::SchemaError> errors;
        return s.validate(document, errors) ? "" : errors.front().toString();
    }
    static const Field* find(const std::vector<Field>& fields, const std::string& pointer)
    {
        const auto at = std::find_if(fields.begin(), fields.end(), [&](const Field& f) { return f.pointer == pointer; });
        return at == fields.end() ? nullptr : &*at;
    }
};

// Every property name that a schema declares anywhere.
void propertyNames(const Value& schema, std::set<std::string>& out)
{
    if (const Value* properties = schema.find("properties"); properties != nullptr && properties->type == json::Type::Object) {
        for (const auto& member : properties->members) out.insert(member.first);
    }
    for (const auto& member : schema.members) propertyNames(member.second, out);
    for (const Value& item : schema.items) propertyNames(item, out);
}

// Adds every optional field, and an entry to every empty list, until there is nothing left.
void fillIn(const Value& schema, Value& document)
{
    for (int i = 0; i < 2000; ++i) {
        const std::vector<Field> fields = formFields(schema, document);
        const auto next = std::find_if(fields.begin(), fields.end(), [&](const Field& f) {
            const Value* now = valueAt(document, f.pointer);
            return f.addable && (!f.present || (f.kind == FieldKind::List && now != nullptr && now->items.empty()));
        });
        if (next == fields.end()) return;
        ASSERT_TRUE(addField(schema, document, next->pointer)) << next->pointer;
    }
    FAIL() << "it never ends";
}

Field number(FieldKind kind, const std::string& name, double value, std::optional<double> min, std::optional<double> max)
{
    Field f;
    f.kind = kind;
    f.name = name;
    f.present = true;
    f.value = kind == FieldKind::Whole ? Value::makeInteger(static_cast<long long>(value)) : Value::makeNumber(value);
    f.min = min;
    f.max = max;
    return f;
}
}  // namespace

// ---- The form ----

TEST_F(SettingsEditorTest, UT22_EveryPropertyOfEverySchemaGetsAControl)
{
    ASSERT_EQ(7u, settingsFiles().size());
    for (const SettingsFile& file : settingsFiles()) {
        SCOPED_TRACE(file.name);
        std::set<std::string> wanted, got;
        propertyNames(schema(file.name), wanted);
        ASSERT_FALSE(wanted.empty());
        // Once for each shape, which decides which other fields a mask has.
        std::vector<std::string> shapes;
        for (const Field& f : formFields(schema(file.name), defaults(file.name))) {
            if (f.name == "shape") shapes = f.choices;
        }
        if (shapes.empty()) shapes.push_back("");
        for (const std::string& shape : shapes) {
            Value document = defaults(file.name);
            ASSERT_NO_FATAL_FAILURE(fillIn(schema(file.name), document));
            for (const Field& f : formFields(schema(file.name), document)) {
                if (f.name == "shape") {
                    ASSERT_TRUE(setField(schema(file.name), document, f.pointer, Value::makeString(shape)));
                }
            }
            ASSERT_NO_FATAL_FAILURE(fillIn(schema(file.name), document));
            EXPECT_EQ("", schemaError(file.name, document)) << shape;
            for (const Field& f : formFields(schema(file.name), document)) got.insert(f.pointer.substr(f.pointer.rfind('/') + 1));
        }
        for (const std::string& name : wanted) EXPECT_TRUE(got.count(name)) << name;
    }
}

TEST_F(SettingsEditorTest, UT22_TheFormShowsWhatTheFileHas)
{
    for (const SettingsFile& file : settingsFiles()) {
        SCOPED_TRACE(file.name);
        const Value document = defaults(file.name);
        for (const Field& f : formFields(schema(file.name), document)) {
            const Value* value = valueAt(document, f.pointer);
            EXPECT_EQ(f.present, value != nullptr) << f.pointer;
            if (value == nullptr || f.kind == FieldKind::Group || f.kind == FieldKind::List) continue;
            EXPECT_EQ(json::write(*value), json::write(f.value)) << f.pointer;
            EXPECT_FALSE(f.fixed && f.choices.size() != 1) << f.pointer;
        }
    }
}

TEST_F(SettingsEditorTest, UT22_EveryStepStaysWithinTheSchema)
{
    for (const SettingsFile& file : settingsFiles()) {
        SCOPED_TRACE(file.name);
        Value full = defaults(file.name);
        ASSERT_NO_FATAL_FAILURE(fillIn(schema(file.name), full));
        int changed = 0;
        for (const Field& f : formFields(schema(file.name), full)) {
            for (const int step : {-1, 1}) {
                const std::optional<Value> next = steppedValue(f, step, 0.05);
                if (!next) continue;
                ++changed;
                Value document = full;
                ASSERT_TRUE(setField(schema(file.name), document, f.pointer, *next));
                EXPECT_EQ("", schemaError(file.name, document)) << f.pointer << " " << step;
            }
        }
        EXPECT_GT(changed, 0);
    }
}

TEST_F(SettingsEditorTest, UT22_AnotherShapeBringsItsOwnFields)
{
    const Value s = schema("rig.json");
    Value document = defaults("rig.json");
    const std::vector<Field> fields = formFields(s, document);
    const auto shape = std::find_if(fields.begin(), fields.end(), [](const Field& f) { return f.name == "shape" && f.value.text == "torus"; });
    ASSERT_NE(fields.end(), shape);
    const Value* mask = valueAt(document, shape->partPointer.empty() ? shape->pointer.substr(0, shape->pointer.rfind('/')) : shape->partPointer);
    ASSERT_NE(nullptr, mask);
    EXPECT_NE(nullptr, mask->find("major_radius_m"));
    ASSERT_TRUE(setField(s, document, shape->pointer, Value::makeString("box")));
    EXPECT_EQ(nullptr, mask->find("major_radius_m"));
    EXPECT_NE(nullptr, mask->find("size_m"));
    EXPECT_EQ("", store->check("rig.json", document));
}

TEST_F(SettingsEditorTest, UT22_ListsGrowAndShrinkAndIdsStayDifferent)
{
    const Value s = schema("rig.json");
    Value document = defaults("rig.json");
    const std::size_t before = valueAt(document, "/rigs/0/masks")->items.size();
    ASSERT_TRUE(addField(s, document, "/rigs/0/masks"));
    ASSERT_TRUE(addField(s, document, "/rigs/0/masks"));
    const Value* masks = valueAt(document, "/rigs/0/masks");
    ASSERT_EQ(before + 2, masks->items.size());
    EXPECT_NE(masks->items[before].find("id")->text, masks->items[before + 1].find("id")->text);
    EXPECT_EQ("", store->check("rig.json", document));
    ASSERT_TRUE(removeField(s, document, "/rigs/0/masks/" + std::to_string(before)));
    EXPECT_EQ(before + 1, valueAt(document, "/rigs/0/masks")->items.size());
}

TEST_F(SettingsEditorTest, UT22_WhatIsNotInTheSchemaIsNotChanged)
{
    const Value s = schema("rig.json");
    Value document = defaults("rig.json");
    const std::string before = json::write(document);
    EXPECT_FALSE(setField(s, document, "/no_such", Value::makeBool(true)));
    EXPECT_FALSE(setField(s, document, "/rigs/99/name", Value::makeString("x")));
    EXPECT_FALSE(setField(s, document, "", Value::makeNull()));
    EXPECT_FALSE(addField(s, document, "/rigs/0/no_such"));
    EXPECT_FALSE(removeField(s, document, "/rigs/x"));
    EXPECT_EQ(nullptr, valueAt(document, "/rigs/99"));
    EXPECT_EQ(before, json::write(document));
}

TEST_F(SettingsEditorTest, UT22_StepsOfNumbers)
{
    const auto next = [](const Field& f, int step) -> std::string {
        const std::optional<Value> v = steppedValue(f, step, 0.05);
        return v ? json::formatNumber(v->number) : "stays";
    };
    EXPECT_EQ("0.4", next(number(FieldKind::Number, "position_m 1", 0.35, std::nullopt, std::nullopt), 1));
    EXPECT_EQ("0.3", next(number(FieldKind::Number, "position_m 1", 0.35, std::nullopt, std::nullopt), -1));
    EXPECT_EQ("0.51", next(number(FieldKind::Number, "share", 0.5, 0.0, 1.0), 1));
    EXPECT_EQ("1", next(number(FieldKind::Number, "share", 0.995, 0.0, 1.0), 1)) << "the last step is shorter";
    EXPECT_EQ("stays", next(number(FieldKind::Number, "share", 1.0, 0.0, 1.0), 1));
    EXPECT_EQ("8", next(number(FieldKind::Whole, "count", 7, 1.0, 1000.0), 1));
    EXPECT_EQ("stays", next(number(FieldKind::Whole, "count", 1, 1.0, 1000.0), -1));
    Field above = number(FieldKind::Number, "width_m", 0.05, 0.0, 1.0);
    above.aboveMin = true;
    EXPECT_EQ("stays", next(above, -1)) << "0 itself isn't allowed";
    Field fixed = number(FieldKind::Whole, "version", 1, 1.0, 2.0);
    fixed.fixed = true;
    EXPECT_EQ("stays", next(fixed, 1));
}

// ---- Opening and saving ----

TEST_F(SettingsEditorTest, UT22_WithoutAFileTheBuiltInOneIsShownAndSaved)
{
    for (const SettingsFile& file : settingsFiles()) {
        SCOPED_TRACE(file.name);
        SettingsStore::Opened opened = store->open(file.name);
        ASSERT_TRUE(opened.ok) << opened.error;
        EXPECT_FALSE(opened.exists);
        EXPECT_EQ("", store->check(file.name, opened.document));
        std::string error;
        ASSERT_TRUE(store->save(file.name, opened.document, opened, error)) << error;
        const SettingsStore::Opened again = store->open(file.name);
        ASSERT_TRUE(again.ok) << again.error;
        EXPECT_TRUE(again.exists);
        EXPECT_EQ(json::write(opened.document), json::write(again.document));
    }
}

TEST_F(SettingsEditorTest, UT22_AWrongValueIsNamedAndNotSaved)
{
    SettingsStore::Opened opened = store->open("rig.json");
    Value document = opened.document;
    ASSERT_TRUE(setField(schema("rig.json"), document, "/active_rig", Value::makeString("no_such_rig")));
    EXPECT_NE(std::string::npos, store->check("rig.json", document).find("active_rig"));
    std::string error;
    EXPECT_FALSE(store->save("rig.json", document, opened, error));
    EXPECT_NE(std::string::npos, error.find("active_rig")) << error;
    EXPECT_FALSE(fs::exists(folder / "rig.json"));

    opened = store->open("launcher.json");
    document = opened.document;
    ASSERT_TRUE(setField(schema("launcher.json"), document, "/recenter/hotkey", Value::makeString("Ctrl+Nothing")));
    EXPECT_NE("", store->check("launcher.json", document));
}

TEST_F(SettingsEditorTest, UT22_OneKeyForTwoJobsIsRefused)
{
    const Value shipped = store->open("launcher.json").document;
    EXPECT_EQ("", store->check("launcher.json", shipped));
    for (const char* field : {"/maskHotkeys/wheel", "/headsetMenu/hotkey"}) {
        Value document = shipped;
        ASSERT_TRUE(setField(schema("launcher.json"), document, field, Value::makeString("Ctrl+Alt+Home")));  // the recenter key
        EXPECT_NE("", store->check("launcher.json", document)) << field;
    }
    Value document = shipped;
    ASSERT_TRUE(setField(schema("launcher.json"), document, "/pictureFinder/minScore", Value::makeNumber(7)));
    EXPECT_NE("", store->check("launcher.json", document));
}

TEST_F(SettingsEditorTest, UT22_AFileChangedMeanwhileIsNotReplaced)
{
    SettingsStore::Opened opened = store->open("pipeline.json");
    const std::string other = std::string(cfg::embeddedDefault("pipeline.json")) + "\n";
    write("pipeline.json", other);
    std::string error;
    EXPECT_FALSE(store->save("pipeline.json", opened.document, opened, error));
    EXPECT_NE(std::string::npos, error.find("changed meanwhile")) << error;
    EXPECT_EQ(other, read("pipeline.json"));
    opened = store->open("pipeline.json");
    failReplace = "UT-22 disk full";
    EXPECT_FALSE(store->save("pipeline.json", opened.document, opened, error));
    EXPECT_NE(std::string::npos, error.find("UT-22 disk full")) << error;
    EXPECT_EQ(other, read("pipeline.json"));
    failReplace.clear();
    EXPECT_TRUE(store->save("pipeline.json", opened.document, opened, error)) << error;
}

TEST_F(SettingsEditorTest, UT22_ABrokenFileIsNotEdited)
{
    write("games.json", "{ not json");
    SettingsStore::Opened opened = store->open("games.json");
    EXPECT_FALSE(opened.ok);
    EXPECT_NE("", opened.error);
    std::string error;
    EXPECT_FALSE(store->save("games.json", defaults("games.json"), opened, error));
    EXPECT_EQ("{ not json", read("games.json"));
    EXPECT_FALSE(store->open("no_such.json").ok);
}

// ---- The headset menu's lines ----

TEST_F(SettingsEditorTest, UT22_TheMenuReachesAndChangesEverySettingThatKeysCan)
{
    SettingsPicker picker(*store, 0.05);
    const auto text = [&](MenuLine line) { return picker.text(line).value_or(srxr::frontend::menu::ChoiceText{"none", ""}).value; };
    for (const SettingsFile& file : settingsFiles()) {
        SCOPED_TRACE(file.name);
        ASSERT_EQ(file.name, picker.file());
        EXPECT_EQ(file.title, text(MenuLine::SettingsOf));
        std::set<std::pair<std::string, std::string>> wanted, seen;
        for (const Field& f : formFields(schema(file.name), defaults(file.name))) {
            const bool keys = f.kind == FieldKind::Toggle || f.kind == FieldKind::Choice || f.kind == FieldKind::Whole || f.kind == FieldKind::Number;
            if (keys && f.present && !f.fixed) wanted.insert({f.part.empty() ? "General" : f.part, f.name});
        }
        for (std::size_t part = 0; part < 200 && seen.size() < wanted.size(); ++part) {
            const std::string first = text(MenuLine::Setting);
            for (int i = 0; i < 200; ++i) {
                seen.insert({text(MenuLine::SettingsPart), text(MenuLine::Setting)});
                EXPECT_FALSE(picker.change(MenuLine::Setting, 1).failed);
                if (text(MenuLine::Setting) == first) break;
            }
            EXPECT_FALSE(picker.change(MenuLine::SettingsPart, 1).failed);
        }
        EXPECT_TRUE(wanted == seen);
        picker.change(MenuLine::SettingsOf, 1);
    }
    EXPECT_EQ("rig.json", picker.file()) << "round to the first";
    picker.change(MenuLine::SettingsOf, -1);
    EXPECT_EQ("launcher.json", picker.file());
}

TEST_F(SettingsEditorTest, UT22_AValueChangedInTheMenuIsSavedAtOnce)
{
    SettingsPicker picker(*store, 0.05);
    const auto goTo = [&](FieldKind kind) {
        for (int part = 0; part < 50; ++part) {
            const std::string first = picker.text(MenuLine::Setting)->value;
            do {
                for (const Field& f : formFields(schema("rig.json"), store->open("rig.json").document)) {
                    if (f.kind == kind && f.name == picker.text(MenuLine::Setting)->value &&
                        (f.part.empty() ? "General" : f.part) == picker.text(MenuLine::SettingsPart)->value) return f.pointer;
                }
                picker.change(MenuLine::Setting, 1);
            } while (picker.text(MenuLine::Setting)->value != first);
            picker.change(MenuLine::SettingsPart, 1);
        }
        return std::string();
    };
    const std::string pointer = goTo(FieldKind::Toggle);
    ASSERT_NE("", pointer);
    const bool was = valueAt(store->open("rig.json").document, pointer)->boolean;
    MenuMessage message = picker.change(MenuLine::SettingValue, was ? -1 : 1);
    EXPECT_FALSE(message.failed) << message.text;
    EXPECT_EQ(!was, valueAt(store->open("rig.json").document, pointer)->boolean);
    EXPECT_EQ(was ? "Off" : "On", picker.text(MenuLine::SettingValue)->value);
    EXPECT_TRUE(picker.change(MenuLine::SettingValue, was ? -1 : 1).failed) << "it is that already";

    // What the window saved meanwhile stays, and a failed write changes nothing.
    SettingsStore::Opened opened = store->open("rig.json");
    Value document = opened.document;
    std::string error;
    ASSERT_TRUE(setField(schema("rig.json"), document, "/rigs/0/name", Value::makeString("From the window")));
    ASSERT_TRUE(store->save("rig.json", document, opened, error)) << error;
    EXPECT_FALSE(picker.change(MenuLine::SettingValue, was ? 1 : -1).failed);
    EXPECT_EQ("From the window", valueAt(store->open("rig.json").document, "/rigs/0/name")->text);
    failReplace = "UT-22 disk full";
    message = picker.change(MenuLine::SettingValue, was ? -1 : 1);
    EXPECT_TRUE(message.failed);
    EXPECT_NE(std::string::npos, message.text.find("UT-22 disk full")) << message.text;
    EXPECT_EQ(was ? "On" : "Off", picker.text(MenuLine::SettingValue)->value);
}

TEST_F(SettingsEditorTest, UT22_ABrokenFileSaysWhyInTheMenu)
{
    write("rig.json", "{ not json");
    SettingsPicker picker(*store, 0.05);
    EXPECT_NE(std::string::npos, picker.text(MenuLine::SettingsOf)->hint.find("rig.json"));
    EXPECT_FALSE(picker.text(MenuLine::SettingValue));
    EXPECT_TRUE(picker.change(MenuLine::SettingValue, 1).failed);
    EXPECT_EQ("{ not json", read("rig.json"));
    EXPECT_FALSE(picker.change(MenuLine::SettingsOf, 1).failed) << "the next file is fine";
}
