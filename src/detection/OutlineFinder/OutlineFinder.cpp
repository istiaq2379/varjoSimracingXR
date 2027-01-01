#include "OutlineFinder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace srxr::detection
{
namespace
{
constexpr float kPiF = 3.14159265f;

std::string number(double value, int decimals)
{
    const double scale = std::pow(10.0, decimals);
    std::string text = std::to_string(std::round(value * scale) / scale);
    return text.substr(0, text.find('.') + (decimals > 0 ? static_cast<std::size_t>(decimals) + 1 : 0));
}

// --- The picture's outline ----------------------------------------------------------------------

// 1 where the part is. Empty with the cause when the picture's background isn't plain.
std::vector<uint8_t> partPixels(const ColourPicture& p, int tolerance, std::string& error)
{
    const std::size_t count = static_cast<std::size_t>(p.width) * static_cast<std::size_t>(p.height);
    std::vector<uint8_t> part(count);
    std::size_t clear = 0;
    for (std::size_t i = 0; i < count; ++i) {
        part[i] = p.rgba[4 * i + 3] >= 128 ? 1 : 0;
        clear += part[i] == 0 ? 1 : 0;
    }
    if (clear * 100 >= count) {
        return part;  // cut out
    }
    std::vector<std::size_t> border;
    for (int x = 0; x < p.width; ++x) {
        border.push_back(static_cast<std::size_t>(x));
        border.push_back(count - 1 - static_cast<std::size_t>(x));
    }
    for (int y = 1; y + 1 < p.height; ++y) {
        border.push_back(static_cast<std::size_t>(y) * p.width);
        border.push_back(static_cast<std::size_t>(y) * p.width + p.width - 1);
    }
    std::array<int, 3> background{};
    for (std::size_t c = 0; c < 3; ++c) {
        std::vector<uint8_t> values;
        for (const std::size_t i : border) {
            values.push_back(p.rgba[4 * i + c]);
        }
        std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2), values.end());
        background[c] = values[values.size() / 2];
    }
    const auto isBackground = [&](std::size_t i) {
        int off = 0;
        for (std::size_t c = 0; c < 3; ++c) {
            off = std::max(off, std::abs(p.rgba[4 * i + c] - background[c]));
        }
        return off <= tolerance;
    };
    const auto plain = std::count_if(border.begin(), border.end(), isBackground);
    if (static_cast<double>(plain) < 0.95 * static_cast<double>(border.size())) {
        error = "The picture's background isn't plain, or the part reaches the picture's edge. Use a picture of the whole part on a plain background, or with the background cut out.";
        return {};
    }
    for (std::size_t i = 0; i < count; ++i) {
        part[i] = isBackground(i) ? 0 : 1;
    }
    return part;
}

// Keeps the largest connected area only. Returns its size and the next largest one's.
std::pair<std::size_t, std::size_t> keepLargest(std::vector<uint8_t>& part, int width, int height)
{
    std::vector<int> label(part.size(), 0);
    std::vector<std::size_t> stack;
    std::size_t largest = 0, second = 0;
    int largestLabel = 0, labels = 0;
    for (std::size_t seed = 0; seed < part.size(); ++seed) {
        if (part[seed] == 0 || label[seed] != 0) {
            continue;
        }
        label[seed] = ++labels;
        stack.push_back(seed);
        std::size_t size = 0;
        while (!stack.empty()) {
            const std::size_t i = stack.back();
            stack.pop_back();
            ++size;
            const int x = static_cast<int>(i % static_cast<std::size_t>(width)), y = static_cast<int>(i / static_cast<std::size_t>(width));
            const auto visit = [&](int nx, int ny) {
                const std::size_t n = static_cast<std::size_t>(ny) * width + nx;
                if (nx >= 0 && ny >= 0 && nx < width && ny < height && part[n] != 0 && label[n] == 0) {
                    label[n] = labels;
                    stack.push_back(n);
                }
            };
            visit(x + 1, y);
            visit(x - 1, y);
            visit(x, y + 1);
            visit(x, y - 1);
        }
        if (size > largest) {
            second = largest;
            largest = size;
            largestLabel = labels;
        } else {
            second = std::max(second, size);
        }
    }
    for (std::size_t i = 0; i < part.size(); ++i) {
        part[i] = label[i] != 0 && label[i] == largestLabel ? 1 : 0;
    }
    return {largest, second};
}

