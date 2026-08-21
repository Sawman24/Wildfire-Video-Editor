#include "MainWindow.h"
#include "VideoDecoder.h"
#include "VideoViewport.h"
#include "TimelineWidget.h"
#include "ExportDialog.h"
#include "InspectorWidget.h"
#include "AudioMeterWidget.h"
#include "ProjectManager.h"
#include "AudioEngine.h"
#include "UndoCommands.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QMenuBar>
#include <QMenu>
#include <QStatusBar>
#include <QFileDialog>
#include <QMessageBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QFileInfo>
#include <QKeyEvent>
#include <QShortcut>
#include <cmath>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_decoder(std::make_unique<VideoDecoder>(this))
    , m_audioEngine(std::make_unique<AudioEngine>(this))
{
    setWindowTitle("Wildfire Video Editor");
    resize(1560, 940);
    setAcceptDrops(true);

    setupUi();
    setupStyles();

    m_lastSavedClips = m_timeline->clips();
    m_lastSavedTracks = m_timeline->tracks();

    // Master Timeline Playback Timer
    m_playbackTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_playbackTimer, &QTimer::timeout, this, &MainWindow::onPlaybackTimerTick);

    // Wire up Decoder & Controls
    connect(m_decoder.get(), &VideoDecoder::mediaLoaded, this, &MainWindow::onMediaLoaded);
    connect(m_decoder.get(), &VideoDecoder::errorOccurred, this, &MainWindow::onErrorOccurred);

    // Wire up Audio Engine to Audio Meter
    connect(m_audioEngine.get(), &AudioEngine::levelsUpdated, m_audioMeter, &AudioMeterWidget::setLevels);

    // Wire up Timeline Seek, Selection & Media Drag-and-Drop
    connect(m_timeline, &TimelineWidget::seekRequested, this, &MainWindow::onTimelineSeekRequested);
    connect(m_timeline, &TimelineWidget::timelineModified, this, &MainWindow::onTimelineModified);
    connect(m_timeline, &TimelineWidget::clipSelected, this, &MainWindow::onTimelineClipSelected);

    // Global Window-Level Shortcuts
    new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_L), this, [this]() {
        m_timeline->toggleLinkSelectedClips();
    }, Qt::WindowShortcut);

    new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L), this, [this]() {
        if (m_linkBtn) {
            m_linkBtn->setChecked(!m_linkBtn->isChecked());
        } else {
            m_timeline->setLinkedSelectionEnabled(!m_timeline->isLinkedSelectionEnabled());
        }
    }, Qt::WindowShortcut);

    new QShortcut(QKeySequence("["), this, [this]() {
        onSnapSelectedToPreviousLeftClicked();
    }, Qt::WindowShortcut);
    connect(m_timeline, &TimelineWidget::mediaDropped, this, [this](const QString &filePath, int trackIdx, double dropTime) {
        if (filePath.isEmpty()) return;
        QFileInfo info(filePath);
        QString ext = info.suffix().toLower();
        static const QStringList imageExts = {"png", "jpg", "jpeg", "webp", "bmp", "tiff", "tif", "gif", "ico", "svg"};
        bool isPhoto = imageExts.contains(ext);

        double clipDuration = 5.0;
        double sourceDur = 36000.0;
        if (!isPhoto) {
            if (m_decoder->openMedia(filePath)) {
                clipDuration = std::max(0.1, m_decoder->duration());
                sourceDur = clipDuration;
            } else {
                clipDuration = 10.0;
                sourceDur = 10.0;
            }
        }

        int groupId = m_timeline->generateNextGroupId();
        bool isAudioTrack = (trackIdx >= 0 && trackIdx < m_timeline->tracks().size()) ? m_timeline->tracks()[trackIdx].isAudio : false;

        TimelineClip clip;
        clip.id = 0;
        clip.name = info.fileName();
        clip.filePath = filePath;
        clip.trackIndex = trackIdx;
        clip.startTimeSec = dropTime;
        clip.durationSec = clipDuration;
        clip.mediaStartOffsetSec = 0.0;
        clip.sourceMediaDurationSec = sourceDur;
        clip.isAudio = isAudioTrack;
        clip.color = isPhoto ? QColor(245, 158, 11) : (isAudioTrack ? QColor(16, 185, 129) : QColor(59, 130, 246));
        clip.linkedGroupId = groupId;
        int newId = m_timeline->addClip(clip);
        m_timeline->selectClip(newId);

        // If dropped a video file with audio onto a video track, create paired audio clip on the first audio track
        if (!isAudioTrack && !isPhoto && m_audioEngine && m_audioEngine->hasAudioStream(filePath)) {
            // Find the first audio track — don't hardcode index 2
            int firstAudioTrack = -1;
            const auto &tracks = m_timeline->tracks();
            for (int ti = 0; ti < tracks.size(); ++ti) {
                if (tracks[ti].isAudio) { firstAudioTrack = ti; break; }
            }
            if (firstAudioTrack >= 0) {
                TimelineClip audioClip = clip;
                audioClip.name = info.fileName() + " [Audio]";
                audioClip.trackIndex = firstAudioTrack;
                audioClip.isAudio = true;
                audioClip.color = QColor(16, 185, 129);
                audioClip.linkedGroupId = groupId;
                m_timeline->addClip(audioClip);
            }
        }

        pushUndoSnapshot("Insert Clip from Media Pool");
        syncTimelinePlayback(m_timeline->playheadPosition());
    });

    // Wire up Inspector Modification
    connect(m_inspector, &InspectorWidget::clipModified, this, &MainWindow::onInspectorClipModified);
}

MainWindow::~MainWindow() {
    pausePlayback();
    if (m_decoder) {
        m_decoder->closeMedia();
    }
}

void MainWindow::setupUi() {
    setDockNestingEnabled(true);

    setupCentralViewport();
    setupDocks();
    setupMenus();

    // Status Bar Setup
    m_statusMediaInfo = new QLabel("Ready", this);
    m_statusMediaInfo->setStyleSheet("color: #9ca3af; font-size: 11px; padding-left: 8px;");
    statusBar()->addWidget(m_statusMediaInfo);

    m_statusToolInfo = new QLabel("Tool: Selection", this);
    m_statusToolInfo->setStyleSheet("color: #60a5fa; font-size: 11px; padding-right: 12px;");
    statusBar()->addPermanentWidget(m_statusToolInfo);
}

