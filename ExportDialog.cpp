#include "ExportDialog.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QFileDialog>
#include <QMessageBox>
#include <QStandardPaths>
#include <QDir>
#include <QFileInfo>

ExportDialog::ExportDialog(const QVector<TimelineClip> &clips, const QVector<TimelineTrack> &tracks, double totalDuration, double inPointSec, double outPointSec, QWidget *parent)
    : QDialog(parent)
    , m_clips(clips)
    , m_tracks(tracks)
    , m_duration(totalDuration)
    , m_inPointSec(inPointSec)
    , m_outPointSec(outPointSec)
    , m_exporter(new VideoExporter(this))
{
    setWindowTitle("Export Video");
    resize(600, 420);
    setModal(true);

    setupUi();

    connect(m_exporter, &VideoExporter::progressChanged, this, &ExportDialog::onProgressChanged);
    connect(m_exporter, &VideoExporter::exportFinished, this, &ExportDialog::onExportFinished);
}

ExportDialog::~ExportDialog() {
    if (m_exporter && m_exporter->isExporting()) {
        m_exporter->cancelExport();
    }
}

void ExportDialog::setupUi() {
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setSpacing(14);
    mainLayout->setContentsMargins(18, 18, 18, 18);

    QGridLayout *gridLayout = new QGridLayout();
    gridLayout->setSpacing(10);

    // 1. Output Format / Preset
    gridLayout->addWidget(new QLabel("Export Format:", this), 0, 0);
    m_formatCombo = new QComboBox(this);
    m_formatCombo->addItem("MP4 (H.264 / AAC) — Standard Web & Devices", "mp4");
    m_formatCombo->addItem("MOV (Apple ProRes) — High Quality Master", "mov");
    m_formatCombo->addItem("MKV (HEVC / H.265) — High Efficiency", "mkv");
    m_formatCombo->addItem("WebM (VP9 / Opus) — Open Web Media", "webm");
    connect(m_formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ExportDialog::onFormatChanged);
    gridLayout->addWidget(m_formatCombo, 0, 1);

    // 2. Export Range
    gridLayout->addWidget(new QLabel("Export Range:", this), 1, 0);
    m_rangeCombo = new QComboBox(this);

    double minClipStart = std::numeric_limits<double>::max();
    double maxClipEnd = 0.0;
    for (const auto &c : m_clips) {
        minClipStart = std::min(minClipStart, c.startTimeSec);
        maxClipEnd = std::max(maxClipEnd, c.startTimeSec + c.durationSec);
    }
    if (minClipStart > maxClipEnd) { minClipStart = 0.0; maxClipEnd = 10.0; }

    bool hasInOut = (m_inPointSec >= 0.0 && m_outPointSec > m_inPointSec);
    if (hasInOut) {
        m_rangeCombo->addItem(QString("Marked In/Out Range (%1s to %2s — %3s)")
            .arg(m_inPointSec, 0, 'f', 2)
            .arg(m_outPointSec, 0, 'f', 2)
            .arg(m_outPointSec - m_inPointSec, 0, 'f', 2), "inout");
    }

    m_rangeCombo->addItem(QString("Active Clips Span (%1s to %2s — %3s)")
        .arg(minClipStart, 0, 'f', 2)
        .arg(maxClipEnd, 0, 'f', 2)
        .arg(maxClipEnd - minClipStart, 0, 'f', 2), "span");

    m_rangeCombo->addItem(QString("Entire Timeline (00:00:00:00 to %1s)")
        .arg(maxClipEnd, 0, 'f', 2), "timeline");

    gridLayout->addWidget(m_rangeCombo, 1, 1);

    // 3. Resolution & Form Factor
    gridLayout->addWidget(new QLabel("Resolution / Preset:", this), 2, 0);
    m_resolutionCombo = new QComboBox(this);
    m_resolutionCombo->addItem("1920 × 1080 (16:9 1080p Full HD — YouTube, Desktop)", QSize(1920, 1080));
    m_resolutionCombo->addItem("1080 × 1920 (9:16 Vertical HD — TikTok, Reels, Shorts)", QSize(1080, 1920));
    m_resolutionCombo->addItem("720 × 1280 (9:16 Mobile Vertical Lite)", QSize(720, 1280));
    m_resolutionCombo->addItem("2160 × 3840 (9:16 4K Vertical UHD)", QSize(2160, 3840));
    m_resolutionCombo->addItem("1080 × 1080 (1:1 Square — Instagram / Social Post)", QSize(1080, 1080));
    m_resolutionCombo->addItem("1080 × 1350 (4:5 Portrait — Instagram Feed)", QSize(1080, 1350));
    m_resolutionCombo->addItem("3840 × 2160 (16:9 4K UHD Master)", QSize(3840, 2160));
    m_resolutionCombo->addItem("1280 × 720 (16:9 720p HD)", QSize(1280, 720));
    m_resolutionCombo->addItem("2560 × 1080 (21:9 UltraWide Cinema)", QSize(2560, 1080));
    m_resolutionCombo->addItem("1440 × 1080 (4:3 Classic Format)", QSize(1440, 1080));
    gridLayout->addWidget(m_resolutionCombo, 2, 1);

    // 4. Frame Rate
    gridLayout->addWidget(new QLabel("Frame Rate:", this), 3, 0);
    m_fpsCombo = new QComboBox(this);
    m_fpsCombo->addItem("30 fps", 30.0);
    m_fpsCombo->addItem("60 fps (Smooth)", 60.0);
    m_fpsCombo->addItem("24 fps (Cinematic)", 24.0);
    gridLayout->addWidget(m_fpsCombo, 3, 1);

    // 5. Quality / Bitrate
    gridLayout->addWidget(new QLabel("Quality Preset:", this), 4, 0);
    m_qualityCombo = new QComboBox(this);
    m_qualityCombo->addItem("High (16 Mbps)", static_cast<qint64>(16000000));
    m_qualityCombo->addItem("Medium (10 Mbps)", static_cast<qint64>(10000000));
    m_qualityCombo->addItem("Ultra / Master (32 Mbps)", static_cast<qint64>(32000000));
    gridLayout->addWidget(m_qualityCombo, 4, 1);

    // 6. Audio Export Toggle & Bitrate
    gridLayout->addWidget(new QLabel("Export Audio:", this), 5, 0);
    QHBoxLayout *audioLayout = new QHBoxLayout();
    m_exportAudioCheck = new QCheckBox("Include audio track", this);
    m_exportAudioCheck->setChecked(true);
    audioLayout->addWidget(m_exportAudioCheck);
    audioLayout->addSpacing(12);
    m_audioBitrateCombo = new QComboBox(this);
    m_audioBitrateCombo->addItem("96 kbps",  96000);
    m_audioBitrateCombo->addItem("128 kbps", 128000);
    m_audioBitrateCombo->addItem("192 kbps (Default)", 192000);
    m_audioBitrateCombo->addItem("320 kbps", 320000);
    m_audioBitrateCombo->setCurrentIndex(2); // Default: 192 kbps
    audioLayout->addWidget(m_audioBitrateCombo);
    audioLayout->addStretch(1);
    connect(m_exportAudioCheck, &QCheckBox::toggled, m_audioBitrateCombo, &QComboBox::setEnabled);
    gridLayout->addLayout(audioLayout, 5, 1);

    // 7. Output Path
    gridLayout->addWidget(new QLabel("Destination File:", this), 6, 0);
    QHBoxLayout *pathLayout = new QHBoxLayout();
    m_pathEdit = new QLineEdit(this);
    QString defaultMovies = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (defaultMovies.isEmpty()) defaultMovies = QDir::homePath();
    m_pathEdit->setText(QDir(defaultMovies).filePath("Exported_Project.mp4"));

    m_browseBtn = new QPushButton("Browse...", this);
    m_browseBtn->setFixedWidth(80);
    connect(m_browseBtn, &QPushButton::clicked, this, &ExportDialog::onBrowseClicked);

    pathLayout->addWidget(m_pathEdit);
    pathLayout->addWidget(m_browseBtn);
    gridLayout->addLayout(pathLayout, 6, 1);

    mainLayout->addLayout(gridLayout);

    // Progress Section
    m_statusLabel = new QLabel("Ready to export", this);
    m_statusLabel->setStyleSheet("color: #9ca3af; font-size: 11px;");
    mainLayout->addWidget(m_statusLabel);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setFixedHeight(16);
    m_progressBar->setTextVisible(true);
    mainLayout->addWidget(m_progressBar);

    // Action Buttons
    QHBoxLayout *btnLayout = new QHBoxLayout();
    btnLayout->addStretch(1);

    m_cancelBtn = new QPushButton("Cancel", this);
    connect(m_cancelBtn, &QPushButton::clicked, this, &ExportDialog::onCancelExportClicked);
    btnLayout->addWidget(m_cancelBtn);

    m_exportBtn = new QPushButton("Export Video", this);
    m_exportBtn->setDefault(true);
    m_exportBtn->setStyleSheet("background-color: #2563eb; color: #ffffff; font-weight: bold; padding: 6px 16px;");
    connect(m_exportBtn, &QPushButton::clicked, this, &ExportDialog::onStartExportClicked);
    btnLayout->addWidget(m_exportBtn);

    mainLayout->addLayout(btnLayout);

    // Modern Dialog Stylesheet
    setStyleSheet(R"(
        QDialog {
            background-color: #1a1b20;
            color: #e5e7eb;
        }
        QLabel {
            color: #d1d5db;
            font-size: 12px;
        }
        QComboBox, QLineEdit {
            background-color: #242630;
            border: 1px solid #363946;
            border-radius: 5px;
            padding: 5px 8px;
            color: #f3f4f6;
        }
        QPushButton {
            background-color: #282a36;
            border: 1px solid #3a3d4e;
            border-radius: 5px;
            padding: 5px 12px;
            color: #f3f4f6;
            font-weight: 500;
        }
        QPushButton:hover {
            background-color: #343746;
            border-color: #4b4f64;
        }
        QProgressBar {
            background-color: #141518;
            border: 1px solid #282a34;
            border-radius: 4px;
            text-align: center;
            color: #ffffff;
            font-size: 10px;
        }
        QProgressBar::chunk {
            background-color: #2563eb;
            border-radius: 3px;
        }
    )");
}

