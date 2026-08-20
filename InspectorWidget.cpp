#include "InspectorWidget.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QScrollArea>
#include <cmath>

InspectorWidget::InspectorWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumWidth(300);
    setMaximumWidth(420);
    setupUi();
    setClip(std::nullopt);
}

void InspectorWidget::setupUi() {
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(6, 6, 6, 6);
    mainLayout->setSpacing(6);

    // Clip Header
    QWidget *headerWidget = new QWidget(this);
    headerWidget->setStyleSheet("background-color: #1a1b22; border-radius: 4px; padding: 4px;");
    QHBoxLayout *headerLayout = new QHBoxLayout(headerWidget);
    headerLayout->setContentsMargins(8, 6, 8, 6);

    m_clipNameLabel = new QLabel("No Clip Selected", headerWidget);
    m_clipNameLabel->setFont(QFont("Inter", 10, QFont::Bold));
    m_clipNameLabel->setStyleSheet("color: #38bdf8; border: none;");
    headerLayout->addWidget(m_clipNameLabel);

    mainLayout->addWidget(headerWidget);

    // Tabs
    QTabWidget *tabWidget = new QTabWidget(this);

    QWidget *transformTab = new QWidget(tabWidget);
    setupTransformTab(transformTab);
    tabWidget->addTab(transformTab, "Transform");

    QWidget *transitionsTab = new QWidget(tabWidget);
    setupTransitionsTab(transitionsTab);
    tabWidget->addTab(transitionsTab, "Transitions");

    QWidget *speedTab = new QWidget(tabWidget);
    setupSpeedTab(speedTab);
    tabWidget->addTab(speedTab, "Speed");

    QWidget *colorTab = new QWidget(tabWidget);
    setupColorTab(colorTab);
    tabWidget->addTab(colorTab, "Color");

    QWidget *audioTab = new QWidget(tabWidget);
    setupAudioTab(audioTab);
    tabWidget->addTab(audioTab, "Audio");

    mainLayout->addWidget(tabWidget);

    setStyleSheet(R"(
        QWidget {
            background-color: #141518;
            color: #e5e7eb;
            font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
            font-size: 11px;
        }
        QTabWidget::pane {
            border: 1px solid #282a34;
            background-color: #18191f;
            border-radius: 4px;
        }
        QTabBar::tab {
            background-color: #141518;
            border: 1px solid #282a34;
            padding: 5px 8px;
            margin-right: 2px;
            border-top-left-radius: 4px;
            border-top-right-radius: 4px;
            font-weight: 600;
        }
        QTabBar::tab:selected {
            background-color: #1e3a8a;
            border-color: #3b82f6;
            color: #ffffff;
        }
        QGroupBox {
            font-weight: 600;
            border: 1px solid #282a34;
            border-radius: 5px;
            margin-top: 10px;
            padding-top: 12px;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            left: 8px;
            padding: 0 4px;
            color: #9ca3af;
        }
        QDoubleSpinBox, QComboBox {
            background-color: #20222a;
            border: 1px solid #333644;
            border-radius: 4px;
            padding: 2px 4px;
            color: #f3f4f6;
        }
        QSlider::groove:horizontal {
            height: 4px;
            background: #23252d;
            border-radius: 2px;
        }
        QSlider::sub-page:horizontal {
            background: #2563eb;
            border-radius: 2px;
        }
        QSlider::handle:horizontal {
            background: #60a5fa;
            width: 12px;
            margin-top: -4px;
            margin-bottom: -4px;
            border-radius: 6px;
        }
        QPushButton {
            background-color: #252834;
            border: 1px solid #383c4e;
            border-radius: 4px;
            padding: 4px 8px;
            color: #d1d5db;
            font-weight: 600;
        }
        QPushButton:hover {
            background-color: #323748;
            color: #ffffff;
        }
    )");
}

