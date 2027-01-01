#include "PartDetector.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace srxr::detection
{
namespace
{
constexpr std::size_t kPlanes = 3;
// What the model's pictures were normalised with in training (ImageNet's mean and spread).
constexpr std::array<float, kPlanes> kMean = {0.485f, 0.456f, 0.406f};
constexpr std::array<float, kPlanes> kSpread = {0.229f, 0.224f, 0.225f};
constexpr float kClear = 0.5f;        // the grey of what is transparent
constexpr float kSamePlace = 0.5f;    // two boxes sharing this much are one part

bool usable(const ColourPicture& p)
{
    return p.width > 0 && p.height > 0 && p.rgba.size() == 4 * static_cast<std::size_t>(p.width) * static_cast<std::size_t>(p.height);
}

float area(const PixelRect& r) { return std::max(r.right - r.left, 0.0f) * std::max(r.bottom - r.top, 0.0f); }

// How much two boxes share, of what they cover together.
float overlap(const PixelRect& a, const PixelRect& b)
{
    const PixelRect both{std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
    const float shared = area(both);
    const float together = area(a) + area(b) - shared;
    return together > 0.0f ? shared / together : 0.0f;
}

// The part of the picture in and around the box.
ColourPicture cutOut(const ColourPicture& p, const PixelRect& box, float margin, int& left, int& top)
{
    const float acrossPx = (box.right - box.left) * margin, downPx = (box.bottom - box.top) * margin;
    left = std::clamp(static_cast<int>(std::floor(box.left - acrossPx)), 0, p.width - 1);
    top = std::clamp(static_cast<int>(std::floor(box.top - downPx)), 0, p.height - 1);
    const int right = std::clamp(static_cast<int>(std::ceil(box.right + acrossPx)), left + 1, p.width);
    const int bottom = std::clamp(static_cast<int>(std::ceil(box.bottom + downPx)), top + 1, p.height);
    ColourPicture out;
    out.width = right - left;
    out.height = bottom - top;
    for (int y = top; y < bottom; ++y) {
        const auto row = p.rgba.begin() + 4 * (static_cast<std::ptrdiff_t>(y) * p.width + left);
        out.rgba.insert(out.rgba.end(), row, row + 4 * static_cast<std::ptrdiff_t>(out.width));
    }
    return out;
}
}  // namespace

std::vector<float> partModelInput(const ColourPicture& picture, PartModelSize size)
{
    if (!usable(picture) || size.width <= 0 || size.height <= 0) {
        return {};
    }
    const std::size_t plane = static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height);
    std::vector<float> input(kPlanes * plane);
    const auto value = [&picture](int x, int y, std::size_t c) {
        const std::size_t i = 4 * (static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(x));
        const float alpha = static_cast<float>(picture.rgba[i + 3]) / 255.0f;
        return static_cast<float>(picture.rgba[i + c]) / 255.0f * alpha + kClear * (1.0f - alpha);
    };
    // Between the four nearest pixels, pixel middles on pixel middles, as in training.
    const auto place = [](int at, int to, int from, int& first, int& second) {
        const float p = std::clamp((static_cast<float>(at) + 0.5f) * static_cast<float>(from) / static_cast<float>(to) - 0.5f, 0.0f, static_cast<float>(from - 1));
        first = static_cast<int>(p);
        second = std::min(first + 1, from - 1);
        return p - static_cast<float>(first);
    };
    for (int y = 0; y < size.height; ++y) {
        int y0 = 0, y1 = 0;
        const float fy = place(y, size.height, picture.height, y0, y1);
        for (int x = 0; x < size.width; ++x) {
            int x0 = 0, x1 = 0;
            const float fx = place(x, size.width, picture.width, x0, x1);
            for (std::size_t c = 0; c < kPlanes; ++c) {
                const float above = value(x0, y0, c) * (1 - fx) + value(x1, y0, c) * fx;
                const float below = value(x0, y1, c) * (1 - fx) + value(x1, y1, c) * fx;
                input[c * plane + static_cast<std::size_t>(y) * static_cast<std::size_t>(size.width) + static_cast<std::size_t>(x)] =
                    (above * (1 - fy) + below * fy - kMean[c]) / kSpread[c];
            }
        }
    }
    return input;
}

std::vector<PicturePart> partsFromOutput(const PartModelOutput& output, int pictureWidth, int pictureHeight, float minScore, std::string& error)
{
    error.clear();
    const std::size_t guesses = output.boxes.size() / 4;
    if (output.classes != kPartKinds + 1 || guesses == 0 || output.boxes.size() != 4 * guesses || output.scores.size() != guesses * output.classes) {
        error = "The model in the models folder isn't one for the steering wheel and the button box. Train it with tools/part-detector.";
        return {};
    }
    const float w = static_cast<float>(pictureWidth), h = static_cast<float>(pictureHeight);
    std::vector<PicturePart> found;
    for (std::size_t g = 0; g < guesses; ++g) {
        const float* b = output.boxes.data() + 4 * g;
        PixelRect box{(b[0] - b[2] / 2) * w, (b[1] - b[3] / 2) * h, (b[0] + b[2] / 2) * w, (b[1] + b[3] / 2) * h};
        box = {std::clamp(box.left, 0.0f, w), std::clamp(box.top, 0.0f, h), std::clamp(box.right, 0.0f, w), std::clamp(box.bottom, 0.0f, h)};
        if (!(area(box) >= 1.0f)) {  // also when a number isn't one
            continue;
        }
        for (std::size_t k = 0; k < kPartKinds; ++k) {
            const float score = 1.0f / (1.0f + std::exp(-output.scores[g * output.classes + k]));
            if (score >= minScore) {
                found.push_back({static_cast<PartKind>(k), box, score, true, false});
            }
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const PicturePart& a, const PicturePart& b) { return a.score > b.score; });
    std::vector<PicturePart> parts;
    for (const PicturePart& part : found) {
        // One place holds one part, whatever its kind: the better guess stays.
        if (std::none_of(parts.begin(), parts.end(), [&part](const PicturePart& better) { return overlap(better.box, part.box) > kSamePlace; })) {
            parts.push_back(part);
        }
    }
    return parts;
}

PictureFind findInPicture(const ColourPicture& picture, const PartModel& model, PartKind alone, const PictureFindLimits& limits)
{
    PictureFind find;
    if (!usable(picture)) {
        find.note = "The picture is empty.";
        return find;
    }
    std::string why = "There is no trained model yet.";
    if (model.run) {
        PartModelOutput output;
        why.clear();
        if (model.run(partModelInput(picture, model.size), output, why)) {
            find.parts = partsFromOutput(output, picture.width, picture.height, limits.minScore, why);
            if (find.parts.empty() && why.empty()) {
                why = "The model found neither a steering wheel nor a button box.";
            }
        }
    }
    std::string ignored;
    for (PicturePart& part : find.parts) {
        int left = 0, top = 0;
        const ColourPicture around = cutOut(picture, part.box, limits.marginShare, left, top);
        if (const auto outline = outlineFromPicture(around, 1.0, limits.outline, ignored)) {
            const PixelRect& o = outline->inPicture;
            const PixelRect edge{o.left + static_cast<float>(left), o.top + static_cast<float>(top), o.right + static_cast<float>(left), o.bottom + static_cast<float>(top)};
            if (overlap(edge, part.box) > kSamePlace) {  // else it is the edge of something else
                part.box = edge;
                part.outlined = true;
            }
        }
    }
    if (!find.parts.empty()) {
        return find;
    }
    std::string noOutline;
    if (const auto outline = outlineFromPicture(picture, 1.0, limits.outline, noOutline)) {
        find.parts.push_back({alone, outline->inPicture, 0.0f, false, true});
        find.note = why + " The outline search found one part.";
    } else {
        find.note = why + " The outline search: " + noOutline;
    }
    return find;
}

double heightFromWidth(const PicturePart& part, double widthM)
{
    const float width = part.box.right - part.box.left;
    return width > 0.0f ? widthM * static_cast<double>((part.box.bottom - part.box.top) / width) : 0.0;
}
}  // namespace srxr::detection
