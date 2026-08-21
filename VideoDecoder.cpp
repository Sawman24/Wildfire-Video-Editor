#include "VideoDecoder.h"
#include <QDebug>
#include <QFileInfo>
#include <QStringList>
#include <algorithm>
#include <cmath>

StreamDecoderContext::~StreamDecoderContext() {
    cleanup();
}

void StreamDecoderContext::cleanup() {
    if (swsCtx) {
        sws_freeContext(swsCtx);
        swsCtx = nullptr;
    }
    if (rgbaBuffer) {
        av_freep(&rgbaBuffer);
    }
    if (rgbaFrame) {
        av_frame_free(&rgbaFrame);
    }
    if (rawFrame) {
        av_frame_free(&rawFrame);
    }
    if (packet) {
        av_packet_free(&packet);
    }
    if (codecCtx) {
        avcodec_free_context(&codecCtx);
    }
    if (formatCtx) {
        avformat_close_input(&formatCtx);
    }
    videoStreamIdx = -1;
    currentPts = -1.0;
}

VideoDecoder::VideoDecoder(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<QImage>("QImage");
}

VideoDecoder::~VideoDecoder() {
    closeMedia();
}

void VideoDecoder::closeMedia() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_frameBuffer.clear();
    m_contextCache.clear();
    m_activeFilePath.clear();
}

bool VideoDecoder::openMedia(const QString &filePath) {
    std::lock_guard<std::mutex> lock(m_mutex);
    StreamDecoderContext *ctx = getOrCreateContext(filePath);
    if (!ctx) return false;

    m_activeFilePath = filePath;
    emit mediaLoaded(ctx->duration, ctx->width, ctx->height, ctx->fps, ctx->codecName);
    return true;
}

bool VideoDecoder::getMediaInfo(const QString &filePath, double &duration, int &width, int &height, double &fps, QString &codecName) {
    std::lock_guard<std::mutex> lock(m_mutex);
    StreamDecoderContext *ctx = getOrCreateContext(filePath);
    if (!ctx) return false;

    duration = ctx->duration;
    width = ctx->width;
    height = ctx->height;
    fps = ctx->fps;
    codecName = ctx->codecName;
    return true;
}

