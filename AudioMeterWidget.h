#pragma once

#include <QWidget>
#include <QPainter>
#include <QTimer>

/**
 * @brief Master Stereo VU Audio Level Meter widget with peak hold indicators
 * and color-graded broadcast dB scales.
 */
class AudioMeterWidget : public QWidget {
    Q_OBJECT

public:
    explicit AudioMeterWidget(QWidget *parent = nullptr);
    ~AudioMeterWidget() override = default;

public slots:
    void setLevels(double leftDb, double rightDb);
    void resetLevels();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void drawChannel(QPainter &painter, const QRect &rect, double levelDb, double peakDb, const QString &channelLabel);

    double m_leftDb = -60.0;
    double m_rightDb = -60.0;
    double m_leftPeakDb = -60.0;
    double m_rightPeakDb = -60.0;

    QTimer m_decayTimer;
};
