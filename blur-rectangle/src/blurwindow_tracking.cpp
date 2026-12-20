#include "blurwindow.h"

#include "blurwindow_constants.h"
#include "facetracker.h"
#include "tracker.h"

#include <QScreen>
#include <QTimer>
#include <QWindow>

#include <algorithm>

using namespace blurwindow;

// A spotlight that followed the mouse stays where it is; with autotrack it follows the object there.
void BlurWindow::dropFollowingSpotlight()
{
    m_followingMouse = false;
    if (m_autoTrack) {
        startTracking();
    }
    updateInputShape();
}

// Autotrack: counts down while a dragged or following spotlight stays in one place.
void BlurWindow::restartDwellIfMoved()
{
    const bool resting = m_dwellTimer->isActive()
        && (m_spotlightCenter - m_dwellAnchor).manhattanLength() <= kDwellJitterPx;
    if (!m_autoTrack || resting) {
        return;
    }
    m_dwellAnchor = m_spotlightCenter;
    m_dwellTimer->start();
}

// The spotlight rested long enough: let go of it and track what is under it.
void BlurWindow::trackRestingSpotlight()
{
    if (!m_autoTrack) {
        return;
    }
    if (m_followingMouse) {
        dropFollowingSpotlight();
    } else if (m_draggingSpotlight) {
        m_draggingSpotlight = false;
        m_spotlightDragged = false;
        setInteractiveState(false);
        startTracking();
        updateInputShape();
    } else {
        return;
    }
    saveSettings();
    update();
}

// `tracker` started on the spotlight's current area. Its updates are ignored until registerTracking().
Tracker *BlurWindow::launchTracker(Tracker *tracker, TrackKind kind)
{
    if (!tracker) {
        return nullptr;
    }
    if (!windowHandle() || !windowHandle()->screen()) {
        delete tracker;
        return nullptr;
    }
    tracker->setParent(this);
    connect(tracker, &Tracker::targetUpdated, this, [this, tracker](const QRectF &box) {
        onTargetUpdated(tracker, box);
    });
    connect(tracker, &Tracker::lost, this, [this, tracker] { stopTracker(tracker); });
    tracker->setAutoSize(m_autoSize);
    tracker->setAnchorPull(m_anchorPull);
    if (auto *faceTracker = qobject_cast<FaceTracker *>(tracker)) {
        faceTracker->setEyeBand(kind == TrackKind::Eyes);
    }
    const QRectF bounds = m_apertureShape == ApertureShape::Circle ? spotlightRect() : spotlightRectangleRect();
    tracker->setTaken(takenFrom(tracker));
    tracker->start(bounds.toAlignedRect(), windowHandle()->screen()->name());
    return tracker;
}

// The spotlight starts following `tracker`; a Face or Eyes tracker also gives it the size of its box.
void BlurWindow::registerTracking(Tracker *tracker, TrackKind kind)
{
    m_followingMouse = false;
    const QRectF bounds = m_apertureShape == ApertureShape::Circle ? spotlightRect() : spotlightRectangleRect();
    const QPointF size(bounds.width(), bounds.height());
    TrackState state{QPointF(m_spotlightCenter), QPointF(), bounds.width(), m_spotlightRadius, m_spotlightRectSize,
                     kind, size, size, QPointF(), OneEuroFilter()};
    if (!m_targetClock.isValid()) {
        m_targetClock.start();
    }
    state.targetFilter.apply(cv::Point2d(m_spotlightCenter.x(), m_spotlightCenter.y()), targetTime());
    m_trackStates.insert(tracker, state);
    if (!m_trackTimer->isActive()) {
        m_trackClock.start();
        m_trackTimer->start();
    }
}

void BlurWindow::startTracking()
{
    if (m_tracker || !m_trackerFactory) {
        return;
    }
    m_tracker = launchTracker(m_trackerFactory());
    if (m_tracker) {
        registerTracking(m_tracker, TrackKind::Object);
    }
}

// Track object on the current spotlight, or stop it. Replaces face tracking there.
void BlurWindow::toggleObjectTracking()
{
    const bool trackingObject = m_tracker && trackKindOf(m_tracker) == TrackKind::Object;
    stopTracking();
    if (!trackingObject) {
        startTracking();
    }
}