StreamDecoderContext* VideoDecoder::getOrCreateContext(const QString &filePath) {
    if (filePath.isEmpty()) return nullptr;

    if (m_contextCache.contains(filePath)) {
        return m_contextCache[filePath].get();
    }

    auto ctx = std::make_shared<StreamDecoderContext>();
    ctx->filePath = filePath;

    // Check for Still Image file formats (PNG, JPG, JPEG, WEBP, BMP, TIFF, GIF)
    QString ext = QFileInfo(filePath).suffix().toLower();
    static const QStringList imageExts = {"png", "jpg", "jpeg", "webp", "bmp", "tiff", "tif", "gif", "ico", "svg"};
    if (imageExts.contains(ext)) {
        QImage img(filePath);
        if (!img.isNull()) {
            ctx->isStillImage = true;
            ctx->stillImage = img.convertToFormat(QImage::Format_RGBA8888);
            ctx->width = ctx->stillImage.width();
            ctx->height = ctx->stillImage.height();
            ctx->duration = 36000.0; // Unlimited photo duration
            ctx->fps = 30.0;
            ctx->codecName = QString("Photo (%1)").arg(ext.toUpper());
            m_contextCache[filePath] = ctx;
            return ctx.get();
        }
    }

    if (avformat_open_input(&ctx->formatCtx, filePath.toUtf8().constData(), nullptr, nullptr) != 0) {
        emit errorOccurred(QString("Failed to open media file: %1").arg(filePath));
        return nullptr;
    }

    if (avformat_find_stream_info(ctx->formatCtx, nullptr) < 0) {
        emit errorOccurred("Failed to retrieve stream info.");
        return nullptr;
    }

    ctx->videoStreamIdx = -1;
    for (unsigned int i = 0; i < ctx->formatCtx->nb_streams; ++i) {
        if (ctx->formatCtx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            ctx->videoStreamIdx = static_cast<int>(i);
            break;
        }
    }

    if (ctx->videoStreamIdx == -1) {
        emit errorOccurred("No video stream found.");
        return nullptr;
    }

    AVStream *stream = ctx->formatCtx->streams[ctx->videoStreamIdx];
    ctx->timeBase = stream->time_base;

    const AVCodec *codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!codec) {
        emit errorOccurred("Unsupported video codec.");
        return nullptr;
    }

    ctx->codecName = QString::fromUtf8(codec->name);
    ctx->codecCtx = avcodec_alloc_context3(codec);
    if (!ctx->codecCtx) return nullptr;

    if (avcodec_parameters_to_context(ctx->codecCtx, stream->codecpar) < 0) {
        return nullptr;
    }

    ctx->codecCtx->thread_count = 0;
    if (codec->capabilities & AV_CODEC_CAP_FRAME_THREADS) {
        ctx->codecCtx->thread_type = FF_THREAD_FRAME;
    } else if (codec->capabilities & AV_CODEC_CAP_SLICE_THREADS) {
        ctx->codecCtx->thread_type = FF_THREAD_SLICE;
    }

    if (avcodec_open2(ctx->codecCtx, codec, nullptr) < 0) {
        emit errorOccurred("Failed to open video decoder.");
        return nullptr;
    }

    ctx->width = ctx->codecCtx->width;
    ctx->height = ctx->codecCtx->height;

    if (stream->avg_frame_rate.den > 0 && stream->avg_frame_rate.num > 0) {
        ctx->fps = av_q2d(stream->avg_frame_rate);
    } else if (stream->r_frame_rate.den > 0 && stream->r_frame_rate.num > 0) {
        ctx->fps = av_q2d(stream->r_frame_rate);
    } else {
        ctx->fps = 30.0;
    }

    if (ctx->formatCtx->duration != AV_NOPTS_VALUE) {
        ctx->duration = static_cast<double>(ctx->formatCtx->duration) / AV_TIME_BASE;
    } else if (stream->duration != AV_NOPTS_VALUE) {
        ctx->duration = static_cast<double>(stream->duration) * av_q2d(ctx->timeBase);
    } else {
        ctx->duration = 0.0;
    }

    ctx->rawFrame = av_frame_alloc();
    ctx->rgbaFrame = av_frame_alloc();
    ctx->packet = av_packet_alloc();

    int bufferSize = av_image_get_buffer_size(AV_PIX_FMT_RGBA, ctx->width, ctx->height, 1);
    ctx->rgbaBuffer = static_cast<uint8_t *>(av_malloc(bufferSize * sizeof(uint8_t)));
    av_image_fill_arrays(ctx->rgbaFrame->data, ctx->rgbaFrame->linesize, ctx->rgbaBuffer,
                         AV_PIX_FMT_RGBA, ctx->width, ctx->height, 1);

    ctx->swsCtx = sws_getContext(
        ctx->width, ctx->height, ctx->codecCtx->pix_fmt,
        ctx->width, ctx->height, AV_PIX_FMT_RGBA,
        SWS_FAST_BILINEAR, nullptr, nullptr, nullptr
    );

    m_contextCache[filePath] = ctx;
    return ctx.get();
}

bool VideoDecoder::requestFrame(const QString &filePath, double sourceTimestampSec) {
    // --- 1. Cache lookup (brief global lock) ---
    std::unique_lock<std::mutex> cacheLock(m_mutex);

    StreamDecoderContext *ctx = getOrCreateContext(filePath);
    if (!ctx) return false;

    if (ctx->isStillImage) {
        cacheLock.unlock();
        emit frameReady(ctx->stillImage, sourceTimestampSec);
        return true;
    }

    double frameTolerance = 0.05;
    for (const auto &cached : m_frameBuffer) {
        if (cached.filePath == filePath && std::abs(cached.pts - sourceTimestampSec) <= frameTolerance) {
            cacheLock.unlock();
            emit frameReady(cached.image, cached.pts);
            return true;
        }
    }

    // --- 2. Decode under per-context lock (releases global lock first) ---
    std::mutex &ctxMutex = ctx->decodeMutex;
    cacheLock.unlock();

    std::lock_guard<std::mutex> decodeLock(ctxMutex);
    return decodeFrameInternal(ctx, sourceTimestampSec);
}