void InspectorWidget::setupTransformTab(QWidget *container) {
    QVBoxLayout *layout = new QVBoxLayout(container);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(10);

    QGroupBox *transformGroup = new QGroupBox("Position & Geometry", container);
    QGridLayout *grid = new QGridLayout(transformGroup);
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(6);

    // Position X
    grid->addWidget(new QLabel("Position X:"), 0, 0);
    m_posXSpin = new QDoubleSpinBox(transformGroup);
    m_posXSpin->setRange(-4000.0, 4000.0);
    m_posXSpin->setSingleStep(5.0);
    m_posXSpin->setSuffix(" px");
    connect(m_posXSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onTransformChanged);
    grid->addWidget(m_posXSpin, 0, 1);

    // Position Y
    grid->addWidget(new QLabel("Position Y:"), 1, 0);
    m_posYSpin = new QDoubleSpinBox(transformGroup);
    m_posYSpin->setRange(-4000.0, 4000.0);
    m_posYSpin->setSingleStep(5.0);
    m_posYSpin->setSuffix(" px");
    connect(m_posYSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &InspectorWidget::onTransformChanged);
    grid->addWidget(m_posYSpin, 1, 1);

    // Scale
    grid->addWidget(new QLabel("Scale:"), 2, 0);
    QHBoxLayout *scaleLayout = new QHBoxLayout();
    m_scaleSlider = new QSlider(Qt::Horizontal, transformGroup);
    m_scaleSlider->setRange(10, 400); // 10% to 400%
    m_scaleSpin = new QDoubleSpinBox(transformGroup);
    m_scaleSpin->setRange(0.1, 4.0);
    m_scaleSpin->setSingleStep(0.05);
    m_scaleSpin->setSuffix("x");
    connect(m_scaleSlider, &QSlider::valueChanged, this, [this](int val) {
        m_scaleSpin->blockSignals(true);
        m_scaleSpin->setValue(val / 100.0);
        m_scaleSpin->blockSignals(false);
        onTransformChanged();
    });
    connect(m_scaleSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double val) {
        m_scaleSlider->blockSignals(true);
        m_scaleSlider->setValue(static_cast<int>(val * 100.0));
        m_scaleSlider->blockSignals(false);
        onTransformChanged();
    });
    scaleLayout->addWidget(m_scaleSlider);
    scaleLayout->addWidget(m_scaleSpin);
    grid->addLayout(scaleLayout, 2, 1);

    // Rotation
    grid->addWidget(new QLabel("Rotation:"), 3, 0);
    QHBoxLayout *rotLayout = new QHBoxLayout();
    m_rotSlider = new QSlider(Qt::Horizontal, transformGroup);
    m_rotSlider->setRange(-180, 180);
    m_rotSpin = new QDoubleSpinBox(transformGroup);
    m_rotSpin->setRange(-180.0, 180.0);
    m_rotSpin->setSingleStep(1.0);
    m_rotSpin->setSuffix("°");
    connect(m_rotSlider, &QSlider::valueChanged, this, [this](int val) {
        m_rotSpin->blockSignals(true);
        m_rotSpin->setValue(val);
        m_rotSpin->blockSignals(false);
        onTransformChanged();
    });
    connect(m_rotSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double val) {
        m_rotSlider->blockSignals(true);
        m_rotSlider->setValue(static_cast<int>(val));
        m_rotSlider->blockSignals(false);
        onTransformChanged();
    });
    rotLayout->addWidget(m_rotSlider);
    rotLayout->addWidget(m_rotSpin);
    grid->addLayout(rotLayout, 3, 1);

    // Opacity
    grid->addWidget(new QLabel("Opacity:"), 4, 0);
    QHBoxLayout *opLayout = new QHBoxLayout();
    m_opacitySlider = new QSlider(Qt::Horizontal, transformGroup);
    m_opacitySlider->setRange(0, 100);
    m_opacitySpin = new QDoubleSpinBox(transformGroup);
    m_opacitySpin->setRange(0.0, 100.0);
    m_opacitySpin->setSingleStep(1.0);
    m_opacitySpin->setSuffix("%");
    connect(m_opacitySlider, &QSlider::valueChanged, this, [this](int val) {
        m_opacitySpin->blockSignals(true);
        m_opacitySpin->setValue(val);
        m_opacitySpin->blockSignals(false);
        onTransformChanged();
    });
    connect(m_opacitySpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double val) {
        m_opacitySlider->blockSignals(true);
        m_opacitySlider->setValue(static_cast<int>(val));
        m_opacitySlider->blockSignals(false);
        onTransformChanged();
    });
    opLayout->addWidget(m_opacitySlider);
    opLayout->addWidget(m_opacitySpin);
    grid->addLayout(opLayout, 4, 1);

    layout->addWidget(transformGroup);

    // 1-Click Motion & Animation Presets
    QGroupBox *motionGroup = new QGroupBox("Motion & Animation Presets", container);
    QVBoxLayout *motionLayout = new QVBoxLayout(motionGroup);
    motionLayout->setSpacing(6);

    m_motionStatusLabel = new QLabel("No Animation Active", motionGroup);
    m_motionStatusLabel->setStyleSheet("color: #9ca3af; font-style: italic;");
    motionLayout->addWidget(m_motionStatusLabel);

    QGridLayout *btnGrid = new QGridLayout();
    QPushButton *zoomInBtn = new QPushButton("Zoom In", motionGroup);
    QPushButton *zoomOutBtn = new QPushButton("Zoom Out", motionGroup);
    QPushButton *panBtn = new QPushButton("Pan Left -> Right", motionGroup);
    QPushButton *kenBurnsBtn = new QPushButton("Ken Burns", motionGroup);

    connect(zoomInBtn, &QPushButton::clicked, this, &InspectorWidget::onPresetZoomIn);
    connect(zoomOutBtn, &QPushButton::clicked, this, &InspectorWidget::onPresetZoomOut);
    connect(panBtn, &QPushButton::clicked, this, &InspectorWidget::onPresetPan);
    connect(kenBurnsBtn, &QPushButton::clicked, this, &InspectorWidget::onPresetKenBurns);

    btnGrid->addWidget(zoomInBtn, 0, 0);
    btnGrid->addWidget(zoomOutBtn, 0, 1);
    btnGrid->addWidget(panBtn, 1, 0);
    btnGrid->addWidget(kenBurnsBtn, 1, 1);
    motionLayout->addLayout(btnGrid);

    QPushButton *clearAnimBtn = new QPushButton("Clear Animation", motionGroup);
    connect(clearAnimBtn, &QPushButton::clicked, this, &InspectorWidget::onClearMotion);
    motionLayout->addWidget(clearAnimBtn);

    layout->addWidget(motionGroup);

    m_resetTransformBtn = new QPushButton("Reset Transform", container);
    connect(m_resetTransformBtn, &QPushButton::clicked, this, &InspectorWidget::onResetTransformClicked);
    layout->addWidget(m_resetTransformBtn);

    layout->addStretch(1);
}