struct P2 {
    float x = 0.0f, y = 0.0f;
};

// The area's outer edge, along the pixels' sides, clockwise as seen (rows go down).
std::vector<P2> traceEdge(const std::vector<uint8_t>& part, int width, int height)
{
    const auto at = [&](int x, int y) { return x >= 0 && y >= 0 && x < width && y < height && part[static_cast<std::size_t>(y) * width + x] != 0; };
    const std::size_t first = static_cast<std::size_t>(std::find(part.begin(), part.end(), uint8_t{1}) - part.begin());
    const int startX = static_cast<int>(first % static_cast<std::size_t>(width)), startY = static_cast<int>(first / static_cast<std::size_t>(width));
    // Corners between pixels; heading 0 right, 1 down, 2 left, 3 up, the area on the right.
    constexpr int dx[4] = {1, 0, -1, 0}, dy[4] = {0, 1, 0, -1};
    int x = startX, y = startY, heading = 0;
    std::vector<P2> edge;
    do {
        edge.push_back({static_cast<float>(x), static_cast<float>(y)});
        x += dx[heading];
        y += dy[heading];
        // The two pixels ahead of this corner.
        const bool right = at(x - (heading == 1 || heading == 2 ? 1 : 0), y - (heading >= 2 ? 1 : 0));
        const bool left = at(x - (heading >= 2 ? 1 : 0), y - (heading == 0 || heading == 3 ? 1 : 0));
        if (!right) {
            heading = (heading + 1) % 4;
        } else if (left) {
            heading = (heading + 3) % 4;
        }
    } while ((x != startX || y != startY || heading != 0) && edge.size() <= 4 * part.size());
    return edge;
}

// The closed line smoothed over a few pixels: pixel sides only go across and down.
std::vector<P2> smoothed(const std::vector<P2>& line)
{
    constexpr int kReach = 4;
    std::vector<P2> out(line.size());
    const int n = static_cast<int>(line.size());
    for (int i = 0; i < n; ++i) {
        float sum = 0.0f;
        for (int k = -kReach; k <= kReach; ++k) {
            const float weight = static_cast<float>(kReach + 1 - std::abs(k));
            const P2& p = line[static_cast<std::size_t>(((i + k) % n + n) % n)];
            out[static_cast<std::size_t>(i)].x += weight * p.x;
            out[static_cast<std::size_t>(i)].y += weight * p.y;
            sum += weight;
        }
        out[static_cast<std::size_t>(i)].x /= sum;
        out[static_cast<std::size_t>(i)].y /= sum;
    }
    return out;
}

// --- Edges in a camera picture --------------------------------------------------------------------

constexpr int kDirections = 8;  // of an edge, over half a turn

int directionBin(float x, float y)
{
    float angle = std::atan2(y, x);
    if (angle < 0.0f) {
        angle += kPiF;
    }
    return static_cast<int>(angle / kPiF * kDirections + 0.5f) % kDirections;
}

// One line of the squared distance to the nearest marked pixel (Felzenszwalb and Huttenlocher).
void distanceLine(const float* in, float* out, int n, std::vector<int>& at, std::vector<float>& from)
{
    int k = 0;
    at[0] = 0;
    from[0] = -std::numeric_limits<float>::infinity();
    from[1] = std::numeric_limits<float>::infinity();
    const auto meet = [in](int q, int p) {
        return ((in[q] + static_cast<float>(q * q)) - (in[p] + static_cast<float>(p * p))) / static_cast<float>(2 * (q - p));
    };
    for (int q = 1; q < n; ++q) {
        float s = meet(q, at[static_cast<std::size_t>(k)]);
        while (s <= from[static_cast<std::size_t>(k)]) {
            --k;
            s = meet(q, at[static_cast<std::size_t>(k)]);
        }
        ++k;
        at[static_cast<std::size_t>(k)] = q;
        from[static_cast<std::size_t>(k)] = s;
        from[static_cast<std::size_t>(k) + 1] = std::numeric_limits<float>::infinity();
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (from[static_cast<std::size_t>(k) + 1] < static_cast<float>(q)) {
            ++k;
        }
        const int p = at[static_cast<std::size_t>(k)];
        out[q] = static_cast<float>((q - p) * (q - p)) + in[p];
    }
}