void MainWindow::setupTopHeaderBar(QVBoxLayout *layout) {
    QWidget *headerWidget = new QWidget(this);
    headerWidget->setFixedHeight(38);
    headerWidget->setStyleSheet("background-color: #121316; border-bottom: 1px solid #23252d;");

    QHBoxLayout *headerLayout = new QHBoxLayout(headerWidget);
    headerLayout->setContentsMargins(12, 0, 12, 0);
    headerLayout->setSpacing(12);

    QLabel *logo = new QLabel("WILDFIRE", headerWidget);
    logo->setFont(QFont("Inter", 11, QFont::Black));
    logo->setStyleSheet("color: #38bdf8; font-weight: 800; letter-spacing: 1.5px; border: none;");
    headerLayout->addWidget(logo);

    QLabel *badge = new QLabel("EDITING", headerWidget);
    badge->setFont(QFont("Inter", 9, QFont::Bold));
    badge->setStyleSheet("background-color: #1e293b; color: #94a3b8; border-radius: 3px; padding: 2px 6px; border: none;");
    headerLayout->addWidget(badge);

    headerLayout->addStretch(1);

    QPushButton *topExportBtn = new QPushButton("Export Video", headerWidget);
    topExportBtn->setToolTip("Export Timeline to Video File (Cmd+E / Ctrl+E)");
    topExportBtn->setFixedHeight(28);
    topExportBtn->setStyleSheet(
        "QPushButton { background-color: #2563eb; color: #ffffff; font-weight: bold; border-radius: 4px; padding: 4px 14px; border: none; }"
        "QPushButton:hover { background-color: #3b82f6; }"
        "QPushButton:pressed { background-color: #1d4ed8; }"
    );
    connect(topExportBtn, &QPushButton::clicked, this, &MainWindow::onExportClicked);
    headerLayout->addWidget(topExportBtn);

    layout->addWidget(headerWidget);
}

void MainWindow::setupCentralViewport() {
    QWidget *centralContainer = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(centralContainer);
    layout->setContentsMargins(0, 0, 0, 6);
    layout->setSpacing(4);

    setupTopHeaderBar(layout);

    // Viewport + Audio Meter Center Strip
    QWidget *monitorContainer = new QWidget(centralContainer);
    QHBoxLayout *monitorLayout = new QHBoxLayout(monitorContainer);
    monitorLayout->setContentsMargins(6, 4, 6, 4);
    monitorLayout->setSpacing(8);

    m_viewport = new VideoViewport(monitorContainer);
    monitorLayout->addWidget(m_viewport, 1);

    m_audioMeter = new AudioMeterWidget(monitorContainer);
    monitorLayout->addWidget(m_audioMeter);

    layout->addWidget(monitorContainer, 1);

    setupTransportBar();
    layout->addWidget(m_scrubSlider);
    
    // Transport controls bar
    QWidget *controlsWidget = new QWidget(centralContainer);
    QHBoxLayout *controlsLayout = new QHBoxLayout(controlsWidget);
    controlsLayout->setContentsMargins(8, 2, 8, 4);
    controlsLayout->setSpacing(8);

    controlsLayout->addWidget(m_timecodeLabel);
    controlsLayout->addStretch(1);
    controlsLayout->addWidget(m_jumpStartBtn);
    controlsLayout->addWidget(m_stepBackBtn);
    controlsLayout->addWidget(m_playPauseBtn);
    controlsLayout->addWidget(m_stepForwardBtn);
    controlsLayout->addWidget(m_jumpEndBtn);
    controlsLayout->addStretch(1);

    QLabel *speedLabel = new QLabel("Rate:", controlsWidget);
    speedLabel->setStyleSheet("color: #9ca3af; font-size: 11px; font-weight: 500;");
    controlsLayout->addWidget(speedLabel);
    controlsLayout->addWidget(m_speedCombo);

    layout->addWidget(controlsWidget);

    setCentralWidget(centralContainer);
}

void MainWindow::setupTransportBar() {
    m_scrubSlider = new QSlider(Qt::Horizontal, this);
    m_scrubSlider->setRange(0, 10000);
    m_scrubSlider->setValue(0);
    connect(m_scrubSlider, &QSlider::sliderMoved, this, &MainWindow::onSliderMoved);
    connect(m_scrubSlider, &QSlider::sliderPressed, this, [this]() { 
        m_isUserScrubbing = true; 
        pausePlayback();
    });
    connect(m_scrubSlider, &QSlider::sliderReleased, this, [this]() {
        m_isUserScrubbing = false;
        double ratio = static_cast<double>(m_scrubSlider->value()) / m_scrubSlider->maximum();
        syncTimelinePlayback(ratio * m_timeline->duration());
    });

    m_timecodeLabel = new QLabel("00:00:00:00 / 00:00:00:00", this);
    m_timecodeLabel->setFont(QFont("JetBrains Mono", 10, QFont::Bold));
    m_timecodeLabel->setStyleSheet(
        "background-color: #121316; "
        "color: #38bdf8; "
        "border: 1px solid #282a32; "
        "border-radius: 4px; "
        "padding: 4px 10px;"
    );

    m_jumpStartBtn = new QPushButton("|<", this);
    m_jumpStartBtn->setToolTip("Jump to Start (Home)");
    m_jumpStartBtn->setFixedSize(36, 28);
    connect(m_jumpStartBtn, &QPushButton::clicked, this, &MainWindow::onJumpStartClicked);

    m_stepBackBtn = new QPushButton("<", this);
    m_stepBackBtn->setToolTip("Step 1 Frame Backward (Left Arrow)");
    m_stepBackBtn->setFixedSize(32, 28);
    connect(m_stepBackBtn, &QPushButton::clicked, this, &MainWindow::onStepBackwardClicked);

    m_playPauseBtn = new QPushButton("Play", this);
    m_playPauseBtn->setToolTip("Play / Pause (Space)");
    m_playPauseBtn->setFixedSize(56, 28);
    connect(m_playPauseBtn, &QPushButton::clicked, this, &MainWindow::onPlayPauseClicked);

    m_stepForwardBtn = new QPushButton(">", this);
    m_stepForwardBtn->setToolTip("Step 1 Frame Forward (Right Arrow)");
    m_stepForwardBtn->setFixedSize(32, 28);
    connect(m_stepForwardBtn, &QPushButton::clicked, this, &MainWindow::onStepForwardClicked);

    m_jumpEndBtn = new QPushButton(">|", this);
    m_jumpEndBtn->setToolTip("Jump to End (End)");
    m_jumpEndBtn->setFixedSize(36, 28);
    connect(m_jumpEndBtn, &QPushButton::clicked, this, &MainWindow::onJumpEndClicked);

    m_speedCombo = new QComboBox(this);
    m_speedCombo->addItems({"0.5x", "1.0x", "1.5x", "2.0x", "4.0x"});
    m_speedCombo->setCurrentIndex(1);
    m_speedCombo->setFixedWidth(75);
    connect(m_speedCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::onSpeedIndexChanged);
}