void InspectorWidget::setupTransitionsTab(QWidget *container) {
    QVBoxLayout *layout = new QVBoxLayout(container);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(10);

    // Fade In
    QGroupBox *fadeInGroup = new QGroupBox("Fade In (Start of Clip)", container);
    QVBoxLayout *inLayout = new QVBoxLayout(fadeInGroup);

    QHBoxLayout *inRow = new QHBoxLayout();
    m_fadeInSlider = new QSlider(Qt::Horizontal, fadeInGroup);
    m_fadeInSlider->setRange(0, 30); // 0.0s to 3.0s
    m_fadeInSpin = new QDoubleSpinBox(fadeInGroup);
    m_fadeInSpin->setRange(0.0, 3.0);
    m_fadeInSpin->setSingleStep(0.1);
    m_fadeInSpin->setSuffix(" s");

    connect(m_fadeInSlider, &QSlider::valueChanged, this, [this](int val) {
        m_fadeInSpin->blockSignals(true);
        m_fadeInSpin->setValue(val / 10.0);
        m_fadeInSpin->blockSignals(false);
        onTransitionChanged();
    });
    connect(m_fadeInSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double val) {
        m_fadeInSlider->blockSignals(true);
        m_fadeInSlider->setValue(static_cast<int>(val * 10.0));
        m_fadeInSlider->blockSignals(false);
        onTransitionChanged();
    });

    inRow->addWidget(m_fadeInSlider);
    inRow->addWidget(m_fadeInSpin);
    inLayout->addLayout(inRow);

    m_fadeInCombo = new QComboBox(fadeInGroup);
    m_fadeInCombo->addItem("Cross Dissolve", static_cast<int>(TransitionType::CrossDissolve));
    m_fadeInCombo->addItem("Dip to Black", static_cast<int>(TransitionType::DipToBlack));
    m_fadeInCombo->addItem("Dip to White", static_cast<int>(TransitionType::DipToWhite));
    connect(m_fadeInCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &InspectorWidget::onTransitionChanged);
    inLayout->addWidget(m_fadeInCombo);

    layout->addWidget(fadeInGroup);

    // Fade Out
    QGroupBox *fadeOutGroup = new QGroupBox("Fade Out (End of Clip)", container);
    QVBoxLayout *outLayout = new QVBoxLayout(fadeOutGroup);

    QHBoxLayout *outRow = new QHBoxLayout();
    m_fadeOutSlider = new QSlider(Qt::Horizontal, fadeOutGroup);
    m_fadeOutSlider->setRange(0, 30); // 0.0s to 3.0s
    m_fadeOutSpin = new QDoubleSpinBox(fadeOutGroup);
    m_fadeOutSpin->setRange(0.0, 3.0);
    m_fadeOutSpin->setSingleStep(0.1);
    m_fadeOutSpin->setSuffix(" s");

    connect(m_fadeOutSlider, &QSlider::valueChanged, this, [this](int val) {
        m_fadeOutSpin->blockSignals(true);
        m_fadeOutSpin->setValue(val / 10.0);
        m_fadeOutSpin->blockSignals(false);
        onTransitionChanged();
    });
    connect(m_fadeOutSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double val) {
        m_fadeOutSlider->blockSignals(true);
        m_fadeOutSlider->setValue(static_cast<int>(val * 10.0));
        m_fadeOutSlider->blockSignals(false);
        onTransitionChanged();
    });

    outRow->addWidget(m_fadeOutSlider);
    outRow->addWidget(m_fadeOutSpin);
    outLayout->addLayout(outRow);

    m_fadeOutCombo = new QComboBox(fadeOutGroup);
    m_fadeOutCombo->addItem("Cross Dissolve", static_cast<int>(TransitionType::CrossDissolve));
    m_fadeOutCombo->addItem("Dip to Black", static_cast<int>(TransitionType::DipToBlack));
    m_fadeOutCombo->addItem("Dip to White", static_cast<int>(TransitionType::DipToWhite));
    connect(m_fadeOutCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &InspectorWidget::onTransitionChanged);
    outLayout->addWidget(m_fadeOutCombo);

    layout->addWidget(fadeOutGroup);
    layout->addStretch(1);
}

