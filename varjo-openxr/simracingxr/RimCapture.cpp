#include "RimCapture.hpp"

#include "ConfigStore.h"
#include "RigAnchor.h"
#include "RigConfig.h"
#include "RimCalibration.h"
#include "DeviceFile.h"

#include <cmath>
#include <cstdio>
#include <utility>

namespace cfg = srxr::config;
namespace det = srxr::detection;

namespace
{
constexpr int kRingPieces = 72;                             // how finely the fitted ring is drawn

struct Files {
    cfg::RigConfig rig;
    cfg::CalibrationConfig calibration;
};

// Both files as they are now, or their defaults where there is none. nullopt when one was
// refused: saving would then overwrite what the person wrote in it.
std::optional<Files> loadFiles(const RimCapture::Access& access, std::string& error)
{
    bool missing = false;
    cfg::ConfigLoader loader(access.folder, [&](const std::filesystem::path& path) {
        cfg::FileRead read = access.read(path);
        missing = read.status == cfg::FileRead::Status::Missing;
        return read;
    });
    const auto usable = [&missing, &error](bool ok, const cfg::LoadResult& load) {
        if (ok && (load.accepted || missing)) {
            return true;
        }
        error = load.error;
        return false;
    };
    const cfg::RigLoad rig = cfg::loadRigConfig(loader);
    if (!usable(rig.ok, rig.load)) {
        return std::nullopt;
    }
    const cfg::CalibrationLoad calibration = cfg::loadCalibration(loader);
    if (!usable(calibration.ok, calibration.load)) {
        return std::nullopt;
    }
    return Files{rig.config, calibration.config};
}

std::string fitText(const det::RimFit& fit)
{
    char text[200];
    std::snprintf(text, sizeof(text), "%zu points, arc %.0f deg, radius %.1f mm, RMS %.1f mm, largest error %.1f mm", fit.points, fit.arcDeg,
        fit.radiusM * 1000.0, fit.rmsM * 1000.0, fit.maxErrorM * 1000.0);
    return text;
}
}  // namespace

RimCapture::RimCapture(Access access, bool handTracking)
    : m_access(std::move(access))
    , m_handTracking(handTracking)
{
}

bool RimCapture::handleKey(char key)
{
    if (key == 'o') {
        if (active()) {
            stop();
            m_access.say("Rim calibration cancelled, nothing was saved.");
        } else {
            start();
        }
        return true;
    }
    if (!active()) {
        return false;
    }
    switch (key) {
        case 'p':
            if (m_sampler->addNow()) {
                pointsChanged();
            } else {
                m_access.say(m_sampler->full() ? std::string("No point added: there are as many as calibration.json allows.")
                                               : std::string("No point added: the ") + handName() + " hand isn't tracked.");
            }
            return true;
        case 'u':
            if (m_sampler->undo()) {
                pointsChanged();
            } else {
                m_access.say("There is no point to take back.");
            }
            return true;
        case 'l':
            m_hand = 1 - m_hand;
            m_access.say(std::string("Rim calibration follows your ") + handName() + " hand.");
            return true;
        case '\r':
        case '\n': save(); return true;
        default: return false;
    }
}

void RimCapture::start()
{
    if (!m_handTracking) {
        m_access.say("Rim calibration needs hand tracking: start the bench with --use-hands.");
        return;
    }
    if (m_access.folder.empty()) {
        m_access.say("Rim calibration can't start: there is no config folder (LOCALAPPDATA isn't set).");
        return;
    }
    const cfg::FileRead read = m_access.read(m_access.folder / kAnchorFileName);
    if (read.status == cfg::FileRead::Status::Missing) {
        m_access.say("Rim calibration needs the rig's centre: start iRacing with the layer on, sit as you drive, press the recenter key once, "
                     "close iRacing, then try again here.");
        return;
    }
    const det::AnchorParse anchor = det::anchorFromText(read.text);
    if (read.status != cfg::FileRead::Status::Ok || !anchor.anchor) {
        m_access.say("Rim calibration can't start: rig-anchor.json can't be used (" + (read.error.empty() ? anchor.error : read.error) +
                     "). Press the recenter key in iRacing to write it again.");
        return;
    }
    std::string error;
    const std::optional<Files> files = loadFiles(m_access, error);
    if (!files) {
        m_access.say("Rim calibration can't start: " + error);
        return;
    }
    stop();
    m_undoWritten = false;
    m_anchorInStage = *anchor.anchor;
    m_limits = cfg::rimFitLimits(files->calibration.capture);
    m_sampler.emplace(cfg::rimSamplerSettings(files->calibration.capture));
    m_access.say(std::string("Rim calibration: hold the rim between thumb and index finger of your ") + handName() +
                 " hand and keep still until a point appears. Go around the whole rim; the wheel must not turn. "
                 "p adds a point now, u takes the last back, l changes the hand, Enter fits and saves, o cancels.");
}