// For each edge direction, how far each pixel is from the nearest edge of about that direction.
struct EdgeMap {
    const CameraPicture* camera = nullptr;
    Pose rigToCamera;
    std::array<std::vector<float>, kDirections> distance;
    float cap = 0.0f;

    float at(int bin, float u, float v) const
    {
        const int width = camera->width, height = camera->height;
        if (!(u >= 0.0f && v >= 0.0f && u < static_cast<float>(width - 1) && v < static_cast<float>(height - 1))) {
            return cap;
        }
        const int x = static_cast<int>(u), y = static_cast<int>(v);
        const float fx = u - static_cast<float>(x), fy = v - static_cast<float>(y);
        const float* d = distance[static_cast<std::size_t>(bin)].data() + static_cast<std::ptrdiff_t>(y) * width + x;
        return (d[0] * (1 - fx) + d[1] * fx) * (1 - fy) + (d[width] * (1 - fx) + d[width + 1] * fx) * fy;
    }
};

EdgeMap edgesOf(const CameraPicture& camera, const FindLimits& limits)
{
    const int w = camera.width, h = camera.height;
    const std::size_t count = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    EdgeMap map;
    map.camera = &camera;
    map.rigToCamera = inverse(camera.cameraInRig);
    map.cap = limits.searchPx;
    // Slopes of the lightly smoothed picture: (1 2 1) across, central difference along.
    std::vector<float> gx(count), gy(count), size(count);
    const auto grey = [&](int x, int y) { return static_cast<float>(camera.grey[static_cast<std::size_t>(y) * w + x]); };
    for (int y = 1; y + 1 < h; ++y) {
        for (int x = 1; x + 1 < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * w + x;
            gx[i] = (grey(x + 1, y - 1) + 2 * grey(x + 1, y) + grey(x + 1, y + 1) - grey(x - 1, y - 1) - 2 * grey(x - 1, y) - grey(x - 1, y + 1)) / 8;
            gy[i] = (grey(x - 1, y + 1) + 2 * grey(x, y + 1) + grey(x + 1, y + 1) - grey(x - 1, y - 1) - 2 * grey(x, y - 1) - grey(x + 1, y - 1)) / 8;
            size[i] = std::sqrt(gx[i] * gx[i] + gy[i] * gy[i]);
        }
    }
    constexpr float kFar = 1.0e9f;
    for (std::vector<float>& d : map.distance) {
        d.assign(count, kFar);
    }
    for (int y = 1; y + 1 < h; ++y) {
        for (int x = 1; x + 1 < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * w + x;
            if (size[i] < limits.edgeContrast) {
                continue;
            }
            // Only the steepest pixel across the edge.
            const float steep = std::max(std::fabs(gx[i]), std::fabs(gy[i]));
            const int sx = static_cast<int>(std::lround(gx[i] / steep)), sy = static_cast<int>(std::lround(gy[i] / steep));
            if (size[i] < size[static_cast<std::size_t>(y + sy) * w + (x + sx)] || size[i] <= size[static_cast<std::size_t>(y - sy) * w + (x - sx)]) {
                continue;
            }
            const int bin = directionBin(gx[i], gy[i]);
            for (const int b : {bin, (bin + 1) % kDirections, (bin + kDirections - 1) % kDirections}) {
                map.distance[static_cast<std::size_t>(b)][i] = 0.0f;
            }
        }
    }
    const std::size_t longest = static_cast<std::size_t>(std::max(w, h));
    std::vector<int> at(longest);
    std::vector<float> from(longest + 1), in(longest), out(longest);
    for (std::vector<float>& d : map.distance) {
        for (int x = 0; x < w; ++x) {
            for (int y = 0; y < h; ++y) {
                in[static_cast<std::size_t>(y)] = d[static_cast<std::size_t>(y) * w + x];
            }
            distanceLine(in.data(), out.data(), h, at, from);
            for (int y = 0; y < h; ++y) {
                d[static_cast<std::size_t>(y) * w + x] = out[static_cast<std::size_t>(y)];
            }
        }
        for (int y = 0; y < h; ++y) {
            float* row = d.data() + static_cast<std::ptrdiff_t>(y) * w;
            std::copy(row, row + w, in.begin());
            distanceLine(in.data(), out.data(), w, at, from);
            for (int x = 0; x < w; ++x) {
                row[x] = std::min(std::sqrt(out[static_cast<std::size_t>(x)]), map.cap);
            }
        }
    }
    return map;
}

// --- The pose ------------------------------------------------------------------------------------------