void InspectorWidget::setupSpeedTab(QWidget *container) {
    QVBoxLayout *layout = new QVBoxLayout(container);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(10);

    QGroupBox *speedGroup = new QGroupBox("Playback Speed", container);
    QVBoxLayout *spLayout = new QVBoxLayout(speedGroup);

    QHBoxLayout *sliderRow = new QHBoxLayout();
    m_speedSlider = new QSlider(Qt::Horizontal, speedGroup);
    m_speedSlider->setRange(25, 400); // 0.25x to 4.0x
    m_speedSpin = new QDoubleSpinBox(speedGroup);
    m_speedSpin->setRange(0.25, 4.0);
    m_speedSpin->setSingleStep(0.25);
    m_speedSpin->setSuffix("x");

    connect(m_speedSlider, &QSlider::valueChanged, this, [this](int val) {
        m_speedSpin->blockSignals(true);
        m_speedSpin->setValue(val / 100.0);
        m_speedSpin->blockSignals(false);
        onSpeedChanged();
    });
    connect(m_speedSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double val) {
        m_speedSlider->blockSignals(true);
        m_speedSlider->setValue(static_cast<int>(val * 100.0));
        m_speedSlider->blockSignals(false);
        onSpeedChanged();
    });

    sliderRow->addWidget(m_speedSlider);
    sliderRow->addWidget(m_speedSpin);
    spLayout->addLayout(sliderRow);

    // Preset Speed Buttons
    QGridLayout *presetGrid = new QGridLayout();
    auto makeBtn = [this, presetGrid](const QString &text, double val, int r, int c) {
        QPushButton *btn = new QPushButton(text);
        connect(btn, &QPushButton::clicked, this, [this, val]() {
            m_speedSpin->setValue(val);
        });
        presetGrid->addWidget(btn, r, c);
    };

    makeBtn("0.25x Slow", 0.25, 0, 0);
    makeBtn("0.5x Slow", 0.5, 0, 1);
    makeBtn("1.0x Normal", 1.0, 1, 0);
    makeBtn("2.0x Fast", 2.0, 1, 1);
    makeBtn("4.0x Fast", 4.0, 2, 0);

    spLayout->addLayout(presetGrid);

    m_reverseCheck = new QCheckBox("Reverse Playback Direction", speedGroup);
    connect(m_reverseCheck, &QCheckBox::toggled, this, &InspectorWidget::onSpeedChanged);
    spLayout->addWidget(m_reverseCheck);

    layout->addWidget(speedGroup);
    layout->addStretch(1);
}

