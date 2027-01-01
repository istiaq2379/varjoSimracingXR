// HeadsetMenuWin: the headset menu's Windows side (SR-14, SR-19, IF-12).
#include "HeadsetMenuWin.h"

#include "WinUtil.h"

#include <windows.h>

#include <dxgi.h>

#include <cstdio>
#include <utility>

namespace srxr::frontend::menu {

namespace {

// Fixed mechanics, not settings: how often to look again when Windows didn't tell which
// program is in front, or doesn't let the game's process be watched.
constexpr std::uint64_t kLookAgainMs = 1000;

HeadsetMenuWin* gMenu = nullptr;  // for the hook, which has no user data; UI thread only

void CALLBACK onForeground(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD)
{
    if (gMenu != nullptr) {
        gMenu->update();
    }
}

std::string fontFolder()
{
    wchar_t folder[MAX_PATH] = {};
    const UINT n = GetWindowsDirectoryW(folder, MAX_PATH);
    return n != 0 && n < MAX_PATH ? win::narrow(std::wstring(folder, n) + L"\\Fonts") : std::string();
}

std::string adapterText(ID3D11Device* device)
{
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC desc{};
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(dxgi.GetAddressOf()))) || FAILED(dxgi->GetAdapter(adapter.GetAddressOf())) ||
        FAILED(adapter->GetDesc(&desc))) {
        return "unknown";
    }
    char luid[40];
    std::snprintf(luid, sizeof(luid), " (LUID %08lX:%08lX)", static_cast<unsigned long>(desc.AdapterLuid.HighPart),
                  static_cast<unsigned long>(desc.AdapterLuid.LowPart));
    return win::narrow(std::wstring(desc.Description)) + luid;
}

}  // namespace

HeadsetMenuWin::HeadsetMenuWin(void* hwnd, ID3D11Device* device, ID3D11DeviceContext* context, const MenuConfig& config,
                               const DesktopSettings& desktop, std::vector<std::string> games, MenuActions& actions)
    : hwnd_(hwnd),
      hotkey_(*config.hotkey),
      session_(*config.hotkey, {config.settings.positionStepMeters, config.settings.turnStepDegrees}, std::move(games), actions),
      picture_(device, context, config.settings.pictureWidthPixels, config.settings.pictureHeightPixels, fontFolder()),
      desktopPicture_(device, context),
      adapter_(adapterText(device))
{
    panel::PanelError why;
    os_ = panel::makeWindowsPanelShareOs(why);
    if (!os_) {
        showError_ = why.text;
        return;  // no panel, so no keys either
    }
    writer_.emplace(*os_);
    publisher_.emplace(*writer_, picture_, config.settings);
    publisher_->start(showError_);
    desktop_.emplace(*writer_, desktopPicture_, desktop);

    gMenu = this;
    frontHook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, onForeground, 0, 0, WINEVENT_OUTOFCONTEXT);
    update();
}

HeadsetMenuWin::~HeadsetMenuWin()
{
    release();
}

void HeadsetMenuWin::release()
{
    if (released_) {
        return;
    }
    released_ = true;
    if (gMenu == this) {
        gMenu = nullptr;
    }
    if (frontHook_ != nullptr) {
        UnhookWinEvent(static_cast<HWINEVENTHOOK>(frontHook_));
        frontHook_ = nullptr;
    }
    for (std::size_t i = 0; i < keys_.size(); ++i) {
        if (keys_[i].registered) {
            win::unregisterHotkey(hwnd_, kFirstHotkeyId + static_cast<int>(i));
            keys_[i].registered = false;
        }
    }
    session_.close();
    if (desktop_) {
        desktop_->turnOff();
    }
    if (publisher_) {
        publisher_->stop();
    }
    stopWatchingGame();
}

void HeadsetMenuWin::onHotkey(int id)
{
    if (released_ || !publisher_) {
        return;
    }
    checkFront();
    // Before the release is looked at: a press that waited in the queue may come from the
    // menu key, although that is up by now.
    session_.press(static_cast<MenuKey>(id - kFirstHotkeyId));
    update();
}

void HeadsetMenuWin::update()
{
    if (released_ || !publisher_) {
        return;
    }
    checkMenuKey();
    checkFront();
    checkGame();
    syncKeys();  // before drawing, so the keys never wait for it
    std::string error;
    if (!session_.isOpen()) {
        publisher_->hide();
        if (!desktop_->update(static_cast<std::int64_t>(GetTickCount64()), false, error)) {
            desktopError_ = error;
        }
        return;
    }
    desktop_->update(0, true, error);
    if (publisher_->show(session_.view(), error)) {
        showError_.clear();
        return;
    }
    showError_ = error;
    session_.close();
    syncKeys();
}