QImage VideoDecoder::getFrame(const QString &filePath, double sourceTimestampSec) {
    // --- 1. Cache lookup (brief global lock) ---
    std::unique_lock<std::mutex> cacheLock(m_mutex);

    StreamDecoderContext *ctx = getOrCreateContext(filePath);
    if (!ctx) return QImage();

    if (ctx->isStillImage) {
        QImage img = ctx->stillImage;
        cacheLock.unlock();
        return img;
    }

    double frameTolerance = 0.05;
    for (const auto &cached : m_frameBuffer) {
        if (cached.filePath == filePath && std::abs(cached.pts - sourceTimestampSec) <= frameTolerance) {
            QImage img = cached.image;
            cacheLock.unlock();
            return img;
        }
    }

    // --- 2. Decode under per-context lock ---
    std::mutex &ctxMutex = ctx->decodeMutex;
    cacheLock.unlock();

    std::lock_guard<std::mutex> decodeLock(ctxMutex);

    if (decodeFrameInternal(ctx, sourceTimestampSec)) {
        std::lock_guard<std::mutex> cacheReadLock(m_mutex);
        for (auto it = m_frameBuffer.rbegin(); it != m_frameBuffer.rend(); ++it) {
            if (it->filePath == filePath) {
                return it->image;
            }
        }
        if (!ctx->lastDecodedImage.isNull()) {
            return ctx->lastDecodedImage;
        }
    }

    // --- 3. Fallback ---
    if (!ctx->lastDecodedImage.isNull()) {
        return ctx->lastDecodedImage;
    }
    std::lock_guard<std::mutex> cacheReadLock2(m_mutex);
    for (auto it = m_frameBuffer.rbegin(); it != m_frameBuffer.rend(); ++it) {
        if (it->filePath == filePath) {
            return it->image;
        }
    }
    return QImage();
}

void VideoDecoder::prefetch(const QString &filePath, double sourceTimestampSec) {
    // --- 1. Cache lookup (brief global lock) ---
    std::unique_lock<std::mutex> cacheLock(m_mutex);

    StreamDecoderContext *ctx = getOrCreateContext(filePath);
    if (!ctx || ctx->isStillImage) return;

    double frameTolerance = 0.05;
    for (const auto &cached : m_frameBuffer) {
        if (cached.filePath == filePath && std::abs(cached.pts - sourceTimestampSec) <= frameTolerance) {
            return; // Already cached
        }
    }

    // --- 2. Decode under per-context lock ---
    std::mutex &ctxMutex = ctx->decodeMutex;
    cacheLock.unlock();

    std::lock_guard<std::mutex> decodeLock(ctxMutex);
    decodeFrameInternal(ctx, sourceTimestampSec);
}

