#pragma once

#include <QWidget>
#include <QScrollBar>
#include <QVector>
#include <QString>
#include <QColor>
#include <QRectF>
#include <QPointF>
#include <optional>
#include <vector>
#include <cstdint>

enum class EditTool {
    Select,
    Razor
};

enum class TransitionType {
    None,
    CrossDissolve,
    DipToBlack,
    DipToWhite
};

struct Keyframe {
    double timeOffsetSec = 0.0; // Offset from clip start
    double posX = 0.0;
    double posY = 0.0;
    double scale = 1.0;
    double rotation = 0.0;
    double opacity = 1.0;
    double volumeDb = 0.0;

    bool operator==(const Keyframe &o) const {
        return timeOffsetSec == o.timeOffsetSec && posX == o.posX && posY == o.posY &&
               scale == o.scale && rotation == o.rotation && opacity == o.opacity && volumeDb == o.volumeDb;
    }
};

struct TimelineMarker {
    double timeSec = 0.0;
    QColor color = QColor(239, 68, 68); // Red
    QString name;
};

/**
 * @brief Represents a video or audio clip instance on the timeline canvas.
 */
struct TimelineClip {
    int     id = -1;
    QString name;
    int     trackIndex = 0;
    double  startTimeSec = 0.0;
    double  durationSec = 5.0;
    double  mediaStartOffsetSec = 0.0;
    double  sourceMediaDurationSec = 0.0;
    QString filePath;
    bool    isAudio = false;
    QColor  color = QColor(59, 130, 246);
    int     linkedGroupId = -1; // Links paired audio and video clips together

    // Transform Properties
    double posX = 0.0;
    double posY = 0.0;
    double scale = 1.0;      // 1.0 = 100%
    double rotation = 0.0;   // Degrees
    double opacity = 1.0;    // 0.0 to 1.0

    // Primary Color Grading Properties
    double exposure = 0.0;    // -1.0 to +1.0
    double contrast = 1.0;    // 0.0 to 2.0 (1.0 default)
    double saturation = 1.0;  // 0.0 to 2.0 (1.0 default)
    double temperature = 0.0; // -1.0 (cool) to +1.0 (warm)
    double tint = 0.0;        // -1.0 (green) to +1.0 (magenta)

    // Audio Properties
    double volumeDb = 0.0;    // -60 dB to +12 dB
    double pan = 0.0;         // -1.0 (L) to +1.0 (R)

    // Transitions & Fades
    double         fadeInDurationSec = 0.0;  // 0.0 to 3.0s
    TransitionType fadeInType = TransitionType::CrossDissolve;
    double         fadeOutDurationSec = 0.0; // 0.0 to 3.0s
    TransitionType fadeOutType = TransitionType::CrossDissolve;

    // Speed & Retiming
    double speedMultiplier = 1.0; // 0.25x to 4.0x
    bool   isReversed = false;

    // Keyframe Animation
    bool                  hasKeyframes = false;
    std::vector<Keyframe> keyframes;

    bool operator==(const TimelineClip &o) const {
        return id == o.id && name == o.name && trackIndex == o.trackIndex &&
               startTimeSec == o.startTimeSec && durationSec == o.durationSec &&
               mediaStartOffsetSec == o.mediaStartOffsetSec && sourceMediaDurationSec == o.sourceMediaDurationSec &&
               filePath == o.filePath && isAudio == o.isAudio && color == o.color &&
               linkedGroupId == o.linkedGroupId && posX == o.posX && posY == o.posY &&
               scale == o.scale && rotation == o.rotation && opacity == o.opacity &&
               exposure == o.exposure && contrast == o.contrast && saturation == o.saturation &&
               temperature == o.temperature && tint == o.tint && volumeDb == o.volumeDb &&
               pan == o.pan && fadeInDurationSec == o.fadeInDurationSec && fadeInType == o.fadeInType &&
               fadeOutDurationSec == o.fadeOutDurationSec && fadeOutType == o.fadeOutType &&
               speedMultiplier == o.speedMultiplier && isReversed == o.isReversed &&
               hasKeyframes == o.hasKeyframes && keyframes == o.keyframes;
    }
};

