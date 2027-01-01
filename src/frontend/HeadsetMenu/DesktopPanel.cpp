// DesktopPanel: the desktop in the headset, without Windows (M12b; SR-19, SR-14, IF-12).
#include "DesktopPanel.h"

#include "JsonValue.h"
#include "LauncherLogic.h"  // pathToUtf8
#include "LauncherSection.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace srxr::frontend::menu {

namespace json = srxr::config::json;

// ---- launcher.json's "desktopPanel" section ------------------------------------------

namespace {

// The limits of schemas/launcher.schema.json.
struct Field {
    const char* name;
    double min;
    double max;
    double DesktopSettings::*number;
    std::uint32_t DesktopSettings::*whole;
};
constexpr Field kFields[] = {
    {"monitor", 1, 16, nullptr, &DesktopSettings::monitor},
    {"distanceMeters", 0.3, 5.0, &DesktopSettings::distanceMeters, nullptr},
    {"belowEyeMeters", -1.0, 1.0, &DesktopSettings::belowEyeMeters, nullptr},
    {"widthMeters", 0.1, 3.0, &DesktopSettings::widthMeters, nullptr},
    {"pictureWidthPixels", 256, 2048, nullptr, &DesktopSettings::pictureWidthPixels},
    {"framesPerSecond", 1, 60, nullptr, &DesktopSettings::framesPerSecond},
};

}  // namespace

DesktopConfig parseDesktopConfig(std::string_view launcherJsonText)
{
    DesktopConfig config;
    const json::ParseResult parsed = json::parse(launcherJsonText);
    if (!parsed.ok) {
        config.problems.push_back("not valid JSON: " + parsed.error);
        return config;
    }
    const json::Value* section = parsed.value.type == json::Type::Object ? parsed.value.find(kDesktopSection) : nullptr;
    if (section == nullptr) {
        config.sectionMissing = true;
        return config;
    }
    if (section->type != json::Type::Object) {
        config.problems.push_back(kDesktopSection + jsonPlace(*section) + "must be an object, not " + json::toString(section->type));
        return config;
    }
    for (const auto& member : section->members) {
        if (std::none_of(std::begin(kFields), std::end(kFields), [&](const Field& f) { return member.first == f.name; })) {
            config.problems.push_back(std::string(kDesktopSection) + "." + member.first + jsonPlace(member.second) + "unknown field, ignored");
        }
    }
    for (const Field& field : kFields) {
        const auto value = sectionNumber(kDesktopSection, *section, field.name, field.min, field.max, field.whole != nullptr, config.problems);
        if (value && field.whole != nullptr) {
            config.settings.*field.whole = static_cast<std::uint32_t>(*value);
        } else if (value) {
            config.settings.*field.number = *value;
        }
    }
    return config;
}

DesktopConfig loadDesktopConfig(const std::filesystem::path& dataRoot, const std::filesystem::path& exeDir, const IsFileFn& isFile,
                                const ReadTextFn& readText)
{
    DesktopConfig config;
    const SectionLookup lookup =
        findLauncherSection(kDesktopSection, dataRoot, exeDir, isFile, readText, [&config](const std::string& text) {
            config = parseDesktopConfig(text);
            return !config.sectionMissing;
        });
    if (!lookup.found) {
        config = {};
        config.sectionMissing = lookup.source.empty();
        if (!lookup.source.empty()) {
            config.problems.push_back(lookup.error);
        }
        return config;
    }
    for (std::string& problem : config.problems) {
        problem.insert(0, pathToUtf8(lookup.source) + ": ");
    }
    return config;
}

// ---- Pictures -------------------------------------------------------------------------

PixelSize panelPictureSize(PixelSize desktop, std::uint32_t maxWidth)
{
    if (desktop.width == 0 || desktop.height == 0) {
        return {};
    }
    const double w = desktop.width, h = desktop.height;
    const double scale = std::min({1.0, maxWidth / w, panel::kPanelMaxPixels / h});
    const auto size = [&](double pixels) {
        return std::clamp(static_cast<std::uint32_t>(std::lround(pixels * scale)), panel::kPanelMinPixels, panel::kPanelMaxPixels);
    };
    return {size(w), size(h)};
}

