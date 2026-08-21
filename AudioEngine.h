#pragma once

#include <QObject>
#include <QAudioSink>
#include <QAudioFormat>
#include <QMediaDevices>
#include <QIODevice>
#include <QByteArray>
#include <QVector>
#include <QString>
#include <deque>
#include <vector>
#include <memory>
#include <mutex>
#include <map>
#include <atomic>
#include <cstdint>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
#include <libavutil/opt.h>
#include <libavutil/channel_layout.h>
}

#include "TimelineWidget.h"

struct AudioSourceContext {
    AVFormatContext *formatCtx = nullptr;
    AVCodecContext  *codecCtx = nullptr;
    SwrContext      *swrCtx = nullptr;
    AVFrame         *rawFrame = nullptr;
    AVPacket        *packet = nullptr;
    int              audioStreamIdx = -1;
    AVRational       timeBase{0, 1};
    int              sampleRate = 48000;
    int              channels = 2;
    double           duration = 0.0;
    double           currentPts = -1.0;
    std::deque<float> sampleQueue;

    ~AudioSourceContext();
    void cleanup();
    void getSamples(double sourceTimeSec, int numFrames, float *outStereo);
};

/**
 * @brief High-performance real-time audio playback, decoding, resampling,
 * and multi-track mixing engine.
 */
class AudioEngine : public QIODevice {
    Q_OBJECT

public:
    explicit AudioEngine(QObject *parent = nullptr);
    ~AudioEngine() override;

    bool hasAudioStream(const QString &filePath);
    bool getAudioInfo(const QString &filePath, double &duration, int &sampleRate, int &channels);

    void setTimelineComposition(const QVector<TimelineClip> &clips, const QVector<TimelineTrack> &tracks);
    void startPlayback(double startTimelineSec);
    void pausePlayback();
    void seekPlayback(double timelineSec);

    double currentPlaybackTime() const;
    bool isPlaying() const { return m_isPlaying.load(); }

    // QIODevice interface for QAudioSink
    qint64 readData(char *data, qint64 maxlen) override;
    qint64 writeData(const char *data, qint64 len) override { Q_UNUSED(data); Q_UNUSED(len); return 0; }
    qint64 bytesAvailable() const override { return 48000 * 4; }

signals:
    void levelsUpdated(double leftDb, double rightDb);

private:
    AudioSourceContext* getOrCreateContext(const QString &filePath);

    std::unique_ptr<QAudioSink> m_audioSink;
    QAudioFormat                m_audioFormat;

    mutable std::mutex          m_mutex;
    std::map<QString, std::shared_ptr<AudioSourceContext>> m_contexts;

    QVector<TimelineClip>       m_clips;
    QVector<TimelineTrack>      m_tracks;

    std::atomic<double>         m_currentTimelineSec{0.0};
    std::atomic<double>         m_playbackStartTimelineSec{0.0};
    std::atomic<qint64>         m_audioBaseUSecs{0};
    std::atomic<bool>           m_isPlaying{false};
};