/**
 * @brief Represents a video or audio timeline layer track.
 */
struct TimelineTrack {
    int     id = 0;
    QString name;
    QString label;
    bool    isAudio = false;
    bool    isMuted = false;
    bool    isLocked = false;
    bool    isSolo = false;

    bool operator==(const TimelineTrack &o) const {
        return id == o.id && name == o.name && label == o.label &&
               isAudio == o.isAudio && isMuted == o.isMuted &&
               isLocked == o.isLocked && isSolo == o.isSolo;
    }
};

/**
 * @brief Multi-track NLE timeline canvas with interactive clips, In/Out ranges,
 * markers, multi-track layering, and precision editing tools.
 */
class TimelineWidget : public QWidget {
    Q_OBJECT

public:
    explicit TimelineWidget(QWidget *parent = nullptr);
    ~TimelineWidget() override = default;

    // Timeline Configuration
    void setPlayheadPosition(double seconds);
    [[nodiscard]] double playheadPosition() const { return m_playheadSec; }

    void setDuration(double seconds);
    [[nodiscard]] double duration() const { return m_durationSec; }

    void addTrack(const QString &name, const QString &label, bool isAudio);
    [[nodiscard]] const QVector<TimelineTrack>& tracks() const { return m_tracks; }
    [[nodiscard]] const QVector<TimelineClip>& clips() const { return m_clips; }
    [[nodiscard]] const QVector<TimelineMarker>& markers() const { return m_markers; }

    // Clip Management
    int addClip(const TimelineClip &clip);
    void removeClip(int clipId);
    void clearTimeline();
    void setZoomFactor(double pixelsPerSecond);

    // In / Out Ranges & Markers
    void setInPoint(double timeSec);
    void setOutPoint(double timeSec);
    void clearInOut();
    [[nodiscard]] double inPoint() const { return m_inPointSec; }
    [[nodiscard]] double outPoint() const { return m_outPointSec; }
    void addMarkerAtPlayhead(const QString &name = QString(), const QColor &color = QColor(239, 68, 68));

    // Editing Tools & Actions
    void setActiveTool(EditTool tool);
    [[nodiscard]] EditTool activeTool() const { return m_activeTool; }
    void setSnappingEnabled(bool enabled);
    [[nodiscard]] bool isSnappingEnabled() const { return m_snappingEnabled; }
    void setLinkedSelectionEnabled(bool enabled);
    [[nodiscard]] bool isLinkedSelectionEnabled() const { return m_linkedSelectionEnabled; }
    [[nodiscard]] QVector<int> getLinkedClipIds(int clipId) const;
    int generateNextGroupId() { return m_nextGroupId++; }

    void selectClip(int clipId, bool multiSelect = false);
    void clearSelection();
    [[nodiscard]] int selectedClipId() const { return m_selectedClipId; }
    [[nodiscard]] const QSet<int>& selectedClipIds() const { return m_selectedClipIds; }
    [[nodiscard]] bool isClipSelected(int clipId) const;
    std::optional<TimelineClip> getSelectedClip() const;
    void updateClipProperties(const TimelineClip &updatedClip);

    // Link / Unlink Clips
    void linkSelectedClips();
    void unlinkSelectedClips();
    void toggleLinkSelectedClips();

    // Copy / Paste / Duplicate
    void copySelectedClip();
    bool pasteClipAtPlayhead();
    bool duplicateSelectedClip();
    [[nodiscard]] bool hasCopiedClip() const { return m_clipboardClip.has_value(); }

    bool deleteSelectedClip();
    bool splitClip(int clipId, double splitTimeSec);
    bool splitAtPlayhead();
    bool snapSelectedClipsToPreviousLeft();

    // Snapshot & Undo/Redo
    void restoreSnapshot(const QVector<TimelineClip> &clips, const QVector<TimelineTrack> &tracks);