using Step = std::array<float, 6>;  // metres along, then radians about, the rig's axes

Pose moved(const Pose& pose, const Step& step)
{
    const Vec3 turn{step[3], step[4], step[5]};
    const float angle = length(turn);
    Pose out = pose;
    out.position = pose.position + Vec3{step[0], step[1], step[2]};
    if (angle > 1e-9f) {
        Quat q = fromAxisAngle(turn * (1.0f / angle), angle) * pose.orientation;
        normalized(q, out.orientation);
    }
    return out;
}

// Each outline point's distance to the nearest edge, in every picture, every stride-th point.
// use returns false to stop.
template <class Use>
void eachDistance(const PartOutline& outline, const std::vector<EdgeMap>& maps, const Pose& partInRig, std::size_t stride, Use&& use)
{
    for (const EdgeMap& map : maps) {
        const Pose toCamera = compose(map.rigToCamera, partInRig);
        const Vec3 ex = rotate(toCamera.orientation, {1, 0, 0}), ey = rotate(toCamera.orientation, {0, 1, 0});
        const CameraPicture& c = *map.camera;
        for (std::size_t i = 0; i < outline.points.size(); i += stride) {
            const PartOutline::Point& o = outline.points[i];
            const Vec3 p = toCamera.position + ex * o.x + ey * o.y;
            if (p.z > -0.05f) {
                if (!use(map.cap)) {  // behind the camera, or touching it
                    return;
                }
                continue;
            }
            const float inv = -1.0f / p.z;
            const float u = c.cx + c.fx * p.x * inv, v = c.cy - c.fy * p.y * inv;
            // The edge's direction in the picture, and across it.
            const Vec3 along = ex * -o.normalY + ey * o.normalX;
            const float du = c.fx * (along.x + p.x * inv * along.z), dv = -c.fy * (along.y + p.y * inv * along.z);
            if (!use(map.at(directionBin(-dv, du), u, v))) {
                return;
            }
        }
    }
}

struct Candidate {
    Pose pose;
    float cost = 0.0f;
};

// The distances added up; stops once the sum passes enough.
float costOf(const PartOutline& outline, const std::vector<EdgeMap>& maps, const Pose& pose, std::size_t stride, float enough)
{
    float sum = 0.0f;
    eachDistance(outline, maps, pose, stride, [&sum, enough](float d) { return (sum += d) < enough; });
    return sum;
}

// Least squares on the distances, those at the cap left out (they pull nowhere), damped.
Pose refined(const PartOutline& outline, const std::vector<EdgeMap>& maps, Pose pose, float reach, int rounds)
{
    std::vector<float> base, side;
    const auto distances = [&](const Pose& p, std::vector<float>& out) {
        out.clear();
        eachDistance(outline, maps, p, 1, [&](float d) {
            out.push_back(std::min(d, reach));
            return true;
        });
        double sum = 0.0;
        for (const float d : out) {
            sum += static_cast<double>(d) * d;
        }
        return sum;
    };
    double cost = distances(pose, base), damping = 1e-3;
    constexpr Step kDelta = {5e-4f, 5e-4f, 5e-4f, 2e-3f, 2e-3f, 2e-3f};
    for (int round = 0; round < rounds && damping < 1e6; ++round) {
        std::array<std::vector<float>, 6> slopes;
        for (std::size_t k = 0; k < 6; ++k) {
            Step up{}, down{};
            up[k] = kDelta[k];
            down[k] = -kDelta[k];
            distances(moved(pose, up), slopes[k]);
            distances(moved(pose, down), side);
            for (std::size_t i = 0; i < side.size(); ++i) {
                slopes[k][i] = base[i] < reach ? (slopes[k][i] - side[i]) / (2 * kDelta[k]) : 0.0f;
            }
        }
        double a[6][7] = {};
        for (std::size_t r = 0; r < 6; ++r) {
            for (std::size_t i = 0; i < base.size(); ++i) {
                for (std::size_t c = 0; c < 6; ++c) {
                    a[r][c] += static_cast<double>(slopes[r][i]) * slopes[c][i];
                }
                a[r][6] -= static_cast<double>(slopes[r][i]) * base[i];
            }
            a[r][r] += damping * a[r][r] + 1e-6;
        }
        for (int p = 0; p < 6; ++p) {  // elimination; the matrix is symmetric and positive
            for (int r = 0; r < 6; ++r) {
                if (r != p) {
                    const double f = a[r][p] / a[p][p];
                    for (int c = p; c < 7; ++c) {
                        a[r][c] -= f * a[p][c];
                    }
                }
            }
        }
        Step step{};
        for (std::size_t k = 0; k < 6; ++k) {
            step[k] = static_cast<float>(a[k][6] / a[k][k]);
        }
        const Pose next = moved(pose, step);
        const double nextCost = isFinite(next) ? distances(next, side) : cost;
        if (isFinite(next) && nextCost < cost) {
            const bool settled = cost - nextCost < 1e-5 * cost;
            pose = next;
            cost = nextCost;
            base = side;
            damping *= 0.3;
            if (settled) {
                break;
            }
        } else {
            damping *= 8.0;
        }
    }
    return pose;
}