void InspectorWidget::setupColorTab(QWidget *container) {
    QVBoxLayout *layout = new QVBoxLayout(container);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);

    QGroupBox *colorGroup = new QGroupBox("Primary Color Grading", container);
    QGridLayout *grid = new QGridLayout(colorGroup);

    auto addSliderRow = [this, grid](const QString &label, QSlider* &slider, QDoubleSpinBox* &spin,
                                    int minS, int maxS, double minV, double maxV, double step, int row) {
        grid->addWidget(new QLabel(label), row, 0);
        QHBoxLayout *h = new QHBoxLayout();
        slider = new QSlider(Qt::Horizontal);
        slider->setRange(minS, maxS);
        spin = new QDoubleSpinBox();
        spin->setRange(minV, maxV);
        spin->setSingleStep(step);

        connect(slider, &QSlider::valueChanged, this, [spin, minS, maxS, minV, maxV, this](int val) {
            double ratio = static_cast<double>(val - minS) / (maxS - minS);
            spin->blockSignals(true);
            spin->setValue(minV + ratio * (maxV - minV));
            spin->blockSignals(false);
            onColorChanged();
        });
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [slider, minS, maxS, minV, maxV, this](double val) {
            double ratio = (val - minV) / (maxV - minV);
            slider->blockSignals(true);
            slider->setValue(static_cast<int>(minS + ratio * (maxS - minS)));
            slider->blockSignals(false);
            onColorChanged();
        });

        h->addWidget(slider);
        h->addWidget(spin);
        grid->addLayout(h, row, 1);
    };

    addSliderRow("Exposure:", m_exposureSlider, m_exposureSpin, -100, 100, -1.0, 1.0, 0.05, 0);
    addSliderRow("Contrast:", m_contrastSlider, m_contrastSpin, 0, 200, 0.0, 2.0, 0.05, 1);
    addSliderRow("Saturation:", m_satSlider, m_satSpin, 0, 200, 0.0, 2.0, 0.05, 2);
    addSliderRow("Temperature:", m_tempSlider, m_tempSpin, -100, 100, -1.0, 1.0, 0.05, 3);
    addSliderRow("Tint:", m_tintSlider, m_tintSpin, -100, 100, -1.0, 1.0, 0.05, 4);

    layout->addWidget(colorGroup);

    m_resetColorBtn = new QPushButton("Reset Color Grade", container);
    connect(m_resetColorBtn, &QPushButton::clicked, this, &InspectorWidget::onResetColorClicked);
    layout->addWidget(m_resetColorBtn);

    layout->addStretch(1);
}