// Track face or eyes on the current spotlight, or stop it. Replaces any other tracking there.
// Tracking eyes makes the shape rectangular.
void BlurWindow::toggleFaceTracking(TrackKind kind)
{
    const bool alreadyTracking = m_tracker && trackKindOf(m_tracker) == kind;
    stopTracking();
    if (alreadyTracking || m_faceModelPath.isEmpty() || !m_faceTrackerFactory) {
        return;
    }
    m_tracker = launchTracker(m_faceTrackerFactory(), kind);
    if (m_tracker) {
        if (kind == TrackKind::Eyes) {
            setApertureShape(ApertureShape::Rectangle);
        }
        registerTracking(m_tracker, kind);
    }
}

BlurWindow::TrackKind BlurWindow::trackKindOf(Tracker *tracker) const
{
    const auto state = m_trackStates.constFind(tracker);
    return state != m_trackStates.cend() ? state->kind : TrackKind::Object;
}

void BlurWindow::stopTracking()
{
    stopTracker(m_tracker);
}

void BlurWindow::stopTracker(Tracker *tracker)
{
    if (!tracker) {
        return;
    }
    if (m_tracker == tracker) {
        m_tracker = nullptr;
    }
    for (Spotlight &spotlight : m_otherSpotlights) {
        if (spotlight.tracker == tracker) {
            spotlight.tracker = nullptr;
        }
    }
    m_trackStates.remove(tracker);
    if (m_trackStates.isEmpty()) {
        m_trackTimer->stop();
    }
    tracker->stop();
    tracker->disconnect(this);
    tracker->deleteLater();
}

void BlurWindow::stopAllTracking()
{
    stopTracking();
    for (const Spotlight &spotlight : QVector<Spotlight>(m_otherSpotlights)) {
        stopTracker(spotlight.tracker);
    }
}

void BlurWindow::onTargetUpdated(Tracker *tracker, const QRectF &box)
{
    auto state = m_trackStates.find(tracker);
    if (state == m_trackStates.end()) {
        return;
    }
    const cv::Point2d boxCenter(box.center().x(), box.center().y());
    // A jump to an object found elsewhere is a new claim on it, and no motion to smooth or predict.
    const bool jumped = cv::norm(boxCenter - state->targetFilter.position()) > qMax(box.width(), box.height());
    if (jumped) {
        state->lastSeen = kNeverSeen;
    }
    // A tracker may report before it has heard what the others hold.
    shareTakenTargets();
    if (tracker->isTaken(box)) {
        return;
    }
    const double now = targetTime();
    if (!holdsTarget(tracker)) {
        state->heldSince = now;
    }
    state->lastSeen = now;
    state->targetBox = box;
    if (jumped) {
        state->targetFilter.reset();
    }
    state->targetFilter.apply(boxCenter, now);
    if (state->kind != TrackKind::Object) {
        // stepTracking() eases the spotlight to this size.
        const double margin = state->kind == TrackKind::Face ? kFaceMargin : kEyesMargin;
        state->sizeTarget = QPointF(box.width(), box.height()) * (1.0 + margin);
        return;
    }
    if (!m_autoSize || state->baseWidth <= 0) {
        return;
    }
    // Follow the object's size within 20% of what the user set, never beyond the screen.
    const double ratio = qBound(1.0 - kAutoSizeRange, box.width() / state->baseWidth, 1.0 + kAutoSizeRange);
    const int radius = qBound(kMinimumSpotlightRadius, qRound(state->baseRadius * ratio),
                              qMin(kMaximumSpotlightRadius, qMin(width(), height()) / 2));
    const QSize rectSize = (state->baseSize * ratio)
                           .expandedTo(QSize(kMinimumSpotlightRectWidth, kMinimumSpotlightRectHeight))
                           .boundedTo(size());
    int *currentRadius = &m_spotlightRadius;
    QSize *currentSize = &m_spotlightRectSize;
    if (tracker != m_tracker) {
        currentRadius = nullptr;
        for (Spotlight &spotlight : m_otherSpotlights) {
            if (spotlight.tracker == tracker) {
                currentRadius = &spotlight.radius;
                currentSize = &spotlight.size;
            }
        }
        if (!currentRadius) {
            return;
        }
    }
    if (*currentRadius == radius && *currentSize == rectSize) {
        return;
    }
    *currentRadius = radius;
    *currentSize = rectSize;
    applyBlur();
    updateInputShape();
    update();
}

bool BlurWindow::holdsTarget(Tracker *tracker) const
{
    const auto state = m_trackStates.constFind(tracker);
    return state != m_trackStates.cend() && targetTime() - state->lastSeen < kTargetHoldSeconds;
}

