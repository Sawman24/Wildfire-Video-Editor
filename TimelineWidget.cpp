#include "TimelineWidget.h"
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QFileInfo>
#include <QFontMetrics>
#include <algorithm>
#include <cmath>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
#include <libavutil/opt.h>
}

TimelineWidget::TimelineWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumHeight(240);
    setMouseTracking(true);
    setAcceptDrops(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    // Setup Standard NLE Tracks (2 Video, 2 Audio)
    m_tracks.push_back({0, "Video 2", "V2", false, false, false, false});
    m_tracks.push_back({1, "Video 1", "V1", false, false, false, false});
    m_tracks.push_back({2, "Audio 1", "A1", true,  false, false, false});
    m_tracks.push_back({3, "Audio 2", "A2", true,  false, false, false});

    // Horizontal Scrollbar
    m_hScrollBar = new QScrollBar(Qt::Horizontal, this);
    m_hScrollBar->setStyleSheet(
        "QScrollBar:horizontal { height: 12px; background: #111215; margin: 0px; border-top: 1px solid #23252d; }"
        "QScrollBar::handle:horizontal { background: #374151; min-width: 40px; border-radius: 3px; margin: 2px 1px; }"
        "QScrollBar::handle:horizontal:hover { background: #4b5563; }"
        "QScrollBar::handle:horizontal:pressed { background: #3b82f6; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; height: 0px; }"
        "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }"
    );
    connect(m_hScrollBar, &QScrollBar::valueChanged, this, [this](int value) {
        m_scrollOffsetX = value;
        update();
    });
}

double TimelineWidget::getMaxScrollOffset() const {
    double maxTime = m_durationSec;
    for (const auto &c : m_clips) {
        maxTime = std::max(maxTime, c.startTimeSec + c.durationSec + 5.0);
    }
    int totalPixelWidth = static_cast<int>(maxTime * m_pixelsPerSec);
    int visibleWidth = std::max(10, width() - HEADER_WIDTH);
    return std::max(0.0, static_cast<double>(totalPixelWidth - visibleWidth + 300));
}

void TimelineWidget::updateScrollRange() {
    if (!m_hScrollBar) return;
    int maxScroll = static_cast<int>(getMaxScrollOffset());
    int visibleWidth = std::max(10, width() - HEADER_WIDTH);
    m_hScrollBar->blockSignals(true);
    m_hScrollBar->setRange(0, maxScroll);
    m_hScrollBar->setPageStep(visibleWidth);
    m_hScrollBar->setValue(static_cast<int>(m_scrollOffsetX));
    m_hScrollBar->blockSignals(false);
}

void TimelineWidget::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    if (m_hScrollBar) {
        m_hScrollBar->setGeometry(HEADER_WIDTH, height() - SCROLLBAR_HEIGHT, width() - HEADER_WIDTH, SCROLLBAR_HEIGHT);
    }
    updateScrollRange();
}

void TimelineWidget::setPlayheadPosition(double seconds) {
    m_playheadSec = std::clamp(seconds, 0.0, m_durationSec);
    update();
}

void TimelineWidget::setDuration(double seconds) {
    m_durationSec = std::max(1.0, seconds);
    updateScrollRange();
    update();
}

void TimelineWidget::addTrack(const QString &name, const QString &label, bool isAudio) {
    int id = static_cast<int>(m_tracks.size());
    m_tracks.push_back({id, name, label, isAudio, false, false, false});
    update();
}

int TimelineWidget::addClip(const TimelineClip &clip) {
    TimelineClip newClip = clip;
    newClip.id = m_nextClipId++;
    if (newClip.sourceMediaDurationSec <= 0.0) {
        newClip.sourceMediaDurationSec = newClip.durationSec;
    }
    
    if (newClip.isAudio) {
        newClip.color = QColor(16, 185, 129); // Emerald
    } else {
        newClip.color = QColor(59, 130, 246); // Sapphire
    }

    m_clips.push_back(newClip);
    updateScrollRange();
    emit timelineModified();
    update();
    return newClip.id;
}

void TimelineWidget::removeClip(int clipId) {
    m_clips.erase(
        std::remove_if(m_clips.begin(), m_clips.end(), [clipId](const TimelineClip &c) {
            return c.id == clipId;
        }),
        m_clips.end()
    );
    if (m_selectedClipId == clipId) {
        m_selectedClipId = -1;
    }
    updateScrollRange();
    emit clipDeleted(clipId);
    emit timelineModified();
    update();
}

void TimelineWidget::clearTimeline() {
    m_clips.clear();
    m_selectedClipId = -1;
    m_playheadSec = 0.0;
    m_inPointSec = -1.0;
    m_outPointSec = -1.0;
    m_markers.clear();
    m_scrollOffsetX = 0.0;
    updateScrollRange();
    emit timelineModified();
    update();
}

void TimelineWidget::setZoomFactor(double pixelsPerSecond) {
    m_pixelsPerSec = std::clamp(pixelsPerSecond, 10.0, 400.0);
    updateScrollRange();
    update();
}

void TimelineWidget::setInPoint(double timeSec) {
    m_inPointSec = std::clamp(timeSec, 0.0, m_durationSec);
    if (m_outPointSec >= 0.0 && m_outPointSec < m_inPointSec) {
        m_outPointSec = m_inPointSec;
    }
    update();
}

void TimelineWidget::setOutPoint(double timeSec) {
    m_outPointSec = std::clamp(timeSec, 0.0, m_durationSec);
    if (m_inPointSec >= 0.0 && m_inPointSec > m_outPointSec) {
        m_inPointSec = m_outPointSec;
    }
    update();
}

void TimelineWidget::clearInOut() {
    m_inPointSec = -1.0;
    m_outPointSec = -1.0;
    update();
}

void TimelineWidget::addMarkerAtPlayhead(const QString &name, const QColor &color) {
    m_markers.push_back({m_playheadSec, color, name});
    update();
}

void TimelineWidget::setActiveTool(EditTool tool) {
    m_activeTool = tool;
    if (m_activeTool == EditTool::Razor) {
        setCursor(Qt::CrossCursor);
    } else {
        setCursor(Qt::ArrowCursor);
    }
    update();
}

void TimelineWidget::setSnappingEnabled(bool enabled) {
    m_snappingEnabled = enabled;
    update();
}

void TimelineWidget::selectClip(int clipId, bool multiSelect) {
    if (!multiSelect) {
        m_selectedClipIds.clear();
    }

    if (clipId != -1) {
        m_selectedClipId = clipId;
        m_selectedClipIds.insert(clipId);

        if (m_linkedSelectionEnabled) {
            QVector<int> linked = getLinkedClipIds(clipId);
            for (int id : linked) {
                m_selectedClipIds.insert(id);
            }
        }
        emit clipSelected(clipId);
    } else {
        m_selectedClipId = -1;
    }
    update();
}

void TimelineWidget::clearSelection() {
    m_selectedClipId = -1;
    m_selectedClipIds.clear();
    update();
}

bool TimelineWidget::isClipSelected(int clipId) const {
    return m_selectedClipIds.contains(clipId) || (clipId == m_selectedClipId);
}

void TimelineWidget::linkSelectedClips() {
    if (m_selectedClipIds.isEmpty() && m_selectedClipId != -1) {
        m_selectedClipIds.insert(m_selectedClipId);
    }
    if (m_selectedClipIds.size() >= 2) {
        int gid = m_nextGroupId++;
        for (auto &clip : m_clips) {
            if (m_selectedClipIds.contains(clip.id)) {
                clip.linkedGroupId = gid;
            }
        }
        emit timelineModified();
        update();
    }
}