void MainWindow::setupTimelineToolbar(QWidget *container, QVBoxLayout *parentLayout) {
    QWidget *toolbar = new QWidget(container);
    QHBoxLayout *tbLayout = new QHBoxLayout(toolbar);
    tbLayout->setContentsMargins(4, 2, 4, 4);
    tbLayout->setSpacing(6);

    // 0. Undo & Redo Actions
    QPushButton *undoBtn = new QPushButton("Undo", toolbar);
    undoBtn->setToolTip("Undo Last Action (Cmd+Z / Ctrl+Z)");
    connect(undoBtn, &QPushButton::clicked, &m_undoStack, &QUndoStack::undo);
    tbLayout->addWidget(undoBtn);

    QPushButton *redoBtn = new QPushButton("Redo", toolbar);
    redoBtn->setToolTip("Redo Action (Cmd+Shift+Z / Ctrl+Y)");
    connect(redoBtn, &QPushButton::clicked, &m_undoStack, &QUndoStack::redo);
    tbLayout->addWidget(redoBtn);

    QFrame *sepUndo = new QFrame(toolbar);
    sepUndo->setFrameShape(QFrame::VLine);
    sepUndo->setStyleSheet("color: #333644;");
    tbLayout->addWidget(sepUndo);

    // 1. Tool Selection (Select vs Razor)
    m_toolSelectBtn = new QPushButton("Select", toolbar);
    m_toolSelectBtn->setCheckable(true);
    m_toolSelectBtn->setChecked(true);
    m_toolSelectBtn->setToolTip("Selection Tool (V) - Select, move, and trim clips");
    connect(m_toolSelectBtn, &QPushButton::clicked, this, &MainWindow::onSelectToolClicked);
    tbLayout->addWidget(m_toolSelectBtn);

    m_toolRazorBtn = new QPushButton("Razor", toolbar);
    m_toolRazorBtn->setCheckable(true);
    m_toolRazorBtn->setChecked(false);
    m_toolRazorBtn->setToolTip("Razor Tool (C) - Cut clips directly with mouse");
    connect(m_toolRazorBtn, &QPushButton::clicked, this, &MainWindow::onRazorToolClicked);
    tbLayout->addWidget(m_toolRazorBtn);

    QFrame *sep1 = new QFrame(toolbar);
    sep1->setFrameShape(QFrame::VLine);
    sep1->setStyleSheet("color: #333644;");
    tbLayout->addWidget(sep1);

    // 2. Cut, Delete, Copy, Paste Actions
    m_splitBtn = new QPushButton("Split", toolbar);
    m_splitBtn->setToolTip("Split active clip at current playhead timestamp (Cmd+B)");
    connect(m_splitBtn, &QPushButton::clicked, this, &MainWindow::onSplitAtPlayheadClicked);
    tbLayout->addWidget(m_splitBtn);

    m_deleteBtn = new QPushButton("Delete", toolbar);
    m_deleteBtn->setToolTip("Delete selected clip from timeline (Backspace / Delete)");
    connect(m_deleteBtn, &QPushButton::clicked, this, &MainWindow::onDeleteSelectedClicked);
    tbLayout->addWidget(m_deleteBtn);

    QPushButton *copyBtn = new QPushButton("Copy", toolbar);
    copyBtn->setToolTip("Copy selected clip to clipboard (Cmd+C / Ctrl+C)");
    connect(copyBtn, &QPushButton::clicked, this, &MainWindow::onCopyClipClicked);
    tbLayout->addWidget(copyBtn);

    QPushButton *pasteBtn = new QPushButton("Paste", toolbar);
    pasteBtn->setToolTip("Paste copied clip at playhead position (Cmd+V / Ctrl+V)");
    connect(pasteBtn, &QPushButton::clicked, this, &MainWindow::onPasteClipClicked);
    tbLayout->addWidget(pasteBtn);

    QFrame *sep2 = new QFrame(toolbar);
    sep2->setFrameShape(QFrame::VLine);
    sep2->setStyleSheet("color: #333644;");
    tbLayout->addWidget(sep2);

    // 3. Insertion & Snapping
    m_insertBtn = new QPushButton("Insert", toolbar);
    m_insertBtn->setToolTip("Insert selected Media Pool clip at playhead position (W)");
    connect(m_insertBtn, &QPushButton::clicked, this, &MainWindow::onInsertMediaAtPlayhead);
    tbLayout->addWidget(m_insertBtn);

    m_snapBtn = new QPushButton("Snap", toolbar);
    m_snapBtn->setCheckable(true);
    m_snapBtn->setChecked(true);
    m_snapBtn->setToolTip("Toggle magnetic snapping (N)");
    connect(m_snapBtn, &QPushButton::toggled, this, &MainWindow::onSnappingToggled);
    tbLayout->addWidget(m_snapBtn);

    QPushButton *snapLeftBtn = new QPushButton("Snap Left", toolbar);
    snapLeftBtn->setToolTip("Snap selected clip(s) flush to the end of the closest track/clip to the left ([)");
    connect(snapLeftBtn, &QPushButton::clicked, this, &MainWindow::onSnapSelectedToPreviousLeftClicked);
    tbLayout->addWidget(snapLeftBtn);

    m_linkBtn = new QPushButton("Link", toolbar);
    m_linkBtn->setCheckable(true);
    m_linkBtn->setChecked(true);
    m_linkBtn->setToolTip("Linked Selection (Cmd+Shift+L / Ctrl+Shift+L) — Keep paired video and audio clips synchronized");
    connect(m_linkBtn, &QPushButton::toggled, this, [this](bool checked) {
        m_timeline->setLinkedSelectionEnabled(checked);
    });
    tbLayout->addWidget(m_linkBtn);

    QFrame *sep3 = new QFrame(toolbar);
    sep3->setFrameShape(QFrame::VLine);
    sep3->setStyleSheet("color: #333644;");
    tbLayout->addWidget(sep3);

    QPushButton *addVTrackBtn = new QPushButton("+ Video", toolbar);
    addVTrackBtn->setToolTip("Add new Video Layer Track");
    connect(addVTrackBtn, &QPushButton::clicked, this, &MainWindow::onAddVideoTrackClicked);
    tbLayout->addWidget(addVTrackBtn);

    QPushButton *addATrackBtn = new QPushButton("+ Audio", toolbar);
    addATrackBtn->setToolTip("Add new Audio Layer Track");
    connect(addATrackBtn, &QPushButton::clicked, this, &MainWindow::onAddAudioTrackClicked);
    tbLayout->addWidget(addATrackBtn);

    tbLayout->addStretch(1);

    m_statusToolInfo = new QLabel("Tool: Selection", toolbar);
    m_statusToolInfo->setStyleSheet("color: #38bdf8; font-weight: bold; font-size: 11px; padding-right: 8px;");
    tbLayout->addWidget(m_statusToolInfo);

    QLabel *zoomLabel = new QLabel("Zoom:", toolbar);
    zoomLabel->setStyleSheet("color: #9ca3af; font-size: 11px; font-weight: 500;");
    tbLayout->addWidget(zoomLabel);

    m_zoomSlider = new QSlider(Qt::Horizontal, toolbar);
    m_zoomSlider->setRange(10, 300);
    m_zoomSlider->setValue(50);
    m_zoomSlider->setMaximumWidth(130);
    connect(m_zoomSlider, &QSlider::valueChanged, this, [this](int val) {
        m_timeline->setZoomFactor(static_cast<double>(val));
    });
    tbLayout->addWidget(m_zoomSlider);

    parentLayout->addWidget(toolbar);
}

class MediaPoolListWidget : public QListWidget {
public:
    explicit MediaPoolListWidget(QWidget *parent = nullptr) : QListWidget(parent) {
        setDragEnabled(true);
        setSelectionMode(QAbstractItemView::SingleSelection);
        viewport()->setAcceptDrops(false);
    }

protected:
    QMimeData* mimeData(const QList<QListWidgetItem *> &items) const override {
        QMimeData *mime = new QMimeData();
        QList<QUrl> urls;
        for (const auto *item : items) {
            QString path = item->data(Qt::UserRole).toString();
            if (!path.isEmpty()) {
                urls.append(QUrl::fromLocalFile(path));
            }
        }
        mime->setUrls(urls);
        if (!urls.isEmpty()) {
            mime->setText(urls.first().toLocalFile());
        }
        return mime;
    }
};