void RimCapture::stop()
{
    m_sampler.reset();
    m_fit.reset();
    m_whyNoFit.clear();
    m_rigInApp.reset();
    m_handInApp.reset();
    m_saidNoStage = false;
}

void RimCapture::update(const std::optional<det::Pose>& stageInApp, const Hands& handsInApp, double timeSeconds)
{
    if (!active()) {
        return;
    }
    if (!stageInApp) {
        if (!m_saidNoStage) {
            m_access.say("The room's space (STAGE) isn't located, so no point can be taken. Check the headset's tracking.");
        }
        m_saidNoStage = true;
        m_rigInApp.reset();
        m_handInApp.reset();
        m_sampler->update(std::nullopt, timeSeconds);
        return;
    }
    m_saidNoStage = false;
    m_rigInApp = det::compose(*stageInApp, m_anchorInStage);
    m_handInApp = handsInApp[m_hand];
    std::optional<det::Vec3> handInRig;
    if (m_handInApp) {
        handInRig = det::transformPoint(det::inverse(*m_rigInApp), *m_handInApp);
    }
    if (m_sampler->update(handInRig, timeSeconds)) {
        pointsChanged();
    }
}

void RimCapture::pointsChanged()
{
    m_fit = det::fitRim(m_sampler->points(), m_limits, m_whyNoFit);
    m_access.say(m_fit ? fitText(*m_fit) + ". Enter saves it." : std::to_string(m_sampler->points().size()) + " points. " + m_whyNoFit);
}

void RimCapture::save()
{
    if (!m_fit) {
        m_access.say("Not saved. " + (m_whyNoFit.empty() ? std::string("There are no points yet.") : m_whyNoFit));
        return;
    }
    // Read again: the launcher may have changed a file since the start.
    std::string error;
    std::optional<Files> files = loadFiles(m_access, error);
    // What is there now, for the launcher's "Undo the last rim measurement" (M18). Once per
    // capture: after a failed write rig.json can hold the new rim already.
    std::string undo;
    if (const cfg::RigProfile* rig = files && !m_undoWritten ? files->rig.activeRigProfile() : nullptr; rig != nullptr && rig->activeWheel) {
        if (const auto wheel = cfg::deviceOf(files->rig, files->calibration, cfg::MaskOwner::Wheel, rig->id, *rig->activeWheel)) {
            undo = cfg::deviceToJson(*wheel);
        }
    }
    if (!files || !cfg::applyRimFit(files->rig, files->calibration, *m_fit, error)) {
        m_access.say("Not saved: " + error);
        return;
    }
    if (!undo.empty()) {
        if (!m_access.write(m_access.folder / cfg::kCalibrationUndoFileName, undo, error)) {
            m_access.say(std::string("Not saved: ") + cfg::kCalibrationUndoFileName + " can't be written (" + error + "). Press Enter to try again.");
            return;
        }
        m_undoWritten = true;
    }
    if (!m_access.write(m_access.folder / cfg::kRigFileName, cfg::rigToJson(files->rig), error)) {
        m_access.say("Not saved: rig.json can't be written (" + error + "). Press Enter to try again.");
        return;
    }
    if (!m_access.write(m_access.folder / cfg::kCalibrationFileName, cfg::calibrationToJson(files->calibration), error)) {
        m_access.say("rig.json has the new rim, but calibration.json can't be written (" + error + "). Press Enter to try again.");
        return;
    }
    m_access.say("Saved the rim to rig.json and calibration.json in " + cfg::pathToUtf8(m_access.folder) + ": " + fitText(*m_fit) + ".");
    stop();
}

RimCapture::Drawing RimCapture::drawing() const
{
    Drawing out;
    if (!active() || !m_rigInApp) {
        return out;
    }
    out.hand = m_handInApp;
    for (const det::Vec3& point : m_sampler->points()) {
        out.points.push_back(det::transformPoint(*m_rigInApp, point));
    }
    if (m_fit) {
        const det::Pose ringInApp = det::compose(*m_rigInApp, det::rimPose(*m_fit));  // axis along local +Y
        for (int i = 0; i < kRingPieces; ++i) {
            const float a = 6.28318531f * static_cast<float>(i) / static_cast<float>(kRingPieces);
            out.ring.push_back(det::transformPoint(ringInApp, {m_fit->radiusM * std::cos(a), 0.0f, m_fit->radiusM * std::sin(a)}));
        }
    }
    return out;
}