void TimelineWidget::unlinkSelectedClips() {
    if (m_selectedClipIds.isEmpty() && m_selectedClipId != -1) {
        m_selectedClipIds.insert(m_selectedClipId);
    }
    QSet<int> targetGroups;
    for (const auto &clip : m_clips) {
        if (m_selectedClipIds.contains(clip.id) && clip.linkedGroupId != -1) {
            targetGroups.insert(clip.linkedGroupId);
        }
    }
    for (auto &clip : m_clips) {
        if (m_selectedClipIds.contains(clip.id) || targetGroups.contains(clip.linkedGroupId)) {
            clip.linkedGroupId = -1;
        }
    }
    emit timelineModified();
    update();
}

void TimelineWidget::toggleLinkSelectedClips() {
    if (m_selectedClipIds.isEmpty() && m_selectedClipId != -1) {
        m_selectedClipIds.insert(m_selectedClipId);
    }
    if (m_selectedClipIds.isEmpty()) return;

    bool anyLinked = false;
    for (const auto &clip : m_clips) {
        if (m_selectedClipIds.contains(clip.id) && clip.linkedGroupId != -1) {
            anyLinked = true;
            break;
        }
    }
    if (anyLinked) {
        unlinkSelectedClips();
    } else {
        linkSelectedClips();
    }
}

std::optional<TimelineClip> TimelineWidget::getSelectedClip() const {
    if (m_selectedClipId == -1) return std::nullopt;
    for (const auto &clip : m_clips) {
        if (clip.id == m_selectedClipId) return clip;
    }
    return std::nullopt;
}

void TimelineWidget::setLinkedSelectionEnabled(bool enabled) {
    m_linkedSelectionEnabled = enabled;
    update();
}

QVector<int> TimelineWidget::getLinkedClipIds(int clipId) const {
    if (!m_linkedSelectionEnabled || clipId == -1) return {clipId};

    int targetGroupId = -1;
    for (const auto &c : m_clips) {
        if (c.id == clipId) {
            targetGroupId = c.linkedGroupId;
            break;
        }
    }

    if (targetGroupId == -1) return {clipId};

    QVector<int> result;
    for (const auto &c : m_clips) {
        if (c.linkedGroupId == targetGroupId) {
            result.push_back(c.id);
        }
    }
    return result;
}

void TimelineWidget::updateClipProperties(const TimelineClip &updatedClip) {
    for (auto &clip : m_clips) {
        if (clip.id == updatedClip.id) {
            clip = updatedClip;
            emit clipPropertiesChanged(clip.id);
            emit timelineModified();
            update();
            return;
        }
    }
}

void TimelineWidget::copySelectedClip() {
    auto clip = getSelectedClip();
    if (clip.has_value()) {
        m_clipboardClip = clip.value();
    }
}

bool TimelineWidget::pasteClipAtPlayhead() {
    if (!m_clipboardClip.has_value()) return false;

    TimelineClip newClip = m_clipboardClip.value();
    newClip.id = m_nextClipId++;
    newClip.startTimeSec = m_playheadSec;

    m_clips.push_back(newClip);
    m_selectedClipId = newClip.id;
    m_selectedClipIds.clear();
    m_selectedClipIds.insert(newClip.id);
    emit clipSelected(newClip.id);
    emit timelineModified();
    update();
    return true;
}

bool TimelineWidget::duplicateSelectedClip() {
    auto clip = getSelectedClip();
    if (!clip.has_value()) return false;

    TimelineClip newClip = clip.value();
    newClip.id = m_nextClipId++;
    newClip.startTimeSec = clip->startTimeSec + clip->durationSec;

    m_clips.push_back(newClip);
    m_selectedClipId = newClip.id;
    m_selectedClipIds.clear();
    m_selectedClipIds.insert(newClip.id);
    emit clipSelected(newClip.id);
    emit timelineModified();
    update();
    return true;
}

bool TimelineWidget::deleteSelectedClip() {
    if (m_selectedClipIds.isEmpty() && m_selectedClipId != -1) {
        m_selectedClipIds.insert(m_selectedClipId);
    }

    if (!m_selectedClipIds.isEmpty()) {
        QSet<int> toDelete = m_selectedClipIds;
        if (m_linkedSelectionEnabled) {
            for (int id : m_selectedClipIds) {
                QVector<int> linked = getLinkedClipIds(id);
                for (int lid : linked) toDelete.insert(lid);
            }
        }

        // Batch erase — one pass through m_clips, one repaint, one signal
        QVector<int> deletedIds;
        m_clips.erase(
            std::remove_if(m_clips.begin(), m_clips.end(), [&](const TimelineClip &c) {
                if (toDelete.contains(c.id)) {
                    deletedIds.append(c.id);
                    return true;
                }
                return false;
            }),
            m_clips.end()
        );

        for (int id : deletedIds) {
            emit clipDeleted(id);
        }

        m_selectedClipIds.clear();
        m_selectedClipId = -1;
        updateScrollRange();
        emit timelineModified();
        update();
        return true;
    }
    return false;
}

bool TimelineWidget::splitClip(int clipId, double splitTimeSec) {
    QVector<int> toSplit = getLinkedClipIds(clipId);
    int newGroupId = -1;
    if (toSplit.size() > 1) {
        newGroupId = m_nextGroupId++;
    }

    bool anySplit = false;
    for (int id : toSplit) {
        auto it = std::find_if(m_clips.begin(), m_clips.end(), [id](const TimelineClip &c) {
            return c.id == id;
        });

        if (it == m_clips.end()) continue;

        if (splitTimeSec <= it->startTimeSec + 0.08 || splitTimeSec >= it->startTimeSec + it->durationSec - 0.08) {
            continue;
        }

        double firstPartDuration = splitTimeSec - it->startTimeSec;
        double secondPartDuration = it->durationSec - firstPartDuration;

        TimelineClip secondClip = *it;
        secondClip.id = m_nextClipId++;
        secondClip.startTimeSec = splitTimeSec;
        secondClip.durationSec = secondPartDuration;
        secondClip.mediaStartOffsetSec = it->mediaStartOffsetSec + (firstPartDuration * it->speedMultiplier);

        if (newGroupId != -1) {
            secondClip.linkedGroupId = newGroupId;
        }

        it->durationSec = firstPartDuration;

        int newId = secondClip.id;
        m_clips.push_back(secondClip);

        if (id == clipId) {
            m_selectedClipId = newId;
            emit clipSplit(clipId, newId);
            emit clipSelected(newId);
        }
        anySplit = true;
    }

    if (anySplit) {
        emit timelineModified();
        update();
    }
    return anySplit;
}

bool TimelineWidget::splitAtPlayhead() {
    bool splitAny = false;
    double targetSec = m_playheadSec;

    QVector<int> candidateIds;
    for (const auto &clip : m_clips) {
        if (targetSec > clip.startTimeSec + 0.05 && targetSec < clip.startTimeSec + clip.durationSec - 0.05) {
            if (m_selectedClipId == -1 || clip.id == m_selectedClipId) {
                candidateIds.push_back(clip.id);
            }
        }
    }

    for (int id : candidateIds) {
        if (splitClip(id, targetSec)) {
            splitAny = true;
        }
    }

    return splitAny;
}

