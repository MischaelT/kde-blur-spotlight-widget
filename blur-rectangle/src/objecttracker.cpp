#include "objecttracker.h"

#include "framesource.h"
#include "jitterfilter.h"
#include "matcher.h"

#include <opencv2/tracking.hpp>

#include <QDebug>
#include <QMetaObject>

#include <chrono>
#include <cmath>

namespace
{
constexpr int kMaxMissedFrames = 5;
constexpr int kRefreshFrames = 10;     // on a substitute, look for the chosen object this often
constexpr int kViewFrames = 60;        // how often to consider remembering a new look of the chosen object
constexpr double kNewViewMinScore = 0.7; // still clearly the chosen object ...
constexpr double kNewViewMaxScore = 0.9; // ... but looking different enough to be worth keeping
constexpr int kFastSearchFrames = 90;  // search every frame-few while freshly lost, then slower
constexpr int kFastSearchEvery = 3;
constexpr int kSlowSearchEvery = 10;
}

ObjectTracker::ObjectTracker(QObject *parent)
    : Tracker(parent)
{
}

ObjectTracker::~ObjectTracker()
{
    stop();
}

void ObjectTracker::start(const QRect &initialBox, const QString &screenName)
{
    stop();
    m_stop = false;
    m_thread = std::thread([this, initialBox, screenName] { run(initialBox, screenName); });
}

