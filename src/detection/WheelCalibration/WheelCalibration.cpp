#include "WheelCalibration.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace srxr::detection
{
namespace
{
constexpr double kPi = 3.14159265358979323846;

struct Vec3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};
Vec3d operator+(Vec3d a, Vec3d b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3d operator-(Vec3d a, Vec3d b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3d operator*(Vec3d a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(Vec3d a, Vec3d b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3d cross(Vec3d a, Vec3d b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(Vec3d a) { return std::sqrt(dot(a, a)); }
Vec3d unit(Vec3d a) { return a * (1.0 / length(a)); }
Vec3d toDouble(Vec3 a) { return {a.x, a.y, a.z}; }
Vec3 toFloat(Vec3d a) { return {static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(a.z)}; }

// Two unit vectors that make a right-handed basis with the unit vector n.
void basisAround(Vec3d n, Vec3d& u, Vec3d& v)
{
    const Vec3d other = std::fabs(n.x) < 0.6 ? Vec3d{1.0, 0.0, 0.0} : Vec3d{0.0, 1.0, 0.0};
    u = unit(cross(other, n));
    v = cross(n, u);
}

// Gaussian elimination with partial pivoting. False when a has no usable inverse.
template <std::size_t N>
bool solve(std::array<std::array<double, N>, N> a, std::array<double, N> b, std::array<double, N>& x)
{
    double largest = 0.0;
    for (const auto& row : a) {
        for (const double value : row) {
            largest = std::max(largest, std::fabs(value));
        }
    }
    for (std::size_t k = 0; k < N; ++k) {
        std::size_t pivot = k;
        for (std::size_t r = k + 1; r < N; ++r) {
            if (std::fabs(a[r][k]) > std::fabs(a[pivot][k])) {
                pivot = r;
            }
        }
        if (!(std::fabs(a[pivot][k]) > 1e-12 * largest)) {
            return false;
        }
        std::swap(a[k], a[pivot]);
        std::swap(b[k], b[pivot]);
        for (std::size_t r = k + 1; r < N; ++r) {
            const double factor = a[r][k] / a[k][k];
            for (std::size_t c = k; c < N; ++c) {
                a[r][c] -= factor * a[k][c];
            }
            b[r] -= factor * b[k];
        }
    }
    for (std::size_t k = N; k-- > 0;) {
        double sum = b[k];
        for (std::size_t c = k + 1; c < N; ++c) {
            sum -= a[k][c] * x[c];
        }
        x[k] = sum / a[k][k];
    }
    return true;
}

// Eigenvalues (ascending) and unit eigenvectors of a symmetric 3x3 matrix, by Jacobi rotations.
void eigenSymmetric(std::array<std::array<double, 3>, 3> a, std::array<double, 3>& values, std::array<Vec3d, 3>& vectors)
{
    std::array<std::array<double, 3>, 3> v{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    for (int sweep = 0; sweep < 32; ++sweep) {
        const double off = std::fabs(a[0][1]) + std::fabs(a[0][2]) + std::fabs(a[1][2]);
        if (off <= 1e-18 * (std::fabs(a[0][0]) + std::fabs(a[1][1]) + std::fabs(a[2][2]))) {
            break;
        }
        for (std::size_t p = 0; p < 2; ++p) {
            for (std::size_t q = p + 1; q < 3; ++q) {
                if (a[p][q] == 0.0) {
                    continue;
                }
                const double theta = (a[q][q] - a[p][p]) / (2.0 * a[p][q]);
                const double t = (theta >= 0.0 ? 1.0 : -1.0) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0));
                const double c = 1.0 / std::sqrt(t * t + 1.0);
                const double s = t * c;
                for (std::size_t k = 0; k < 3; ++k) {
                    const double kp = a[k][p];
                    const double kq = a[k][q];
                    a[k][p] = c * kp - s * kq;
                    a[k][q] = s * kp + c * kq;
                }
                for (std::size_t k = 0; k < 3; ++k) {
                    const double pk = a[p][k];
                    const double qk = a[q][k];
                    a[p][k] = c * pk - s * qk;
                    a[q][k] = s * pk + c * qk;
                }
                for (std::size_t k = 0; k < 3; ++k) {
                    const double kp = v[k][p];
                    const double kq = v[k][q];
                    v[k][p] = c * kp - s * kq;
                    v[k][q] = s * kp + c * kq;
                }
            }
        }
    }
    std::array<std::size_t, 3> order{0, 1, 2};
    std::sort(order.begin(), order.end(), [&a](std::size_t i, std::size_t j) { return a[i][i] < a[j][j]; });
    for (std::size_t k = 0; k < 3; ++k) {
        const std::size_t from = order[k];
        values[k] = a[from][from];
        vectors[k] = {v[0][from], v[1][from], v[2][from]};
    }
}

struct Circle {
    Vec3d center;
    Vec3d axis;
    double radius = 0.0;
};

// Plane through the points, then the circle in it with the least algebraic error.
bool firstCircle(const std::vector<Vec3d>& points, Circle& circle)
{
    Vec3d mean;
    for (const Vec3d& p : points) {
        mean = mean + p;
    }
    mean = mean * (1.0 / static_cast<double>(points.size()));
    std::array<std::array<double, 3>, 3> spread{};
    for (const Vec3d& p : points) {
        const Vec3d d = p - mean;
        const double c[3] = {d.x, d.y, d.z};
        for (std::size_t i = 0; i < 3; ++i) {
            for (std::size_t j = 0; j < 3; ++j) {
                spread[i][j] += c[i] * c[j];
            }
        }
    }
    std::array<double, 3> values{};
    std::array<Vec3d, 3> vectors{};
    eigenSymmetric(spread, values, vectors);
    if (!(values[1] > 1e-6 * values[2])) {
        return false;  // all on one line, or all the same point
    }
    circle.axis = unit(vectors[0]);
    Vec3d u;
    Vec3d v;
    basisAround(circle.axis, u, v);
    // x^2 + y^2 = 2 cx x + 2 cy y + (r^2 - cx^2 - cy^2), linear in the three unknowns.
    std::array<std::array<double, 3>, 3> a{};
    std::array<double, 3> b{};
    for (const Vec3d& p : points) {
        const double x = dot(p - mean, u);
        const double y = dot(p - mean, v);
        const double row[3] = {2.0 * x, 2.0 * y, 1.0};
        for (std::size_t i = 0; i < 3; ++i) {
            for (std::size_t j = 0; j < 3; ++j) {
                a[i][j] += row[i] * row[j];
            }
            b[i] += row[i] * (x * x + y * y);
        }
    }
    std::array<double, 3> s{};
    if (!solve(a, b, s)) {
        return false;
    }
    const double squared = s[2] + s[0] * s[0] + s[1] * s[1];
    if (!(squared > 0.0) || !std::isfinite(squared)) {
        return false;
    }
    circle.center = mean + u * s[0] + v * s[1];
    circle.radius = std::sqrt(squared);
    return true;
}

// A point's distance to the circle, split into along the axis and along the radius.
struct Offset {
    double along = 0.0;
    double outward = 0.0;
    Vec3d out;  // unit, from the axis to the point; zero when the point is on the axis
    Vec3d fromCenter;
};

Offset offsetOf(const Circle& circle, Vec3d p)
{
    Offset o;
    o.fromCenter = p - circle.center;
    o.along = dot(circle.axis, o.fromCenter);
    const Vec3d inPlane = o.fromCenter - circle.axis * o.along;
    const double rho = length(inPlane);
    o.outward = rho - circle.radius;
    if (rho > 0.0) {
        o.out = inPlane * (1.0 / rho);
    }
    return o;
}

double sumOfSquares(const Circle& circle, const std::vector<Vec3d>& points)
{
    double sum = 0.0;
    for (const Vec3d& p : points) {
        const Offset o = offsetOf(circle, p);
        sum += o.along * o.along + o.outward * o.outward;
    }
    return sum;
}

// Gauss-Newton on the squared distances over centre (3), axis tilt (2) and radius (1).
// A step that makes the fit worse ends it, so the result is never worse than the start.
void refine(Circle& circle, const std::vector<Vec3d>& points)
{
    double best = sumOfSquares(circle, points);
    for (int step = 0; step < 50; ++step) {
        Vec3d u;
        Vec3d v;
        basisAround(circle.axis, u, v);
        std::array<std::array<double, 6>, 6> a{};
        std::array<double, 6> b{};
        for (const Vec3d& p : points) {
            const Offset o = offsetOf(circle, p);
            const double tiltU = dot(u, o.fromCenter);
            const double tiltV = dot(v, o.fromCenter);
            const double rows[2][6] = {
                {-circle.axis.x, -circle.axis.y, -circle.axis.z, tiltU, tiltV, 0.0},
                {-o.out.x, -o.out.y, -o.out.z, -o.along * dot(u, o.out), -o.along * dot(v, o.out), -1.0},
            };
            const double residuals[2] = {o.along, o.outward};
            for (std::size_t r = 0; r < 2; ++r) {
                for (std::size_t i = 0; i < 6; ++i) {
                    for (std::size_t j = 0; j < 6; ++j) {
                        a[i][j] += rows[r][i] * rows[r][j];
                    }
                    b[i] -= rows[r][i] * residuals[r];
                }
            }
        }
        std::array<double, 6> d{};
        if (!solve(a, b, d)) {
            return;
        }
        Circle next;
        next.center = circle.center + Vec3d{d[0], d[1], d[2]};
        next.axis = unit(circle.axis + u * d[3] + v * d[4]);
        next.radius = circle.radius + d[5];
        const double sum = sumOfSquares(next, points);
        if (!(sum <= best) || !(next.radius > 0.0)) {
            return;
        }
        const double change = std::fabs(d[0]) + std::fabs(d[1]) + std::fabs(d[2]) + std::fabs(d[3]) + std::fabs(d[4]) + std::fabs(d[5]);
        circle = next;
        best = sum;
        if (change < 1e-12) {
            return;
        }
    }
}

double arcDegrees(const Circle& circle, const std::vector<Vec3d>& points)
{
    Vec3d u;
    Vec3d v;
    basisAround(circle.axis, u, v);
    std::vector<double> angles;
    angles.reserve(points.size());
    for (const Vec3d& p : points) {
        const Vec3d d = p - circle.center;
        angles.push_back(std::atan2(dot(d, v), dot(d, u)));
    }
    std::sort(angles.begin(), angles.end());
    double gap = angles.front() + 2.0 * kPi - angles.back();
    for (std::size_t k = 1; k < angles.size(); ++k) {
        gap = std::max(gap, angles[k] - angles[k - 1]);
    }
    return (2.0 * kPi - gap) * 180.0 / kPi;
}

template <class... Args>
std::string format(const char* pattern, Args... args)
{
    char text[224];
    std::snprintf(text, sizeof(text), pattern, args...);
    return text;
}

// Rotation whose columns are the local axes x, y, z (right-handed, unit).
Quat fromAxes(Vec3d x, Vec3d y, Vec3d z)
{
    const double trace = x.x + y.y + z.z;
    double qx = 0.0;
    double qy = 0.0;
    double qz = 0.0;
    double qw = 1.0;
    if (trace > 0.0) {
        const double s = 2.0 * std::sqrt(trace + 1.0);
        qw = 0.25 * s;
        qx = (y.z - z.y) / s;
        qy = (z.x - x.z) / s;
        qz = (x.y - y.x) / s;
    } else if (x.x > y.y && x.x > z.z) {
        const double s = 2.0 * std::sqrt(1.0 + x.x - y.y - z.z);
        qw = (y.z - z.y) / s;
        qx = 0.25 * s;
        qy = (y.x + x.y) / s;
        qz = (z.x + x.z) / s;
    } else if (y.y > z.z) {
        const double s = 2.0 * std::sqrt(1.0 + y.y - x.x - z.z);
        qw = (z.x - x.z) / s;
        qx = (y.x + x.y) / s;
        qy = 0.25 * s;
        qz = (z.y + y.z) / s;
    } else {
        const double s = 2.0 * std::sqrt(1.0 + z.z - x.x - y.y);
        qw = (x.y - y.x) / s;
        qx = (z.x + x.z) / s;
        qy = (z.y + y.z) / s;
        qz = 0.25 * s;
    }
    Quat q{static_cast<float>(qx), static_cast<float>(qy), static_cast<float>(qz), static_cast<float>(qw)};
    Quat unitQuat;
    return normalized(q, unitQuat) ? unitQuat : identityQuat();
}
}  // namespace

std::optional<RimFit> fitRim(const std::vector<Vec3>& pointsInRig, const RimFitLimits& limits, std::string& error)
{
    error.clear();
    const std::size_t needed = std::max<std::size_t>(limits.minPoints, 3);
    if (pointsInRig.size() < needed) {
        error = format("The rim needs at least %zu points, there are %zu.", needed, pointsInRig.size());
        return std::nullopt;
    }
    std::vector<Vec3d> points;
    points.reserve(pointsInRig.size());
    for (const Vec3& p : pointsInRig) {
        if (!isFinite(p)) {
            error = "A rim point is not a number.";
            return std::nullopt;
        }
        points.push_back(toDouble(p));
    }
    Circle circle;
    if (!firstCircle(points, circle)) {
        error = "The points lie on one line, so they give no circle. Spread them around the rim.";
        return std::nullopt;
    }
    refine(circle, points);
    if (!std::isfinite(length(circle.center)) || !std::isfinite(length(circle.axis)) || !std::isfinite(circle.radius)) {
        error = "The points give no circle. Spread them around the rim.";
        return std::nullopt;
    }
    // Away from the driver. A wheel that lies flat (z about 0) has no such side: down then.
    const bool flat = std::fabs(circle.axis.z) < 1e-6;
    if (flat ? circle.axis.y > 0.0 : circle.axis.z > 0.0) {
        circle.axis = circle.axis * -1.0;
    }

    RimFit fit;
    double sum = 0.0;
    for (const Vec3d& p : points) {
        const Offset o = offsetOf(circle, p);
        const double squared = o.along * o.along + o.outward * o.outward;
        sum += squared;
        fit.maxErrorM = std::max(fit.maxErrorM, std::sqrt(squared));
    }
    fit.center = toFloat(circle.center);
    fit.axis = toFloat(circle.axis);
    fit.radiusM = static_cast<float>(circle.radius);
    fit.rmsM = std::sqrt(sum / static_cast<double>(points.size()));
    fit.points = points.size();
    fit.arcDeg = arcDegrees(circle, points);

    // The arc first: with a short one the radius and the error mean little.
    if (!(fit.arcDeg >= limits.minArcDeg)) {
        error = format("The points cover %.0f degrees of the rim, at least %.0f are needed. Add points on the empty side.", fit.arcDeg, limits.minArcDeg);
        return std::nullopt;
    }
    if (!(circle.radius >= limits.minRadiusM && circle.radius <= limits.maxRadiusM)) {
        error = format("The fitted rim has a radius of %.1f cm, outside %.1f to %.1f cm.", 100.0 * circle.radius, 100.0 * limits.minRadiusM,
            100.0 * limits.maxRadiusM);
        return std::nullopt;
    }
    if (!(fit.rmsM <= limits.maxRmsM)) {
        error = format("The points are %.1f mm off a circle on average, at most %.1f mm is allowed. Take back the point that is off, or start again.",
            1000.0 * fit.rmsM, 1000.0 * limits.maxRmsM);
        return std::nullopt;
    }
    return fit;
}

Pose rimPose(const RimFit& fit)
{
    Pose pose;
    pose.position = fit.center;
    const Vec3d axis = toDouble(fit.axis);
    const double size = length(axis);
    if (!(size > 0.0) || !std::isfinite(size)) {
        return pose;
    }
    const Vec3d y = axis * (-1.0 / size);
    Vec3d x = cross({0.0, 1.0, 0.0}, y);  // level, and right when y points to the driver
    if (length(x) < 1e-6) {
        x = Vec3d{1.0, 0.0, 0.0} - y * y.x;  // a flat wheel: any direction is level, take right
    }
    x = unit(x);
    pose.orientation = fromAxes(x, y, cross(x, y));
    return pose;
}

RimSampler::RimSampler(const RimSamplerSettings& settings)
    : m_settings(settings)
{
}

bool RimSampler::update(std::optional<Vec3> positionInRig, double timeSeconds)
{
    if (!positionInRig || !isFinite(*positionInRig) || !std::isfinite(timeSeconds)) {
        m_latest.reset();
        m_held.clear();
        return false;
    }
    m_latest = positionInRig;
    if (m_takenBack && length(*positionInRig - *m_takenBack) >= m_settings.minSpacingM) {
        m_takenBack.reset();
    }
    if (!m_held.empty()) {
        const double since = timeSeconds - m_held.back().time;
        if (!(since > 0.0) || since >= m_settings.holdSeconds) {
            m_held.clear();  // time went back, or nobody looked for too long: start over
        }
    }
    m_held.push_back({*positionInRig, timeSeconds});
    // Keep just enough to span holdSeconds.
    std::size_t old = 0;
    while (old + 1 < m_held.size() && timeSeconds - m_held[old + 1].time >= m_settings.holdSeconds) {
        ++old;
    }
    m_held.erase(m_held.begin(), m_held.begin() + static_cast<std::ptrdiff_t>(old));
    if (full() || timeSeconds - m_held.front().time < m_settings.holdSeconds) {
        return false;
    }
    Vec3d sum;
    for (const Sample& sample : m_held) {
        sum = sum + toDouble(sample.position);
    }
    const Vec3 mean = toFloat(sum * (1.0 / static_cast<double>(m_held.size())));
    for (const Sample& sample : m_held) {
        if (length(sample.position - mean) > m_settings.holdRadiusM) {
            return false;
        }
    }
    if (m_takenBack && length(mean - *m_takenBack) < m_settings.minSpacingM) {
        return false;
    }
    for (const Vec3& point : m_points) {
        if (length(mean - point) < m_settings.minSpacingM) {
            return false;
        }
    }
    m_points.push_back(mean);
    return true;
}

bool RimSampler::addNow()
{
    if (!m_latest || full()) {
        return false;
    }
    m_points.push_back(*m_latest);
    return true;
}

bool RimSampler::undo()
{
    if (m_points.empty()) {
        return false;
    }
    m_takenBack = m_points.back();
    m_points.pop_back();
    return true;
}

void RimSampler::clear()
{
    m_points.clear();
    m_held.clear();
    m_takenBack.reset();
}
}  // namespace srxr::detection