bool TimelineWidget::snapSelectedClipsToPreviousLeft() {
    QSet<int> targetIds;
    if (!m_selectedClipIds.isEmpty()) {
        targetIds = m_selectedClipIds;
    } else if (m_selectedClipId != -1) {
        targetIds.insert(m_selectedClipId);
    }

    if (targetIds.isEmpty()) return false;

    // Include linked clips if linked selection is active
    if (m_linkedSelectionEnabled) {
        QVector<int> baseIds = targetIds.values();
        for (int id : baseIds) {
            QVector<int> linked = getLinkedClipIds(id);
            for (int lid : linked) {
                targetIds.insert(lid);
            }
        }
    }

    // 1. Gather all selected clip pointers and find the earliest start time
    double minStartTime = std::numeric_limits<double>::max();
    QSet<int> involvedTracks;
    QVector<TimelineClip*> selectedClips;

    for (auto &clip : m_clips) {
        if (targetIds.contains(clip.id)) {
            selectedClips.push_back(&clip);
            involvedTracks.insert(clip.trackIndex);
            if (clip.startTimeSec < minStartTime) {
                minStartTime = clip.startTimeSec;
            }
        }
    }

    if (selectedClips.isEmpty()) return false;

    // 2. For each involved track, find the latest end time of unselected clips that precede the selection
    double targetSnapTime = 0.0;
    bool foundPrecedingClip = false;

    for (const auto &clip : m_clips) {
        if (targetIds.contains(clip.id)) continue; // Skip selected clips

        if (involvedTracks.contains(clip.trackIndex)) {
            double clipEnd = clip.startTimeSec + clip.durationSec;
            // Only consider clips that end at or before the selection's start time (with slight epsilon)
            if (clipEnd <= minStartTime + 0.001) {
                if (clipEnd > targetSnapTime) {
                    targetSnapTime = clipEnd;
                    foundPrecedingClip = true;
                }
            }
        }
    }

    // If no preceding clip on the same tracks, also check all other tracks for the closest preceding boundary
    if (!foundPrecedingClip) {
        for (const auto &clip : m_clips) {
            if (targetIds.contains(clip.id)) continue;
            double clipEnd = clip.startTimeSec + clip.durationSec;
            if (clipEnd <= minStartTime + 0.001) {
                if (clipEnd > targetSnapTime) {
                    targetSnapTime = clipEnd;
                    foundPrecedingClip = true;
                }
            }
        }
    }

    double delta = minStartTime - targetSnapTime;
    if (delta <= 0.0001) {
        return false; // Already snapped flush
    }

    // 3. Collision check: ensure no selected clip would overlap an unselected clip after the shift.
    //    If it would, clamp delta so we only move as far as allowed.
    for (const auto *selClip : selectedClips) {
        double newStart = selClip->startTimeSec - delta;
        double newEnd   = newStart + selClip->durationSec;

        for (const auto &other : m_clips) {
            if (targetIds.contains(other.id)) continue;           // skip selected
            if (other.trackIndex != selClip->trackIndex) continue; // different track — no collision

            double otherEnd   = other.startTimeSec + other.durationSec;
            double otherStart = other.startTimeSec;

            // Would the moved clip overlap this unselected clip?
            if (newStart < otherEnd - 0.001 && newEnd > otherStart + 0.001) {
                // Clamp: don't move further left than the right edge of this blocker
                double maxAllowedDelta = selClip->startTimeSec - otherEnd;
                if (maxAllowedDelta < 0.0) maxAllowedDelta = 0.0;
                delta = std::min(delta, maxAllowedDelta);
            }
        }
    }

    if (delta <= 0.0001) {
        return false; // Collision prevents any movement
    }

    // 4. Shift all selected clips to the left by delta
    for (auto *clipPtr : selectedClips) {
        clipPtr->startTimeSec = std::max(0.0, clipPtr->startTimeSec - delta);
        emit clipMoved(clipPtr->id, clipPtr->trackIndex, clipPtr->startTimeSec);
    }

    emit timelineModified();
    update();
    return true;
}

void TimelineWidget::restoreSnapshot(const QVector<TimelineClip> &clips, const QVector<TimelineTrack> &tracks) {
    m_clips = clips;
    m_tracks = tracks;
    if (m_selectedClipId != -1) {
        bool found = false;
        for (const auto &c : m_clips) {
            if (c.id == m_selectedClipId) { found = true; break; }
        }
        if (!found) {
            m_selectedClipId = -1;
            m_selectedClipIds.clear();
        }
    }
    updateScrollRange();
    emit timelineModified();
    update();
}

TimelineClip TimelineWidget::interpolateClipAt(const TimelineClip &clip, double clipLocalTimeSec) const {
    TimelineClip result = clip;

    // 1. Keyframe interpolation
    if (clip.hasKeyframes && !clip.keyframes.empty()) {
        if (clip.keyframes.size() == 1 || clipLocalTimeSec <= clip.keyframes.front().timeOffsetSec) {
            const auto &kf = clip.keyframes.front();
            result.posX = kf.posX;
            result.posY = kf.posY;
            result.scale = kf.scale;
            result.rotation = kf.rotation;
            result.opacity = kf.opacity;
            result.volumeDb = kf.volumeDb;
        } else if (clipLocalTimeSec >= clip.keyframes.back().timeOffsetSec) {
            const auto &kf = clip.keyframes.back();
            result.posX = kf.posX;
            result.posY = kf.posY;
            result.scale = kf.scale;
            result.rotation = kf.rotation;
            result.opacity = kf.opacity;
            result.volumeDb = kf.volumeDb;
        } else {
            for (size_t i = 0; i < clip.keyframes.size() - 1; ++i) {
                const auto &k0 = clip.keyframes[i];
                const auto &k1 = clip.keyframes[i + 1];
                if (clipLocalTimeSec >= k0.timeOffsetSec && clipLocalTimeSec <= k1.timeOffsetSec) {
                    double span = k1.timeOffsetSec - k0.timeOffsetSec;
                    double t = (span > 1e-5) ? ((clipLocalTimeSec - k0.timeOffsetSec) / span) : 0.0;
                    double smoothT = t * t * (3.0 - 2.0 * t); // Smooth S-curve Ease

                    result.posX = k0.posX + (k1.posX - k0.posX) * smoothT;
                    result.posY = k0.posY + (k1.posY - k0.posY) * smoothT;
                    result.scale = k0.scale + (k1.scale - k0.scale) * smoothT;
                    result.rotation = k0.rotation + (k1.rotation - k0.rotation) * smoothT;
                    result.opacity = k0.opacity + (k1.opacity - k0.opacity) * smoothT;
                    result.volumeDb = k0.volumeDb + (k1.volumeDb - k0.volumeDb) * smoothT;
                    break;
                }
            }
        }
    }

    // 2. Transitions / Fades calculations
    double transitionOpacity = 1.0;
    if (clip.fadeInDurationSec > 0.0 && clipLocalTimeSec < clip.fadeInDurationSec) {
        double progress = std::clamp(clipLocalTimeSec / clip.fadeInDurationSec, 0.0, 1.0);
        if (clip.fadeInType == TransitionType::CrossDissolve || clip.fadeInType == TransitionType::DipToBlack) {
            transitionOpacity *= progress;
        } else if (clip.fadeInType == TransitionType::DipToWhite) {
            transitionOpacity *= progress;
            result.exposure = std::clamp(result.exposure + (1.0 - progress) * 1.5, -1.0, 1.0);
        }
    }

    if (clip.fadeOutDurationSec > 0.0 && clipLocalTimeSec > (clip.durationSec - clip.fadeOutDurationSec)) {
        double remainingSec = clip.durationSec - clipLocalTimeSec;
        double progress = std::clamp(remainingSec / clip.fadeOutDurationSec, 0.0, 1.0);
        if (clip.fadeOutType == TransitionType::CrossDissolve || clip.fadeOutType == TransitionType::DipToBlack) {
            transitionOpacity *= progress;
        } else if (clip.fadeOutType == TransitionType::DipToWhite) {
            transitionOpacity *= progress;
            result.exposure = std::clamp(result.exposure + (1.0 - progress) * 1.5, -1.0, 1.0);
        }
    }

    result.opacity *= transitionOpacity;
    return result;
}