void MainWindow::setupDocks() {
    // 1. Media Pool Dock (Left)
    m_mediaPoolDock = new QDockWidget("Media Pool", this);
    m_mediaPoolDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

    QWidget *mediaContainer = new QWidget(m_mediaPoolDock);
    QVBoxLayout *mediaLayout = new QVBoxLayout(mediaContainer);
    mediaLayout->setContentsMargins(8, 8, 8, 8);
    mediaLayout->setSpacing(8);

    QPushButton *importBtn = new QPushButton("Import Media...", mediaContainer);
    importBtn->setFixedHeight(30);
    connect(importBtn, &QPushButton::clicked, this, &MainWindow::onImportMediaClicked);
    mediaLayout->addWidget(importBtn);

    m_mediaList = new MediaPoolListWidget(mediaContainer);
    m_mediaList->setAlternatingRowColors(true);
    connect(m_mediaList, &QListWidget::itemDoubleClicked, this, &MainWindow::onMediaItemDoubleClicked);
    mediaLayout->addWidget(m_mediaList);

    m_mediaPoolDock->setWidget(mediaContainer);
    addDockWidget(Qt::LeftDockWidgetArea, m_mediaPoolDock);

    // 2. Inspector Dock (Right)
    m_inspectorDock = new QDockWidget("Inspector & Color", this);
    m_inspectorDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

    m_inspector = new InspectorWidget(m_inspectorDock);
    m_inspectorDock->setWidget(m_inspector);
    addDockWidget(Qt::RightDockWidgetArea, m_inspectorDock);

    // 3. Multi-Track Timeline Dock (Bottom)
    m_timelineDock = new QDockWidget("Timeline", this);
    m_timelineDock->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::TopDockWidgetArea);

    QWidget *timelineContainer = new QWidget(m_timelineDock);
    QVBoxLayout *timelineLayout = new QVBoxLayout(timelineContainer);
    timelineLayout->setContentsMargins(6, 4, 6, 6);
    timelineLayout->setSpacing(4);

    setupTimelineToolbar(timelineContainer, timelineLayout);

    m_timeline = new TimelineWidget(timelineContainer);
    timelineLayout->addWidget(m_timeline, 1);

    m_timelineDock->setWidget(timelineContainer);
    addDockWidget(Qt::BottomDockWidgetArea, m_timelineDock);
}

void MainWindow::setupMenus() {
    // File Menu
    QMenu *fileMenu = menuBar()->addMenu("&File");
    fileMenu->addAction("&New Project", QKeySequence::New, this, &MainWindow::onNewProjectClicked);
    fileMenu->addAction("&Open Project...", QKeySequence::Open, this, &MainWindow::onOpenProjectClicked);
    fileMenu->addAction("&Save Project", QKeySequence::Save, this, &MainWindow::onSaveProjectClicked);
    fileMenu->addAction("Save Project &As...", QKeySequence("Ctrl+Shift+S"), this, &MainWindow::onSaveProjectAsClicked);
    fileMenu->addSeparator();
    fileMenu->addAction("&Import Media...", QKeySequence("Ctrl+I"), this, &MainWindow::onImportMediaClicked);
    fileMenu->addAction("&Export Video...", QKeySequence("Ctrl+E"), this, &MainWindow::onExportClicked);
    fileMenu->addSeparator();
    fileMenu->addAction("E&xit", QKeySequence::Quit, this, &QWidget::close);

    // Edit Menu
    QMenu *editMenu = menuBar()->addMenu("&Edit");
    editMenu->addAction("&Undo", QKeySequence::Undo, &m_undoStack, &QUndoStack::undo);
    editMenu->addAction("&Redo", QKeySequence::Redo, &m_undoStack, &QUndoStack::redo);
    editMenu->addSeparator();
    editMenu->addAction("&Copy Clip", QKeySequence::Copy, this, &MainWindow::onCopyClipClicked);
    editMenu->addAction("&Paste Clip", QKeySequence::Paste, this, &MainWindow::onPasteClipClicked);
    editMenu->addAction("D&uplicate Clip", QKeySequence("Ctrl+D"), this, &MainWindow::onDuplicateClipClicked);
    editMenu->addSeparator();
    editMenu->addAction("&Link / Unlink Selected", QKeySequence(Qt::CTRL | Qt::Key_L), this, [this]() {
        m_timeline->toggleLinkSelectedClips();
    });
    editMenu->addAction("&Snap Selected to Previous Clip (Left)", QKeySequence("["), this, &MainWindow::onSnapSelectedToPreviousLeftClicked);
    editMenu->addSeparator();
    editMenu->addAction("Split at &Playhead", QKeySequence(Qt::CTRL | Qt::Key_B), this, &MainWindow::onSplitAtPlayheadClicked);
    editMenu->addAction("&Delete Selected", QKeySequence::Delete, this, &MainWindow::onDeleteSelectedClicked);
    editMenu->addAction("&Insert at Playhead", QKeySequence("W"), this, &MainWindow::onInsertMediaAtPlayhead);

    // Mark Menu (In/Out & Markers)
    QMenu *markMenu = menuBar()->addMenu("&Mark");
    markMenu->addAction("Mark &In", QKeySequence("I"), this, &MainWindow::onMarkInClicked);
    markMenu->addAction("Mark &Out", QKeySequence("O"), this, &MainWindow::onMarkOutClicked);
    markMenu->addAction("&Clear In and Out", QKeySequence("Alt+X"), this, &MainWindow::onClearInOutClicked);
    markMenu->addSeparator();
    markMenu->addAction("Add &Marker", QKeySequence("M"), this, &MainWindow::onAddMarkerClicked);

    // Tools Menu
    QMenu *toolsMenu = menuBar()->addMenu("&Tools");
    toolsMenu->addAction("&Selection Tool", QKeySequence("V"), this, &MainWindow::onSelectToolClicked);
    toolsMenu->addAction("&Razor Tool", QKeySequence("C"), this, &MainWindow::onRazorToolClicked);
    toolsMenu->addAction("Toggle &Linked Selection", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L), this, [this]() {
        if (m_linkBtn) {
            m_linkBtn->setChecked(!m_linkBtn->isChecked());
        } else {
            m_timeline->setLinkedSelectionEnabled(!m_timeline->isLinkedSelectionEnabled());
        }
    });
    toolsMenu->addAction("Toggle &Snapping", QKeySequence("N"), this, [this]() {
        m_snapBtn->setChecked(!m_snapBtn->isChecked());
    });

    // Playback Menu
    QMenu *playbackMenu = menuBar()->addMenu("&Playback");
    playbackMenu->addAction("Play / &Pause", QKeySequence(Qt::Key_Space), this, &MainWindow::onPlayPauseClicked);
    playbackMenu->addAction("Step &Forward", QKeySequence(Qt::Key_Right), this, &MainWindow::onStepForwardClicked);
    playbackMenu->addAction("Step &Backward", QKeySequence(Qt::Key_Left), this, &MainWindow::onStepBackwardClicked);
    playbackMenu->addSeparator();
    playbackMenu->addAction("Jump to &Start", QKeySequence(Qt::Key_Home), this, &MainWindow::onJumpStartClicked);
    playbackMenu->addAction("Jump to &End", QKeySequence(Qt::Key_End), this, &MainWindow::onJumpEndClicked);

    // View Menu
    QMenu *viewMenu = menuBar()->addMenu("&View");
    viewMenu->addAction(m_mediaPoolDock->toggleViewAction());
    viewMenu->addAction(m_inspectorDock->toggleViewAction());
    viewMenu->addAction(m_timelineDock->toggleViewAction());
}