bool VideoDecoder::decodeFrameInternal(StreamDecoderContext *ctx, double targetTimestampSec) {
    if (!ctx || !ctx->formatCtx || !ctx->codecCtx) return false;

    if (ctx->duration > 0.0) {
        targetTimestampSec = std::clamp(targetTimestampSec, 0.0, ctx->duration);
    } else {
        targetTimestampSec = std::max(0.0, targetTimestampSec);
    }

    double frameDuration = (ctx->fps > 0.0) ? (1.0 / ctx->fps) : (1.0 / 30.0);
    
    bool isSequential = (ctx->currentPts >= 0.0 && 
                         targetTimestampSec >= ctx->currentPts - (frameDuration * 0.5) && 
                         targetTimestampSec <= ctx->currentPts + 1.5);

    if (!isSequential) {
        int64_t targetPts = static_cast<int64_t>(targetTimestampSec / av_q2d(ctx->timeBase));
        if (av_seek_frame(ctx->formatCtx, ctx->videoStreamIdx, targetPts, AVSEEK_FLAG_BACKWARD) < 0) {
            if (av_seek_frame(ctx->formatCtx, -1, static_cast<int64_t>(targetTimestampSec * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD) < 0) {
                av_seek_frame(ctx->formatCtx, ctx->videoStreamIdx, 0, AVSEEK_FLAG_BACKWARD);
            }
        }
        avcodec_flush_buffers(ctx->codecCtx);
        ctx->currentPts = -1.0;
    }

    int attempts = 400; // Increased to ensure large GOPs in long media are fully traversed
    QImage latestDecoded;

    while (attempts-- > 0) {
        int res = avcodec_receive_frame(ctx->codecCtx, ctx->rawFrame);
        if (res == 0) {
            int64_t pts = ctx->rawFrame->best_effort_timestamp;
            if (pts == AV_NOPTS_VALUE) pts = ctx->rawFrame->pts;
            double currentSec = (pts != AV_NOPTS_VALUE) ? (pts * av_q2d(ctx->timeBase)) : targetTimestampSec;
            ctx->currentPts = currentSec;

            sws_scale(
                ctx->swsCtx,
                static_cast<const uint8_t *const *>(ctx->rawFrame->data),
                ctx->rawFrame->linesize,
                0,
                ctx->height,
                ctx->rgbaFrame->data,
                ctx->rgbaFrame->linesize
            );

            QImage image(ctx->rgbaFrame->data[0], ctx->width, ctx->height, ctx->rgbaFrame->linesize[0], QImage::Format_RGBA8888);
            QImage imgCopy = image.copy();
            latestDecoded = imgCopy;
            ctx->lastDecodedImage = imgCopy;

            {
                std::lock_guard<std::mutex> bufLock(m_mutex);
                m_frameBuffer.push_back({imgCopy, currentSec, frameDuration, ctx->filePath});
                if (m_frameBuffer.size() > MAX_BUFFERED_FRAMES) {
                    m_frameBuffer.pop_front();
                }
            }

            if (currentSec >= targetTimestampSec - (frameDuration * 0.75) || isSequential) {
                emit frameReady(imgCopy, targetTimestampSec);
                return true;
            }
        } else if (res == AVERROR(EAGAIN)) {
            int readRes = av_read_frame(ctx->formatCtx, ctx->packet);
            if (readRes < 0) {
                avcodec_send_packet(ctx->codecCtx, nullptr);
                if (readRes == AVERROR_EOF) break;
                continue;
            }

            if (ctx->packet->stream_index == ctx->videoStreamIdx) {
                if (avcodec_send_packet(ctx->codecCtx, ctx->packet) < 0) {
                    av_packet_unref(ctx->packet);
                    break;
                }
            }
            av_packet_unref(ctx->packet);
        } else {
            break;
        }
    }

    if (!latestDecoded.isNull()) {
        emit frameReady(latestDecoded, targetTimestampSec);
        return true;
    }
    if (!ctx->lastDecodedImage.isNull()) {
        emit frameReady(ctx->lastDecodedImage, targetTimestampSec);
        return true;
    }

    return false;
}

bool VideoDecoder::isOpen() const {
    return !m_activeFilePath.isEmpty() && m_contextCache.contains(m_activeFilePath);
}

double VideoDecoder::duration() const {
    if (m_contextCache.contains(m_activeFilePath)) {
        return m_contextCache[m_activeFilePath]->duration;
    }
    return 0.0;
}

int VideoDecoder::width() const {
    if (m_contextCache.contains(m_activeFilePath)) {
        return m_contextCache[m_activeFilePath]->width;
    }
    return 0;
}

int VideoDecoder::height() const {
    if (m_contextCache.contains(m_activeFilePath)) {
        return m_contextCache[m_activeFilePath]->height;
    }
    return 0;
}

double VideoDecoder::fps() const {
    if (m_contextCache.contains(m_activeFilePath)) {
        return m_contextCache[m_activeFilePath]->fps;
    }
    return 30.0;
}

QString VideoDecoder::codecName() const {
    if (m_contextCache.contains(m_activeFilePath)) {
        return m_contextCache[m_activeFilePath]->codecName;
    }
    return QString();
}

QString VideoDecoder::filePath() const {
    return m_activeFilePath;
}