// The farthest any point of one placed outline is from the other: 0 for a round wheel turned
// about its middle, which is the same answer.
float apart(const PartOutline& outline, const Pose& a, const Pose& b)
{
    std::vector<Vec3> other;
    for (const PartOutline::Point& p : outline.points) {
        other.push_back(transformPoint(b, {p.x, p.y, 0.0f}));
    }
    float farthest = 0.0f;
    for (const PartOutline::Point& p : outline.points) {
        const Vec3 at = transformPoint(a, {p.x, p.y, 0.0f});
        float nearest = std::numeric_limits<float>::infinity();
        for (const Vec3& o : other) {
            const Vec3 d = at - o;
            nearest = std::min(nearest, dot(d, d));
        }
        farthest = std::max(farthest, nearest);
    }
    return std::sqrt(farthest);
}

bool isUsable(const CameraPicture& c)
{
    return c.width > 2 && c.height > 2 && c.grey.size() == static_cast<std::size_t>(c.width) * static_cast<std::size_t>(c.height) &&
           c.fx > 0.0f && c.fy > 0.0f && std::isfinite(c.fx + c.fy + c.cx + c.cy) && isFinite(c.cameraInRig);
}
}  // namespace

std::optional<PartOutline> outlineFromPicture(const ColourPicture& picture, double widthM, const OutlineLimits& limits, std::string& error)
{
    error.clear();
    const std::size_t count = picture.width > 0 && picture.height > 0 ? static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height) : 0;
    if (picture.width < 16 || picture.height < 16 || picture.rgba.size() != 4 * count) {
        error = "The picture is empty or too small.";
        return std::nullopt;
    }
    if (!(widthM > 0.0) || !std::isfinite(widthM) || limits.points < 16) {
        error = "The part's real width is needed.";
        return std::nullopt;
    }
    std::vector<uint8_t> part = partPixels(picture, limits.backgroundTolerance, error);
    if (part.empty()) {
        return std::nullopt;
    }
    const auto [size, second] = keepLargest(part, picture.width, picture.height);
    if (static_cast<double>(size) < limits.minAreaShare * static_cast<double>(count) || size == 0) {
        error = "No part stands out from the picture's background.";
        return std::nullopt;
    }
    if (second * 4 > size) {
        error = "The picture shows more than one part. Use a picture of one part alone.";
        return std::nullopt;
    }
    const std::vector<P2> edge = smoothed(traceEdge(part, picture.width, picture.height));
    float left = edge[0].x, right = left, top = edge[0].y, bottom = top;
    std::vector<float> along{0.0f};
    for (std::size_t i = 0; i < edge.size(); ++i) {
        left = std::min(left, edge[i].x);
        right = std::max(right, edge[i].x);
        top = std::min(top, edge[i].y);
        bottom = std::max(bottom, edge[i].y);
        const P2& next = edge[(i + 1) % edge.size()];
        along.push_back(along.back() + std::hypot(next.x - edge[i].x, next.y - edge[i].y));
    }
    if (left < 0.5f || top < 0.5f || right > static_cast<float>(picture.width) - 0.5f || bottom > static_cast<float>(picture.height) - 0.5f) {
        error = "The part reaches the picture's edge. Use a picture of the whole part.";
        return std::nullopt;
    }
    const float scale = static_cast<float>(widthM) / (right - left);
    const float middleX = 0.5f * (left + right), middleY = 0.5f * (top + bottom);
    PartOutline outline;
    outline.widthM = static_cast<float>(widthM);
    outline.heightM = (bottom - top) * scale;
    outline.inPicture = {left, top, right, bottom};
    outline.points.resize(limits.points);
    std::size_t segment = 0;
    for (std::size_t i = 0; i < limits.points; ++i) {
        const float want = along.back() * static_cast<float>(i) / static_cast<float>(limits.points);
        while (segment + 1 < edge.size() && along[segment + 1] <= want) {
            ++segment;
        }
        const P2 &a = edge[segment], &b = edge[(segment + 1) % edge.size()];
        const float t = (want - along[segment]) / std::max(along[segment + 1] - along[segment], 1e-6f);
        outline.points[i].x = (a.x + (b.x - a.x) * t - middleX) * scale;
        outline.points[i].y = -(a.y + (b.y - a.y) * t - middleY) * scale;
    }
    for (std::size_t i = 0; i < limits.points; ++i) {  // clockwise, so outwards is to the left
        const PartOutline::Point &a = outline.points[(i + limits.points - 1) % limits.points], &b = outline.points[(i + 1) % limits.points];
        const float dx = b.x - a.x, dy = b.y - a.y, len = std::max(std::hypot(dx, dy), 1e-9f);
        outline.points[i].normalX = -dy / len;
        outline.points[i].normalY = dx / len;
    }
    return outline;
}