void MainWindow::setupStyles() {
    setStyleSheet(R"(
        QMainWindow, QWidget {
            background-color: #16171b;
            color: #e5e7eb;
            font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
            font-size: 12px;
        }
        QMenuBar {
            background-color: #121316;
            border-bottom: 1px solid #22242c;
            padding: 3px 6px;
        }
        QMenuBar::item {
            padding: 4px 8px;
            border-radius: 4px;
        }
        QMenuBar::item:selected {
            background-color: #262832;
        }
        QMenu {
            background-color: #1a1b20;
            border: 1px solid #2e303c;
            padding: 4px;
            border-radius: 6px;
        }
        QMenu::item {
            padding: 6px 20px 6px 12px;
            border-radius: 4px;
        }
        QMenu::item:selected {
            background-color: #2563eb;
            color: #ffffff;
        }
        QDockWidget {
            font-weight: 600;
        }
        QDockWidget::title {
            background-color: #1c1d23;
            padding: 7px 10px;
            border-bottom: 1px solid #262832;
            border-top: 1px solid #262832;
        }
        QPushButton {
            background-color: #23252d;
            border: 1px solid #333644;
            border-radius: 5px;
            padding: 4px 10px;
            font-weight: 600;
            color: #f3f4f6;
        }
        QPushButton:hover {
            background-color: #2c2f3a;
            border-color: #4b5062;
        }
        QPushButton:checked {
            background-color: #2563eb;
            border-color: #3b82f6;
            color: #ffffff;
        }
        QPushButton:pressed {
            background-color: #1d4ed8;
            color: #ffffff;
        }
        QListWidget {
            background-color: #141518;
            border: 1px solid #262832;
            border-radius: 5px;
            padding: 4px;
        }
        QListWidget::item {
            padding: 8px 10px;
            border-radius: 4px;
            margin-bottom: 3px;
            border-bottom: 1px solid #1c1d22;
        }
        QListWidget::item:selected {
            background-color: #1e3a8a;
            border: 1px solid #3b82f6;
            color: #ffffff;
        }
        QSlider::groove:horizontal {
            height: 5px;
            background: #23252d;
            border-radius: 2.5px;
        }
        QSlider::sub-page:horizontal {
            background: #ef4444;
            border-radius: 2.5px;
        }
        QSlider::handle:horizontal {
            background: #ffffff;
            width: 14px;
            height: 14px;
            margin-top: -4.5px;
            margin-bottom: -4.5px;
            border-radius: 7px;
            border: 1px solid #d1d5db;
        }
        QSlider::handle:horizontal:hover {
            background: #38bdf8;
        }
        QComboBox {
            background-color: #23252d;
            border: 1px solid #333644;
            border-radius: 5px;
            padding: 4px 8px;
            color: #e5e7eb;
            font-weight: 500;
        }
        QComboBox::drop-down {
            border: none;
            width: 18px;
        }
        QStatusBar {
            background-color: #121316;
            border-top: 1px solid #22242c;
            color: #9ca3af;
        }
    )");
}

void MainWindow::onNewProjectClicked() {
    pausePlayback();
    m_timeline->clearTimeline();
    m_inspector->setClip(std::nullopt);
    m_viewport->clearViewport();
    m_currentProjectPath.clear();
    setWindowTitle("Wildfire Video Editor — Untitled Project");
}

void MainWindow::onOpenProjectClicked() {
    QString path = QFileDialog::getOpenFileName(this, "Open Project", QString(), "Wildfire Project (*.wildfire)");
    if (path.isEmpty()) return;

    pausePlayback();
    QVector<TimelineTrack> tracks;
    QVector<TimelineClip> clips;
    QVector<TimelineMarker> markers;
    double duration = 60.0;
    double inPoint = -1.0;
    double outPoint = -1.0;

    if (ProjectManager::loadProject(path, tracks, clips, markers, duration, inPoint, outPoint)) {
        m_timeline->clearTimeline();
        for (const auto &clip : clips) {
            m_timeline->addClip(clip);
        }
        m_timeline->setDuration(duration);
        if (inPoint >= 0) m_timeline->setInPoint(inPoint);
        if (outPoint >= 0) m_timeline->setOutPoint(outPoint);

        m_currentProjectPath = path;
        QFileInfo info(path);
        setWindowTitle(QString("Wildfire Video Editor — %1").arg(info.fileName()));
        syncTimelinePlayback(0.0);
    } else {
        QMessageBox::warning(this, "Open Project", "Failed to load project file.");
    }
}

void MainWindow::onSaveProjectClicked() {
    if (m_currentProjectPath.isEmpty()) {
        onSaveProjectAsClicked();
        return;
    }

    if (ProjectManager::saveProject(m_currentProjectPath, m_timeline->tracks(), m_timeline->clips(),
                                   m_timeline->markers(), m_timeline->duration(), m_timeline->inPoint(), m_timeline->outPoint())) {
        statusBar()->showMessage("Project saved successfully.", 3000);
    }
}

void MainWindow::onSaveProjectAsClicked() {
    QString path = QFileDialog::getSaveFileName(this, "Save Project As", "Untitled_Project.wildfire", "Wildfire Project (*.wildfire)");
    if (path.isEmpty()) return;

    if (ProjectManager::saveProject(path, m_timeline->tracks(), m_timeline->clips(),
                                   m_timeline->markers(), m_timeline->duration(), m_timeline->inPoint(), m_timeline->outPoint())) {
        m_currentProjectPath = path;
        QFileInfo info(path);
        setWindowTitle(QString("Wildfire Video Editor — %1").arg(info.fileName()));
        statusBar()->showMessage("Project saved successfully.", 3000);
    }
}

void MainWindow::onMarkInClicked() {
    m_timeline->setInPoint(m_timeline->playheadPosition());
}

void MainWindow::onMarkOutClicked() {
    m_timeline->setOutPoint(m_timeline->playheadPosition());
}

void MainWindow::onClearInOutClicked() {
    m_timeline->clearInOut();
}

void MainWindow::onAddMarkerClicked() {
    m_timeline->addMarkerAtPlayhead();
}

void MainWindow::onTimelineClipSelected(int clipId) {
    Q_UNUSED(clipId);
    auto clip = m_timeline->getSelectedClip();
    m_inspector->setClip(clip);
    // Viewport layers are always rebuilt from clip data in syncTimelinePlayback —
    // no need to patch a single layer here.
    syncTimelinePlayback(m_timeline->playheadPosition());
}

