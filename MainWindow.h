#pragma once

#include <QMainWindow>
#include <QDockWidget>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QLabel>
#include <QComboBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTimer>
#include <QElapsedTimer>
#include <QUndoStack>
#include <memory>
#include "TimelineWidget.h"

class VideoDecoder;
class VideoViewport;
class InspectorWidget;
class AudioMeterWidget;
class AudioEngine;
class MediaPoolWidget;

/**
 * @brief Professional native NLE workstation main window featuring dockable panels,
 * real-time GPU grading, inspector controls, audio meters, and multi-clip composition.
 */
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private slots:
    // Project Management
    void onNewProjectClicked();
    void onOpenProjectClicked();
    void onSaveProjectClicked();
    void onSaveProjectAsClicked();

    // Media & Asset Management
    void onImportMediaClicked();
    void onInsertMediaAtPlayhead();
    void onMediaInsertRequested(const QString &filePath);
    void onMediaRelinked(const QString &oldPath, const QString &newPath);
    void onMediaRemoved(const QString &filePath);

    // Master Timeline Playback Controls
    void onPlayPauseClicked();
    void startPlayback();
    void pausePlayback();
    void onPlaybackTimerTick();
    void onStepForwardClicked();
    void onStepBackwardClicked();
    void onJumpStartClicked();
    void onJumpEndClicked();
    void onTimelineSeekRequested(double seconds);
    void onSliderMoved(int value);
    void onSpeedIndexChanged(int index);

    // In / Out Points & Markers
    void onMarkInClicked();
    void onMarkOutClicked();
    void onClearInOutClicked();
    void onAddMarkerClicked();

    // Editing Tools Slots
    void onSelectToolClicked();
    void onRazorToolClicked();
    void onSplitAtPlayheadClicked();
    void onDeleteSelectedClicked();
    void onCopyClipClicked();
    void onPasteClipClicked();
    void onDuplicateClipClicked();
    void onSnapSelectedToPreviousLeftClicked();
    void onSnappingToggled(bool checked);
    void onAddVideoTrackClicked();
    void onAddAudioTrackClicked();

    // Inspector & Selection
    void onTimelineClipSelected(int clipId);
    void onInspectorClipModified(const struct TimelineClip &clip);

    // Exporting
    void onExportClicked();

    // Decoder & Composition Callbacks
    void onMediaLoaded(double durationSeconds, int width, int height, double fps, const QString &codecName);
    void onErrorOccurred(const QString &errorMessage);
    void onTimelineModified();

private:
    void setupUi();
    void setupTopHeaderBar(QVBoxLayout *layout);
    void setupDocks();
    void setupCentralViewport();
    void setupTransportBar();
    void setupTimelineToolbar(QWidget *container, QVBoxLayout *parentLayout);
    void setupMenus();
    void setupStyles();
    void syncTimelinePlayback(double timelineSec);
    void pushUndoSnapshot(const QString &actionName);

    [[nodiscard]] QString formatTimecode(double seconds) const;

    // Core Components
    std::unique_ptr<VideoDecoder> m_decoder;
    std::unique_ptr<AudioEngine>  m_audioEngine;
    VideoViewport                *m_viewport = nullptr;
    TimelineWidget               *m_timeline = nullptr;
    InspectorWidget              *m_inspector = nullptr;
    AudioMeterWidget             *m_audioMeter = nullptr;

    // Undo / Redo
    QUndoStack                    m_undoStack;
    QVector<TimelineClip>         m_lastSavedClips;
    QVector<TimelineTrack>        m_lastSavedTracks;

    // Master Composition Clock & Timer
    QTimer        m_playbackTimer;
    QElapsedTimer m_elapsedTimer;
    bool          m_isPlaying = false;
    double        m_playbackSpeed = 1.0;
    bool          m_isUserScrubbing = false;

    // UI Docks & Widgets
    QDockWidget      *m_mediaPoolDock = nullptr;
    QDockWidget      *m_inspectorDock = nullptr;
    QDockWidget      *m_timelineDock = nullptr;
    MediaPoolWidget  *m_mediaPool = nullptr;

    // Transport Controls
    QPushButton *m_playPauseBtn = nullptr;
    QPushButton *m_stepBackBtn = nullptr;
    QPushButton *m_stepForwardBtn = nullptr;
    QPushButton *m_jumpStartBtn = nullptr;
    QPushButton *m_jumpEndBtn = nullptr;
    QSlider     *m_scrubSlider = nullptr;
    QLabel      *m_timecodeLabel = nullptr;
    QComboBox   *m_speedCombo = nullptr;
    QSlider     *m_zoomSlider = nullptr;

    // Editing Tool Buttons
    QPushButton *m_toolSelectBtn = nullptr;
    QPushButton *m_toolRazorBtn = nullptr;
    QPushButton *m_splitBtn = nullptr;
    QPushButton *m_deleteBtn = nullptr;
    QPushButton *m_snapBtn = nullptr;
    QPushButton *m_linkBtn = nullptr;
    QPushButton *m_insertBtn = nullptr;

    // Status bar labels
    QLabel *m_statusMediaInfo = nullptr;
    QLabel *m_statusToolInfo = nullptr;

    QString m_currentProjectPath;
};
