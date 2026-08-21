#pragma once

#include <QObject>
#include <QImage>
#include <QString>
#include <QMap>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <condition_variable>
#include <atomic>
#include <cstdint>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
#include <libavutil/time.h>
#include <libavutil/opt.h>
}

struct DecodedFrame {
    QImage image;
    double pts = 0.0;
    double duration = 0.0;
    QString filePath;
};

struct StreamDecoderContext {
    AVFormatContext *formatCtx = nullptr;
    AVCodecContext  *codecCtx = nullptr;
    SwsContext      *swsCtx = nullptr;
    AVFrame         *rawFrame = nullptr;
    AVFrame         *rgbaFrame = nullptr;
    uint8_t         *rgbaBuffer = nullptr;
    AVPacket        *packet = nullptr;

    int        videoStreamIdx = -1;
    AVRational timeBase{0, 1};
    int        width = 0;
    int        height = 0;
    double     fps = 30.0;
    double     duration = 0.0;
    double     currentPts = -1.0;
    QString    codecName;
    QString    filePath;
    bool       isStillImage = false;
    QImage     stillImage;
    QImage     lastDecodedImage;

    ~StreamDecoderContext();
    void cleanup();

    // Per-context decode mutex — guards this context's FFmpeg I/O independently
    // so multiple clips from different files can decode concurrently.
    std::mutex decodeMutex;
};

/**
 * @brief High-performance multi-source timeline video frame decoder with
 * thread-safe double-buffering and seamless zero-latency clip switching.
 */
class VideoDecoder : public QObject {
    Q_OBJECT

public:
    explicit VideoDecoder(QObject *parent = nullptr);
    ~VideoDecoder() override;

    // Media Loading & Query
    bool openMedia(const QString &filePath);
    void closeMedia();
    bool getMediaInfo(const QString &filePath, double &duration, int &width, int &height, double &fps, QString &codecName);

    // Frame Request & Prefetch API
    bool requestFrame(const QString &filePath, double sourceTimestampSec);
    QImage getFrame(const QString &filePath, double sourceTimestampSec);
    void prefetch(const QString &filePath, double sourceTimestampSec);

    // Properties
    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] double duration() const;
    [[nodiscard]] int width() const;
    [[nodiscard]] int height() const;
    [[nodiscard]] double fps() const;
    [[nodiscard]] QString codecName() const;
    [[nodiscard]] QString filePath() const;

signals:
    void frameReady(const QImage &frame, double ptsSeconds);
    void mediaLoaded(double durationSeconds, int width, int height, double fps, const QString &codecName);
    void errorOccurred(const QString &errorMessage);

private:
    StreamDecoderContext* getOrCreateContext(const QString &filePath);
    bool decodeFrameInternal(StreamDecoderContext *ctx, double targetTimestampSec);

    std::mutex m_mutex;
    QMap<QString, std::shared_ptr<StreamDecoderContext>> m_contextCache;
    QString m_activeFilePath;

    // Stream-segmented frame ring buffers
    std::deque<DecodedFrame> m_frameBuffer;
    static constexpr size_t MAX_BUFFERED_FRAMES = 32;
};
