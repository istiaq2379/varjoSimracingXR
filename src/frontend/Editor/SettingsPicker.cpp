// SettingsPicker: the settings in the headset menu (SR-14, SR-19, IF-08).
#include "SettingsPicker.h"

#include <algorithm>

namespace srxr::frontend::editor {

using menu::MenuLine;
using menu::MenuMessage;

void SettingsPicker::refresh()
{
    read_ = true;
    opened_ = store_.open(file());
    fields_.clear();
    if (!opened_.ok) {
        return;
    }
    for (Field& field : formFields(store_.schema(file()), opened_.document)) {
        const bool keys = field.kind == FieldKind::Toggle || field.kind == FieldKind::Choice || field.kind == FieldKind::Whole ||
                          field.kind == FieldKind::Number;
        if (keys && field.present && !field.fixed) {
            fields_.push_back(std::move(field));
        }
    }
}

const Field* SettingsPicker::chosen()
{
    if (!read_) {
        refresh();
    }
    const auto at = std::find_if(fields_.begin(), fields_.end(), [this](const Field& field) { return field.pointer == pointer_; });
    if (at != fields_.end()) {
        return &*at;
    }
    if (fields_.empty()) {
        return nullptr;
    }
    pointer_ = fields_.front().pointer;
    return &fields_.front();
}

void SettingsPicker::chooseFirst(const std::string& part)
{
    for (const Field& field : fields_) {
        if (field.partPointer == part) {
            pointer_ = field.pointer;
            return;
        }
    }
}

std::optional<menu::ChoiceText> SettingsPicker::text(MenuLine line)
{
    const Field* field = chosen();
    if (line == MenuLine::SettingsOf) {
        return menu::ChoiceText{settingsFiles()[file_].title, opened_.ok ? "Left, Right: choose what the next three lines are about." : opened_.error};
    }
    if (field == nullptr) {
        return std::nullopt;
    }
    switch (line) {
    case MenuLine::SettingsPart: return menu::ChoiceText{field->part.empty() ? "General" : field->part, "Left, Right: choose a part of " + file() + "."};
    case MenuLine::Setting: return menu::ChoiceText{field->name, field->description};
    case MenuLine::SettingValue: return menu::ChoiceText{valueText(*field), settingsFiles()[file_].effect};
    default: return std::nullopt;
    }
}

MenuMessage SettingsPicker::change(MenuLine line, int step)
{
    if (line == MenuLine::SettingsOf) {
        const std::size_t count = settingsFiles().size();
        file_ = (file_ + (step > 0 ? 1 : count - 1)) % count;
        pointer_.clear();
        refresh();
        return opened_.ok ? MenuMessage{} : MenuMessage{opened_.error, true};
    }
    const Field* field = chosen();
    if (field == nullptr) {
        return {opened_.ok ? "Nothing here can be changed with the keys." : opened_.error, true};
    }
    if (line == MenuLine::SettingsPart) {
        std::vector<std::string> parts;
        for (const Field& other : fields_) {
            if (std::find(parts.begin(), parts.end(), other.partPointer) == parts.end()) {
                parts.push_back(other.partPointer);
            }
        }
        const std::size_t at = static_cast<std::size_t>(std::find(parts.begin(), parts.end(), field->partPointer) - parts.begin());
        chooseFirst(parts[(at + (step > 0 ? 1 : parts.size() - 1)) % parts.size()]);
        return {};
    }
    if (line == MenuLine::Setting) {
        std::vector<const Field*> same;
        for (const Field& other : fields_) {
            if (other.partPointer == field->partPointer) {
                same.push_back(&other);
            }
        }
        const std::size_t at = static_cast<std::size_t>(std::find(same.begin(), same.end(), field) - same.begin());
        pointer_ = same[(at + (step > 0 ? 1 : same.size() - 1)) % same.size()]->pointer;
        return {};
    }
    refresh();  // the value to change is the file's, whoever wrote it last
    const std::string wanted = pointer_;
    field = chosen();
    if (field == nullptr || field->pointer != wanted) {
        return {"This setting isn't there any more.", true};
    }
    std::optional<config::json::Value> next = steppedValue(*field, step, metresStep_);
    if (!next) {
        return {field->name + " can't go further.", true};
    }
    config::json::Value document = opened_.document;
    std::string error;
    if (!setField(store_.schema(file()), document, pointer_, std::move(*next)) || !store_.save(file(), document, opened_, error)) {
        return {"Not changed: " + error, true};
    }
    refresh();
    field = chosen();
    return {(field != nullptr ? field->name + " is now " + valueText(*field) + ". " : std::string()) + settingsFiles()[file_].effect, false};
}

}  // namespace srxr::frontend::editor