    // Multi-clip Composition & Keyframe Interpolation
    [[nodiscard]] TimelineClip interpolateClipAt(const TimelineClip &clip, double clipLocalTimeSec) const;
    [[nodiscard]] std::optional<TimelineClip> getActiveClipAt(double timeSec, bool isAudio = false) const;
    [[nodiscard]] QVector<TimelineClip> getAllActiveClipsAt(double timeSec) const;

signals:
    void playheadChanged(double seconds);
    void seekRequested(double seconds);
    void clipSelected(int clipId);
    void clipMoved(int clipId, int newTrackIndex, double newStartTimeSec);
    void clipSplit(int oldClipId, int newClipId);
    void clipDeleted(int clipId);
    void clipPropertiesChanged(int clipId);
    void trackMuteToggled(int trackIndex, bool isMuted);
    void trackLockToggled(int trackIndex, bool isLocked);
    void trackSoloToggled(int trackIndex, bool isSolo);
    void mediaDropped(const QString &filePath, int trackIndex, double dropTimeSec);
    void timelineModified();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void drawGrid(QPainter &painter);
    void drawRuler(QPainter &painter);
    void drawTracks(QPainter &painter);
    void drawClips(QPainter &painter);
    void drawInOutRange(QPainter &painter);
    void drawMarkers(QPainter &painter);
    void drawPlayhead(QPainter &painter);
    void drawRazorLine(QPainter &painter);

    void drawClipWaveform(QPainter &painter, const QRectF &rect, const TimelineClip &clip);
    void drawClipFilmstrip(QPainter &painter, const QRectF &rect, const QColor &color);

    struct WaveformCache {
        QString filePath;
        int     trackPxWidth = 0;  // cached at this pixel width
        QVector<float> peaks;      // normalized 0.0-1.0 peak per pixel column
    };
    QMap<QString, WaveformCache> m_waveformCache;
    QVector<float> buildWaveformPeaks(const QString &filePath, int numColumns);

    [[nodiscard]] double pixelToTime(double x) const;
    [[nodiscard]] double timeToPixel(double timeSec) const;
    [[nodiscard]] int yToTrackIndex(int y) const;
    [[nodiscard]] QRectF getClipRect(const TimelineClip &clip) const;
    [[nodiscard]] double applySnapping(double targetTimeSec, double thresholdPx = 10.0) const;
    [[nodiscard]] QString formatTimecode(double seconds, bool includeFrames = true) const;

    void updateScrollRange();
    [[nodiscard]] double getMaxScrollOffset() const;

    // Timeline Configuration Constants
    static constexpr int RULER_HEIGHT = 28;
    static constexpr int TRACK_HEIGHT = 56;
    static constexpr int HEADER_WIDTH = 130;
    static constexpr int TRACK_GAP = 3;
    static constexpr int TRIM_HANDLE_WIDTH = 8;
    static constexpr int SCROLLBAR_HEIGHT = 12;

    QVector<TimelineTrack>  m_tracks;
    QVector<TimelineClip>   m_clips;
    QVector<TimelineMarker> m_markers;

    double m_durationSec = 60.0;
    double m_playheadSec = 0.0;
    double m_pixelsPerSec = 50.0;
    double m_scrollOffsetX = 0.0;

    QScrollBar *m_hScrollBar = nullptr;

    double m_inPointSec = -1.0;
    double m_outPointSec = -1.0;

    EditTool m_activeTool = EditTool::Select;
    bool     m_snappingEnabled = true;
    bool     m_linkedSelectionEnabled = true; // Enabled by default: paired video/audio stay linked unless unlinked or toggled

    int       m_selectedClipId = -1;
    QSet<int> m_selectedClipIds;
    int       m_hoveredClipId = -1;
    int       m_nextClipId = 1;
    int       m_nextGroupId = 1;

    enum class DragMode {
        None,
        Scrubbing,
        MovingClip,
        TrimStart,
        TrimEnd,
        Panning
    };

    DragMode m_dragMode = DragMode::None;
    QPointF  m_dragStartPos;
    QPointF  m_currentMousePos;
    QPointF  m_panStartPos;
    double   m_panStartOffset = 0.0;
    double   m_clipDragStartTime = 0.0;
    double   m_clipDragStartDuration = 0.0;
    double   m_clipDragStartOffset = 0.0;
    QMap<int, double> m_linkedDragStartTimes;

    std::optional<TimelineClip> m_clipboardClip;
};