std::optional<TimelineClip> TimelineWidget::getActiveClipAt(double timeSec, bool isAudio) const {
    // Check solo status
    bool hasSolo = false;
    for (const auto &t : m_tracks) {
        if (t.isSolo && t.isAudio == isAudio) { hasSolo = true; break; }
    }

    for (int t = 0; t < m_tracks.size(); ++t) {
        if (m_tracks[t].isAudio != isAudio || m_tracks[t].isMuted) continue;
        if (hasSolo && !m_tracks[t].isSolo) continue;

        for (const auto &clip : m_clips) {
            if (clip.trackIndex == t) {
                if (timeSec >= clip.startTimeSec && timeSec < clip.startTimeSec + clip.durationSec) {
                    double localTime = timeSec - clip.startTimeSec;
                    return interpolateClipAt(clip, localTime);
                }
            }
        }
    }
    return std::nullopt;
}

QVector<TimelineClip> TimelineWidget::getAllActiveClipsAt(double timeSec) const {
    QVector<TimelineClip> result;
    for (int t = 0; t < m_tracks.size(); ++t) {
        if (m_tracks[t].isMuted) continue;
        for (const auto &clip : m_clips) {
            if (clip.trackIndex == t && timeSec >= clip.startTimeSec && timeSec < clip.startTimeSec + clip.durationSec) {
                double localTime = timeSec - clip.startTimeSec;
                result.push_back(interpolateClipAt(clip, localTime));
            }
        }
    }
    return result;
}

double TimelineWidget::pixelToTime(double x) const {
    double relX = x - HEADER_WIDTH + m_scrollOffsetX;
    return std::max(0.0, relX / m_pixelsPerSec);
}

double TimelineWidget::timeToPixel(double timeSec) const {
    return HEADER_WIDTH + (timeSec * m_pixelsPerSec) - m_scrollOffsetX;
}

int TimelineWidget::yToTrackIndex(int y) const {
    if (y < RULER_HEIGHT) return -1;
    int trackAreaY = y - RULER_HEIGHT;
    int index = trackAreaY / (TRACK_HEIGHT + TRACK_GAP);
    if (index >= 0 && index < m_tracks.size()) {
        return index;
    }
    return -1;
}

QRectF TimelineWidget::getClipRect(const TimelineClip &clip) const {
    if (clip.trackIndex < 0 || clip.trackIndex >= m_tracks.size()) return QRectF();

    double x = timeToPixel(clip.startTimeSec);
    double w = clip.durationSec * m_pixelsPerSec;
    double y = RULER_HEIGHT + clip.trackIndex * (TRACK_HEIGHT + TRACK_GAP) + 3;
    double h = TRACK_HEIGHT - 6;

    return QRectF(x, y, std::max(6.0, w), h);
}

double TimelineWidget::applySnapping(double targetTimeSec, double thresholdPx) const {
    if (!m_snappingEnabled) return targetTimeSec;

    double thresholdSec = thresholdPx / m_pixelsPerSec;
    double closest = targetTimeSec;
    double minDiff = thresholdSec;

    if (std::abs(targetTimeSec) < minDiff) {
        minDiff = std::abs(targetTimeSec);
        closest = 0.0;
    }

    if (std::abs(targetTimeSec - m_playheadSec) < minDiff) {
        minDiff = std::abs(targetTimeSec - m_playheadSec);
        closest = m_playheadSec;
    }

    for (const auto &clip : m_clips) {
        if (clip.id == m_selectedClipId) continue;

        double startDiff = std::abs(targetTimeSec - clip.startTimeSec);
        if (startDiff < minDiff) {
            minDiff = startDiff;
            closest = clip.startTimeSec;
        }

        double endSec = clip.startTimeSec + clip.durationSec;
        double endDiff = std::abs(targetTimeSec - endSec);
        if (endDiff < minDiff) {
            minDiff = endDiff;
            closest = endSec;
        }
    }

    return closest;
}

QString TimelineWidget::formatTimecode(double seconds, bool includeFrames) const {
    int totalSec = static_cast<int>(seconds);
    int hours = totalSec / 3600;
    int minutes = (totalSec % 3600) / 60;
    int secs = totalSec % 60;
    int frames = static_cast<int>((seconds - totalSec) * 30.0);

    if (includeFrames) {
        return QString("%1:%2:%3:%4")
            .arg(hours, 2, 10, QChar('0'))
            .arg(minutes, 2, 10, QChar('0'))
            .arg(secs, 2, 10, QChar('0'))
            .arg(frames, 2, 10, QChar('0'));
    }
    return QString("%1:%2:%3")
        .arg(hours, 2, 10, QChar('0'))
        .arg(minutes, 2, 10, QChar('0'))
        .arg(secs, 2, 10, QChar('0'));
}

void TimelineWidget::paintEvent(QPaintEvent *event) {
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);

    painter.fillRect(rect(), QColor(18, 19, 22));

    drawGrid(painter);
    drawTracks(painter);
    drawInOutRange(painter);
    drawClips(painter);
    drawMarkers(painter);
    drawRuler(painter);
    drawPlayhead(painter);

    if (m_activeTool == EditTool::Razor) {
        drawRazorLine(painter);
    }
}

void TimelineWidget::drawGrid(QPainter &painter) {
    double stepSec = 1.0;
    if (m_pixelsPerSec < 20.0) stepSec = 10.0;
    else if (m_pixelsPerSec < 40.0) stepSec = 5.0;
    else if (m_pixelsPerSec < 80.0) stepSec = 2.0;
    else if (m_pixelsPerSec > 160.0) stepSec = 0.5;

    double startTime = pixelToTime(HEADER_WIDTH);
    double endTime = pixelToTime(width());
    double firstTick = std::floor(startTime / stepSec) * stepSec;

    painter.setPen(QPen(QColor(30, 32, 38), 1, Qt::SolidLine));

    for (double t = firstTick; t <= endTime; t += stepSec) {
        double px = timeToPixel(t);
        if (px >= HEADER_WIDTH && px <= width()) {
            painter.drawLine(QPointF(px, RULER_HEIGHT), QPointF(px, height()));
        }
    }
}

void TimelineWidget::drawInOutRange(QPainter &painter) {
    if (m_inPointSec < 0.0 || m_outPointSec < m_inPointSec) return;

    double inPx = timeToPixel(m_inPointSec);
    double outPx = timeToPixel(m_outPointSec);

    double drawLeft = std::max(static_cast<double>(HEADER_WIDTH), inPx);
    double drawRight = std::min(static_cast<double>(width()), outPx);

    if (drawRight > drawLeft) {
        QRectF rangeRect(drawLeft, RULER_HEIGHT, drawRight - drawLeft, height() - RULER_HEIGHT);
        painter.fillRect(rangeRect, QColor(56, 189, 248, 25)); // Subtle cyan highlight

        // In & Out Boundary Lines
        painter.setPen(QPen(QColor(56, 189, 248), 1.5));
        if (inPx >= HEADER_WIDTH) {
            painter.drawLine(QPointF(inPx, 0), QPointF(inPx, height()));
        }
        if (outPx >= HEADER_WIDTH && outPx <= width()) {
            painter.drawLine(QPointF(outPx, 0), QPointF(outPx, height()));
        }
    }
}

void TimelineWidget::drawMarkers(QPainter &painter) {
    for (const auto &marker : m_markers) {
        double px = timeToPixel(marker.timeSec);
        if (px < HEADER_WIDTH || px > width()) continue;

        // Marker Line
        painter.setPen(QPen(marker.color.lighter(120), 1.0, Qt::DashLine));
        painter.drawLine(QPointF(px, RULER_HEIGHT), QPointF(px, height()));

        // Marker Head on Ruler
        QPainterPath pin;
        pin.moveTo(px - 4, RULER_HEIGHT - 10);
        pin.lineTo(px + 4, RULER_HEIGHT - 10);
        pin.lineTo(px, RULER_HEIGHT - 2);
        pin.closeSubpath();
        painter.fillPath(pin, marker.color);
    }
}