QVector<QRectF> BlurWindow::takenFrom(Tracker *tracker) const
{
    QVector<QRectF> taken;
    const bool holds = holdsTarget(tracker);
    const double heldSince = holds ? m_trackStates.constFind(tracker)->heldSince : 0;
    for (auto other = m_trackStates.cbegin(); other != m_trackStates.cend(); ++other) {
        if (other.key() != tracker && holdsTarget(other.key()) && (!holds || other->heldSince < heldSince)) {
            taken.append(other->targetBox);
        }
    }
    return taken;
}

void BlurWindow::shareTakenTargets()
{
    for (auto state = m_trackStates.cbegin(); state != m_trackStates.cend(); ++state) {
        state.key()->setTaken(takenFrom(state.key()));
    }
}

void BlurWindow::setAutoSize(bool enabled)
{
    m_autoSize = enabled;
    for (auto state = m_trackStates.cbegin(); state != m_trackStates.cend(); ++state) {
        state.key()->setAutoSize(enabled);
    }
    saveSettings();
}

void BlurWindow::setAnchorPull(double anchorPull)
{
    m_anchorPull = anchorPull;
    for (auto state = m_trackStates.cbegin(); state != m_trackStates.cend(); ++state) {
        state.key()->setAnchorPull(anchorPull);
    }
    saveSettings();
}

// Critically damped spring toward the target (position and velocity both stay
// continuous). Runs at display rate, so motion stays smooth although frames
// arrive from the tracker only a few times a second.
static void smoothDamp(QPointF &position, QPointF &velocity, const QPointF &target, double smoothTime, double dt)
{
    const double omega = 2.0 / smoothTime;
    const double x = omega * dt;
    const double decay = 1.0 / (1.0 + x + 0.48 * x * x + 0.235 * x * x * x);
    const QPointF change = position - target;
    const QPointF temp = (velocity + change * omega) * dt;
    velocity = (velocity - temp * omega) * decay;
    position = target + (change + temp) * decay;
}

double BlurWindow::targetTime() const
{
    return m_targetClock.nsecsElapsed() / 1e9;
}

void BlurWindow::stepTracking()
{
    const double dt = qBound(0.001, m_trackClock.restart() / 1000.0, 0.05);
    bool moved = false;
    shareTakenTargets(); // a claim ends when its tracker stops reporting
    for (auto state = m_trackStates.begin(); state != m_trackStates.end(); ++state) {
        const double smoothTime = state->kind != TrackKind::Object ? kFaceSmoothTime : kTrackSmoothTime;
        // Aim where the object should be by now: the tracker's box is up to an update old.
        const cv::Point2d predicted = state->targetFilter.predicted(targetTime());
        smoothDamp(state->position, state->velocity, QPointF(predicted.x, predicted.y), smoothTime, dt);
        QPoint *center = nullptr;
        int *radius = nullptr;
        QSize *rectSize = nullptr;
        if (state.key() == m_tracker) {
            center = &m_spotlightCenter;
            radius = &m_spotlightRadius;
            rectSize = &m_spotlightRectSize;
        }
        for (Spotlight &spotlight : m_otherSpotlights) {
            if (spotlight.tracker == state.key()) {
                center = &spotlight.center;
                radius = &spotlight.radius;
                rectSize = &spotlight.size;
            }
        }
        if (!center) {
            continue;
        }
        if (state->kind != TrackKind::Object) {
            // A circle covers the whole box, a rectangle matches it; never beyond the screen.
            smoothDamp(state->size, state->sizeVelocity, state->sizeTarget, smoothTime, dt);
            const int newRadius = qBound(kMinimumSpotlightRadius, qRound(qMax(state->size.x(), state->size.y()) / 2),
                                         qMin(kMaximumSpotlightRadius, qMin(width(), height()) / 2));
            const QSize newRectSize = QSize(qRound(state->size.x()), qRound(state->size.y()))
                                      .expandedTo(QSize(kMinimumSpotlightRectWidth, kMinimumSpotlightRectHeight))
                                      .boundedTo(size());
            moved |= newRadius != *radius || newRectSize != *rectSize;
            *radius = newRadius;
            *rectSize = newRectSize;
        }
        const QPoint clamped = clampedCenter(state->position.toPoint(), *radius, *rectSize);
        moved |= clamped != *center;
        *center = clamped;
    }
    if (moved) {
        applyBlur();
        updateInputShape();
        update();
    }
}