void MainWindow::pushUndoSnapshot(const QString &actionName) {
    auto currentClips = m_timeline->clips();
    auto currentTracks = m_timeline->tracks();

    if (currentClips != m_lastSavedClips || currentTracks != m_lastSavedTracks) {
        m_undoStack.push(new TimelineSnapshotCommand(
            m_timeline,
            m_lastSavedClips,
            currentClips,
            m_lastSavedTracks,
            currentTracks,
            actionName
        ));
        m_lastSavedClips = currentClips;
        m_lastSavedTracks = currentTracks;
    }
}

void MainWindow::onInspectorClipModified(const TimelineClip &clip) {
    m_timeline->updateClipProperties(clip);
    pushUndoSnapshot("Modify Clip");
    syncTimelinePlayback(m_timeline->playheadPosition());
}

void MainWindow::onPlayPauseClicked() {
    if (m_isPlaying) {
        pausePlayback();
    } else {
        startPlayback();
    }
}

void MainWindow::startPlayback() {
    if (m_timeline->playheadPosition() >= m_timeline->duration() - 0.05) {
        syncTimelinePlayback(0.0);
    }

    m_isPlaying = true;
    m_playPauseBtn->setText("Pause");
    m_elapsedTimer.start();
    m_playbackTimer.start(16); // 60 FPS composition tick

    if (m_audioEngine) {
        m_audioEngine->setTimelineComposition(m_timeline->clips(), m_timeline->tracks());
        m_audioEngine->startPlayback(m_timeline->playheadPosition(), m_playbackSpeed);
    }
}

void MainWindow::pausePlayback() {
    m_isPlaying = false;
    m_playPauseBtn->setText("Play");
    m_playbackTimer.stop();

    if (m_audioEngine) {
        m_audioEngine->pausePlayback();
    }
}

void MainWindow::onPlaybackTimerTick() {
    double nextPos = 0.0;
    if (m_audioEngine && m_audioEngine->isPlaying()) {
        nextPos = m_audioEngine->currentPlaybackTime();
    } else {
        qint64 elapsedMs = m_elapsedTimer.restart();
        double deltaSec = (elapsedMs / 1000.0) * m_playbackSpeed;
        nextPos = m_timeline->playheadPosition() + deltaSec;
    }

    if (nextPos >= m_timeline->duration()) {
        nextPos = m_timeline->duration();
        pausePlayback();
    }

    syncTimelinePlayback(nextPos);
}

void MainWindow::onSelectToolClicked() {
    m_toolSelectBtn->setChecked(true);
    m_toolRazorBtn->setChecked(false);
    m_timeline->setActiveTool(EditTool::Select);
    m_statusToolInfo->setText("Tool: Selection");
}

void MainWindow::onRazorToolClicked() {
    m_toolSelectBtn->setChecked(false);
    m_toolRazorBtn->setChecked(true);
    m_timeline->setActiveTool(EditTool::Razor);
    m_statusToolInfo->setText("Tool: Razor");
}

void MainWindow::onSplitAtPlayheadClicked() {
    if (m_timeline->splitAtPlayhead()) {
        pushUndoSnapshot("Split Clip");
    }
}

void MainWindow::onDeleteSelectedClicked() {
    if (m_timeline->deleteSelectedClip()) {
        m_inspector->setClip(std::nullopt);
        pushUndoSnapshot("Delete Clip");
    }
}

void MainWindow::onCopyClipClicked() {
    m_timeline->copySelectedClip();
    statusBar()->showMessage("Clip copied to clipboard.", 2000);
}

void MainWindow::onPasteClipClicked() {
    if (m_timeline->pasteClipAtPlayhead()) {
        pushUndoSnapshot("Paste Clip");
        statusBar()->showMessage("Clip pasted at playhead.", 2000);
    }
}

void MainWindow::onDuplicateClipClicked() {
    if (m_timeline->duplicateSelectedClip()) {
        pushUndoSnapshot("Duplicate Clip");
        statusBar()->showMessage("Clip duplicated.", 2000);
    }
}

void MainWindow::onSnapSelectedToPreviousLeftClicked() {
    if (m_timeline->snapSelectedClipsToPreviousLeft()) {
        pushUndoSnapshot("Snap to Previous Clip");
        statusBar()->showMessage("Snapped selected clip(s) flush to preceding clip/track on the left.", 2000);
    }
}

void MainWindow::onSnappingToggled(bool checked) {
    m_timeline->setSnappingEnabled(checked);
}

void MainWindow::onAddVideoTrackClicked() {
    int vCount = 1;
    for (const auto &t : m_timeline->tracks()) {
        if (!t.isAudio) vCount++;
    }
    m_timeline->addTrack(QString("Video %1").arg(vCount), QString("V%1").arg(vCount), false);
    pushUndoSnapshot("Add Video Track");
}

void MainWindow::onAddAudioTrackClicked() {
    int aCount = 1;
    for (const auto &t : m_timeline->tracks()) {
        if (t.isAudio) aCount++;
    }
    m_timeline->addTrack(QString("Audio %1").arg(aCount), QString("A%1").arg(aCount), true);
    pushUndoSnapshot("Add Audio Track");
}

void MainWindow::onInsertMediaAtPlayhead() {
    QListWidgetItem *curItem = m_mediaList->currentItem();
    if (!curItem) return;

    QString filePath = curItem->data(Qt::UserRole).toString();
    if (filePath.isEmpty()) return;

    QFileInfo info(filePath);
    int groupId = m_timeline->generateNextGroupId();

    TimelineClip clip;
    clip.id = 0;
    clip.name = info.fileName();
    clip.filePath = filePath;
    clip.trackIndex = 0; // Track V1
    clip.startTimeSec = m_timeline->playheadPosition();
    clip.durationSec = 5.0;
    clip.mediaStartOffsetSec = 0.0;
    clip.sourceMediaDurationSec = 5.0;
    clip.isAudio = false;
    clip.color = QColor(59, 130, 246);
    clip.linkedGroupId = groupId;

    m_timeline->addClip(clip);

    if (m_audioEngine && m_audioEngine->hasAudioStream(filePath)) {
        int firstAudioTrack = -1;
        const auto &tracks = m_timeline->tracks();
        for (int ti = 0; ti < tracks.size(); ++ti) {
            if (tracks[ti].isAudio) { firstAudioTrack = ti; break; }
        }
        if (firstAudioTrack >= 0) {
            TimelineClip audioClip = clip;
            audioClip.name = info.fileName() + " [Audio]";
            audioClip.trackIndex = firstAudioTrack;
            audioClip.isAudio = true;
            audioClip.color = QColor(16, 185, 129);
            audioClip.linkedGroupId = groupId;
            m_timeline->addClip(audioClip);
        }
    }

    pushUndoSnapshot("Insert Clip");
    syncTimelinePlayback(m_timeline->playheadPosition());
}