void TimelineWidget::drawRuler(QPainter &painter) {
    QRect rulerRect(0, 0, width(), RULER_HEIGHT);

    QLinearGradient rulerGrad(0, 0, 0, RULER_HEIGHT);
    rulerGrad.setColorAt(0.0, QColor(28, 30, 36));
    rulerGrad.setColorAt(1.0, QColor(22, 23, 28));
    painter.fillRect(rulerRect, rulerGrad);

    painter.setPen(QColor(42, 45, 54));
    painter.drawLine(0, RULER_HEIGHT, width(), RULER_HEIGHT);

    QRect cornerRect(0, 0, HEADER_WIDTH, RULER_HEIGHT);
    painter.fillRect(cornerRect, QColor(32, 34, 42));
    painter.setPen(QColor(46, 49, 60));
    painter.drawLine(HEADER_WIDTH, 0, HEADER_WIDTH, RULER_HEIGHT);

    painter.setPen(QColor(156, 163, 175));
    painter.setFont(QFont("Inter", 10, QFont::DemiBold));
    painter.drawText(QRect(12, 0, HEADER_WIDTH - 24, RULER_HEIGHT), Qt::AlignVCenter | Qt::AlignLeft, "TRACKS");

    double stepSec = 1.0;
    if (m_pixelsPerSec < 20.0) stepSec = 10.0;
    else if (m_pixelsPerSec < 40.0) stepSec = 5.0;
    else if (m_pixelsPerSec < 80.0) stepSec = 2.0;
    else if (m_pixelsPerSec > 160.0) stepSec = 0.5;

    double startTime = pixelToTime(HEADER_WIDTH);
    double endTime = pixelToTime(width());
    double firstTick = std::floor(startTime / stepSec) * stepSec;

    painter.setFont(QFont("JetBrains Mono", 9));

    for (double t = firstTick; t <= endTime; t += stepSec) {
        double px = timeToPixel(t);
        if (px < HEADER_WIDTH || px > width()) continue;

        painter.setPen(QColor(90, 95, 110));
        painter.drawLine(QPointF(px, RULER_HEIGHT - 10), QPointF(px, RULER_HEIGHT));

        painter.setPen(QColor(170, 175, 190));
        painter.drawText(QPointF(px + 4, RULER_HEIGHT - 12), formatTimecode(t, false));

        double subStep = stepSec / 4.0;
        for (int i = 1; i < 4; ++i) {
            double subT = t + (i * subStep);
            double subPx = timeToPixel(subT);
            if (subPx >= HEADER_WIDTH && subPx <= width()) {
                painter.setPen(QColor(55, 60, 72));
                painter.drawLine(QPointF(subPx, RULER_HEIGHT - 5), QPointF(subPx, RULER_HEIGHT));
            }
        }
    }
}

void TimelineWidget::drawTracks(QPainter &painter) {
    for (int i = 0; i < m_tracks.size(); ++i) {
        int y = RULER_HEIGHT + i * (TRACK_HEIGHT + TRACK_GAP);

        QColor laneBg = (i % 2 == 0) ? QColor(22, 23, 28) : QColor(25, 27, 33);
        painter.fillRect(QRect(HEADER_WIDTH, y, width() - HEADER_WIDTH, TRACK_HEIGHT), laneBg);

        painter.setPen(QColor(36, 38, 46));
        painter.drawLine(HEADER_WIDTH, y + TRACK_HEIGHT, width(), y + TRACK_HEIGHT);

        QRect headerRect(0, y, HEADER_WIDTH, TRACK_HEIGHT);
        painter.fillRect(headerRect, QColor(28, 30, 36));

        painter.setPen(QColor(40, 43, 52));
        painter.drawLine(0, y + TRACK_HEIGHT, HEADER_WIDTH, y + TRACK_HEIGHT);
        painter.drawLine(HEADER_WIDTH, y, HEADER_WIDTH, y + TRACK_HEIGHT);

        QColor badgeColor = m_tracks[i].isAudio ? QColor(16, 185, 129) : QColor(59, 130, 246);
        QRect badgeRect(10, y + (TRACK_HEIGHT - 24) / 2, 28, 24);
        
        QPainterPath badgePath;
        badgePath.addRoundedRect(badgeRect, 4, 4);
        painter.fillPath(badgePath, badgeColor.darker(160));
        painter.setPen(badgeColor);
        painter.drawPath(badgePath);

        painter.setFont(QFont("Inter", 10, QFont::Bold));
        painter.drawText(badgeRect, Qt::AlignCenter, m_tracks[i].label);

        painter.setPen(QColor(229, 231, 235));
        painter.setFont(QFont("Inter", 10, QFont::Medium));
        painter.drawText(QRect(44, y + 6, 80, 20), Qt::AlignVCenter | Qt::AlignLeft, m_tracks[i].name);

        int btnY = y + TRACK_HEIGHT - 24;
        
        // Mute Button (M)
        QRect muteRect(44, btnY, 18, 18);
        QPainterPath mutePath;
        mutePath.addRoundedRect(muteRect, 3, 3);
        painter.fillPath(mutePath, m_tracks[i].isMuted ? QColor(239, 68, 68) : QColor(38, 41, 50));
        painter.setPen(m_tracks[i].isMuted ? QColor(255, 255, 255) : QColor(140, 145, 160));
        painter.setFont(QFont("Inter", 8, QFont::Bold));
        painter.drawText(muteRect, Qt::AlignCenter, "M");

        // Solo Button (S)
        QRect soloRect(66, btnY, 18, 18);
        QPainterPath soloPath;
        soloPath.addRoundedRect(soloRect, 3, 3);
        painter.fillPath(soloPath, m_tracks[i].isSolo ? QColor(245, 158, 11) : QColor(38, 41, 50));
        painter.setPen(m_tracks[i].isSolo ? QColor(0, 0, 0) : QColor(140, 145, 160));
        painter.drawText(soloRect, Qt::AlignCenter, "S");

        // Lock Button (L)
        QRect lockRect(88, btnY, 18, 18);
        QPainterPath lockPath;
        lockPath.addRoundedRect(lockRect, 3, 3);
        painter.fillPath(lockPath, m_tracks[i].isLocked ? QColor(59, 130, 246) : QColor(38, 41, 50));
        painter.setPen(m_tracks[i].isLocked ? QColor(255, 255, 255) : QColor(140, 145, 160));
        painter.drawText(lockRect, Qt::AlignCenter, "L");
    }
}

