#pragma once

#include <QDialog>
#include <QComboBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QPushButton>
#include <QProgressBar>
#include <QLabel>
#include <QSlider>
#include "VideoExporter.h"

class ExportDialog : public QDialog {
    Q_OBJECT

public:
    explicit ExportDialog(const QVector<TimelineClip> &clips, const QVector<TimelineTrack> &tracks, double totalDuration, double inPointSec = -1.0, double outPointSec = -1.0, QWidget *parent = nullptr);
    ~ExportDialog() override;

private slots:
    void onBrowseClicked();
    void onFormatChanged(int index);
    void onStartExportClicked();
    void onCancelExportClicked();
    void onProgressChanged(int percent, double currentSec, double totalSec);
    void onExportFinished(bool success, const QString &message);

private:
    void setupUi();
    void updateDefaultExtension();

    QVector<TimelineClip>  m_clips;
    QVector<TimelineTrack> m_tracks;
    double                 m_duration = 0.0;
    double                 m_inPointSec = -1.0;
    double                 m_outPointSec = -1.0;

    VideoExporter *m_exporter = nullptr;

    QComboBox    *m_formatCombo = nullptr;
    QComboBox    *m_rangeCombo = nullptr;
    QComboBox    *m_resolutionCombo = nullptr;
    QComboBox    *m_fpsCombo = nullptr;
    QComboBox    *m_qualityCombo = nullptr;
    QCheckBox    *m_exportAudioCheck = nullptr;
    QComboBox    *m_audioBitrateCombo = nullptr;
    QLineEdit    *m_pathEdit = nullptr;
    QPushButton  *m_browseBtn = nullptr;
    QProgressBar *m_progressBar = nullptr;
    QLabel       *m_statusLabel = nullptr;
    QPushButton  *m_exportBtn = nullptr;
    QPushButton  *m_cancelBtn = nullptr;
};
