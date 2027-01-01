// SettingsPicker: every setting that arrow keys can change, in the headset menu (M18; SR-14,
// SR-19, IF-08, UT-22). Owner: frontend-dev.
//
// Four lines of the menu: the file, a part of it, a setting of that part, and its value. Left and
// Right go to the next one, or change the value and save it. Texts, and fields that aren't in the
// file yet, are for the launcher's window. Portable C++17. UI thread only.
#pragma once

#include "MenuSession.h"
#include "SettingsForm.h"
#include "SettingsStore.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace srxr::frontend::editor {

class SettingsPicker {
public:
    // metresStep: headsetMenu.positionStepMeters. store must outlive this.
    SettingsPicker(const SettingsStore& store, double metresStep) : store_(store), metresStep_(metresStep) {}

    // For the lines SettingsOf, SettingsPart, Setting and SettingValue.
    std::optional<menu::ChoiceText> text(menu::MenuLine line);
    menu::MenuMessage change(menu::MenuLine line, int step);

    const std::string& file() const { return settingsFiles()[file_].name; }
    // Reads the file again: call it now and then while the menu is open.
    void refresh();

private:
    const Field* chosen();  // nullptr: the file has nothing to change, or can't be used
    void chooseFirst(const std::string& part);

    const SettingsStore& store_;
    double metresStep_;
    std::size_t file_ = 0;
    bool read_ = false;
    SettingsStore::Opened opened_;
    std::vector<Field> fields_;  // those the keys can change
    std::string pointer_;        // the chosen one's
};

}  // namespace srxr::frontend::editor
