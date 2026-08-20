#include "VideoExporter.h"
#include <QDebug>
#include <QFileInfo>
#include <QPainter>
#include <QTransform>
#include <map>
#include <algorithm>
#include <cmath>

VideoExporter::VideoExporter(QObject *parent)
    : QObject(parent)
{
}

VideoExporter::~VideoExporter() {
    cancelExport();
    std::lock_guard<std::mutex> lock(m_threadMutex);
    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }
}

void VideoExporter::cancelExport() {
    m_cancelRequested = true;
}

bool VideoExporter::startExport(const ExportSettings &settings, const QVector<TimelineClip> &clips, const QVector<TimelineTrack> &tracks) {
    std::lock_guard<std::mutex> lock(m_threadMutex);
    if (m_exporting.load()) {
        return false;
    }

    if (m_workerThread.joinable()) {
        m_workerThread.join();
    }

    m_cancelRequested = false;
    m_exporting = true;
    m_workerThread = std::thread(&VideoExporter::exportWorker, this, settings, clips, tracks);
    return true;
}

void VideoExporter::exportWorker(ExportSettings settings, QVector<TimelineClip> clips, QVector<TimelineTrack> tracks) {
    AVFormatContext *outFormatCtx = nullptr;
    AVCodecContext  *encoderCtx = nullptr;
    AVStream        *videoStream = nullptr;
    SwsContext      *swsCtx = nullptr;
    AVFrame         *yuvFrame = nullptr;
    AVPacket        *outPacket = nullptr;

    // Helper decoder context cache for source clips
    struct SourceDecoder {
        AVFormatContext *formatCtx = nullptr;
        AVCodecContext  *codecCtx = nullptr;
        SwsContext      *swsCtx = nullptr;
        AVFrame         *rawFrame = nullptr;
        AVFrame         *rgbFrame = nullptr;
        uint8_t         *rgbBuffer = nullptr;
        AVPacket        *packet = nullptr;
        int              videoStreamIdx = -1;
        AVRational       timeBase{0, 1};
        double           currentPts = -1.0;
        int              width = 0;
        int              height = 0;
        double           duration = 0.0;
        double           fps = 30.0;
        bool             isStillImage = false;
        QImage           stillImage;

        ~SourceDecoder() {
            if (swsCtx) { sws_freeContext(swsCtx); swsCtx = nullptr; }
            if (rgbBuffer) { av_freep(&rgbBuffer); }
            if (rgbFrame) { av_frame_free(&rgbFrame); }
            if (rawFrame) { av_frame_free(&rawFrame); }
            if (packet) { av_packet_free(&packet); }
            if (codecCtx) { avcodec_free_context(&codecCtx); }
            if (formatCtx) { avformat_close_input(&formatCtx); }
        }

        QImage getFrameAt(double sourceTime) {
            if (isStillImage) {
                return stillImage;
            }
            if (!formatCtx || !codecCtx) return QImage();

            int64_t targetPts = static_cast<int64_t>(sourceTime / av_q2d(timeBase));
            bool isSeq = (currentPts >= 0.0 && sourceTime >= currentPts && sourceTime < currentPts + 0.5);
            if (!isSeq) {
                av_seek_frame(formatCtx, videoStreamIdx, targetPts, AVSEEK_FLAG_BACKWARD);
                avcodec_flush_buffers(codecCtx);
                currentPts = -1.0;
            }

            int attempts = 80;
            while (attempts-- > 0) {
                if (avcodec_receive_frame(codecCtx, rawFrame) == 0) {
                    int64_t pts = rawFrame->best_effort_timestamp;
                    if (pts == AV_NOPTS_VALUE) pts = rawFrame->pts;
                    currentPts = (pts != AV_NOPTS_VALUE) ? (pts * av_q2d(timeBase)) : sourceTime;

                    if (currentPts >= sourceTime - 0.05 || isSeq) {
                        sws_scale(
                            swsCtx,
                            static_cast<const uint8_t *const *>(rawFrame->data),
                            rawFrame->linesize,
                            0,
                            height,
                            rgbFrame->data,
                            rgbFrame->linesize
                        );
                        QImage img(rgbFrame->data[0], width, height, rgbFrame->linesize[0], QImage::Format_RGBA8888);
                        return img.copy();
                    }
                } else {
                    if (av_read_frame(formatCtx, packet) >= 0) {
                        if (packet->stream_index == videoStreamIdx) {
                            avcodec_send_packet(codecCtx, packet);
                        }
                        av_packet_unref(packet);
                    } else {
                        break;
                    }
                }
            }
            return QImage();
        }
    };

    std::map<QString, std::unique_ptr<SourceDecoder>> decoders;

    auto getDecoder = [&](const QString &path) -> SourceDecoder* {
        if (decoders.find(path) != decoders.end()) {
            return decoders[path].get();
        }
        auto dec = std::make_unique<SourceDecoder>();

        // Check for Still Image file formats
        QString ext = QFileInfo(path).suffix().toLower();
        static const QStringList imageExts = {"png", "jpg", "jpeg", "webp", "bmp", "tiff", "tif", "gif", "ico", "svg"};
        if (imageExts.contains(ext)) {
            QImage img(path);
            if (!img.isNull()) {
                dec->isStillImage = true;
                dec->stillImage = img.convertToFormat(QImage::Format_RGBA8888);
                dec->width = dec->stillImage.width();
                dec->height = dec->stillImage.height();
                dec->duration = 36000.0;
                auto *ptr = dec.get();
                decoders[path] = std::move(dec);
                return ptr;
            }
        }

        if (avformat_open_input(&dec->formatCtx, path.toUtf8().constData(), nullptr, nullptr) != 0) {
            return nullptr;
        }
        if (avformat_find_stream_info(dec->formatCtx, nullptr) < 0) {
            return nullptr;
        }
        for (unsigned int i = 0; i < dec->formatCtx->nb_streams; ++i) {
            if (dec->formatCtx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
                dec->videoStreamIdx = static_cast<int>(i);
                break;
            }
        }
        if (dec->videoStreamIdx == -1) return nullptr;

        AVStream *st = dec->formatCtx->streams[dec->videoStreamIdx];
        dec->timeBase = st->time_base;
        const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
        if (!codec) return nullptr;

        dec->codecCtx = avcodec_alloc_context3(codec);
        avcodec_parameters_to_context(dec->codecCtx, st->codecpar);
        dec->codecCtx->thread_count = 0;
        if (avcodec_open2(dec->codecCtx, codec, nullptr) < 0) return nullptr;

        dec->width = dec->codecCtx->width;
        dec->height = dec->codecCtx->height;
        dec->rawFrame = av_frame_alloc();
        dec->rgbFrame = av_frame_alloc();
        dec->packet = av_packet_alloc();

        int bufSz = av_image_get_buffer_size(AV_PIX_FMT_RGBA, dec->width, dec->height, 1);
        dec->rgbBuffer = static_cast<uint8_t *>(av_malloc(bufSz));
        av_image_fill_arrays(dec->rgbFrame->data, dec->rgbFrame->linesize, dec->rgbBuffer,
                             AV_PIX_FMT_RGBA, dec->width, dec->height, 1);

        dec->swsCtx = sws_getContext(
            dec->width, dec->height, dec->codecCtx->pix_fmt,
            dec->width, dec->height, AV_PIX_FMT_RGBA,
            SWS_FAST_BILINEAR, nullptr, nullptr, nullptr
        );

        auto *ptr = dec.get();
        decoders[path] = std::move(dec);
        return ptr;
    };

    // 1. Allocate Output Format Context
    if (avformat_alloc_output_context2(&outFormatCtx, nullptr, nullptr, settings.outputPath.toUtf8().constData()) < 0 || !outFormatCtx) {
        m_exporting = false;
        QMetaObject::invokeMethod(this, [this]() {
            emit exportFinished(false, "Failed to allocate output container context.");
        }, Qt::QueuedConnection);
        return;
    }

    // 2. Select Video Encoder
    const AVCodec *encoder = nullptr;
    if (settings.videoCodec == AV_CODEC_ID_H264) {
        encoder = avcodec_find_encoder_by_name("libx264");
    } else if (settings.videoCodec == AV_CODEC_ID_HEVC) {
        encoder = avcodec_find_encoder_by_name("libx265");
    } else if (settings.videoCodec == AV_CODEC_ID_VP9) {
        encoder = avcodec_find_encoder_by_name("libvpx-vp9");
    } else if (settings.videoCodec == AV_CODEC_ID_PRORES) {
        encoder = avcodec_find_encoder_by_name("prores_ks");
    }

    if (!encoder) {
        encoder = avcodec_find_encoder(settings.videoCodec);
    }
    if (!encoder) {
        encoder = avcodec_find_encoder(AV_CODEC_ID_H264);
    }
    if (!encoder) {
        avformat_free_context(outFormatCtx);
        m_exporting = false;
        QMetaObject::invokeMethod(this, [this]() {
            emit exportFinished(false, "No suitable video encoder found.");
        }, Qt::QueuedConnection);
        return;
    }

    // 3. Configure Encoder Context
    encoderCtx = avcodec_alloc_context3(encoder);
    encoderCtx->bit_rate = settings.bitrate;
    encoderCtx->width = settings.width;
    encoderCtx->height = settings.height;
    encoderCtx->time_base = {1, static_cast<int>(settings.fps)};
    encoderCtx->framerate = {static_cast<int>(settings.fps), 1};
    encoderCtx->gop_size = static_cast<int>(settings.fps * 2);
    encoderCtx->max_b_frames = 2;
    encoderCtx->pix_fmt = AV_PIX_FMT_YUV420P;

    if (settings.videoCodec == AV_CODEC_ID_H264) {
        av_opt_set(encoderCtx->priv_data, "preset", "fast", 0);
        av_opt_set(encoderCtx->priv_data, "crf", "20", 0);
    }

    if (outFormatCtx->oformat->flags & AVFMT_GLOBALHEADER) {
        encoderCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    }

    if (avcodec_open2(encoderCtx, encoder, nullptr) < 0) {
        avcodec_free_context(&encoderCtx);
        avformat_free_context(outFormatCtx);
        m_exporting = false;
        QMetaObject::invokeMethod(this, [this]() {
            emit exportFinished(false, "Failed to open video encoder context.");
        }, Qt::QueuedConnection);
        return;
    }

    // 4. Create Video Stream in Output File
    videoStream = avformat_new_stream(outFormatCtx, nullptr);
    if (!videoStream) {
        avcodec_free_context(&encoderCtx);
        avformat_free_context(outFormatCtx);
        m_exporting = false;
        QMetaObject::invokeMethod(this, [this]() {
            emit exportFinished(false, "Failed to allocate output video stream.");
        }, Qt::QueuedConnection);
        return;
    }
    videoStream->time_base = encoderCtx->time_base;
    avcodec_parameters_from_context(videoStream->codecpar, encoderCtx);

    // 4b. Configure Audio Encoder and Stream if audio clips exist
    bool hasAudioClips = false;
    for (const auto &c : clips) {
        if (c.isAudio) { hasAudioClips = true; break; }
    }

    AVCodecContext *audioEncoderCtx = nullptr;
    AVStream       *audioStream = nullptr;
    AVFrame        *audioFrame = nullptr;
    SwrContext     *audioSwrCtx = nullptr;

    if (hasAudioClips) {
        enum AVCodecID audioCodecId = (settings.videoCodec == AV_CODEC_ID_VP9) ? AV_CODEC_ID_OPUS : AV_CODEC_ID_AAC;
        const AVCodec *audioEncoder = avcodec_find_encoder(audioCodecId);
        if (!audioEncoder) {
            audioEncoder = avcodec_find_encoder(AV_CODEC_ID_AAC);
        }

        if (audioEncoder) {
            audioEncoderCtx = avcodec_alloc_context3(audioEncoder);
            audioEncoderCtx->sample_rate = 48000;
            av_channel_layout_default(&audioEncoderCtx->ch_layout, 2);
            audioEncoderCtx->sample_fmt = AV_SAMPLE_FMT_FLTP;
            audioEncoderCtx->bit_rate = 192000;
            audioEncoderCtx->time_base = {1, 48000};

            if (outFormatCtx->oformat->flags & AVFMT_GLOBALHEADER) {
                audioEncoderCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
            }

            if (avcodec_open2(audioEncoderCtx, audioEncoder, nullptr) >= 0) {
                audioStream = avformat_new_stream(outFormatCtx, nullptr);
                if (audioStream) {
                    audioStream->time_base = audioEncoderCtx->time_base;
                    avcodec_parameters_from_context(audioStream->codecpar, audioEncoderCtx);

                    audioFrame = av_frame_alloc();
                    audioFrame->nb_samples = audioEncoderCtx->frame_size > 0 ? audioEncoderCtx->frame_size : 1024;
                    audioFrame->format = audioEncoderCtx->sample_fmt;
                    av_channel_layout_copy(&audioFrame->ch_layout, &audioEncoderCtx->ch_layout);
                    av_frame_get_buffer(audioFrame, 0);

                    swr_alloc_set_opts2(
                        &audioSwrCtx,
                        &audioEncoderCtx->ch_layout,
                        audioEncoderCtx->sample_fmt,
                        48000,
                        &audioEncoderCtx->ch_layout,
                        AV_SAMPLE_FMT_FLT,
                        48000,
                        0,
                        nullptr
                    );
                    if (audioSwrCtx) swr_init(audioSwrCtx);
                }
            }
        }
    }

    // 5. Open output file for writing
    if (!(outFormatCtx->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&outFormatCtx->pb, settings.outputPath.toUtf8().constData(), AVIO_FLAG_WRITE) < 0) {
            avcodec_free_context(&encoderCtx);
            avformat_free_context(outFormatCtx);
            m_exporting = false;
            QString msg = QString("Could not open destination file: %1").arg(settings.outputPath);
            QMetaObject::invokeMethod(this, [this, msg]() {
                emit exportFinished(false, msg);
            }, Qt::QueuedConnection);
            return;
        }
    }

    if (avformat_write_header(outFormatCtx, nullptr) < 0) {
        if (outFormatCtx->pb) avio_closep(&outFormatCtx->pb);
        avcodec_free_context(&encoderCtx);
        avformat_free_context(outFormatCtx);
        m_exporting = false;
        QMetaObject::invokeMethod(this, [this]() {
            emit exportFinished(false, "Failed to write container headers.");
        }, Qt::QueuedConnection);
        return;
    }

    // 6. Allocate frames & packets
    yuvFrame = av_frame_alloc();
    yuvFrame->format = AV_PIX_FMT_YUV420P;
    yuvFrame->width = settings.width;
    yuvFrame->height = settings.height;
    av_frame_get_buffer(yuvFrame, 0);

    outPacket = av_packet_alloc();

    int totalFrames = std::max(1, static_cast<int>(settings.durationSec * settings.fps));

    // 7. Timeline Multi-Layer Render Loop
    for (int frameIdx = 0; frameIdx < totalFrames; ++frameIdx) {
        if (m_cancelRequested.load()) {
            break;
        }

        double t = frameIdx / settings.fps;

        // Render multi-track timeline canvas (from bottom track to top track)
        QImage canvas(settings.width, settings.height, QImage::Format_RGBA8888);
        canvas.fill(Qt::black);

        for (int tr = static_cast<int>(tracks.size()) - 1; tr >= 0; --tr) {
            if (tracks[tr].isAudio || tracks[tr].isMuted) continue;

            for (const auto &c : clips) {
                if (c.trackIndex == tr && t >= c.startTimeSec && t < c.startTimeSec + c.durationSec) {
                    SourceDecoder *dec = getDecoder(c.filePath);
                    if (!dec) continue;

                    TimelineClip interpClip = c;
                    double localTime = t - c.startTimeSec;

                    // 1. Keyframe interpolation
                    if (c.hasKeyframes && !c.keyframes.empty()) {
                        if (c.keyframes.size() == 1 || localTime <= c.keyframes.front().timeOffsetSec) {
                            const auto &kf = c.keyframes.front();
                            interpClip.posX = kf.posX;
                            interpClip.posY = kf.posY;
                            interpClip.scale = kf.scale;
                            interpClip.rotation = kf.rotation;
                            interpClip.opacity = kf.opacity;
                            interpClip.volumeDb = kf.volumeDb;
                        } else if (localTime >= c.keyframes.back().timeOffsetSec) {
                            const auto &kf = c.keyframes.back();
                            interpClip.posX = kf.posX;
                            interpClip.posY = kf.posY;
                            interpClip.scale = kf.scale;
                            interpClip.rotation = kf.rotation;
                            interpClip.opacity = kf.opacity;
                            interpClip.volumeDb = kf.volumeDb;
                        } else {
                            for (size_t i = 0; i < c.keyframes.size() - 1; ++i) {
                                const auto &k0 = c.keyframes[i];
                                const auto &k1 = c.keyframes[i + 1];
                                if (localTime >= k0.timeOffsetSec && localTime <= k1.timeOffsetSec) {
                                    double span = k1.timeOffsetSec - k0.timeOffsetSec;
                                    double factor = (span > 1e-5) ? ((localTime - k0.timeOffsetSec) / span) : 0.0;
                                    double smoothT = factor * factor * (3.0 - 2.0 * factor);

                                    interpClip.posX = k0.posX + (k1.posX - k0.posX) * smoothT;
                                    interpClip.posY = k0.posY + (k1.posY - k0.posY) * smoothT;
                                    interpClip.scale = k0.scale + (k1.scale - k0.scale) * smoothT;
                                    interpClip.rotation = k0.rotation + (k1.rotation - k0.rotation) * smoothT;
                                    interpClip.opacity = k0.opacity + (k1.opacity - k0.opacity) * smoothT;
                                    interpClip.volumeDb = k0.volumeDb + (k1.volumeDb - k0.volumeDb) * smoothT;
                                    break;
                                }
                            }
                        }
                    }

                    // 2. Transitions / Fades calculations
                    double transitionOpacity = 1.0;
                    if (c.fadeInDurationSec > 0.0 && localTime < c.fadeInDurationSec) {
                        double progress = std::clamp(localTime / c.fadeInDurationSec, 0.0, 1.0);
                        if (c.fadeInType == TransitionType::CrossDissolve || c.fadeInType == TransitionType::DipToBlack) {
                            transitionOpacity *= progress;
                        } else if (c.fadeInType == TransitionType::DipToWhite) {
                            transitionOpacity *= progress;
                            interpClip.exposure = std::clamp(interpClip.exposure + (1.0 - progress) * 1.5, -1.0, 1.0);
                        }
                    }

                    if (c.fadeOutDurationSec > 0.0 && localTime > (c.durationSec - c.fadeOutDurationSec)) {
                        double remainingSec = c.durationSec - localTime;
                        double progress = std::clamp(remainingSec / c.fadeOutDurationSec, 0.0, 1.0);
                        if (c.fadeOutType == TransitionType::CrossDissolve || c.fadeOutType == TransitionType::DipToBlack) {
                            transitionOpacity *= progress;
                        } else if (c.fadeOutType == TransitionType::DipToWhite) {
                            transitionOpacity *= progress;
                            interpClip.exposure = std::clamp(interpClip.exposure + (1.0 - progress) * 1.5, -1.0, 1.0);
                        }
                    }

                    interpClip.opacity *= transitionOpacity;

                    // 3. Speed & Direction Source Time Calculation
                    double clipProgress = localTime / std::max(0.001, c.durationSec);
                    if (c.isReversed) {
                        clipProgress = 1.0 - clipProgress;
                    }
                    double sourceTime = c.mediaStartOffsetSec + clipProgress * (c.durationSec * c.speedMultiplier);

                    QImage clipFrame = dec->getFrameAt(sourceTime);
                    if (clipFrame.isNull()) continue;

                    // Apply Primary Color Grading to clipFrame
                    if (interpClip.exposure != 0.0 || interpClip.contrast != 1.0 || interpClip.saturation != 1.0 || interpClip.temperature != 0.0 || interpClip.tint != 0.0) {
                        float expMul = std::pow(2.0f, static_cast<float>(interpClip.exposure));
                        float contrast = static_cast<float>(interpClip.contrast);
                        float sat = static_cast<float>(interpClip.saturation);
                        float temp = static_cast<float>(interpClip.temperature) * 0.12f;
                        float tintVal = static_cast<float>(interpClip.tint) * 0.12f;

                        int w = clipFrame.width();
                        int h = clipFrame.height();
                        for (int y = 0; y < h; ++y) {
                            QRgb *scanline = reinterpret_cast<QRgb*>(clipFrame.scanLine(y));
                            for (int x = 0; x < w; ++x) {
                                QRgb p = scanline[x];
                                int a = qAlpha(p);
                                if (a == 0) continue;

                                float r = qRed(p) / 255.0f;
                                float g = qGreen(p) / 255.0f;
                                float b = qBlue(p) / 255.0f;

                                // 1. Exposure
                                r *= expMul;
                                g *= expMul;
                                b *= expMul;

                                // 2. Contrast
                                r = (r - 0.5f) * contrast + 0.5f;
                                g = (g - 0.5f) * contrast + 0.5f;
                                b = (b - 0.5f) * contrast + 0.5f;

                                // 3. Saturation (Rec.709 Luma)
                                float luma = 0.2126f * r + 0.7152f * g + 0.0722f * b;
                                r = luma + sat * (r - luma);
                                g = luma + sat * (g - luma);
                                b = luma + sat * (b - luma);

                                // 4. Temp & Tint
                                r += temp;
                                b -= temp;
                                g += tintVal;

                                int ir = std::clamp(static_cast<int>(r * 255.0f + 0.5f), 0, 255);
                                int ig = std::clamp(static_cast<int>(g * 255.0f + 0.5f), 0, 255);
                                int ib = std::clamp(static_cast<int>(b * 255.0f + 0.5f), 0, 255);

                                scanline[x] = qRgba(ir, ig, ib, a);
                            }
                        }
                    }

                    // Render onto canvas with 2D Affine Transform and Opacity
                    QPainter painter(&canvas);
                    painter.setRenderHint(QPainter::SmoothPixmapTransform);
                    painter.setRenderHint(QPainter::Antialiasing);

                    float targetAspect = static_cast<float>(settings.width) / static_cast<float>(settings.height);
                    float clipAspect = static_cast<float>(clipFrame.width()) / static_cast<float>(clipFrame.height());
                    float baseW = settings.width;
                    float baseH = settings.height;
                    if (targetAspect > clipAspect) {
                        baseW = settings.height * clipAspect;
                    } else {
                        baseH = settings.width / clipAspect;
                    }

                    QTransform transform;
                    transform.translate(settings.width / 2.0 + interpClip.posX, settings.height / 2.0 + interpClip.posY);
                    transform.rotate(interpClip.rotation);
                    transform.scale(interpClip.scale, interpClip.scale);
                    transform.translate(-baseW / 2.0, -baseH / 2.0);

                    painter.setTransform(transform);
                    painter.setOpacity(std::clamp(interpClip.opacity, 0.0, 1.0));
                    painter.drawImage(QRectF(0, 0, baseW, baseH), clipFrame);
                    painter.end();
                    break;
                }
            }
        }

        // Convert canvas RGBA to yuvFrame YUV420P
        av_frame_make_writable(yuvFrame);

        if (!swsCtx) {
            swsCtx = sws_getContext(
                settings.width, settings.height, AV_PIX_FMT_RGBA,
                settings.width, settings.height, AV_PIX_FMT_YUV420P,
                SWS_BICUBIC, nullptr, nullptr, nullptr
            );
        }

        const uint8_t *srcData[4] = { canvas.constBits(), nullptr, nullptr, nullptr };
        int srcLinesize[4] = { static_cast<int>(canvas.bytesPerLine()), 0, 0, 0 };

        sws_scale(
            swsCtx,
            srcData,
            srcLinesize,
            0,
            settings.height,
            yuvFrame->data,
            yuvFrame->linesize
        );

        yuvFrame->pts = frameIdx;

        // Encode Frame
        if (avcodec_send_frame(encoderCtx, yuvFrame) >= 0) {
            while (avcodec_receive_packet(encoderCtx, outPacket) == 0) {
                av_packet_rescale_ts(outPacket, encoderCtx->time_base, videoStream->time_base);
                outPacket->stream_index = videoStream->index;
                av_interleaved_write_frame(outFormatCtx, outPacket);
                av_packet_unref(outPacket);
            }
        }

        // Emit Progress
        if (frameIdx % 10 == 0 || frameIdx == totalFrames - 1) {
            int percent = static_cast<int>((static_cast<double>(frameIdx + 1) / totalFrames) * 100.0);
            QMetaObject::invokeMethod(this, [this, percent, t, duration = settings.durationSec]() {
                emit progressChanged(percent, t, duration);
            }, Qt::QueuedConnection);
        }
    }

    // 8. Flush Encoder
    avcodec_send_frame(encoderCtx, nullptr);
    while (avcodec_receive_packet(encoderCtx, outPacket) == 0) {
        av_packet_rescale_ts(outPacket, encoderCtx->time_base, videoStream->time_base);
        outPacket->stream_index = videoStream->index;
        av_interleaved_write_frame(outFormatCtx, outPacket);
        av_packet_unref(outPacket);
    }

    av_write_trailer(outFormatCtx);

    // 9. Cleanup Resources safely
    if (audioSwrCtx) {
        swr_free(&audioSwrCtx);
        audioSwrCtx = nullptr;
    }
    if (audioFrame) {
        av_frame_free(&audioFrame);
    }
    if (audioEncoderCtx) {
        avcodec_free_context(&audioEncoderCtx);
    }
    if (swsCtx) {
        sws_freeContext(swsCtx);
        swsCtx = nullptr;
    }
    if (yuvFrame) {
        av_frame_free(&yuvFrame);
    }
    if (outPacket) {
        av_packet_free(&outPacket);
    }
    if (encoderCtx) {
        avcodec_free_context(&encoderCtx);
    }
    if (outFormatCtx) {
        if (!(outFormatCtx->oformat->flags & AVFMT_NOFILE) && outFormatCtx->pb) {
            avio_closep(&outFormatCtx->pb);
        }
        avformat_free_context(outFormatCtx);
        outFormatCtx = nullptr;
    }

    decoders.clear();

    bool wasCancelled = m_cancelRequested.load();
    m_exporting = false;

    QMetaObject::invokeMethod(this, [this, wasCancelled]() {
        if (wasCancelled) {
            emit exportFinished(false, "Export was cancelled by user.");
        } else {
            emit exportFinished(true, "Video exported successfully!");
        }
    }, Qt::QueuedConnection);
}
