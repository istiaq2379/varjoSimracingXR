#include "RigAnchor.h"

#include <cmath>
#include <limits>
#include <locale>
#include <sstream>

namespace srxr::detection
{
namespace
{
// Narrowing a parsed double to float relies on IEC 559 rounding and overflow to infinity.
static_assert(std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559);

// Below this, the horizontal part of a unit view direction is rounding noise and has no
// yaw. A limit of float precision, the same as in the bench's SeatedAnchor.cpp.
constexpr float kNoHeading = 1e-6f;

double lengthSquared(Quat q)
{
    const double x = q.x, y = q.y, z = q.z, w = q.w;
    return x * x + y * y + z * z + w * w;
}

// The pose with a unit quaternion, or no result when it is not finite or the quaternion is
// zero. A quaternion that is already unit to float precision is left alone: normalising it
// again could change its last bit, and an anchor has to survive save and load bit for bit.
// Rounding a normalised quaternion to float moves its squared length by at most about half
// an epsilon, so whatever this returns passes that check the next time.
std::optional<Pose> unitPose(const Pose& pose)
{
    if (!isFinite(pose)) {
        return std::nullopt;
    }
    const Quat q = pose.orientation;
    const double n2 = lengthSquared(q);  // double: no float overflows or underflows here
    if (!(n2 > 0.0)) {
        return std::nullopt;
    }
    if (std::fabs(n2 - 1.0) <= std::numeric_limits<float>::epsilon()) {
        return pose;
    }
    const double n = std::sqrt(n2);
    return Pose{{static_cast<float>(q.x / n), static_cast<float>(q.y / n), static_cast<float>(q.z / n),
                 static_cast<float>(q.w / n)},
                pose.position};
}

// Reads the one JSON object described in RigAnchor.h. Small on purpose: src/detection does
// not depend on src/config, which has the full JSON reader.
class AnchorTextParser
{
public:
    explicit AnchorTextParser(std::string_view text) : text_(text) {}

    AnchorParse parse()
    {
        Pose pose;
        if (!readObject(pose)) {
            return {std::nullopt, error_};
        }
        const double n = std::sqrt(lengthSquared(pose.orientation));
        if (!(std::fabs(n - 1.0) <= kAnchorUnitTolerance)) {
            fail("orientation", "the quaternion is not unit length");
            return {std::nullopt, error_};
        }
        return {unitPose(pose), {}};
    }

private:
    bool readObject(Pose& pose)
    {
        if (text_.size() > kMaxAnchorTextLength) {
            return fail("", "the text is too long");
        }
        if (!take('{')) {
            return fail("", "expected '{'");
        }
        bool hasVersion = false;
        bool hasPosition = false;
        bool hasOrientation = false;
        if (!take('}')) {
            do {
                if (!readField(pose, hasVersion, hasPosition, hasOrientation)) {
                    return false;
                }
            } while (take(','));
            if (!take('}')) {
                return fail("", "expected ',' or '}' after a field");
            }
        }
        skipSpace();
        if (pos_ != text_.size()) {
            return fail("", "unexpected text after the closing '}'");
        }
        if (!hasVersion) {
            return fail("version", "missing");
        }
        if (!hasPosition) {
            return fail("position_m", "missing");
        }
        if (!hasOrientation) {
            return fail("orientation", "missing");
        }
        return true;
    }

    bool readField(Pose& pose, bool& hasVersion, bool& hasPosition, bool& hasOrientation)
    {
        std::string_view name;
        if (!readName(name)) {
            return false;
        }
        bool* seen = name == "version"       ? &hasVersion
                     : name == "position_m"  ? &hasPosition
                     : name == "orientation" ? &hasOrientation
                                             : nullptr;
        if (seen == nullptr) {
            return fail(name, "unknown field");
        }
        if (*seen) {
            return fail(name, "given more than once");
        }
        *seen = true;
        if (!take(':')) {
            return fail(name, "expected ':' after the name");
        }
        if (seen == &hasVersion) {
            double version = 0.0;
            if (!readNumber(name, version)) {
                return false;
            }
            return version == kAnchorTextVersion || fail(name, "unsupported version");
        }
        if (seen == &hasPosition) {
            float v[3] = {};
            if (!readArray(name, v, 3, "expected exactly 3 numbers in [ ]")) {
                return false;
            }
            pose.position = {v[0], v[1], v[2]};
            return true;
        }
        float v[4] = {};
        if (!readArray(name, v, 4, "expected exactly 4 numbers in [ ]")) {
            return false;
        }
        pose.orientation = {v[0], v[1], v[2], v[3]};
        return true;
    }

    // Printable ASCII without escapes: no known name needs more, and the name of an unknown
    // field goes into the error, which ends up in a log.
    bool readName(std::string_view& name)
    {
        if (!take('"')) {
            return fail("", "expected a field name in quotes");
        }
        const std::size_t start = pos_;
        while (pos_ < text_.size() && text_[pos_] != '"') {
            const char c = text_[pos_];
            if (c < ' ' || c > '~' || c == '\\') {
                return fail("", "unexpected character in a field name");
            }
            ++pos_;
        }
        if (pos_ == text_.size()) {
            return fail("", "the text ends inside a field name");
        }
        name = text_.substr(start, pos_ - start);
        ++pos_;
        return true;
    }