std::array<std::array<float, 2>, 4> cornersOf(std::uint32_t quarterTurns)
{
    constexpr std::array<std::array<float, 2>, 4> kUpright{{{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
    std::array<std::array<float, 2>, 4> out{};
    for (std::size_t i = 0; i < 4; ++i) {
        out[i] = kUpright[(i + 4 - quarterTurns % 4) % 4];
    }
    return out;
}

PointerPicture pointerPicture(PointerKind kind, std::uint32_t width, std::uint32_t height, std::uint32_t pitch,
                              const std::vector<std::uint8_t>& bytes)
{
    constexpr std::uint32_t kLargest = 1024;  // Windows' largest pointers are 256
    const bool mono = kind == PointerKind::Monochrome;
    const std::uint32_t rows = mono ? height / 2 : height;
    const std::uint32_t rowBytes = mono ? (width + 7) / 8 : width * 4;
    if (width == 0 || rows == 0 || width > kLargest || rows > kLargest || pitch < rowBytes || pitch > kLargest * 8 ||
        bytes.size() < static_cast<std::size_t>(pitch) * (mono ? rows * 2 : rows)) {
        return {};
    }
    PointerPicture out{{width, rows}, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * rows * 4, 0)};
    std::vector<bool> inverts(static_cast<std::size_t>(width) * rows, false);
    const auto set = [&](std::size_t i, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
        out.rgba[i * 4] = r;
        out.rgba[i * 4 + 1] = g;
        out.rgba[i * 4 + 2] = b;
        out.rgba[i * 4 + 3] = a;
    };
    for (std::uint32_t y = 0; y < rows; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * width + x;
            if (mono) {
                const auto bit = [&](std::uint32_t row) { return (bytes[static_cast<std::size_t>(row) * pitch + x / 8] >> (7 - x % 8) & 1) != 0; };
                const bool keeps = bit(y), flips = bit(y + rows);
                inverts[i] = keeps && flips;
                if (!keeps) {
                    const std::uint8_t c = flips ? 255 : 0;
                    set(i, c, c, c, 255);
                }
                continue;
            }
            const std::uint8_t* p = &bytes[static_cast<std::size_t>(y) * pitch + x * 4u];
            if (kind == PointerKind::Color) {
                set(i, p[2], p[1], p[0], p[3]);
            } else if (p[3] == 0) {
                set(i, p[2], p[1], p[0], 255);
            } else {
                inverts[i] = (p[0] | p[1] | p[2]) != 0;
            }
        }
    }
    for (std::uint32_t y = 0; y < rows; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * width + x;
            if (inverts[i]) {
                set(i, 255, 255, 255, 255);
            } else if (out.rgba[i * 4 + 3] == 0 && ((x > 0 && inverts[i - 1]) || (x + 1 < width && inverts[i + 1]) ||
                                                    (y > 0 && inverts[i - width]) || (y + 1 < rows && inverts[i + width]))) {
                set(i, 0, 0, 0, 255);
            }
        }
    }
    return out;
}

// ---- Showing it -----------------------------------------------------------------------

DesktopPublisher::DesktopPublisher(panel::PanelShareWriter& writer, DesktopPicture& picture, const DesktopSettings& settings)
    : writer_(writer), picture_(picture), settings_(settings)
{
    content_.distanceM = static_cast<float>(settings.distanceMeters);
    content_.belowEyeM = static_cast<float>(settings.belowEyeMeters);
    content_.widthM = static_cast<float>(settings.widthMeters);
}

bool DesktopPublisher::publish(bool open, std::string& error)
{
    content_.open = open;
    panel::PanelError why;
    if (!writer_.publish(content_, why)) {
        error = why.text;
        return false;
    }
    shown_ = open;
    return true;
}

bool DesktopPublisher::open(std::string& error)
{
    PixelSize desktop;
    if (!picture_.open(settings_.monitor, desktop, error)) {
        return false;
    }
    const PixelSize size = panelPictureSize(desktop, settings_.pictureWidthPixels);
    if (!(size == PixelSize{content_.widthPixels, content_.heightPixels})) {
        content_.widthPixels = size.width;
        content_.heightPixels = size.height;
        content_.textureId = 0;
    }
    capturing_ = true;
    return true;
}

bool DesktopPublisher::ensureTexture(std::string& error)
{
    if (content_.textureId != 0) {
        return true;
    }
    const std::uint32_t id = nextTextureId_++;
    if (!picture_.create(id, {content_.widthPixels, content_.heightPixels}, content_.adapterLuid, error)) {
        return false;
    }
    content_.textureId = id;
    content_.pictureNumber = 0;
    return true;
}

bool DesktopPublisher::turnOn(std::string& error)
{
    if (on_) {
        return true;
    }
    if (!writer_.started()) {
        panel::PanelError why;
        if (!writer_.start(why)) {
            error = why.text;
            return false;
        }
    }
    content_.pictureNumber = 0;  // never an old desktop, not even for one frame
    if (!open(error)) {
        return false;
    }
    on_ = true;
    nextMs_ = 0;
    return true;
}

void DesktopPublisher::turnOff()
{
    if (capturing_) {
        picture_.close();
        capturing_ = false;
    }
    on_ = false;
    if (shown_) {
        shown_ = false;
        std::string ignored;  // another launcher has the block now, so ours isn't shown
        publish(false, ignored);
    }
}

bool DesktopPublisher::update(std::int64_t nowMs, bool menuOpen, std::string& error)
{
    if (!on_) {
        return true;
    }
    if (menuOpen) {
        shown_ = false;  // the block says the menu's picture
        return true;
    }
    if (shown_ && nowMs < nextMs_) {
        return true;
    }
    if (!capturing_) {
        if (nowMs < nextMs_) {
            return true;
        }
        std::string ignored;  // the lock screen can't be captured, for as long as it is there
        if (!open(ignored)) {
            nextMs_ = nowMs + kReopenMs;
            return true;
        }
    }
    // A texture that failed, e.g. because a game ended while copying it, is replaced once.
    constexpr int kTries = 2;
    for (int i = 0; i < kTries && ensureTexture(error); ++i) {
        const DesktopPicture::Result result = picture_.draw(error);
        if (result == DesktopPicture::Result::Failed) {
            content_.textureId = 0;
            continue;
        }
        if (result == DesktopPicture::Result::Lost) {
            picture_.close();
            capturing_ = false;
            nextMs_ = nowMs + kReopenMs;
            return true;
        }
        if (result == DesktopPicture::Result::Drawn) {
            if (++lastPictureNumber_ == 0) {
                ++lastPictureNumber_;  // 0 means none
            }
            content_.pictureNumber = lastPictureNumber_;
            nextMs_ = nowMs + 1000 / settings_.framesPerSecond;
        }
        const bool news = result == DesktopPicture::Result::Drawn || !shown_;
        if (content_.pictureNumber != 0 && news && !publish(true, error)) {
            break;
        }
        return true;
    }
    turnOff();
    return false;
}

}  // namespace srxr::frontend::menu