void ExportDialog::onFormatChanged(int index) {
    Q_UNUSED(index);
    updateDefaultExtension();
}

void ExportDialog::updateDefaultExtension() {
    QString ext = m_formatCombo->currentData().toString();
    QString current = m_pathEdit->text();
    QFileInfo info(current);
    if (!current.isEmpty()) {
        QString newPath = info.absolutePath() + "/" + info.completeBaseName() + "." + ext;
        m_pathEdit->setText(newPath);
    }
}

void ExportDialog::onBrowseClicked() {
    QString ext = m_formatCombo->currentData().toString();
    QString filter = QString("%1 Video (*.%2);;All Files (*.*)").arg(ext.toUpper()).arg(ext);
    QString path = QFileDialog::getSaveFileName(this, "Select Export Destination", m_pathEdit->text(), filter);
    if (!path.isEmpty()) {
        m_pathEdit->setText(path);
    }
}

void ExportDialog::onStartExportClicked() {
    QString outPath = m_pathEdit->text().trimmed();
    if (outPath.isEmpty()) {
        QMessageBox::warning(this, "Export", "Please specify a destination file path.");
        return;
    }

    if (m_clips.isEmpty()) {
        QMessageBox::warning(this, "Export", "The timeline is empty. Add media clips before exporting.");
        return;
    }

    ExportSettings settings;
    settings.outputPath = outPath;
    
    QSize res = m_resolutionCombo->currentData().toSize();
    settings.width = res.width();
    settings.height = res.height();

    settings.fps = m_fpsCombo->currentData().toDouble();
    settings.bitrate = m_qualityCombo->currentData().toLongLong();
    settings.formatName = m_formatCombo->currentData().toString();

    if (settings.formatName == "mp4") {
        settings.videoCodec = AV_CODEC_ID_H264;
    } else if (settings.formatName == "mov") {
        settings.videoCodec = AV_CODEC_ID_PRORES;
    } else if (settings.formatName == "mkv") {
        settings.videoCodec = AV_CODEC_ID_HEVC;
    } else if (settings.formatName == "webm") {
        settings.videoCodec = AV_CODEC_ID_VP9;
    }

    // Audio settings
    settings.exportAudio  = m_exportAudioCheck->isChecked();
    settings.audioBitrate = m_audioBitrateCombo->currentData().toInt();

    // Determine export start time and duration based on selected range mode
    QString rangeMode = m_rangeCombo->currentData().toString();
    double minClipStart = std::numeric_limits<double>::max();
    double maxClipEnd = 0.0;
    for (const auto &clip : m_clips) {
        minClipStart = std::min(minClipStart, clip.startTimeSec);
        maxClipEnd = std::max(maxClipEnd, clip.startTimeSec + clip.durationSec);
    }
    if (minClipStart > maxClipEnd) { minClipStart = 0.0; maxClipEnd = 10.0; }

    if (rangeMode == "inout" && m_inPointSec >= 0.0 && m_outPointSec > m_inPointSec) {
        settings.startTimelineSec = m_inPointSec;
        settings.durationSec = std::max(0.1, m_outPointSec - m_inPointSec);
    } else if (rangeMode == "span") {
        settings.startTimelineSec = minClipStart;
        settings.durationSec = std::max(0.1, maxClipEnd - minClipStart);
    } else {
        settings.startTimelineSec = 0.0;
        settings.durationSec = std::max(0.1, maxClipEnd);
    }

    // Lock UI during export
    m_formatCombo->setEnabled(false);
    m_rangeCombo->setEnabled(false);
    m_resolutionCombo->setEnabled(false);
    m_fpsCombo->setEnabled(false);
    m_qualityCombo->setEnabled(false);
    m_exportAudioCheck->setEnabled(false);
    m_audioBitrateCombo->setEnabled(false);
    m_pathEdit->setEnabled(false);
    m_browseBtn->setEnabled(false);
    m_exportBtn->setEnabled(false);

    m_statusLabel->setText("Encoding timeline composition...");
    m_progressBar->setValue(0);

    m_exporter->startExport(settings, m_clips, m_tracks);
}