    bool readArray(std::string_view field, float* out, int count, const char* wrongCount)
    {
        if (!take('[')) {
            return fail(field, wrongCount);
        }
        for (int i = 0; i < count; ++i) {
            if (i > 0 && !take(',')) {
                return fail(field, wrongCount);
            }
            double value = 0.0;
            if (!readNumber(field, value)) {
                return false;
            }
            out[i] = static_cast<float>(value);
            if (!std::isfinite(out[i])) {
                return fail(field, "a number is out of range");
            }
        }
        return take(']') || fail(field, wrongCount);
    }

    // The JSON number grammar, so NaN, Infinity, hex, a leading '+' and a decimal comma are
    // all refused before the conversion. Read as double and narrowed by the caller: that
    // gives back the exact float for the digits anchorToText writes, denormals included.
    bool readNumber(std::string_view field, double& out)
    {
        skipSpace();
        const std::size_t start = pos_;
        takeChar('-');
        bool ok = takeChar('0') || takeDigits();
        if (ok && takeChar('.')) {
            ok = takeDigits();
        }
        if (ok && (takeChar('e') || takeChar('E'))) {
            if (!takeChar('+')) {
                takeChar('-');
            }
            ok = takeDigits();
        }
        if (!ok) {
            return fail(field, "expected a finite number");
        }
        std::istringstream in{std::string(text_.substr(start, pos_ - start))};
        in.imbue(std::locale::classic());
        if (!(in >> out)) {
            return fail(field, "a number is out of range");
        }
        return true;
    }

    void skipSpace()
    {
        while (pos_ < text_.size() &&
               (text_[pos_] == ' ' || text_[pos_] == '\t' || text_[pos_] == '\n' || text_[pos_] == '\r')) {
            ++pos_;
        }
    }

    bool take(char c)
    {
        skipSpace();
        return takeChar(c);
    }

    bool takeChar(char c)
    {
        if (pos_ < text_.size() && text_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool takeDigits()
    {
        const std::size_t start = pos_;
        while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
            ++pos_;
        }
        return pos_ > start;
    }

    bool fail(std::string_view field, const char* problem)
    {
        error_ = field.empty() ? "anchor" : std::string(field);
        error_ += ": ";
        error_ += problem;
        return false;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    std::string error_;
};
}  // namespace

std::optional<Pose> levelHeadPose(const Pose& head)
{
    const std::optional<Pose> unit = unitPose(head);
    if (!unit) {
        return std::nullopt;
    }
    const Vec3 forward = rotate(unit->orientation, {0.0f, 0.0f, -1.0f});
    float yaw = 0.0f;
    if (std::fabs(forward.x) >= kNoHeading || std::fabs(forward.z) >= kNoHeading) {
        // A yaw of t about +Y turns -Z into (-sin t, 0, -cos t).
        yaw = std::atan2(-forward.x, -forward.z);
    }
    return unitPose({fromAxisAngle({0.0f, 1.0f, 0.0f}, yaw), unit->position});
}

bool RigAnchor::recenter(const Pose& headInGame, const Pose& anchorSpaceInGame) noexcept
{
    const std::optional<Pose> head = unitPose(headInGame);
    const std::optional<Pose> space = unitPose(anchorSpaceInGame);
    if (!head || !space) {
        return false;
    }
    // levelHeadPose also refuses a position that overflowed in compose.
    const std::optional<Pose> level = levelHeadPose(compose(inverse(*space), *head));
    if (!level) {
        return false;
    }
    anchor_ = level;
    anchorSpaceInGame_ = space;
    return true;
}

bool RigAnchor::set(const Pose& anchorInAnchorSpace) noexcept
{
    const std::optional<Pose> unit = unitPose(anchorInAnchorSpace);
    if (!unit) {
        return false;
    }
    anchor_ = unit;
    return true;
}

std::optional<Pose> RigAnchor::rigPoseInGame(const std::optional<Pose>& anchorSpaceInGame) noexcept
{
    if (anchorSpaceInGame) {
        if (const std::optional<Pose> space = unitPose(*anchorSpaceInGame)) {
            anchorSpaceInGame_ = space;
        }
    }
    if (!anchor_ || !anchorSpaceInGame_) {
        return std::nullopt;
    }
    return unitPose(compose(*anchorSpaceInGame_, *anchor_));
}

std::optional<std::string> anchorToText(const Pose& anchor) noexcept
{
    try {
        const std::optional<Pose> unit = unitPose(anchor);
        if (!unit) {
            return std::nullopt;
        }
        const Vec3 p = unit->position;
        const Quat q = unit->orientation;
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out.precision(std::numeric_limits<float>::max_digits10);
        out << "{\"version\": " << kAnchorTextVersion << ", \"position_m\": [" << p.x << ", " << p.y << ", " << p.z
            << "], \"orientation\": [" << q.x << ", " << q.y << ", " << q.z << ", " << q.w << "]}";
        return out.str();
    } catch (...) {
        return std::nullopt;
    }
}

AnchorParse anchorFromText(std::string_view text) noexcept
{
    try {
        return AnchorTextParser(text).parse();
    } catch (...) {
        return {};  // out of memory
    }
}
}  // namespace srxr::detection