void ObjectTracker::stop()
{
    m_stop = true;
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

void ObjectTracker::run(QRect initialBox, QString screenName)
{
    const std::shared_ptr<FrameSource> source = FrameSource::acquire(screenName);
    uint64_t lastId = 0;

    cv::Ptr<cv::TrackerCSRT> tracker;
    double scale = 1.0;
    int missed = 0;
    int lostFrames = 0;
    int sinceRefresh = 0;
    int sinceView = 0;
    bool searching = false;
    bool onSubstitute = false; // following a look-alike while the chosen object is missing
    bool failed = false;
    cv::Mat previous;
    matcher::TargetMemory memory; // the chosen object, never replaced by a look-alike
    cv::Rect placed;              // where the user put the spotlight
    cv::Rect lastBox;             // where the tracker saw the object last, shake included
    JitterFilter jitter;          // takes a rhythmic shake out of what the spotlight shows

    auto toScreen = [&scale](const cv::Rect2d &box) {
        return QRectF(box.x / scale, box.y / scale, box.width / scale, box.height / scale);
    };

    auto emitBox = [this, &toScreen, &lastBox, &jitter](const cv::Rect &box) {
        lastBox = box;
        jitter.setAnchorPull(m_anchorPull);
        const QRectF screenBox = toScreen(jitter.apply(box));
        QMetaObject::invokeMethod(this, [this, screenBox] { emit targetUpdated(screenBox); }, Qt::QueuedConnection);
    };

    const bool timing = qEnvironmentVariableIsSet("BLUR_TRACK_TIMING");
    double updateMs = 0;
    int updates = 0;
    auto windowStart = std::chrono::steady_clock::now();

    while (!m_stop) {
        const std::shared_ptr<const Frame> shot = source->next(lastId, std::chrono::milliseconds(50));
        if (!shot) {
            if (source->failed()) {
                failed = true;
                break;
            }
            continue;
        }
        const cv::Mat &frame = shot->image;
        scale = shot->scale;
        const bool bigChange = matcher::frameChanged(frame, previous);

        // The chosen object, preferably near where the spotlight was put or is now.
        auto locate = [&](const cv::Rect &current) {
            // Never the object another spotlight tracks.
            std::vector<cv::Rect> takenAreas;
            for (const QRectF &box : taken()) {
                takenAreas.emplace_back(qRound(box.x() * scale), qRound(box.y() * scale),
                                        qRound(box.width() * scale), qRound(box.height() * scale));
            }
            const cv::Mat searched = matcher::without(frame, takenAreas);
            matcher::Match nearPlaced, nearCurrent, anywhere;
            nearPlaced.score = memory.best(searched, nearPlaced.box, m_autoSize, matcher::nearArea(placed, frame.size()));
            nearCurrent.score = memory.best(searched, nearCurrent.box, m_autoSize, matcher::nearArea(current, frame.size()));
            anywhere.score = memory.best(searched, anywhere.box, m_autoSize);
            return matcher::preferNear(nearPlaced.score >= nearCurrent.score ? nearPlaced : nearCurrent, anywhere);
        };

        auto acquire = [&](const cv::Rect &box) {
            tracker = cv::TrackerCSRT::create();
            tracker->init(frame, box);
            missed = 0;
            searching = false;
            jitter.reset(); // a jump to the object found elsewhere, not a shake
            emitBox(box);
        };

        if (!tracker) {
            const cv::Rect box = cv::Rect(qRound(initialBox.x() * scale), qRound(initialBox.y() * scale),
                                          qRound(initialBox.width() * scale), qRound(initialBox.height() * scale))
                & cv::Rect(0, 0, frame.cols, frame.rows);
            if (box.width < 8 || box.height < 8 || isTaken(initialBox)) {
                failed = true;
                break;
            }
            tracker = cv::TrackerCSRT::create();
            tracker->init(frame, box);
            memory.setChosen(frame(box));
            placed = box;
            lastBox = box;
            jitter.setAnchor(cv::Point2d(box.x + box.width / 2.0, box.y + box.height / 2.0));
        } else if (searching) {
            // Target lost: prefer the chosen object itself, else the closest look-alike, which is
            // followed until the chosen object shows up again. Only a near-perfect match may be far
            // away. Searches get rarer the longer it takes.
            ++lostFrames;
            const int every = lostFrames <= kFastSearchFrames ? kFastSearchEvery : kSlowSearchEvery;
            if (lostFrames % every != 0) {
                continue;
            }
            const matcher::Match found = locate(lastBox);
            switch (matcher::afterLoss(found.score)) {
            case matcher::Outcome::Chosen:
                onSubstitute = false;
                acquire(found.box);
                break;
            case matcher::Outcome::Substitute:
                onSubstitute = true;
                sinceRefresh = 0;
                acquire(found.box);
                break;
            case matcher::Outcome::None:
                break; // keep looking, the chosen object may come back
            }
        } else {
            cv::Rect box;
            const auto updateStart = std::chrono::steady_clock::now();
            const bool tracked = tracker->update(frame, box);
            if (timing) {
                const auto now = std::chrono::steady_clock::now();
                updateMs += std::chrono::duration<double, std::milli>(now - updateStart).count();
                if (++updates == 30) {
                    const double seconds = std::chrono::duration<double>(now - windowStart).count();
                    qInfo("timing: CSRT update %.1f ms average, %.1f boxes/s over 30 updates", updateMs / updates, updates / seconds);
                    updates = 0;
                    updateMs = 0;
                    windowStart = now;
                }
            }
            if (tracked && !isTaken(toScreen(box))) {
                missed = 0;
                lostFrames = 0;
                emitBox(box);
                if (bigChange || (onSubstitute && ++sinceRefresh >= kRefreshFrames)) {
                    // The picture changed a lot, or we follow a substitute: check where the chosen
                    // object is and switch (back) to it when it is clearly there.
                    sinceRefresh = 0;
                    const matcher::Match found = locate(box);
                    const bool far = std::hypot(found.box.x - box.x, found.box.y - box.y) > box.width / 2.0;
                    if (found.score >= 0.0
                        && matcher::switchTarget(onSubstitute, found.score, far, memory.scoreAt(frame, box))) {
                        onSubstitute = false;
                        acquire(found.box);
                    }
                }
                if (!onSubstitute && ++sinceView >= kViewFrames) {
                    // Remember a new look of the chosen object (lighting, angle), but only while it
                    // still clearly is the chosen object, so a drifting tracker cannot teach it wrong.
                    sinceView = 0;
                    const double here = memory.scoreAt(frame, box);
                    const cv::Rect inside = box & cv::Rect(0, 0, frame.cols, frame.rows);
                    if (here >= kNewViewMinScore && here < kNewViewMaxScore && inside.width >= 8 && inside.height >= 8) {
                        memory.addView(frame(inside));
                    }
                }
            } else if (++missed >= kMaxMissedFrames) {
                searching = true;
                lostFrames = 0;
            }
        }
    }
    if (failed && !m_stop) {
        QMetaObject::invokeMethod(this, [this] { emit lost(); }, Qt::QueuedConnection);
    }
}