void InspectorWidget::setupAudioTab(QWidget *container) {
    QVBoxLayout *layout = new QVBoxLayout(container);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);

    QGroupBox *audioGroup = new QGroupBox("Audio Controls", container);
    QGridLayout *grid = new QGridLayout(audioGroup);

    // Volume (Gain dB)
    grid->addWidget(new QLabel("Gain:"), 0, 0);
    QHBoxLayout *volLayout = new QHBoxLayout();
    m_volumeSlider = new QSlider(Qt::Horizontal, audioGroup);
    m_volumeSlider->setRange(-60, 12);
    m_volumeSpin = new QDoubleSpinBox(audioGroup);
    m_volumeSpin->setRange(-60.0, 12.0);
    m_volumeSpin->setSingleStep(0.5);
    m_volumeSpin->setSuffix(" dB");
    connect(m_volumeSlider, &QSlider::valueChanged, this, [this](int val) {
        m_volumeSpin->blockSignals(true);
        m_volumeSpin->setValue(val);
        m_volumeSpin->blockSignals(false);
        onAudioChanged();
    });
    connect(m_volumeSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double val) {
        m_volumeSlider->blockSignals(true);
        m_volumeSlider->setValue(static_cast<int>(val));
        m_volumeSlider->blockSignals(false);
        onAudioChanged();
    });
    volLayout->addWidget(m_volumeSlider);
    volLayout->addWidget(m_volumeSpin);
    grid->addLayout(volLayout, 0, 1);

    // Pan
    grid->addWidget(new QLabel("Pan:"), 1, 0);
    QHBoxLayout *panLayout = new QHBoxLayout();
    m_panSlider = new QSlider(Qt::Horizontal, audioGroup);
    m_panSlider->setRange(-100, 100);
    m_panSpin = new QDoubleSpinBox(audioGroup);
    m_panSpin->setRange(-1.0, 1.0);
    m_panSpin->setSingleStep(0.05);
    connect(m_panSlider, &QSlider::valueChanged, this, [this](int val) {
        m_panSpin->blockSignals(true);
        m_panSpin->setValue(val / 100.0);
        m_panSpin->blockSignals(false);
        onAudioChanged();
    });
    connect(m_panSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double val) {
        m_panSlider->blockSignals(true);
        m_panSlider->setValue(static_cast<int>(val * 100.0));
        m_panSlider->blockSignals(false);
        onAudioChanged();
    });
    panLayout->addWidget(m_panSlider);
    panLayout->addWidget(m_panSpin);
    grid->addLayout(panLayout, 1, 1);

    layout->addWidget(audioGroup);
    layout->addStretch(1);
}

void InspectorWidget::setClip(const std::optional<TimelineClip> &clip) {
    m_currentClip = clip;
    updateUiFromClip();
}

