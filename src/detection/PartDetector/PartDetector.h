#pragma once

// PartDetector: where the steering wheel and the button boxes are in a picture the person
// loads, and how big they are (M7b; SR-20, UT-48). Used in setup only, never while racing.
//
// The trained model finds the parts on any background. Without a model, or when it finds
// nothing, OutlineFinder looks for one part on a plain background. Running the model is the
// caller's (OnnxPartModelWin); this file prepares its input and reads its output, in plain
// C++17. The model is an RF-DETR detector trained with tools/part-detector: class 0 is the
// steering wheel, class 1 the button box, and the last class means nothing.

#include "OutlineFinder.h"

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace srxr::detection
{
enum class PartKind { Wheel = 0, ButtonBox = 1 };
constexpr std::size_t kPartKinds = 2;

struct PicturePart {
    PartKind kind = PartKind::Wheel;
    PixelRect box;
    float score = 0.0f;     // 0 to 1; 0 when the outline search found it
    bool byModel = false;
    bool outlined = false;  // the box is the part's own edge and not only the model's box
};

struct PartModelSize {
    int width = 0;
    int height = 0;
};

// What the model gives for one picture: a box (middle x, middle y, width, height, each a share
// of the picture) and a raw score per class, for each of its guesses.
struct PartModelOutput {
    std::vector<float> boxes;
    std::vector<float> scores;
    std::size_t classes = 0;
};

// False with the cause when the model can't be run.
using RunPartModel = std::function<bool(const std::vector<float>& input, PartModelOutput& output, std::string& error)>;

struct PartModel {
    PartModelSize size;
    RunPartModel run;  // empty: no model
};

struct PictureFindLimits {
    float minScore = 0.0f;     // the least score of a part, 0 to 1
    float marginShare = 0.0f;  // how far around the model's box the part's own edge is looked for
    OutlineLimits outline;
};

struct PictureFind {
    std::vector<PicturePart> parts;  // the best first
    std::string note;                // why there is no part, or why the model wasn't used; one sentence or two
};

// The picture as the model takes it: red, green and blue planes, the picture stretched to
// size. What is transparent counts as grey. Empty for a picture or size that isn't usable.
std::vector<float> partModelInput(const ColourPicture& picture, PartModelSize size);

// The guesses at or above minScore, the best first, without a second one of the same kind in
// the same place. Empty with the cause when the output isn't this model's.
std::vector<PicturePart> partsFromOutput(const PartModelOutput& output, int pictureWidth, int pictureHeight, float minScore, std::string& error);

// Runs the model, if there is one, and looks for the parts' own edges in and around its
// boxes. Else, or when it finds nothing, the outline search takes the whole picture as one
// part of the kind `alone`.
PictureFind findInPicture(const ColourPicture& picture, const PartModel& model, PartKind alone, const PictureFindLimits& limits);

// The part's height from its real width, taking the picture as from straight ahead.
double heightFromWidth(const PicturePart& part, double widthM);
}  // namespace srxr::detection
