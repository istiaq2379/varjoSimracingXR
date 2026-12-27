// MenuPublisher: draws and publishes the menu's picture when it changed (SR-19, IF-12).
#include "MenuPublisher.h"

namespace srxr::frontend::menu {

MenuPublisher::MenuPublisher(panel::PanelShareWriter& writer, MenuPicture& picture, const MenuSettings& settings)
    : writer_(writer), picture_(picture)
{
    content_.widthPixels = settings.pictureWidthPixels;
    content_.heightPixels = settings.pictureHeightPixels;
    content_.distanceM = static_cast<float>(settings.distanceMeters);
    content_.belowEyeM = static_cast<float>(settings.belowEyeMeters);
    content_.widthM = static_cast<float>(settings.widthMeters);
}

bool MenuPublisher::publish(bool open, std::string& error)
{
    content_.open = open;
    panel::PanelError why;
    if (!writer_.publish(content_, why)) {
        error = why.text;
        return false;
    }
    return true;
}

bool MenuPublisher::start(std::string& error)
{
    panel::PanelError why;
    if (!writer_.start(why)) {
        error = why.text;
        return false;
    }
    const bool textureReady = ensureTexture(error);
    std::string publishError;
    if (!publish(false, publishError)) {  // without a texture too, so the layer knows the launcher
        error = publishError;
        return false;
    }
    return textureReady;
}

bool MenuPublisher::ensureTexture(std::string& error)
{
    if (content_.textureId != 0) {
        return true;
    }
    if (!picture_.create(++lastTextureId_, content_.widthPixels, content_.heightPixels, content_.adapterLuid, error)) {
        return false;
    }
    content_.textureId = lastTextureId_;
    content_.pictureNumber = 0;
    return true;
}

bool MenuPublisher::show(const MenuView& view, std::string& error)
{
    if (!writer_.started() && !start(error)) {
        return false;
    }
    if (shown_ && *shown_ == view) {
        return true;
    }
    // A texture that failed, e.g. because a game ended while copying it, is replaced once.
    constexpr int kTries = 2;
    for (int i = 0; i < kTries; ++i) {
        if (!ensureTexture(error)) {
            break;
        }
        const MenuPicture::DrawResult result = picture_.draw(view, error);
        if (result == MenuPicture::DrawResult::Busy) {
            return true;
        }
        if (result == MenuPicture::DrawResult::Drawn) {
            if (++lastPictureNumber_ == 0) {
                ++lastPictureNumber_;  // 0 means none
            }
            content_.pictureNumber = lastPictureNumber_;
            if (!publish(true, error)) {
                break;
            }
            shown_ = view;
            return true;
        }
        content_.textureId = 0;
    }
    hide();
    return false;
}

void MenuPublisher::hide()
{
    shown_.reset();
    if (writer_.started() && content_.open) {
        std::string ignored;  // another launcher has the block now, so ours isn't shown
        publish(false, ignored);
    }
}

void MenuPublisher::stop()
{
    shown_.reset();
    content_.open = false;
    writer_.stop();
}

}  // namespace srxr::frontend::menu