void ExportDialog::onCancelExportClicked() {
    if (m_exporter->isExporting()) {
        m_statusLabel->setText("Cancelling export...");
        m_exporter->cancelExport();
    } else {
        reject();
    }
}

void ExportDialog::onProgressChanged(int percent, double currentSec, double totalSec) {
    m_progressBar->setValue(percent);
    m_statusLabel->setText(QString("Encoding: %1% (Time: %2s / %3s)")
        .arg(percent)
        .arg(currentSec, 0, 'f', 1)
        .arg(totalSec, 0, 'f', 1));
}

void ExportDialog::onExportFinished(bool success, const QString &message) {
    m_formatCombo->setEnabled(true);
    m_rangeCombo->setEnabled(true);
    m_resolutionCombo->setEnabled(true);
    m_fpsCombo->setEnabled(true);
    m_qualityCombo->setEnabled(true);
    m_exportAudioCheck->setEnabled(true);
    m_audioBitrateCombo->setEnabled(m_exportAudioCheck->isChecked());
    m_pathEdit->setEnabled(true);
    m_browseBtn->setEnabled(true);
    m_exportBtn->setEnabled(true);
    m_cancelBtn->setText("Close");

    if (success) {
        m_progressBar->setValue(100);
        m_statusLabel->setStyleSheet("color: #10b981; font-size: 11px; font-weight: bold;");
        m_statusLabel->setText("Export finished successfully!");
        QMessageBox::information(this, "Export Complete", QString("Video was successfully exported to:\n\n%1").arg(m_pathEdit->text()));
    } else {
        m_statusLabel->setStyleSheet("color: #ef4444; font-size: 11px; font-weight: bold;");
        m_statusLabel->setText(QString("Export failed: %1").arg(message));
        QMessageBox::warning(this, "Export Failed", message);
    }
}
