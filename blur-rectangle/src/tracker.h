#pragma once

#include <QObject>
#include <QRect>
#include <QRectF>
#include <QString>
#include <QVector>

#include <algorithm>
#include <mutex>

// Follows a region of the screen. Boxes are in logical pixels of the named
// screen, which equal widget coordinates of a fullscreen window on it.
class Tracker : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;
    virtual void start(const QRect &initialBox, const QString &screenName) = 0;
    virtual void stop() = 0;
    // Also try the chosen object at 80%-120% of its size when searching for it.
    virtual void setAutoSize(bool) {}
    // How hard a rhythmic shake pulls the box towards where the user put it: 0 (off) to 1 (full).
    virtual void setAnchorPull(double) {}

    // Boxes other spotlights are tracking. Any thread may ask about them.
    void setTaken(const QVector<QRectF> &boxes)
    {
        const std::lock_guard<std::mutex> lock(m_takenMutex);
        m_taken = boxes;
    }
    QVector<QRectF> taken() const
    {
        const std::lock_guard<std::mutex> lock(m_takenMutex);
        return m_taken;
    }
    // Whether `box` shows an object another spotlight tracks: either box holds the other's centre.
    bool isTaken(const QRectF &box) const
    {
        const QVector<QRectF> boxes = taken();
        return std::any_of(boxes.cbegin(), boxes.cend(), [&box](const QRectF &other) {
            return other.contains(box.center()) || box.contains(other.center());
        });
    }

signals:
    void targetUpdated(const QRectF &box);
    void lost();

private:
    mutable std::mutex m_takenMutex;
    QVector<QRectF> m_taken;
};
