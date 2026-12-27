// MenuPublisher: when the menu's picture is drawn, and what the layer is told about it
// (M5; SR-19, SR-11, IF-12, UT-39). Owner: frontend-dev.
//
// Portable C++17. The writer comes from src/varjo/HeadsetPanel (PanelShare.h, which has the
// order of work followed here); drawing is behind MenuPicture (MenuPictureWin.h), so a test
// runs this with a block in its own memory and a picture that only counts.
#pragma once

#include "MenuHotkey.h"  // MenuSettings
#include "MenuSession.h"  // MenuView
#include "PanelShare.h"

#include <cstdint>
#include <optional>
#include <string>

namespace srxr::frontend::menu {

class MenuPicture {
public:
    virtual ~MenuPicture() = default;

    // Makes the shared texture under this id, instead of the one before. adapterLuid is for
    // PanelContent. False with the cause.
    virtual bool create(std::uint32_t textureId, std::uint32_t widthPixels, std::uint32_t heightPixels, std::uint64_t& adapterLuid,
                        std::string& error) = 0;

    enum class DrawResult {
        Drawn,
        Busy,    // the layer is copying it: the last picture stays, try again soon
        Failed,  // this texture can't be used any more
    };
    virtual DrawResult draw(const MenuView& view, std::string& error) = 0;
};

class MenuPublisher {
public:
    // Both must outlive the publisher.
    MenuPublisher(panel::PanelShareWriter& writer, MenuPicture& picture, const MenuSettings& settings);

    // Creates the shared memory and the texture, and says the menu is closed. The layer can
    // then prepare for the texture before the first opening, not in the middle of a drive. No
    // picture is announced yet. False with the cause; show tries again what failed.
    bool start(std::string& error);

    // Shows the menu with this view. Draws only when the view differs from the one shown;
    // the first picture and "open" are published together. Call it again and again while the
    // menu is open: after Busy the next call draws. False with the cause when the menu can't
    // be shown.
    bool show(const MenuView& view, std::string& error);

    // Says the menu is closed. The texture stays for the next opening.
    void hide();

    // Says there is no launcher. The destructor of the writer does it too.
    void stop();

private:
    bool ensureTexture(std::string& error);
    bool publish(bool open, std::string& error);

    panel::PanelShareWriter& writer_;
    MenuPicture& picture_;
    panel::PanelContent content_;  // as published last, except while a call runs
    std::uint32_t lastTextureId_ = 0;
    std::uint32_t lastPictureNumber_ = 0;
    std::optional<MenuView> shown_;  // the view in the texture; nullopt: draw at the next show
};

}  // namespace srxr::frontend::menu
