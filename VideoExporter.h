#pragma once

#include <QObject>
#include <QString>
#include <QVector>
#include <thread>
#include <atomic>
#include <mutex>
#include <cstdint>
#include "TimelineWidget.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavutil/opt.h>
#include <libavutil/imgutils.h>
#include <libavutil/channel_layout.h>
}

struct ExportSettings {
    QString outputPath;
    int width = 1920;
    int height = 1080;
    double fps = 30.0;
    int64_t bitrate = 14000000; // 14 Mbps default
    AVCodecID videoCodec = AV_CODEC_ID_H264;
    QString formatName = "mp4"; // "mp4", "mov", "mkv", "webm"
    double startTimelineSec = 0.0;
    double durationSec = 10.0;
    // Audio settings
    int  audioBitrate = 192000; // bps (e.g. 96000, 128000, 192000, 320000)
    bool exportAudio  = true;
};

/**
 * @brief High-performance multi-threaded video renderer and container muxer
 * utilizing direct FFmpeg C encoding APIs for MP4, MOV, MKV, and WebM exports.
 */
class VideoExporter : public QObject {
    Q_OBJECT

public:
    explicit VideoExporter(QObject *parent = nullptr);
    ~VideoExporter() override;

    bool startExport(const ExportSettings &settings, const QVector<TimelineClip> &clips, const QVector<TimelineTrack> &tracks);
    void cancelExport();
    [[nodiscard]] bool isExporting() const { return m_exporting.load(); }

signals:
    void progressChanged(int percent, double currentSec, double totalSec);
    void exportFinished(bool success, const QString &message);

private:
    void exportWorker(ExportSettings settings, QVector<TimelineClip> clips, QVector<TimelineTrack> tracks);

    std::thread       m_workerThread;
    std::mutex        m_threadMutex;
    std::atomic<bool> m_exporting{false};
    std::atomic<bool> m_cancelRequested{false};
};