void InspectorWidget::updateUiFromClip() {
    m_updating = true;

    if (!m_currentClip.has_value()) {
        m_clipNameLabel->setText("No Clip Selected");
        setEnabled(false);
        m_updating = false;
        return;
    }

    setEnabled(true);
    const auto &c = m_currentClip.value();
    m_clipNameLabel->setText(c.name);

    // Transform
    m_posXSpin->setValue(c.posX);
    m_posYSpin->setValue(c.posY);
    m_scaleSpin->setValue(c.scale);
    m_scaleSlider->setValue(static_cast<int>(c.scale * 100.0));
    m_rotSpin->setValue(c.rotation);
    m_rotSlider->setValue(static_cast<int>(c.rotation));
    m_opacitySpin->setValue(c.opacity * 100.0);
    m_opacitySlider->setValue(static_cast<int>(c.opacity * 100.0));

    if (c.hasKeyframes) {
        m_motionStatusLabel->setText("Animation Active (" + QString::number(c.keyframes.size()) + " Keyframes)");
        m_motionStatusLabel->setStyleSheet("color: #38bdf8; font-weight: bold;");
    } else {
        m_motionStatusLabel->setText("No Animation Active");
        m_motionStatusLabel->setStyleSheet("color: #9ca3af; font-style: italic;");
    }

    // Transitions
    m_fadeInSpin->setValue(c.fadeInDurationSec);
    m_fadeInSlider->setValue(static_cast<int>(c.fadeInDurationSec * 10.0));
    int inIdx = m_fadeInCombo->findData(static_cast<int>(c.fadeInType));
    if (inIdx >= 0) m_fadeInCombo->setCurrentIndex(inIdx);

    m_fadeOutSpin->setValue(c.fadeOutDurationSec);
    m_fadeOutSlider->setValue(static_cast<int>(c.fadeOutDurationSec * 10.0));
    int outIdx = m_fadeOutCombo->findData(static_cast<int>(c.fadeOutType));
    if (outIdx >= 0) m_fadeOutCombo->setCurrentIndex(outIdx);

    // Speed
    m_speedSpin->setValue(c.speedMultiplier);
    m_speedSlider->setValue(static_cast<int>(c.speedMultiplier * 100.0));
    m_reverseCheck->setChecked(c.isReversed);

    // Color
    m_exposureSpin->setValue(c.exposure);
    m_exposureSlider->setValue(static_cast<int>(c.exposure * 100.0));
    m_contrastSpin->setValue(c.contrast);
    m_contrastSlider->setValue(static_cast<int>(c.contrast * 100.0));
    m_satSpin->setValue(c.saturation);
    m_satSlider->setValue(static_cast<int>(c.saturation * 100.0));
    m_tempSpin->setValue(c.temperature);
    m_tempSlider->setValue(static_cast<int>(c.temperature * 100.0));
    m_tintSpin->setValue(c.tint);
    m_tintSlider->setValue(static_cast<int>(c.tint * 100.0));

    // Audio
    m_volumeSpin->setValue(c.volumeDb);
    m_volumeSlider->setValue(static_cast<int>(c.volumeDb));
    m_panSpin->setValue(c.pan);
    m_panSlider->setValue(static_cast<int>(c.pan * 100.0));

    m_updating = false;
}

void InspectorWidget::onTransformChanged() {
    if (m_updating || !m_currentClip.has_value()) return;

    auto &c = m_currentClip.value();
    c.posX = m_posXSpin->value();
    c.posY = m_posYSpin->value();
    c.scale = m_scaleSpin->value();
    c.rotation = m_rotSpin->value();
    c.opacity = m_opacitySpin->value() / 100.0;

    emit clipModified(c);
}

void InspectorWidget::onTransitionChanged() {
    if (m_updating || !m_currentClip.has_value()) return;

    auto &c = m_currentClip.value();
    c.fadeInDurationSec = m_fadeInSpin->value();
    c.fadeInType = static_cast<TransitionType>(m_fadeInCombo->currentData().toInt());
    c.fadeOutDurationSec = m_fadeOutSpin->value();
    c.fadeOutType = static_cast<TransitionType>(m_fadeOutCombo->currentData().toInt());

    emit clipModified(c);
}

void InspectorWidget::onSpeedChanged() {
    if (m_updating || !m_currentClip.has_value()) return;

    auto &c = m_currentClip.value();
    double oldSpeed = c.speedMultiplier > 0 ? c.speedMultiplier : 1.0;
    double newSpeed = m_speedSpin->value() > 0 ? m_speedSpin->value() : 1.0;
    c.speedMultiplier = newSpeed;
    c.isReversed = m_reverseCheck->isChecked();

    // Adjust timeline duration proportionally: duration = duration * (oldSpeed / newSpeed)
    c.durationSec = std::max(0.1, c.durationSec * (oldSpeed / newSpeed));

    emit clipModified(c);
}

