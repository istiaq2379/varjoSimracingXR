// DesktopPanel: the Windows desktop as a panel in the headset (M12b; SR-19, SR-14, IF-12;
// UT-45): launcher.json's "desktopPanel" section, the picture's size, the mouse pointer's
// picture, and when a frame is drawn and published. Owner: frontend-dev.
//
// Portable C++17. Capturing and drawing are behind DesktopPicture (DesktopPictureWin.h). It
// uses the headset menu's shared memory with textures of its own, so the layer shows it as it
// shows the menu and knows nothing about it. There is one panel: an open menu covers the
// desktop, which comes back when the menu closes. Nothing is captured while it is off.
#pragma once

#include "FileAccess.h"  // IsFileFn, ReadTextFn
#include "PanelShare.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace srxr::frontend::menu {

// ---- launcher.json's "desktopPanel" section ------------------------------------------

inline constexpr const char* kDesktopSection = "desktopPanel";

// The values are the schema's defaults.
struct DesktopSettings {
    std::uint32_t monitor = 1;    // 1: the main one, then the others in Windows' order
    double distanceMeters = 1.4;  // as headsetMenu's
    double belowEyeMeters = 0.1;
    double widthMeters = 1.4;
    std::uint32_t pictureWidthPixels = 2048;  // at most; a smaller desktop keeps its size
    std::uint32_t framesPerSecond = 30;       // at most
};

struct DesktopConfig {
    DesktopSettings settings;
    bool sectionMissing = false;
    std::vector<std::string> problems;  // what was refused, each named; the defaults hold there
};
DesktopConfig parseDesktopConfig(std::string_view launcherJsonText);
// From the first launcher.json that has the section; the defaults when none has.
DesktopConfig loadDesktopConfig(const std::filesystem::path& dataRoot, const std::filesystem::path& exeDir, const IsFileFn& isFile,
                                const ReadTextFn& readText);

// ---- Pictures -------------------------------------------------------------------------

struct PixelSize {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};
inline bool operator==(const PixelSize& a, const PixelSize& b) { return a.width == b.width && a.height == b.height; }

// The desktop's shape at no more than maxWidth, within the panel's limits, never enlarged
// except to reach the smallest size allowed.
PixelSize panelPictureSize(PixelSize desktop, std::uint32_t maxWidth);

// Where in the captured picture the corners of the upright desktop are: top left, top right,
// bottom right, bottom left, each x and y from 0 to 1. quarterTurns: clockwise, 0 to 3.
std::array<std::array<float, 2>, 4> cornersOf(std::uint32_t quarterTurns);

// The mouse pointer as Windows gives it with a captured frame (DXGI_OUTDUPL_POINTER_SHAPE_INFO).
enum class PointerKind {
    Monochrome,   // 1 bit a pixel: the AND mask above the XOR mask, so height is twice the pointer's
    Color,        // BGRA
    MaskedColor,  // BGR, and a byte that is 0 for a plain pixel and not 0 for one that inverts
};
struct PointerPicture {
    PixelSize size;
    std::vector<std::uint8_t> rgba;  // size.width * size.height * 4; empty: nothing to draw
};
// Pixels that invert the screen become white with a black edge, which shows on any background.
// Empty for a shape whose numbers don't fit its bytes.
PointerPicture pointerPicture(PointerKind kind, std::uint32_t width, std::uint32_t height, std::uint32_t pitch,
                              const std::vector<std::uint8_t>& bytes);

class DesktopPicture {
public:
    virtual ~DesktopPicture() = default;

    // Starts capturing this monitor and gives its upright size. False with the cause.
    virtual bool open(std::uint32_t monitor, PixelSize& desktop, std::string& error) = 0;
    virtual void close() = 0;
    // As MenuPicture::create.
    virtual bool create(std::uint32_t textureId, PixelSize size, std::uint64_t& adapterLuid, std::string& error) = 0;

    enum class Result {
        Drawn,
        Same,    // nothing has changed since the last one drawn
        Busy,    // the layer is copying it: try again soon
        Lost,    // Windows ended the capture (another resolution, the lock screen): open again
        Failed,  // this texture can't be used any more
    };
    virtual Result draw(std::string& error) = 0;
};

// ---- Showing it -----------------------------------------------------------------------

class DesktopPublisher {
public:
    // Fixed mechanics: how long after a lost capture to try again.
    static constexpr std::int64_t kReopenMs = 500;
    // Apart from the menu's ids, which count from 1: an id is never used twice in one process.
    static constexpr std::uint32_t kFirstTextureId = 0x40000000u;

    // Both must outlive the publisher.
    DesktopPublisher(panel::PanelShareWriter& writer, DesktopPicture& picture, const DesktopSettings& settings);

    // False with the cause: it stays off.
    bool turnOn(std::string& error);
    void turnOff();
    bool isOn() const { return on_; }

    // Call it often while it is on. menuOpen: the menu has the panel now. False with the cause
    // when the desktop can't be shown; it is off then. A lost capture isn't a failure: the last
    // picture stays until Windows gives a new one.
    bool update(std::int64_t nowMs, bool menuOpen, std::string& error);

private:
    bool open(std::string& error);
    bool ensureTexture(std::string& error);
    bool publish(bool open, std::string& error);

    panel::PanelShareWriter& writer_;
    DesktopPicture& picture_;
    DesktopSettings settings_;
    panel::PanelContent content_;
    std::uint32_t nextTextureId_ = kFirstTextureId;
    std::uint32_t lastPictureNumber_ = 0;
    bool on_ = false;
    bool capturing_ = false;
    bool shown_ = false;  // the block says this desktop's picture, open
    std::int64_t nextMs_ = 0;
};

}  // namespace srxr::frontend::menu
