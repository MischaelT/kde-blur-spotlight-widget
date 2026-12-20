#pragma once

// Sizes and timings shared by the BlurWindow source files.
namespace blurwindow
{
constexpr int kMinimumWidth = 160;
constexpr int kMinimumHeight = 56;
constexpr int kResizeMargin = 10;
constexpr int kVisualRadius = 5;
constexpr int kTitleButtonWidth = 46;
constexpr int kTitleBarHeight = 30;
constexpr int kSpotlightResizeMargin = 10;
constexpr int kMinimumSpotlightRadius = 48;
constexpr int kMaximumSpotlightRadius = 520;
constexpr int kMinimumSpotlightRectWidth = 96;
constexpr int kMinimumSpotlightRectHeight = 64;
constexpr int kMaxSpotlights = 3;
constexpr int kWordIntervalsSeconds[] = {0, 2, 5, 10, 30}; // 0: no automatic change
constexpr int kWordFieldGap = 12;    // between the spotlight and the word below it
constexpr int kWordHintMargin = 16;  // between the key hint and the screen corner
constexpr double kTrackSmoothTime = 0.1; // seconds to settle onto a new target
constexpr int kTrackFrameMs = 16;
constexpr int kFollowMargin = 160;       // extra input area around a following spotlight while the pointer moves
constexpr int kFollowSettleMs = 250;
constexpr int kAutoTrackDwellMs = 2000;  // autotrack: a held spotlight resting this long starts tracking
constexpr int kDwellJitterPx = 8;        // pointer movement that still counts as resting
constexpr double kAutoSizeRange = 0.2;
constexpr double kFaceMargin = 0.1;      // a face-tracking spotlight is this much larger than the face
constexpr double kEyesMargin = 0.2;      // the same for an eyes-tracking spotlight and the band across the eyes
constexpr double kFaceSmoothTime = 0.25; // seconds; slower than objects, to hide face detector jitter
constexpr double kTargetHoldSeconds = 1.0; // a tracker silent this long no longer keeps its object to itself
constexpr double kZoomFactors[] = {1.0, 1.15, 1.25, 1.5, 2.0, 3.0};
// How hard a rhythmic shake pulls a tracking spotlight towards where the user put it.
constexpr double kAnchorPullLevels[] = {0.0, 0.33, 0.66, 1.0};
constexpr const char *kAnchorPullNames[] = {"Off", "Low", "Medium", "High"};
}
