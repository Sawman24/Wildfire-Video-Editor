#include "AudioMeterWidget.h"
#include <QPainterPath>
#include <QFontDatabase>
#include <algorithm>
#include <cmath>

AudioMeterWidget::AudioMeterWidget(QWidget *parent)
    : QWidget(parent)
{
    setFixedWidth(44);
    setMinimumHeight(160);

    connect(&m_decayTimer, &QTimer::timeout, this, [this]() {
        m_leftDb = std::max(-60.0, m_leftDb - 1.5);
        m_rightDb = std::max(-60.0, m_rightDb - 1.5);
        m_leftPeakDb = std::max(-60.0, m_leftPeakDb - 0.4);
        m_rightPeakDb = std::max(-60.0, m_rightPeakDb - 0.4);
        update();
    });
    m_decayTimer.start(30); // ~33 FPS smooth decay
}

void AudioMeterWidget::setLevels(double leftDb, double rightDb) {
    m_leftDb = std::clamp(leftDb, -60.0, 6.0);
    m_rightDb = std::clamp(rightDb, -60.0, 6.0);
    m_leftPeakDb = std::max(m_leftPeakDb, m_leftDb);
    m_rightPeakDb = std::max(m_rightPeakDb, m_rightDb);
    update();
}

void AudioMeterWidget::resetLevels() {
    m_leftDb = -60.0;
    m_rightDb = -60.0;
    m_leftPeakDb = -60.0;
    m_rightPeakDb = -60.0;
    update();
}

void AudioMeterWidget::paintEvent(QPaintEvent *event) {
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    painter.fillRect(rect(), QColor(18, 19, 22));

    int barW = 10;
    int gap = 3;
    int leftX = 4;
    int rightX = leftX + barW + gap;
    int meterH = height() - 20;

    QRect leftRect(leftX, 6, barW, meterH);
    QRect rightRect(rightX, 6, barW, meterH);

    drawChannel(painter, leftRect, m_leftDb, m_leftPeakDb, "L");
    drawChannel(painter, rightRect, m_rightDb, m_rightPeakDb, "R");

    // dB ticks on right
    painter.setFont(QFont("JetBrains Mono", 7));
    painter.setPen(QColor(107, 114, 128));

    double tickDbs[] = {0.0, -6.0, -12.0, -24.0, -48.0};
    for (double db : tickDbs) {
        double norm = (db + 60.0) / 66.0;
        int y = leftRect.bottom() - static_cast<int>(norm * leftRect.height());
        painter.drawText(QRect(rightX + barW + 2, y - 5, 14, 10), Qt::AlignLeft | Qt::AlignVCenter, QString::number(static_cast<int>(db)));
    }
}

void AudioMeterWidget::drawChannel(QPainter &painter, const QRect &rect, double levelDb, double peakDb, const QString &channelLabel) {
    // Channel Background
    painter.fillRect(rect, QColor(28, 30, 36));

    // Calculate level height
    double normLevel = std::clamp((levelDb + 60.0) / 66.0, 0.0, 1.0);
    int barHeight = static_cast<int>(normLevel * rect.height());

    if (barHeight > 0) {
        QRect fillRect(rect.left(), rect.bottom() - barHeight, rect.width(), barHeight);

        QLinearGradient grad(rect.bottomLeft(), rect.topLeft());
        grad.setColorAt(0.0, QColor(16, 185, 129));   // Green (-60 to -12 dB)
        grad.setColorAt(0.72, QColor(245, 158, 11));  // Yellow (-12 to -3 dB)
        grad.setColorAt(0.95, QColor(239, 68, 68));   // Red (-3 to +6 dB Peak)

        painter.fillRect(fillRect, grad);
    }

    // Peak Hold Line
    double normPeak = std::clamp((peakDb + 60.0) / 66.0, 0.0, 1.0);
    int peakY = rect.bottom() - static_cast<int>(normPeak * rect.height());
    painter.setPen(QPen(QColor(255, 255, 255), 1.5));
    painter.drawLine(rect.left(), peakY, rect.right(), peakY);

    // Channel Label (L / R)
    painter.setFont(QFont("Inter", 8, QFont::Bold));
    painter.setPen(QColor(156, 163, 175));
    painter.drawText(QRect(rect.left(), rect.bottom() + 2, rect.width(), 12), Qt::AlignCenter, channelLabel);
}
