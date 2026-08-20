#pragma once

#include <QWidget>
#include <QDoubleSpinBox>
#include <QSlider>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QComboBox>
#include <QCheckBox>
#include <optional>
#include "TimelineWidget.h"

/**
 * @brief Beginner-friendly NLE Clip Inspector panel for real-time video transforms,
 * motion keyframing presets, transitions, clip speed retiming, primary color grading, and audio.
 */
class InspectorWidget : public QWidget {
    Q_OBJECT

public:
    explicit InspectorWidget(QWidget *parent = nullptr);
    ~InspectorWidget() override = default;

    void setClip(const std::optional<TimelineClip> &clip);

signals:
    void clipModified(const TimelineClip &clip);

private slots:
    void onTransformChanged();
    void onColorChanged();
    void onAudioChanged();
    void onTransitionChanged();
    void onSpeedChanged();
    void onResetTransformClicked();
    void onResetColorClicked();

    // Motion Presets
    void onPresetZoomIn();
    void onPresetZoomOut();
    void onPresetPan();
    void onPresetKenBurns();
    void onClearMotion();

private:
    void setupUi();
    void setupTransformTab(QWidget *container);
    void setupTransitionsTab(QWidget *container);
    void setupSpeedTab(QWidget *container);
    void setupColorTab(QWidget *container);
    void setupAudioTab(QWidget *container);
    void updateUiFromClip();

    std::optional<TimelineClip> m_currentClip;
    bool m_updating = false;

    // Header info
    QLabel *m_clipNameLabel = nullptr;

    // Transform controls
    QDoubleSpinBox *m_posXSpin = nullptr;
    QDoubleSpinBox *m_posYSpin = nullptr;
    QSlider        *m_scaleSlider = nullptr;
    QDoubleSpinBox *m_scaleSpin = nullptr;
    QSlider        *m_rotSlider = nullptr;
    QDoubleSpinBox *m_rotSpin = nullptr;
    QSlider        *m_opacitySlider = nullptr;
    QDoubleSpinBox *m_opacitySpin = nullptr;
    QPushButton    *m_resetTransformBtn = nullptr;
    QLabel         *m_motionStatusLabel = nullptr;

    // Transition controls
    QSlider        *m_fadeInSlider = nullptr;
    QDoubleSpinBox *m_fadeInSpin = nullptr;
    QComboBox      *m_fadeInCombo = nullptr;
    QSlider        *m_fadeOutSlider = nullptr;
    QDoubleSpinBox *m_fadeOutSpin = nullptr;
    QComboBox      *m_fadeOutCombo = nullptr;

    // Speed controls
    QSlider        *m_speedSlider = nullptr;
    QDoubleSpinBox *m_speedSpin = nullptr;
    QCheckBox      *m_reverseCheck = nullptr;

    // Color Grading controls
    QSlider        *m_exposureSlider = nullptr;
    QDoubleSpinBox *m_exposureSpin = nullptr;
    QSlider        *m_contrastSlider = nullptr;
    QDoubleSpinBox *m_contrastSpin = nullptr;
    QSlider        *m_satSlider = nullptr;
    QDoubleSpinBox *m_satSpin = nullptr;
    QSlider        *m_tempSlider = nullptr;
    QDoubleSpinBox *m_tempSpin = nullptr;
    QSlider        *m_tintSlider = nullptr;
    QDoubleSpinBox *m_tintSpin = nullptr;
    QPushButton    *m_resetColorBtn = nullptr;

    // Audio controls
    QSlider        *m_volumeSlider = nullptr;
    QDoubleSpinBox *m_volumeSpin = nullptr;
    QSlider        *m_panSlider = nullptr;
    QDoubleSpinBox *m_panSpin = nullptr;
};
