// HeadsetMenuWin: connects the headset menu to Windows (Windows only; M5; SR-14, SR-19,
// IF-12): registers its keys while a game is in front, notices when the game loses focus or
// ends, and shows the picture. What happens is decided in MenuSession and MenuPublisher.
// Owner: frontend-dev.
//
// UI thread only, the thread that owns hwnd and pumps its messages.
#pragma once

#include "DesktopPictureWin.h"
#include "MenuPictureWin.h"
#include "MenuPublisher.h"
#include "MenuSession.h"

#include "PanelShareWin.h"

#include <d3d11.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace srxr::frontend::menu {

class HeadsetMenuWin {
public:
    // config.hotkey must be there. actions must outlive this. Never fails as a whole: what
    // doesn't work is in warnings().
    HeadsetMenuWin(void* hwnd, ID3D11Device* device, ID3D11DeviceContext* context, const MenuConfig& config,
                   const DesktopSettings& desktop, std::vector<std::string> games, MenuActions& actions);
    ~HeadsetMenuWin();
    HeadsetMenuWin(const HeadsetMenuWin&) = delete;
    HeadsetMenuWin& operator=(const HeadsetMenuWin&) = delete;

    // WM_HOTKEY ids kFirstHotkeyId to kFirstHotkeyId + kMenuKeyCount - 1.
    static constexpr int kFirstHotkeyId = 10;
    static bool isMenuHotkey(int id) { return id >= kFirstHotkeyId && id < kFirstHotkeyId + static_cast<int>(kMenuKeyCount); }
    void onHotkey(int id);

    // Looks at the window in front and the game, and draws when something changed. Call it
    // often while the menu is open. Windows also calls it when another window comes to the
    // front, so the keys don't wait for the caller.
    void update();

    // update shows what follows from it.
    void layerState(const std::optional<LayerState>& state, const std::string& recenterKey) { session_.layerState(state, recenterKey); }
    void say(MenuMessage message) { session_.say(std::move(message)); }

    // Gives the keys back and takes the panel away, while the window still exists. Nothing
    // works after it. Safe to call twice.
    void release();

    bool isOpen() const { return session_.isOpen(); }

    // The desktop as a panel (M12b): on when it is off, and off when it is on. It also goes
    // when the game ends. The message says what happened.
    MenuMessage toggleDesktop();
    bool desktopOn() const { return desktop_ && desktop_->isOn(); }
    bool keyRegistered() const { return keys_[0].registered; }     // the menu key, now
    const std::string& adapter() const { return adapter_; }        // name and LUID, for the window
    std::vector<std::string> warnings() const;                     // keys and the picture

private:
    struct Key {
        bool registered = false;
        bool tried = false;  // since it was wanted last
        std::string error;
    };

    void checkMenuKey();
    void checkFront();
    void checkGame();
    void syncKeys();
    void stopWatchingGame();

    void* hwnd_;
    recenter::Hotkey hotkey_;
    MenuSession session_;
    std::unique_ptr<panel::PanelShareOs> os_;
    std::optional<panel::PanelShareWriter> writer_;
    MenuPictureWin picture_;
    std::optional<MenuPublisher> publisher_;
    DesktopPictureWin desktopPicture_;
    std::optional<DesktopPublisher> desktop_;
    std::string desktopError_;  // why it went off by itself
    std::string adapter_;
    std::string showError_;
    std::array<Key, kMenuKeyCount> keys_;  // by MenuKey

    void* frontHook_ = nullptr;
    std::uint32_t frontPid_ = 0;
    bool frontKnown_ = false;
    std::uint64_t frontCheckedMs_ = 0;

    std::uint32_t watchedPid_ = 0;
    void* watched_ = nullptr;  // the game's process handle; nullptr when it can't be opened
    std::uint64_t gameCheckedMs_ = 0;
    bool released_ = false;
};

}  // namespace srxr::frontend::menu