MenuMessage HeadsetMenuWin::toggleDesktop()
{
    if (released_ || !desktop_) {
        return {"No desktop in the headset: " + showError_ + ".", true};
    }
    desktopError_.clear();
    if (desktop_->isOn()) {
        desktop_->turnOff();
        return {"Desktop hidden", false};
    }
    if (session_.gamePid() == 0) {
        return {"No desktop in the headset: start a game first.", true};
    }
    if (std::string error; !desktop_->turnOn(error)) {
        return {"No desktop in the headset: " + error + ".", true};
    }
    session_.close();  // the person asked for the desktop, not for what is over it
    update();
    return {"Desktop shown", false};
}

void HeadsetMenuWin::checkMenuKey()
{
    if (const std::uint32_t key = session_.waitsForRelease(); key != 0 && !win::isKeyDown(key)) {
        session_.menuKeyReleased();
    }
}

void HeadsetMenuWin::checkFront()
{
    DWORD pid = 0;
    if (const HWND front = GetForegroundWindow()) {
        GetWindowThreadProcessId(front, &pid);
    }
    const std::uint64_t now = GetTickCount64();
    if (pid == frontPid_ && (frontKnown_ || now - frontCheckedMs_ < kLookAgainMs)) {
        return;
    }
    const std::string exe = pid != 0 ? win::processExeName(pid) : std::string();
    frontPid_ = pid;
    frontKnown_ = pid == 0 || !exe.empty();
    frontCheckedMs_ = now;
    session_.frontChanged(exe, pid);
}

void HeadsetMenuWin::checkGame()
{
    if (session_.gamePid() != watchedPid_) {
        stopWatchingGame();
        watchedPid_ = session_.gamePid();
        watched_ = OpenProcess(SYNCHRONIZE, FALSE, watchedPid_);
        gameCheckedMs_ = GetTickCount64();
    }
    if (watchedPid_ == 0) {
        return;
    }
    bool ended = false;
    if (watched_ != nullptr) {
        ended = WaitForSingleObject(watched_, 0) == WAIT_OBJECT_0;
    } else if (GetTickCount64() - gameCheckedMs_ >= kLookAgainMs) {
        gameCheckedMs_ = GetTickCount64();
        ended = win::processExeName(watchedPid_).empty();
    }
    if (ended) {
        stopWatchingGame();
        desktop_->turnOff();
        session_.gameEnded();
    }
}

void HeadsetMenuWin::stopWatchingGame()
{
    if (watched_ != nullptr) {
        CloseHandle(watched_);
        watched_ = nullptr;
    }
    watchedPid_ = 0;
}

void HeadsetMenuWin::syncKeys()
{
    std::array<bool, kMenuKeyCount> wanted{};
    const std::vector<KeyBinding> bindings = keyBindings(session_.wantedKeys(), hotkey_);
    for (const KeyBinding& binding : bindings) {
        wanted[static_cast<std::size_t>(binding.key)] = true;
    }
    for (std::size_t i = 0; i < keys_.size(); ++i) {
        if (!wanted[i]) {
            if (keys_[i].registered) {
                win::unregisterHotkey(hwnd_, kFirstHotkeyId + static_cast<int>(i));
            }
            keys_[i].registered = false;
            keys_[i].tried = false;
        }
    }
    for (const KeyBinding& binding : bindings) {
        Key& key = keys_[static_cast<std::size_t>(binding.key)];
        if (key.tried) {
            continue;
        }
        key.tried = true;
        std::string why;
        key.registered = win::registerHotkey(hwnd_, kFirstHotkeyId + static_cast<int>(binding.key), binding.hotkey, why, binding.repeats);
        key.error.clear();
        if (!key.registered) {
            key.error = "Can't use " + binding.name + ": " + why + ".";
            session_.say({key.error, true});
        }
    }
}

std::vector<std::string> HeadsetMenuWin::warnings() const
{
    std::vector<std::string> out;
    if (!showError_.empty()) {
        out.push_back("The menu can't be shown: " + showError_ + ".");
    }
    if (!desktopError_.empty()) {
        out.push_back("The desktop can't be shown: " + desktopError_ + ".");
    }
    for (const Key& key : keys_) {
        if (!key.error.empty()) {
            out.push_back(key.error);
        }
    }
    return out;
}

}  // namespace srxr::frontend::menu