void TimelineWidget::drawClips(QPainter &painter) {
    for (const auto &clip : m_clips) {
        QRectF rect = getClipRect(clip);
        if (rect.isNull() || rect.right() < HEADER_WIDTH || rect.left() > width()) continue;

        bool isSelected = isClipSelected(clip.id);

        QPainterPath path;
        path.addRoundedRect(rect, 5.0, 5.0);

        QColor baseColor = clip.color;

        QLinearGradient bodyGrad(rect.topLeft(), rect.bottomLeft());
        bodyGrad.setColorAt(0.0, isSelected ? baseColor.lighter(115) : baseColor);
        bodyGrad.setColorAt(1.0, isSelected ? baseColor : baseColor.darker(130));
        painter.fillPath(path, bodyGrad);

        QRectF headerStrip(rect.left(), rect.top(), rect.width(), 18);
        QPainterPath stripPath;
        stripPath.addRoundedRect(headerStrip, 5.0, 5.0);
        painter.fillPath(stripPath, baseColor.darker(140));

        QRectF contentRect(rect.left(), rect.top() + 18, rect.width(), rect.height() - 18);
        if (clip.isAudio) {
            drawClipWaveform(painter, contentRect, clip);
        } else {
            drawClipFilmstrip(painter, contentRect, baseColor.lighter(130));
        }

        if (isSelected) {
            painter.setPen(QPen(QColor(251, 191, 36), 2.0)); // Gold selection border
        } else {
            painter.setPen(QPen(baseColor.darker(150), 1.0));
        }
        painter.drawPath(path);

        // Clip Title + Speed & Keyframe Badges
        QString displayName = clip.name;
        if (clip.speedMultiplier != 1.0) {
            displayName += QString(" [%1x]").arg(clip.speedMultiplier, 0, 'f', (clip.speedMultiplier == static_cast<int>(clip.speedMultiplier) ? 0 : 2));
        }
        if (clip.isReversed) {
            displayName += " [REV]";
        }
        if (clip.hasKeyframes) {
            displayName += " [ANIM]";
        }

        painter.setClipRect(rect);
        painter.setPen(QColor(255, 255, 255));
        painter.setFont(QFont("Inter", 9, QFont::DemiBold));
        painter.drawText(rect.adjusted(8, 2, -8, -rect.height() + 16), Qt::AlignVCenter | Qt::AlignLeft, displayName);

        painter.setPen(QColor(220, 225, 235));
        painter.setFont(QFont("JetBrains Mono", 8));
        painter.drawText(rect.adjusted(8, 0, -8, -3), Qt::AlignBottom | Qt::AlignRight, QString("%1s").arg(clip.durationSec, 0, 'f', 2));

        // Draw Fade In Transition Indicator (Dog-ear)
        if (clip.fadeInDurationSec > 0.0) {
            double fadeW = std::min(rect.width() * 0.4, clip.fadeInDurationSec * m_pixelsPerSec);
            QPolygonF inPoly;
            inPoly << rect.topLeft()
                   << QPointF(rect.left() + fadeW, rect.top())
                   << QPointF(rect.left(), rect.top() + 18);
            painter.setBrush(QColor(255, 255, 255, 80));
            painter.setPen(Qt::NoPen);
            painter.drawPolygon(inPoly);
        }

        // Draw Fade Out Transition Indicator (Dog-ear)
        if (clip.fadeOutDurationSec > 0.0) {
            double fadeW = std::min(rect.width() * 0.4, clip.fadeOutDurationSec * m_pixelsPerSec);
            QPolygonF outPoly;
            outPoly << rect.topRight()
                    << QPointF(rect.right() - fadeW, rect.top())
                    << QPointF(rect.right(), rect.top() + 18);
            painter.setBrush(QColor(255, 255, 255, 80));
            painter.setPen(Qt::NoPen);
            painter.drawPolygon(outPoly);
        }

        if (rect.width() > 24) {
            painter.setPen(QColor(255, 255, 255, 80));
            painter.drawLine(QPointF(rect.left() + 3, rect.top() + 6), QPointF(rect.left() + 3, rect.bottom() - 6));
            painter.drawLine(QPointF(rect.right() - 3, rect.top() + 6), QPointF(rect.right() - 3, rect.bottom() - 6));
        }

        painter.setClipping(false);
    }
}

void TimelineWidget::drawClipWaveform(QPainter &painter, const QRectF &rect, const TimelineClip &clip) {
    if (rect.width() < 2) return;

    painter.save();
    painter.setClipRect(rect);
    painter.setPen(QPen(QColor(255, 255, 255, 102), 1.0)); // 40% opacity white

    double sourceDuration = clip.sourceMediaDurationSec > 0 ? clip.sourceMediaDurationSec : clip.durationSec;
    if (sourceDuration <= 0) sourceDuration = 1.0;
    
    int numColumns = static_cast<int>(sourceDuration * m_pixelsPerSec);
    if (numColumns <= 0) numColumns = 1;

    QVector<float> peaks = buildWaveformPeaks(clip.filePath, numColumns);
    if (peaks.isEmpty()) {
        painter.restore();
        return;
    }

    double midY = rect.center().y();
    
    int startCol = static_cast<int>((clip.mediaStartOffsetSec / sourceDuration) * numColumns);
    int endCol = static_cast<int>(((clip.mediaStartOffsetSec + clip.durationSec * clip.speedMultiplier) / sourceDuration) * numColumns);

    startCol = std::max(0, startCol);
    endCol = std::min(numColumns, endCol);

    for (int i = startCol; i < endCol; ++i) {
        double fractionInClip = (float)(i - startCol) / std::max(1, endCol - startCol);
        double x = rect.left() + fractionInClip * rect.width();
        
        float peak = peaks[i];
        double barH = peak * rect.height() * 0.8;
        if (barH < 1.0) barH = 1.0;
        
        painter.drawLine(QPointF(x, midY - barH / 2.0), QPointF(x, midY + barH / 2.0));
    }
    
    painter.restore();
}

void TimelineWidget::drawClipFilmstrip(QPainter &painter, const QRectF &rect, const QColor &color) {
    if (rect.width() < 20) return;

    painter.save();
    painter.setClipRect(rect);

    double frameW = 28.0;
    int frameCount = static_cast<int>(rect.width() / frameW);

    for (int i = 0; i < frameCount; ++i) {
        QRectF fRect(rect.left() + i * frameW + 2, rect.top() + 3, frameW - 4, rect.height() - 6);
        painter.setPen(QPen(color.darker(160), 1));
        painter.setBrush(color.darker(180));
        painter.drawRect(fRect);

        // Perforations
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(18, 19, 22));
        painter.drawRect(QRectF(fRect.left() + 2, fRect.top() + 2, 4, 3));
        painter.drawRect(QRectF(fRect.right() - 6, fRect.top() + 2, 4, 3));
        painter.drawRect(QRectF(fRect.left() + 2, fRect.bottom() - 5, 4, 3));
        painter.drawRect(QRectF(fRect.right() - 6, fRect.bottom() - 5, 4, 3));
    }
    painter.restore();
}

void TimelineWidget::drawRazorLine(QPainter &painter) {
    if (m_currentMousePos.x() < HEADER_WIDTH || m_currentMousePos.y() < RULER_HEIGHT) return;

    painter.setPen(QPen(QColor(239, 68, 68), 1.5, Qt::DashLine)); // Razor Red
    painter.drawLine(QPointF(m_currentMousePos.x(), RULER_HEIGHT), QPointF(m_currentMousePos.x(), height()));
}

void TimelineWidget::drawPlayhead(QPainter &painter) {
    double px = timeToPixel(m_playheadSec);
    if (px < HEADER_WIDTH || px > width()) return;

    painter.setPen(QPen(QColor(56, 189, 248), 2.0)); // Electric Sky Blue
    painter.drawLine(QPointF(px, 0), QPointF(px, height()));

    QPolygonF poly;
    poly << QPointF(px - 7, 0)
         << QPointF(px + 7, 0)
         << QPointF(px + 7, RULER_HEIGHT - 6)
         << QPointF(px, RULER_HEIGHT)
         << QPointF(px - 7, RULER_HEIGHT - 6);

    painter.setBrush(QColor(56, 189, 248));
    painter.setPen(Qt::NoPen);
    painter.drawPolygon(poly);
}