void InspectorWidget::onColorChanged() {
    if (m_updating || !m_currentClip.has_value()) return;

    auto &c = m_currentClip.value();
    c.exposure = m_exposureSpin->value();
    c.contrast = m_contrastSpin->value();
    c.saturation = m_satSpin->value();
    c.temperature = m_tempSpin->value();
    c.tint = m_tintSpin->value();

    emit clipModified(c);
}

void InspectorWidget::onAudioChanged() {
    if (m_updating || !m_currentClip.has_value()) return;

    auto &c = m_currentClip.value();
    c.volumeDb = m_volumeSpin->value();
    c.pan = m_panSpin->value();

    emit clipModified(c);
}

void InspectorWidget::onResetTransformClicked() {
    if (!m_currentClip.has_value()) return;
    m_posXSpin->setValue(0.0);
    m_posYSpin->setValue(0.0);
    m_scaleSpin->setValue(1.0);
    m_rotSpin->setValue(0.0);
    m_opacitySpin->setValue(100.0);
    onClearMotion();
}

void InspectorWidget::onResetColorClicked() {
    if (!m_currentClip.has_value()) return;
    m_exposureSpin->setValue(0.0);
    m_contrastSpin->setValue(1.0);
    m_satSpin->setValue(1.0);
    m_tempSpin->setValue(0.0);
    m_tintSpin->setValue(0.0);
}

void InspectorWidget::onPresetZoomIn() {
    if (!m_currentClip.has_value()) return;
    auto &c = m_currentClip.value();
    c.hasKeyframes = true;
    c.keyframes.clear();

    Keyframe k0;
    k0.timeOffsetSec = 0.0;
    k0.scale = 1.0;
    k0.opacity = 1.0;

    Keyframe k1;
    k1.timeOffsetSec = c.durationSec;
    k1.scale = 1.35;
    k1.opacity = 1.0;

    c.keyframes = {k0, k1};
    updateUiFromClip();
    emit clipModified(c);
}

void InspectorWidget::onPresetZoomOut() {
    if (!m_currentClip.has_value()) return;
    auto &c = m_currentClip.value();
    c.hasKeyframes = true;
    c.keyframes.clear();

    Keyframe k0;
    k0.timeOffsetSec = 0.0;
    k0.scale = 1.35;
    k0.opacity = 1.0;

    Keyframe k1;
    k1.timeOffsetSec = c.durationSec;
    k1.scale = 1.0;
    k1.opacity = 1.0;

    c.keyframes = {k0, k1};
    updateUiFromClip();
    emit clipModified(c);
}

void InspectorWidget::onPresetPan() {
    if (!m_currentClip.has_value()) return;
    auto &c = m_currentClip.value();
    c.hasKeyframes = true;
    c.keyframes.clear();

    Keyframe k0;
    k0.timeOffsetSec = 0.0;
    k0.posX = -80.0;
    k0.scale = 1.15;

    Keyframe k1;
    k1.timeOffsetSec = c.durationSec;
    k1.posX = 80.0;
    k1.scale = 1.15;

    c.keyframes = {k0, k1};
    updateUiFromClip();
    emit clipModified(c);
}

void InspectorWidget::onPresetKenBurns() {
    if (!m_currentClip.has_value()) return;
    auto &c = m_currentClip.value();
    c.hasKeyframes = true;
    c.keyframes.clear();

    Keyframe k0;
    k0.timeOffsetSec = 0.0;
    k0.posX = -40.0;
    k0.posY = -20.0;
    k0.scale = 1.0;

    Keyframe k1;
    k1.timeOffsetSec = c.durationSec;
    k1.posX = 30.0;
    k1.posY = 20.0;
    k1.scale = 1.25;

    c.keyframes = {k0, k1};
    updateUiFromClip();
    emit clipModified(c);
}

void InspectorWidget::onClearMotion() {
    if (!m_currentClip.has_value()) return;
    auto &c = m_currentClip.value();
    c.hasKeyframes = false;
    c.keyframes.clear();
    updateUiFromClip();
    emit clipModified(c);
}