void MainWindow::onImportMediaClicked() {
    QStringList files = QFileDialog::getOpenFileNames(
        this,
        "Import Media Files",
        QString(),
        "All Supported Media (*.mp4 *.mov *.mkv *.avi *.webm *.png *.jpg *.jpeg *.webp *.bmp *.tiff *.gif *.wav *.mp3 *.aac);;"
        "Video Files (*.mp4 *.mov *.mkv *.avi *.webm);;"
        "Image & Photo Files (*.png *.jpg *.jpeg *.webp *.bmp *.tiff *.gif);;"
        "Audio Files (*.wav *.mp3 *.aac);;"
        "All Files (*)"
    );

    for (const QString &f : files) {
        loadMediaFile(f, true);
    }
    pushUndoSnapshot("Import Media");
}

void MainWindow::onMediaItemDoubleClicked(QListWidgetItem *item) {
    if (!item) return;
    QString filePath = item->data(Qt::UserRole).toString();
    if (!filePath.isEmpty()) {
        loadMediaFile(filePath, false);
    }
}

void MainWindow::loadMediaFile(const QString &filePath, bool insertToTimeline) {
    if (filePath.isEmpty()) return;

    QFileInfo info(filePath);
    m_mediaList->addItem(info.fileName());
    m_mediaList->item(m_mediaList->count() - 1)->setData(Qt::UserRole, filePath);

    if (m_decoder->openMedia(filePath)) {
        if (insertToTimeline) {
            int groupId = m_timeline->generateNextGroupId();

            QString ext = info.suffix().toLower();
            static const QStringList imageExts = {"png", "jpg", "jpeg", "webp", "bmp", "tiff", "tif", "gif", "ico", "svg"};
            bool isPhoto = imageExts.contains(ext);
            double clipDuration = m_decoder->duration();
            if (isPhoto || clipDuration <= 0.1 || clipDuration >= 30000.0) {
                clipDuration = 5.0; // Default 5.0 seconds for still photos
            }

            // 1. Create Video / Photo Clip on Track V1
            TimelineClip clip;
            clip.id = 0;
            clip.name = info.fileName();
            clip.filePath = filePath;
            clip.trackIndex = 0; // Track V1
            clip.startTimeSec = m_timeline->playheadPosition();
            clip.durationSec = clipDuration;
            clip.mediaStartOffsetSec = 0.0;
            clip.sourceMediaDurationSec = isPhoto ? 36000.0 : m_decoder->duration();
            clip.isAudio = false;
            clip.color = isPhoto ? QColor(245, 158, 11) : QColor(59, 130, 246); // Amber for photos, Sapphire for video
            clip.linkedGroupId = groupId;
            m_timeline->addClip(clip);

            // 2. Auto-create Paired Audio Clip on first audio track (for video files with audio)
            if (!isPhoto && m_audioEngine && m_audioEngine->hasAudioStream(filePath)) {
                int firstAudioTrack = -1;
                const auto &tracks = m_timeline->tracks();
                for (int ti = 0; ti < tracks.size(); ++ti) {
                    if (tracks[ti].isAudio) { firstAudioTrack = ti; break; }
                }
                if (firstAudioTrack >= 0) {
                    TimelineClip audioClip = clip;
                    audioClip.name = info.fileName() + " [Audio]";
                    audioClip.trackIndex = firstAudioTrack;
                    audioClip.isAudio = true;
                    audioClip.color = QColor(16, 185, 129);
                    audioClip.linkedGroupId = groupId;
                    m_timeline->addClip(audioClip);
                }
            }
        }
    }
}

void MainWindow::onStepForwardClicked() {
    pausePlayback();
    double frameStep = 1.0 / 30.0;
    syncTimelinePlayback(m_timeline->playheadPosition() + frameStep);
}

void MainWindow::onStepBackwardClicked() {
    pausePlayback();
    double frameStep = 1.0 / 30.0;
    syncTimelinePlayback(std::max(0.0, m_timeline->playheadPosition() - frameStep));
}

void MainWindow::onJumpStartClicked() {
    pausePlayback();
    syncTimelinePlayback(0.0);
}

void MainWindow::onJumpEndClicked() {
    pausePlayback();
    syncTimelinePlayback(m_timeline->duration());
}

void MainWindow::onTimelineSeekRequested(double seconds) {
    syncTimelinePlayback(seconds);
}

void MainWindow::syncTimelinePlayback(double timelineSec) {
    m_timeline->setPlayheadPosition(timelineSec);

    if (!m_isPlaying && m_audioEngine) {
        m_audioEngine->seekPlayback(timelineSec);
    }

    // Update timecode readout and scrub slider
    if (!m_isUserScrubbing) {
        double duration = m_timeline->duration();
        if (duration > 0.0) {
            int sliderVal = static_cast<int>((timelineSec / duration) * m_scrubSlider->maximum());
            m_scrubSlider->setValue(sliderVal);
        }
        m_timecodeLabel->setText(QString("%1 / %2")
            .arg(formatTimecode(timelineSec))
            .arg(formatTimecode(duration)));
    }

    // Active multi-track composition query across all video tracks
    auto activeClips = m_timeline->getAllActiveClipsAt(timelineSec);
    QVector<TimelineClip> videoClips;
    for (const auto &c : activeClips) {
        if (!c.isAudio) {
            videoClips.push_back(c);
        }
    }

    if (!videoClips.isEmpty()) {
        // Sort tracks so bottom track (e.g. Track V1, index 1) is rendered first, and top track (Track V2, index 0) on top
        std::sort(videoClips.begin(), videoClips.end(), [](const TimelineClip &a, const TimelineClip &b) {
            return a.trackIndex > b.trackIndex;
        });

        QVector<ViewportLayer> layers;
        for (const auto &c : videoClips) {
            double clipProgress = (timelineSec - c.startTimeSec) / std::max(0.001, c.durationSec);
            if (c.isReversed) {
                clipProgress = 1.0 - clipProgress;
            }
            double sourceTime = c.mediaStartOffsetSec + clipProgress * (c.durationSec * c.speedMultiplier);

            QImage frame = m_decoder->getFrame(c.filePath, sourceTime);
            if (!frame.isNull()) {
                ViewportLayer layer;
                layer.frame = frame;
                layer.posX = static_cast<float>(c.posX);
                layer.posY = static_cast<float>(c.posY);
                layer.scale = static_cast<float>(c.scale);
                layer.rotation = static_cast<float>(c.rotation);
                layer.opacity = static_cast<float>(c.opacity);
                layer.exposure = static_cast<float>(c.exposure);
                layer.contrast = static_cast<float>(c.contrast);
                layer.saturation = static_cast<float>(c.saturation);
                layer.temperature = static_cast<float>(c.temperature);
                layer.tint = static_cast<float>(c.tint);
                layers.push_back(layer);
            }
        }

        if (!layers.isEmpty()) {
            m_viewport->setLayers(layers);
        } else {
            m_viewport->clearViewport();
        }
    } else {
        m_viewport->resetRenderParams();
        m_viewport->clearViewport();
        if (!m_isPlaying) {
            m_audioMeter->resetLevels();
        }
    }

    // Lookahead cut-point prefetching (pre-decodes adjacent upcoming clips)
    if (m_isPlaying) {
        double lookaheadSec = timelineSec + 0.6;
        auto nextClips = m_timeline->getAllActiveClipsAt(lookaheadSec);
        for (const auto &nc : nextClips) {
            if (!nc.isAudio) {
                double nextSourceTime = nc.mediaStartOffsetSec + (lookaheadSec - nc.startTimeSec);
                m_decoder->prefetch(nc.filePath, nextSourceTime);
            }
        }
    }
}