void TimelineWidget::mousePressEvent(QMouseEvent *event) {
    m_dragStartPos = event->position();
    m_currentMousePos = event->position();

    // Middle Mouse or Alt+LeftClick -> Pan Timeline Canvas
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && (event->modifiers() & Qt::AltModifier))) {
        m_dragMode = DragMode::Panning;
        m_panStartPos = event->position();
        m_panStartOffset = m_scrollOffsetX;
        setCursor(Qt::ClosedHandCursor);
        return;
    }

    if (event->button() == Qt::LeftButton) {
        // 1. Header track button clicks (Mute, Solo, Lock)
        if (event->position().x() < HEADER_WIDTH && event->position().y() > RULER_HEIGHT) {
            int trackIdx = yToTrackIndex(static_cast<int>(event->position().y()));
            if (trackIdx >= 0 && trackIdx < m_tracks.size()) {
                int y = RULER_HEIGHT + trackIdx * (TRACK_HEIGHT + TRACK_GAP);
                int btnY = y + 16;
                QRect muteRect(44, btnY, 18, 18);
                QRect soloRect(66, btnY, 18, 18);
                QRect lockRect(88, btnY, 18, 18);

                if (muteRect.contains(event->position().toPoint())) {
                    m_tracks[trackIdx].isMuted = !m_tracks[trackIdx].isMuted;
                    emit trackMuteToggled(trackIdx, m_tracks[trackIdx].isMuted);
                    update();
                    return;
                } else if (soloRect.contains(event->position().toPoint())) {
                    m_tracks[trackIdx].isSolo = !m_tracks[trackIdx].isSolo;
                    emit trackSoloToggled(trackIdx, m_tracks[trackIdx].isSolo);
                    update();
                    return;
                } else if (lockRect.contains(event->position().toPoint())) {
                    m_tracks[trackIdx].isLocked = !m_tracks[trackIdx].isLocked;
                    emit trackLockToggled(trackIdx, m_tracks[trackIdx].isLocked);
                    update();
                    return;
                }
            }
            return;
        }

        // 2. Ruler scrubbing
        if (event->position().y() <= RULER_HEIGHT) {
            m_dragMode = DragMode::Scrubbing;
            double targetSec = pixelToTime(event->position().x());
            setPlayheadPosition(targetSec);
            emit seekRequested(targetSec);
            return;
        }

        // 3. Razor Tool Click on Clip
        if (m_activeTool == EditTool::Razor) {
            double clickTime = pixelToTime(event->position().x());
            for (const auto &clip : m_clips) {
                QRectF rect = getClipRect(clip);
                if (rect.contains(event->position())) {
                    splitClip(clip.id, clickTime);
                    return;
                }
            }
            return;
        }

        // 4. Select Tool: Check for Trimming or Moving
        bool multiSelect = (event->modifiers() & Qt::ShiftModifier || event->modifiers() & Qt::MetaModifier || event->modifiers() & Qt::ControlModifier);
        bool foundClip = false;

        for (int i = static_cast<int>(m_clips.size()) - 1; i >= 0; --i) {
            QRectF rect = getClipRect(m_clips[i]);
            if (rect.contains(event->position())) {
                foundClip = true;
                int clickedId = m_clips[i].id;
                selectClip(clickedId, multiSelect);

                m_clipDragStartTime = m_clips[i].startTimeSec;
                m_clipDragStartDuration = m_clips[i].durationSec;
                m_clipDragStartOffset = m_clips[i].mediaStartOffsetSec;

                m_linkedDragStartTimes.clear();
                QVector<int> linked = getLinkedClipIds(clickedId);
                for (int lid : linked) {
                    for (const auto &c : m_clips) {
                        if (c.id == lid) {
                            m_linkedDragStartTimes[lid] = c.startTimeSec;
                            break;
                        }
                    }
                }

                if (event->position().x() <= rect.left() + TRIM_HANDLE_WIDTH) {
                    m_dragMode = DragMode::TrimStart;
                } else if (event->position().x() >= rect.right() - TRIM_HANDLE_WIDTH) {
                    m_dragMode = DragMode::TrimEnd;
                } else {
                    m_dragMode = DragMode::MovingClip;
                }
                update();
                return;
            }
        }

        if (!foundClip && !multiSelect) {
            clearSelection();
        }

        // 5. Clicked empty track area -> move playhead
        if (event->position().x() >= HEADER_WIDTH) {
            m_dragMode = DragMode::Scrubbing;
            double targetSec = pixelToTime(event->position().x());
            setPlayheadPosition(targetSec);
            emit seekRequested(targetSec);
        }
    }
}

void TimelineWidget::mouseMoveEvent(QMouseEvent *event) {
    m_currentMousePos = event->position();

    if (m_dragMode == DragMode::Panning) {
        double deltaX = event->position().x() - m_panStartPos.x();
        m_scrollOffsetX = std::clamp(m_panStartOffset - deltaX, 0.0, getMaxScrollOffset());
        if (m_hScrollBar) {
            m_hScrollBar->setValue(static_cast<int>(m_scrollOffsetX));
        }
        update();
        return;
    }

    if (m_dragMode == DragMode::None) {
        if (m_activeTool == EditTool::Razor) {
            setCursor(Qt::CrossCursor);
        } else {
            bool foundEdge = false;
            for (const auto &clip : m_clips) {
                QRectF rect = getClipRect(clip);
                if (rect.contains(event->position())) {
                    if (event->position().x() <= rect.left() + TRIM_HANDLE_WIDTH ||
                        event->position().x() >= rect.right() - TRIM_HANDLE_WIDTH) {
                        setCursor(Qt::SizeHorCursor);
                        foundEdge = true;
                        break;
                    }
                }
            }
            if (!foundEdge) {
                setCursor(Qt::ArrowCursor);
            }
        }
    }

    if (m_dragMode == DragMode::Scrubbing) {
        double targetSec = pixelToTime(event->position().x());
        setPlayheadPosition(targetSec);
        emit seekRequested(targetSec);
    } else if (m_dragMode == DragMode::MovingClip && m_selectedClipId != -1) {
        auto it = std::find_if(m_clips.begin(), m_clips.end(), [this](const TimelineClip &c) {
            return c.id == m_selectedClipId;
        });

        if (it != m_clips.end()) {
            double deltaX = event->position().x() - m_dragStartPos.x();
            double deltaTime = deltaX / m_pixelsPerSec;
            double rawStart = std::max(0.0, m_clipDragStartTime + deltaTime);
            double snappedStart = applySnapping(rawStart);
            double actualDelta = snappedStart - m_clipDragStartTime;

            int newTrack = yToTrackIndex(static_cast<int>(event->position().y()));
            if (newTrack == -1) newTrack = it->trackIndex;

            if (m_tracks[newTrack].isAudio == it->isAudio) {
                it->trackIndex = newTrack;
            }

            QVector<int> linkedIds = getLinkedClipIds(m_selectedClipId);
            for (int id : linkedIds) {
                auto linkIt = std::find_if(m_clips.begin(), m_clips.end(), [id](const TimelineClip &c) {
                    return c.id == id;
                });
                if (linkIt != m_clips.end()) {
                    double origStart = m_linkedDragStartTimes.value(id, linkIt->startTimeSec);
                    linkIt->startTimeSec = std::max(0.0, origStart + actualDelta);
                    emit clipMoved(linkIt->id, linkIt->trackIndex, linkIt->startTimeSec);
                }
            }

            emit timelineModified();
            update();
        }
    } else if (m_dragMode == DragMode::TrimStart && m_selectedClipId != -1) {
        auto it = std::find_if(m_clips.begin(), m_clips.end(), [this](const TimelineClip &c) {
            return c.id == m_selectedClipId;
        });

        if (it != m_clips.end()) {
            double deltaX = event->position().x() - m_dragStartPos.x();
            double deltaSec = deltaX / m_pixelsPerSec;
            double maxTrimDelta = m_clipDragStartDuration - 0.1;
            double clampedDelta = std::clamp(deltaSec, -m_clipDragStartOffset, maxTrimDelta);

            QVector<int> linkedIds = getLinkedClipIds(m_selectedClipId);
            for (int id : linkedIds) {
                auto linkIt = std::find_if(m_clips.begin(), m_clips.end(), [id](const TimelineClip &c) {
                    return c.id == id;
                });
                if (linkIt != m_clips.end()) {
                    linkIt->startTimeSec = std::max(0.0, m_clipDragStartTime + clampedDelta);
                    linkIt->durationSec = m_clipDragStartDuration - clampedDelta;
                    linkIt->mediaStartOffsetSec = m_clipDragStartOffset + clampedDelta;
                }
            }

            emit timelineModified();
            update();
        }
    } else if (m_dragMode == DragMode::TrimEnd && m_selectedClipId != -1) {
        auto it = std::find_if(m_clips.begin(), m_clips.end(), [this](const TimelineClip &c) {
            return c.id == m_selectedClipId;
        });

        if (it != m_clips.end()) {
            double deltaX = event->position().x() - m_dragStartPos.x();
            double deltaSec = deltaX / m_pixelsPerSec;

            QVector<int> linkedIds = getLinkedClipIds(m_selectedClipId);
            for (int id : linkedIds) {
                auto linkIt = std::find_if(m_clips.begin(), m_clips.end(), [id](const TimelineClip &c) {
                    return c.id == id;
                });
                if (linkIt != m_clips.end()) {
                    double maxDur = (linkIt->sourceMediaDurationSec > 0.0) 
                        ? (linkIt->sourceMediaDurationSec - linkIt->mediaStartOffsetSec) 
                        : 36000.0;
                    linkIt->durationSec = std::clamp(m_clipDragStartDuration + deltaSec, 0.1, maxDur);
                }
            }

            emit timelineModified();
            update();
        }
    } else if (m_activeTool == EditTool::Razor) {
        update();
    }
}