std::optional<FoundPart> findPart(const PartOutline& outline, const std::vector<CameraPicture>& pictures, const PartSearch& search,
    const FindLimits& limits, std::string& error)
{
    error.clear();
    if (outline.points.size() < 16 || pictures.empty() || !std::all_of(pictures.begin(), pictures.end(), isUsable) || !isFinite(search.start) ||
        !(search.positionM >= 0.0f && search.angleRad >= 0.0f && search.positionStepM > 0.0f && search.angleStepRad > 0.0f) ||
        !(limits.searchPx > 0.0f && limits.matchPx > 0.0f && limits.edgeContrast > 0.0f)) {
        error = "The outline, a camera picture or a setting isn't usable.";
        return std::nullopt;
    }
    std::vector<EdgeMap> maps;
    for (const CameraPicture& picture : pictures) {
        maps.push_back(edgesOf(picture, limits));
    }

    // Every pose of the grid, on a few points; the best ones, no two next to each other.
    const int alongSteps = static_cast<int>(std::ceil(search.positionM / search.positionStepM - 1e-3f));
    const int turnSteps = static_cast<int>(std::ceil(search.angleRad / search.angleStepRad - 1e-3f));
    const std::size_t stride = std::max<std::size_t>(1, outline.points.size() / 32);
    constexpr std::size_t kKept = 24;
    std::vector<Candidate> best;
    Step step{};
    const auto tryPose = [&] {
        const Pose pose = moved(search.start, step);
        const float cost = costOf(outline, maps, pose, stride, best.size() == kKept ? best.back().cost : std::numeric_limits<float>::infinity());
        if (best.size() == kKept && cost >= best.back().cost) {
            return;
        }
        for (std::size_t i = 0; i < best.size(); ++i) {
            const float turn = 2.0f * std::acos(std::min(1.0f, std::fabs((conjugate(best[i].pose.orientation) * pose.orientation).w)));
            if (length(best[i].pose.position - pose.position) < 1.5f * search.positionStepM && turn < 1.5f * search.angleStepRad) {
                if (cost >= best[i].cost) {
                    return;
                }
                best.erase(best.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
        const auto place = std::upper_bound(best.begin(), best.end(), cost, [](float c, const Candidate& b) { return c < b.cost; });
        best.insert(place, {pose, cost});
        if (best.size() > kKept) {
            best.pop_back();
        }
    };
    const auto sweep = [&](const auto& self, std::size_t k) -> void {
        if (k == 6) {
            tryPose();
            return;
        }
        const int steps = k < 3 ? alongSteps : turnSteps;
        for (int i = -steps; i <= steps; ++i) {
            step[k] = static_cast<float>(i) * (k < 3 ? search.positionStepM : search.angleStepRad);
            self(self, k + 1);
        }
    };
    sweep(sweep, 0);

    std::vector<FoundPart> answers;
    for (const Candidate& candidate : best) {
        FoundPart answer;
        answer.partInRig = refined(outline, maps, candidate.pose, limits.searchPx, 20);
        answer.partInRig = refined(outline, maps, answer.partInRig, 3.0f * limits.matchPx, 20);
        // Pulled out of the searched area: something else of about this shape.
        const Vec3 off = answer.partInRig.position - search.start.position;
        const float turn = 2.0f * std::acos(std::min(1.0f, std::fabs((conjugate(search.start.orientation) * answer.partInRig.orientation).w)));
        const float reach = search.positionM + search.positionStepM;
        if (std::fabs(off.x) > reach || std::fabs(off.y) > reach || std::fabs(off.z) > reach || turn > 1.7321f * search.angleRad + search.angleStepRad) {
            continue;
        }
        std::size_t matched = 0, all = 0;
        eachDistance(outline, maps, answer.partInRig, 1, [&](float d) {
            ++all;
            if (d <= limits.matchPx) {
                ++matched;
                answer.meanErrorPx += d;
            }
            return true;
        });
        answer.meanErrorPx /= static_cast<float>(std::max<std::size_t>(matched, 1));
        answer.matchedShare = static_cast<float>(matched) / static_cast<float>(all);
        answers.push_back(answer);
    }
    answers.push_back(FoundPart{});  // nothing at all
    const FoundPart found = *std::max_element(answers.begin(), answers.end(), [](const FoundPart& a, const FoundPart& b) {
        return a.matchedShare != b.matchedShare ? a.matchedShare < b.matchedShare : a.meanErrorPx > b.meanErrorPx;
    });
    if (found.matchedShare < limits.minMatchedShare) {
        error = "The part wasn't found: at best " + number(100.0 * found.matchedShare, 0) + " % of its outline lies on an edge in the camera pictures. "
                "Look straight at it in good light, or line the mask up by hand.";
        return std::nullopt;
    }
    // Another place that fits about as well: no telling which one is right.
    const float close = found.matchedShare - 0.25f * (1.0f - limits.minMatchedShare);
    for (const FoundPart& other : answers) {
        if (other.matchedShare >= std::max(close, limits.minMatchedShare) && apart(outline, found.partInRig, other.partInRig) > limits.maxErrorM) {
            error = "Not sure where the part is: it fits in two places " + number(1000.0 * apart(outline, found.partInRig, other.partInRig), 0) +
                    " mm apart. Look at it from a little closer, or line the mask up by hand.";
            return std::nullopt;
        }
    }
    return found;
}

std::optional<Box> boxMask(const PartOutline& outline, const FoundPart& found, float depthM, float maxErrorM, std::string& error)
{
    error.clear();
    const float halfWidth = 0.5f * outline.widthM, halfHeight = 0.5f * outline.heightM;
    float worst = 0.0f;
    for (const PartOutline::Point& p : outline.points) {
        worst = std::max(worst, std::min(halfWidth - std::fabs(p.x), halfHeight - std::fabs(p.y)));
    }
    Box box;
    box.pose = found.partInRig;
    box.pose.position = transformPoint(found.partInRig, {0.0f, 0.0f, -0.5f * depthM});
    box.halfExtents = {halfWidth, halfHeight, 0.5f * depthM};
    if (worst > maxErrorM || !isValid(box)) {
        error = "A box doesn't fit this part: its outline is up to " + number(1000.0 * worst, 0) + " mm inside the box.";
        return std::nullopt;
    }
    return box;
}

std::optional<Torus> ringMask(const PartOutline& outline, const FoundPart& found, float tubeRadiusM, float maxErrorM, std::string& error)
{
    error.clear();
    float sum = 0.0f;
    for (const PartOutline::Point& p : outline.points) {
        sum += std::hypot(p.x, p.y);
    }
    const float radius = sum / static_cast<float>(std::max<std::size_t>(outline.points.size(), 1));
    float worst = 0.0f;
    for (const PartOutline::Point& p : outline.points) {
        worst = std::max(worst, std::fabs(std::hypot(p.x, p.y) - radius));
    }
    Torus ring;
    ring.pose = found.partInRig;
    ring.pose.orientation = found.partInRig.orientation * fromAxisAngle({1, 0, 0}, 0.5f * kPiF);  // its axis, +y, towards the driver
    ring.majorRadius = radius - tubeRadiusM;
    ring.minorRadius = tubeRadiusM;
    if (worst > maxErrorM || !isValid(ring)) {
        error = "A ring doesn't fit this part: its outline is up to " + number(1000.0 * worst, 0) + " mm from a circle.";
        return std::nullopt;
    }
    return ring;
}
}  // namespace srxr::detection