void MainWindow::onSliderMoved(int value) {
    double ratio = static_cast<double>(value) / m_scrubSlider->maximum();
    double targetSec = ratio * m_timeline->duration();
    m_timecodeLabel->setText(QString("%1 / %2")
        .arg(formatTimecode(targetSec))
        .arg(formatTimecode(m_timeline->duration())));
}

void MainWindow::onSpeedIndexChanged(int index) {
    double speeds[] = {0.5, 1.0, 1.5, 2.0, 4.0};
    if (index >= 0 && index < 5) {
        m_playbackSpeed = speeds[index];
    }
}

void MainWindow::onExportClicked() {
    pausePlayback();
    ExportDialog dialog(m_timeline->clips(), m_timeline->tracks(), m_timeline->duration(), m_timeline->inPoint(), m_timeline->outPoint(), this);
    dialog.exec();
}

void MainWindow::onMediaLoaded(double durationSeconds, int width, int height, double fps, const QString &codecName) {
    m_timeline->setDuration(std::max(m_timeline->duration(), durationSeconds));
    m_statusMediaInfo->setText(QString("%1  •  %2×%3 @ %4 fps  •  %5")
        .arg(codecName.toUpper())
        .arg(width)
        .arg(height)
        .arg(fps, 0, 'f', 2)
        .arg(formatTimecode(durationSeconds)));
}

void MainWindow::onTimelineModified() {
    double maxEnd = 30.0;
    for (const auto &clip : m_timeline->clips()) {
        maxEnd = std::max(maxEnd, clip.startTimeSec + clip.durationSec + 2.0);
    }
    m_timeline->setDuration(maxEnd);
    pushUndoSnapshot("Edit Timeline");
    syncTimelinePlayback(m_timeline->playheadPosition());
}

void MainWindow::onErrorOccurred(const QString &errorMessage) {
    QMessageBox::warning(this, "Import Error", errorMessage);
}

QString MainWindow::formatTimecode(double seconds) const {
    int totalSec = static_cast<int>(seconds);
    int hours = totalSec / 3600;
    int minutes = (totalSec % 3600) / 60;
    int secs = totalSec % 60;
    int frames = static_cast<int>((seconds - totalSec) * 30.0);

    return QString("%1:%2:%3:%4")
        .arg(hours, 2, 10, QChar('0'))
        .arg(minutes, 2, 10, QChar('0'))
        .arg(secs, 2, 10, QChar('0'))
        .arg(frames, 2, 10, QChar('0'));
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent *event) {
    const QList<QUrl> urls = event->mimeData()->urls();
    for (const QUrl &url : urls) {
        if (url.isLocalFile()) {
            loadMediaFile(url.toLocalFile(), true);
            break;
        }
    }
}

void MainWindow::keyPressEvent(QKeyEvent *event) {
    bool hasCtrlOrMeta = (event->modifiers() & Qt::ControlModifier || event->modifiers() & Qt::MetaModifier);

    if (event->key() == Qt::Key_Space) {
        onPlayPauseClicked();
        event->accept();
    } else if (event->key() == Qt::Key_Z && hasCtrlOrMeta) {
        if (event->modifiers() & Qt::ShiftModifier) {
            m_undoStack.redo();
        } else {
            m_undoStack.undo();
        }
        event->accept();
    } else if (event->key() == Qt::Key_Y && hasCtrlOrMeta) {
        m_undoStack.redo();
        event->accept();
    } else if (event->key() == Qt::Key_C && hasCtrlOrMeta) {
        onCopyClipClicked();
        event->accept();
    } else if (event->key() == Qt::Key_V && hasCtrlOrMeta) {
        onPasteClipClicked();
        event->accept();
    } else if (event->key() == Qt::Key_D && hasCtrlOrMeta) {
        onDuplicateClipClicked();
        event->accept();
    } else if (event->key() == Qt::Key_L && hasCtrlOrMeta) {
        if (event->modifiers() & Qt::ShiftModifier) {
            if (m_linkBtn) {
                m_linkBtn->setChecked(!m_linkBtn->isChecked());
            } else {
                m_timeline->setLinkedSelectionEnabled(!m_timeline->isLinkedSelectionEnabled());
            }
        } else {
            m_timeline->toggleLinkSelectedClips();
        }
        event->accept();
    } else if (event->key() == Qt::Key_BracketLeft) {
        onSnapSelectedToPreviousLeftClicked();
        event->accept();
    } else if (event->key() == Qt::Key_V && !hasCtrlOrMeta) {
        onSelectToolClicked();
        event->accept();
    } else if (event->key() == Qt::Key_C && !hasCtrlOrMeta) {
        onRazorToolClicked();
        event->accept();
    } else if (event->key() == Qt::Key_B && hasCtrlOrMeta) {
        onSplitAtPlayheadClicked();
        event->accept();
    } else if (event->key() == Qt::Key_E && hasCtrlOrMeta) {
        onExportClicked();
        event->accept();
    } else if (event->key() == Qt::Key_S && hasCtrlOrMeta) {
        if (event->modifiers() & Qt::ShiftModifier) {
            onSaveProjectAsClicked();
        } else {
            onSaveProjectClicked();
        }
        event->accept();
    } else if (event->key() == Qt::Key_O && hasCtrlOrMeta) {
        onOpenProjectClicked();
        event->accept();
    } else if (event->key() == Qt::Key_N && hasCtrlOrMeta) {
        onNewProjectClicked();
        event->accept();
    } else if (event->key() == Qt::Key_I) {
        onMarkInClicked();
        event->accept();
    } else if (event->key() == Qt::Key_O) {
        onMarkOutClicked();
        event->accept();
    } else if (event->key() == Qt::Key_X && event->modifiers() & Qt::AltModifier) {
        onClearInOutClicked();
        event->accept();
    } else if (event->key() == Qt::Key_M) {
        onAddMarkerClicked();
        event->accept();
    } else if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
        onDeleteSelectedClicked();
        event->accept();
    } else if (event->key() == Qt::Key_N) {
        m_snapBtn->setChecked(!m_snapBtn->isChecked());
        event->accept();
    } else if (event->key() == Qt::Key_W) {
        onInsertMediaAtPlayhead();
        event->accept();
    } else if (event->key() == Qt::Key_Left) {
        onStepBackwardClicked();
        event->accept();
    } else if (event->key() == Qt::Key_Right) {
        onStepForwardClicked();
        event->accept();
    } else if (event->key() == Qt::Key_Home) {
        onJumpStartClicked();
        event->accept();
    } else if (event->key() == Qt::Key_End) {
        onJumpEndClicked();
        event->accept();
    } else {
        QMainWindow::keyPressEvent(event);
    }
}