void TimelineWidget::mouseReleaseEvent(QMouseEvent *event) {
    Q_UNUSED(event);
    m_dragMode = DragMode::None;
    if (m_activeTool == EditTool::Razor) {
        setCursor(Qt::CrossCursor);
    } else {
        setCursor(Qt::ArrowCursor);
    }
    updateScrollRange();
    update();
}

void TimelineWidget::wheelEvent(QWheelEvent *event) {
    // 1. Zoom with Ctrl / Cmd / Alt modifier
    if (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier)) {
        double numDegrees = event->angleDelta().y() / 8.0;
        double numSteps = numDegrees / 15.0;
        double factor = std::pow(1.12, numSteps);

        double cursorTime = pixelToTime(event->position().x());
        double newPixelsPerSec = std::clamp(m_pixelsPerSec * factor, 10.0, 400.0);

        m_pixelsPerSec = newPixelsPerSec;
        double newCursorPx = timeToPixel(cursorTime);
        m_scrollOffsetX += (newCursorPx - event->position().x());
        m_scrollOffsetX = std::clamp(m_scrollOffsetX, 0.0, getMaxScrollOffset());

        updateScrollRange();
        update();
    } else {
        // 2. Horizontal & Vertical Scroll (Trackpad 2-finger swipe or standard mouse wheel)
        double deltaX = 0.0;
        if (event->pixelDelta().x() != 0) {
            deltaX = -event->pixelDelta().x();
        } else if (event->angleDelta().x() != 0) {
            deltaX = -event->angleDelta().x() * 0.8;
        } else if (event->pixelDelta().y() != 0) {
            deltaX = -event->pixelDelta().y();
        } else if (event->angleDelta().y() != 0) {
            deltaX = -event->angleDelta().y() * 0.8;
        }

        m_scrollOffsetX = std::clamp(m_scrollOffsetX + deltaX, 0.0, getMaxScrollOffset());
        if (m_hScrollBar) {
            m_hScrollBar->setValue(static_cast<int>(m_scrollOffsetX));
        }
        update();
    }
    event->accept();
}

void TimelineWidget::leaveEvent(QEvent *event) {
    Q_UNUSED(event);
    m_hoveredClipId = -1;
    m_currentMousePos = QPointF(-100, -100);
    update();
}

void TimelineWidget::dragEnterEvent(QDragEnterEvent *event) {
    if (event->mimeData()->hasUrls() || event->mimeData()->hasText()) {
        event->acceptProposedAction();
    }
}

void TimelineWidget::dragMoveEvent(QDragMoveEvent *event) {
    if (event->mimeData()->hasUrls() || event->mimeData()->hasText()) {
        event->acceptProposedAction();
    }
}

void TimelineWidget::dropEvent(QDropEvent *event) {
    QString filePath;
    if (event->mimeData()->hasUrls()) {
        for (const QUrl &url : event->mimeData()->urls()) {
            if (url.isLocalFile()) {
                filePath = url.toLocalFile();
                break;
            }
        }
    } else if (event->mimeData()->hasText()) {
        filePath = event->mimeData()->text();
    }

    if (!filePath.isEmpty()) {
        int trackIdx = yToTrackIndex(static_cast<int>(event->position().y()));
        if (trackIdx == -1) trackIdx = 1;

        double dropTime = pixelToTime(event->position().x());
        emit mediaDropped(filePath, trackIdx, dropTime);
        event->acceptProposedAction();
    }
}

QVector<float> TimelineWidget::buildWaveformPeaks(const QString &filePath, int numColumns) {
    if (m_waveformCache.contains(filePath) && m_waveformCache[filePath].trackPxWidth == numColumns) {
        return m_waveformCache[filePath].peaks;
    }

    QVector<float> peaks(numColumns, 0.0f);
    
    AVFormatContext *formatCtx = nullptr;
    if (avformat_open_input(&formatCtx, filePath.toUtf8().constData(), nullptr, nullptr) != 0) return peaks;
    if (avformat_find_stream_info(formatCtx, nullptr) < 0) {
        avformat_close_input(&formatCtx);
        return peaks;
    }

    int audioStreamIdx = -1;
    for (unsigned int i = 0; i < formatCtx->nb_streams; ++i) {
        if (formatCtx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            audioStreamIdx = i;
            break;
        }
    }
    if (audioStreamIdx == -1) {
        avformat_close_input(&formatCtx);
        return peaks;
    }

    AVStream *stream = formatCtx->streams[audioStreamIdx];
    const AVCodec *codec = avcodec_find_decoder(stream->codecpar->codec_id);
    AVCodecContext *codecCtx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(codecCtx, stream->codecpar);
    avcodec_open2(codecCtx, codec, nullptr);

    SwrContext *swrCtx = nullptr;
    AVChannelLayout outLayout;
    av_channel_layout_default(&outLayout, 1); // Mono for peaks
    swr_alloc_set_opts2(&swrCtx, &outLayout, AV_SAMPLE_FMT_FLT, 48000,
                        &codecCtx->ch_layout, codecCtx->sample_fmt, codecCtx->sample_rate, 0, nullptr);
    swr_init(swrCtx);

    std::vector<float> allSamples;
    AVPacket *packet = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();

    while (av_read_frame(formatCtx, packet) >= 0) {
        if (packet->stream_index == audioStreamIdx) {
            if (avcodec_send_packet(codecCtx, packet) == 0) {
                while (avcodec_receive_frame(codecCtx, frame) == 0) {
                    int outSamples = swr_get_out_samples(swrCtx, frame->nb_samples);
                    std::vector<float> resampled(outSamples, 0.0f);
                    uint8_t *outPlanes[1] = { reinterpret_cast<uint8_t*>(resampled.data()) };
                    int converted = swr_convert(swrCtx, outPlanes, outSamples,
                                                const_cast<const uint8_t**>(frame->extended_data), frame->nb_samples);
                    if (converted > 0) {
                        allSamples.insert(allSamples.end(), resampled.begin(), resampled.begin() + converted);
                    }
                }
            }
        }
        av_packet_unref(packet);
    }
    av_frame_free(&frame);
    av_packet_free(&packet);
    swr_free(&swrCtx);
    avcodec_free_context(&codecCtx);
    avformat_close_input(&formatCtx);

    if (allSamples.empty()) return peaks;

    int samplesPerCol = allSamples.size() / numColumns;
    if (samplesPerCol == 0) samplesPerCol = 1;

    for (int i = 0; i < numColumns; ++i) {
        int start = i * samplesPerCol;
        int end = std::min(start + samplesPerCol, (int)allSamples.size());
        float maxPeak = 0.0f;
        for (int j = start; j < end; ++j) {
            maxPeak = std::max(maxPeak, std::abs(allSamples[j]));
        }
        peaks[i] = maxPeak;
    }

    WaveformCache cache;
    cache.filePath = filePath;
    cache.trackPxWidth = numColumns;
    cache.peaks = peaks;
    m_waveformCache[filePath] = cache;

    return peaks;
}
