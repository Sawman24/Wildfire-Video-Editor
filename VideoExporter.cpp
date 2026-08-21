#include "VideoExporter.h"
#include <QDebug>
#include <QFileInfo>
#include <QPainter>
#include <QTransform>
#include <map>
#include <deque>
#include <vector>
#include <algorithm>
#include <cmath>

// Structure for decoded audio chunks within the exporter
struct ExportAudioChunk {
    std::vector<float> samples; // 48kHz Stereo Float Interleaved
    double pts = 0.0;
    double duration = 0.0;
};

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

    // Dedicated high-precision video stream decoder for export
    struct VideoSourceDecoder {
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
        double           frameDuration = 1.0 / 30.0;
        int              width = 0;
        int              height = 0;
        double           duration = 0.0;
        double           fps = 30.0;
        bool             isStillImage = false;
        QImage           stillImage;
        QImage           lastDecodedImage;
        double           lastDecodedPts = -1.0;

        ~VideoSourceDecoder() {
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

            if (duration > 0.0) {
                sourceTime = std::clamp(sourceTime, 0.0, duration);
            } else {
                sourceTime = std::max(0.0, sourceTime);
            }

            // 1. Frame reuse check: if the currently cached frame covers sourceTime,
            // return it immediately! This ensures smooth cadence without repeated decoding.
            if (!lastDecodedImage.isNull() && lastDecodedPts >= 0.0) {
                if (sourceTime >= lastDecodedPts && sourceTime < lastDecodedPts + frameDuration - 0.001) {
                    return lastDecodedImage;
                }
            }

            // 2. Check if we can decode forward sequentially or need to seek backward
            bool canAdvance = (currentPts >= 0.0 && 
                               sourceTime >= currentPts && 
                               sourceTime <= currentPts + 2.0);

            if (!canAdvance) {
                int64_t targetPts = static_cast<int64_t>(sourceTime / av_q2d(timeBase));
                if (av_seek_frame(formatCtx, videoStreamIdx, targetPts, AVSEEK_FLAG_BACKWARD) < 0) {
                    if (av_seek_frame(formatCtx, -1, static_cast<int64_t>(sourceTime * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD) < 0) {
                        av_seek_frame(formatCtx, videoStreamIdx, 0, AVSEEK_FLAG_BACKWARD);
                    }
                }
                avcodec_flush_buffers(codecCtx);
                currentPts = -1.0;
            }

            int attempts = 500;
            while (attempts-- > 0) {
                int res = avcodec_receive_frame(codecCtx, rawFrame);
                if (res == 0) {
                    int64_t pts = rawFrame->best_effort_timestamp;
                    if (pts == AV_NOPTS_VALUE) pts = rawFrame->pts;
                    double framePts = (pts != AV_NOPTS_VALUE) ? (pts * av_q2d(timeBase)) : sourceTime;
                    currentPts = framePts;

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
                    lastDecodedImage = img.copy();
                    lastDecodedPts = framePts;

                    // If this frame reached our target source timestamp:
                    if (framePts >= sourceTime - (frameDuration * 0.5)) {
                        return lastDecodedImage;
                    }
                } else if (res == AVERROR(EAGAIN)) {
                    if (av_read_frame(formatCtx, packet) >= 0) {
                        if (packet->stream_index == videoStreamIdx) {
                            avcodec_send_packet(codecCtx, packet);
                        }
                        av_packet_unref(packet);
                    } else {
                        avcodec_send_packet(codecCtx, nullptr);
                        if (res != 0) break;
                    }
                } else {
                    break;
                }
            }

            if (!lastDecodedImage.isNull()) return lastDecodedImage;
            return QImage();
        }
    };

    // Dedicated high-precision audio stream decoder for export with atempo speed stretching
    struct AudioSourceDecoder {
        AVFormatContext *formatCtx = nullptr;
        AVCodecContext  *codecCtx = nullptr;
        SwrContext      *swrCtx = nullptr;
        AVFrame         *rawFrame = nullptr;
        AVPacket        *packet = nullptr;
        int              audioStreamIdx = -1;
        AVRational       timeBase{0, 1};
        int              sampleRate = 48000;
        double           lastDecodedPts = 0.0;
        std::deque<ExportAudioChunk> audioChunks;

        // atempo filter graph for speed-adjusted export
        AVFilterGraph   *filterGraph = nullptr;
        AVFilterContext *bufSrcCtx   = nullptr;
        AVFilterContext *bufSinkCtx  = nullptr;
        double           currentSpeed = 1.0;

        ~AudioSourceDecoder() {
            cleanup();
        }

        void cleanup() {
            audioChunks.clear();
            if (filterGraph) { avfilter_graph_free(&filterGraph); filterGraph = nullptr; }
            if (swrCtx) { swr_free(&swrCtx); swrCtx = nullptr; }
            if (rawFrame) { av_frame_free(&rawFrame); }
            if (packet) { av_packet_free(&packet); }
            if (codecCtx) { avcodec_free_context(&codecCtx); }
            if (formatCtx) { avformat_close_input(&formatCtx); }
        }

        void setupAtempoFilter(double speed) {
            if (filterGraph) {
                avfilter_graph_free(&filterGraph);
                filterGraph = nullptr;
            }
            bufSrcCtx = nullptr;
            bufSinkCtx = nullptr;
            currentSpeed = speed;

            if (std::abs(speed - 1.0) < 0.001) return;

            filterGraph = avfilter_graph_alloc();
            const AVFilter *abuffer = avfilter_get_by_name("abuffer");
            const AVFilter *abuffersink = avfilter_get_by_name("abuffersink");

            char args[512];
            snprintf(args, sizeof(args),
                     "time_base=1/48000:sample_rate=48000:sample_fmt=%s:channel_layout=0x3",
                     av_get_sample_fmt_name(AV_SAMPLE_FMT_FLT));

            avfilter_graph_create_filter(&bufSrcCtx, abuffer, "in", args, nullptr, filterGraph);
            avfilter_graph_create_filter(&bufSinkCtx, abuffersink, "out", nullptr, nullptr, filterGraph);

            QString filterSpec;
            if (speed > 2.0) {
                filterSpec = QString("atempo=2.0,atempo=%1").arg(speed / 2.0);
            } else if (speed < 0.5) {
                filterSpec = QString("atempo=0.5,atempo=%1").arg(speed / 0.5);
            } else {
                filterSpec = QString("atempo=%1").arg(speed);
            }

            AVFilterInOut *outputs = avfilter_inout_alloc();
            AVFilterInOut *inputs  = avfilter_inout_alloc();

            outputs->name       = av_strdup("in");
            outputs->filter_ctx = bufSrcCtx;
            outputs->pad_idx    = 0;
            outputs->next       = nullptr;

            inputs->name       = av_strdup("out");
            inputs->filter_ctx = bufSinkCtx;
            inputs->pad_idx    = 0;
            inputs->next       = nullptr;

            avfilter_graph_parse_ptr(filterGraph, filterSpec.toUtf8().constData(), &inputs, &outputs, nullptr);
            avfilter_graph_config(filterGraph, nullptr);

            avfilter_inout_free(&inputs);
            avfilter_inout_free(&outputs);
        }

        void getAudioSamples(double sourcePtsSec, int numFrames, float *outStereo, double speed = 1.0) {
            int neededFloats = numFrames * 2;
            std::fill(outStereo, outStereo + neededFloats, 0.0f);

            if (!formatCtx || !codecCtx || !swrCtx) return;

            double requestStartPts = sourcePtsSec;
            double requestEndPts = sourcePtsSec + (static_cast<double>(numFrames) / 48000.0);

            bool needsSeek = false;
            if (audioChunks.empty()) {
                needsSeek = true;
            } else {
                double bufferStart = audioChunks.front().pts;
                double bufferEnd = audioChunks.back().pts + audioChunks.back().duration;
                if (requestStartPts < bufferStart - 0.05 || requestStartPts > bufferEnd + 0.15) {
                    needsSeek = true;
                }
            }

            if (needsSeek) {
                audioChunks.clear();
                int64_t targetPts = static_cast<int64_t>(requestStartPts / av_q2d(timeBase));
                if (av_seek_frame(formatCtx, audioStreamIdx, targetPts, AVSEEK_FLAG_BACKWARD) < 0) {
                    av_seek_frame(formatCtx, -1, static_cast<int64_t>(requestStartPts * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD);
                }
                avcodec_flush_buffers(codecCtx);
                lastDecodedPts = requestStartPts;
            }

            int attempts = 150;
            while (attempts-- > 0) {
                if (!audioChunks.empty() && (audioChunks.back().pts + audioChunks.back().duration >= requestEndPts)) {
                    break;
                }

                int res = avcodec_receive_frame(codecCtx, rawFrame);
                if (res == 0) {
                    int64_t pts = rawFrame->best_effort_timestamp;
                    if (pts == AV_NOPTS_VALUE) pts = rawFrame->pts;
                    double framePts = (pts != AV_NOPTS_VALUE) ? (pts * av_q2d(timeBase)) : lastDecodedPts;

                    int inRate = sampleRate > 0 ? sampleRate : 48000;
                    int outSamplesEstimate = av_rescale_rnd(
                        swr_get_delay(swrCtx, 48000) + rawFrame->nb_samples,
                        48000,
                        inRate,
                        AV_ROUND_UP
                    );

                    std::vector<float> resampled(outSamplesEstimate * 2 + 1024, 0.0f);
                    uint8_t *outPlanes[2] = { reinterpret_cast<uint8_t*>(resampled.data()), nullptr };

                    int convertedCount = swr_convert(
                        swrCtx,
                        outPlanes,
                        outSamplesEstimate,
                        const_cast<const uint8_t**>(rawFrame->extended_data),
                        rawFrame->nb_samples
                    );

                    if (convertedCount > 0) {
                        resampled.resize(convertedCount * 2);
                        double chunkDur = static_cast<double>(convertedCount) / 48000.0;
                        audioChunks.push_back({std::move(resampled), framePts, chunkDur});
                        lastDecodedPts = framePts + chunkDur;
                    }
                } else if (res == AVERROR(EAGAIN)) {
                    if (av_read_frame(formatCtx, packet) >= 0) {
                        if (packet->stream_index == audioStreamIdx) {
                            avcodec_send_packet(codecCtx, packet);
                        }
                        av_packet_unref(packet);
                    } else {
                        break;
                    }
                } else {
                    break;
                }
            }

            if (std::abs(speed - 1.0) >= 0.001) {
                if (!filterGraph || std::abs(currentSpeed - speed) >= 0.001 || needsSeek) {
                    setupAtempoFilter(speed);
                }

                int framesToFeed = static_cast<int>(numFrames * speed) + 2048;
                std::vector<float> inBuf(framesToFeed * 2, 0.0f);

                for (int i = 0; i < framesToFeed; ++i) {
                    double samplePts = requestStartPts + (static_cast<double>(i) / 48000.0);
                    for (const auto &chunk : audioChunks) {
                        if (samplePts >= chunk.pts && samplePts < chunk.pts + chunk.duration) {
                            int sampleIdx = static_cast<int>((samplePts - chunk.pts) * 48000.0 + 0.5);
                            if (sampleIdx >= 0 && (sampleIdx * 2 + 1) < static_cast<int>(chunk.samples.size())) {
                                inBuf[i * 2]     = chunk.samples[sampleIdx * 2];
                                inBuf[i * 2 + 1] = chunk.samples[sampleIdx * 2 + 1];
                            }
                            break;
                        }
                    }
                }

                AVFrame *inFrame = av_frame_alloc();
                inFrame->nb_samples = framesToFeed;
                inFrame->format = AV_SAMPLE_FMT_FLT;
                av_channel_layout_default(&inFrame->ch_layout, 2);
                inFrame->sample_rate = 48000;
                av_frame_get_buffer(inFrame, 0);
                memcpy(inFrame->extended_data[0], inBuf.data(), framesToFeed * 2 * sizeof(float));

                if (av_buffersrc_add_frame(bufSrcCtx, inFrame) >= 0) {
                    AVFrame *outFrame = av_frame_alloc();
                    int pulled = 0;
                    while (pulled < numFrames && av_buffersink_get_frame(bufSinkCtx, outFrame) >= 0) {
                        int toCopy = std::min(outFrame->nb_samples, numFrames - pulled);
                        memcpy(outStereo + pulled * 2, outFrame->extended_data[0], toCopy * 2 * sizeof(float));
                        pulled += toCopy;
                        av_frame_unref(outFrame);
                    }
                    av_frame_free(&outFrame);
                }
                av_frame_free(&inFrame);
            } else {
                for (int i = 0; i < numFrames; ++i) {
                    double samplePts = requestStartPts + (static_cast<double>(i) / 48000.0);
                    for (const auto &chunk : audioChunks) {
                        if (samplePts >= chunk.pts && samplePts < chunk.pts + chunk.duration) {
                            int sampleIdx = static_cast<int>((samplePts - chunk.pts) * 48000.0 + 0.5);
                            if (sampleIdx >= 0 && (sampleIdx * 2 + 1) < static_cast<int>(chunk.samples.size())) {
                                outStereo[i * 2]     = chunk.samples[sampleIdx * 2];
                                outStereo[i * 2 + 1] = chunk.samples[sampleIdx * 2 + 1];
                            }
                            break;
                        }
                    }
                }
            }

            while (!audioChunks.empty() && (audioChunks.front().pts + audioChunks.front().duration < requestStartPts - 0.2)) {
                audioChunks.pop_front();
            }
        }
    };

    std::map<QString, std::unique_ptr<VideoSourceDecoder>> videoDecoders;
    std::map<QString, std::unique_ptr<AudioSourceDecoder>> audioDecoders;

    auto getVideoDecoder = [&](const QString &path) -> VideoSourceDecoder* {
        if (videoDecoders.find(path) != videoDecoders.end()) {
            return videoDecoders[path].get();
        }
        auto dec = std::make_unique<VideoSourceDecoder>();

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
                dec->frameDuration = 1.0 / 30.0;
                auto *ptr = dec.get();
                videoDecoders[path] = std::move(dec);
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

        if (dec->videoStreamIdx != -1) {
            AVStream *st = dec->formatCtx->streams[dec->videoStreamIdx];
            dec->timeBase = st->time_base;
            if (st->avg_frame_rate.num > 0 && st->avg_frame_rate.den > 0) {
                dec->fps = av_q2d(st->avg_frame_rate);
            } else if (st->r_frame_rate.num > 0 && st->r_frame_rate.den > 0) {
                dec->fps = av_q2d(st->r_frame_rate);
            } else {
                dec->fps = 30.0;
            }
            dec->frameDuration = (dec->fps > 0.0) ? (1.0 / dec->fps) : (1.0 / 30.0);

            if (st->duration != AV_NOPTS_VALUE) {
                dec->duration = st->duration * av_q2d(st->time_base);
            } else if (dec->formatCtx->duration != AV_NOPTS_VALUE) {
                dec->duration = static_cast<double>(dec->formatCtx->duration) / AV_TIME_BASE;
            }

            const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
            if (codec) {
                dec->codecCtx = avcodec_alloc_context3(codec);
                if (dec->codecCtx) {
                    avcodec_parameters_to_context(dec->codecCtx, st->codecpar);
                    dec->codecCtx->thread_count = 0;
                    if (avcodec_open2(dec->codecCtx, codec, nullptr) >= 0) {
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
                    }
                }
            }
        }

        auto *ptr = dec.get();
        videoDecoders[path] = std::move(dec);
        return ptr;
    };

    auto getAudioDecoder = [&](const QString &path) -> AudioSourceDecoder* {
        if (audioDecoders.find(path) != audioDecoders.end()) {
            return audioDecoders[path].get();
        }
        auto dec = std::make_unique<AudioSourceDecoder>();

        if (avformat_open_input(&dec->formatCtx, path.toUtf8().constData(), nullptr, nullptr) != 0) {
            return nullptr;
        }
        if (avformat_find_stream_info(dec->formatCtx, nullptr) < 0) {
            return nullptr;
        }

        for (unsigned int i = 0; i < dec->formatCtx->nb_streams; ++i) {
            if (dec->formatCtx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
                dec->audioStreamIdx = static_cast<int>(i);
                break;
            }
        }

        if (dec->audioStreamIdx != -1) {
            AVStream *aSt = dec->formatCtx->streams[dec->audioStreamIdx];
            dec->timeBase = aSt->time_base;
            const AVCodec *aCodec = avcodec_find_decoder(aSt->codecpar->codec_id);
            if (aCodec) {
                dec->codecCtx = avcodec_alloc_context3(aCodec);
                if (dec->codecCtx) {
                    avcodec_parameters_to_context(dec->codecCtx, aSt->codecpar);
                    if (avcodec_open2(dec->codecCtx, aCodec, nullptr) >= 0) {
                        dec->sampleRate = dec->codecCtx->sample_rate;
                        dec->rawFrame = av_frame_alloc();
                        dec->packet = av_packet_alloc();

                        AVChannelLayout outLayout;
                        av_channel_layout_default(&outLayout, 2);

                        swr_alloc_set_opts2(
                            &dec->swrCtx,
                            &outLayout,
                            AV_SAMPLE_FMT_FLT,
                            48000,
                            &dec->codecCtx->ch_layout,
                            dec->codecCtx->sample_fmt,
                            dec->codecCtx->sample_rate,
                            0,
                            nullptr
                        );
                        if (dec->swrCtx) {
                            swr_init(dec->swrCtx);
                        }
                    }
                }
            }
        }

        auto *ptr = dec.get();
        audioDecoders[path] = std::move(dec);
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

    // 3. Configure Video Encoder Context
    encoderCtx = avcodec_alloc_context3(encoder);
    encoderCtx->bit_rate = settings.bitrate;
    encoderCtx->width = settings.width;
    encoderCtx->height = settings.height;

    // Use a high-resolution time_base that handles fractional framerates (29.97, 23.976, etc.)
    // exactly. {1001, 30000} → 29.97fps, {1001, 24000} → 23.976fps, etc.
    // For integer FPS we use {1, fps} which is exact.
    // We normalise to a 90 kHz clock (MPEG standard) to keep PTS values unambiguous.
    encoderCtx->time_base = {1, 90000};
    encoderCtx->framerate = av_d2q(settings.fps, 1001);   // exact rational, e.g. 30000/1001

    encoderCtx->gop_size  = std::max(1, static_cast<int>(std::round(settings.fps * 2)));
    encoderCtx->max_b_frames = 0; // Disable B-frames: they reorder DTS/PTS and require
                                  // strict monotonic PTS we cannot guarantee when compositing.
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
    videoStream->time_base = encoderCtx->time_base; // muxer may override in avformat_write_header; rescale always uses videoStream->time_base after that point
    avcodec_parameters_from_context(videoStream->codecpar, encoderCtx);

    // 4b. Configure Audio Encoder and Stream
    bool hasAudioClips = false;
    if (settings.exportAudio) {
        for (const auto &c : clips) {
            if (c.isAudio) { hasAudioClips = true; break; }
        }
    }

    AVCodecContext *audioEncoderCtx = nullptr;
    AVStream       *audioStream = nullptr;
    AVFrame        *audioFrame = nullptr;
    SwrContext     *audioSwrCtx = nullptr;

    if (hasAudioClips) {
        enum AVCodecID audioCodecId = (settings.videoCodec == AV_CODEC_ID_VP9) ? AV_CODEC_ID_OPUS : AV_CODEC_ID_AAC;
        const AVCodec *audioEncoder = avcodec_find_encoder(audioCodecId);
        if (!audioEncoder) audioEncoder = avcodec_find_encoder(AV_CODEC_ID_AAC);

        if (audioEncoder) {
            audioEncoderCtx = avcodec_alloc_context3(audioEncoder);
            audioEncoderCtx->sample_rate = 48000;
            av_channel_layout_default(&audioEncoderCtx->ch_layout, 2);
            audioEncoderCtx->sample_fmt = AV_SAMPLE_FMT_FLTP;
            audioEncoderCtx->bit_rate = settings.audioBitrate; // Use user-specified bitrate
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

                    AVChannelLayout inLayout;
                    av_channel_layout_default(&inLayout, 2);
                    swr_alloc_set_opts2(&audioSwrCtx, &audioEncoderCtx->ch_layout, audioEncoderCtx->sample_fmt, 48000, &inLayout, AV_SAMPLE_FMT_FLT, 48000, 0, nullptr);
                    if (audioSwrCtx) swr_init(audioSwrCtx);
                }
            }
        }
    }

    // 5. Open output file for writing
    if (!(outFormatCtx->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&outFormatCtx->pb, settings.outputPath.toUtf8().constData(), AVIO_FLAG_WRITE) < 0) {
            if (audioEncoderCtx) avcodec_free_context(&audioEncoderCtx);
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
        if (audioEncoderCtx) avcodec_free_context(&audioEncoderCtx);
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

    // Audio mixing state
    int64_t audioSamplesWritten = 0;
    int audioFrameSize = (audioFrame && audioEncoderCtx && audioEncoderCtx->frame_size > 0) ? audioEncoderCtx->frame_size : 1024;
    std::vector<float> audioMixBuffer(audioFrameSize * 2, 0.0f);
    std::vector<float> clipAudioBuffer(audioFrameSize * 2, 0.0f);

    // Frame PTS step in the 90 kHz clock: how many ticks each frame advances.
    // Using integer math here avoids float accumulation drift over thousands of frames.
    const int64_t frameDurationPts = static_cast<int64_t>(std::round(90000.0 / settings.fps));

    // 7. Timeline Multi-Layer Render Loop (Video + Interleaved Audio)
    for (int frameIdx = 0; frameIdx < totalFrames; ++frameIdx) {
        if (m_cancelRequested.load()) {
            break;
        }

        // Compute exact timeline time for this frame index
        const double t = settings.startTimelineSec + (static_cast<double>(frameIdx) / settings.fps);

        // --- A. Render Interleaved Audio Packets up to current video timestamp ---
        if (audioEncoderCtx && audioStream && audioFrame && audioSwrCtx) {
            int64_t targetAudioSamples = static_cast<int64_t>((frameIdx + 1) * (48000.0 / settings.fps));
            while (audioSamplesWritten < targetAudioSamples) {
                std::fill(audioMixBuffer.begin(), audioMixBuffer.end(), 0.0f);
                double tAudio = settings.startTimelineSec + (static_cast<double>(audioSamplesWritten) / 48000.0);
                double durationChunk = static_cast<double>(audioFrameSize) / 48000.0;

                // Check Solo track
                bool hasSolo = false;
                for (const auto &tr : tracks) {
                    if (tr.isSolo && tr.isAudio) { hasSolo = true; break; }
                }

                for (const auto &c : clips) {
                    if (!c.isAudio) continue;
                    if (c.trackIndex < 0 || c.trackIndex >= tracks.size()) continue;
                    if (tracks[c.trackIndex].isMuted) continue;
                    if (hasSolo && !tracks[c.trackIndex].isSolo) continue;

                    double clipStart = c.startTimeSec;
                    double clipEnd = c.startTimeSec + c.durationSec;

                    if (tAudio + durationChunk > clipStart && tAudio < clipEnd) {
                        AudioSourceDecoder *dec = getAudioDecoder(c.filePath);
                        if (!dec) continue;

                        double sourceOffset = c.mediaStartOffsetSec + (std::max(0.0, tAudio - clipStart) * c.speedMultiplier);
                        dec->getAudioSamples(sourceOffset, audioFrameSize, clipAudioBuffer.data(), c.speedMultiplier);

                        double gain = std::pow(10.0, c.volumeDb / 20.0);
                        float panL = (c.pan > 0) ? (1.0f - static_cast<float>(c.pan)) : 1.0f;
                        float panR = (c.pan < 0) ? (1.0f + static_cast<float>(c.pan)) : 1.0f;

                        for (int i = 0; i < audioFrameSize; ++i) {
                            double sampleTimelineSec = tAudio + (static_cast<double>(i) / 48000.0);
                            if (sampleTimelineSec >= clipStart && sampleTimelineSec < clipEnd) {
                                audioMixBuffer[i * 2]     += clipAudioBuffer[i * 2]     * static_cast<float>(gain) * panL;
                                audioMixBuffer[i * 2 + 1] += clipAudioBuffer[i * 2 + 1] * static_cast<float>(gain) * panR;
                            }
                        }
                    }
                }

                // Clamp audio mix
                for (int i = 0; i < audioFrameSize * 2; ++i) {
                    audioMixBuffer[i] = std::clamp(audioMixBuffer[i], -1.0f, 1.0f);
                }

                // Convert interleaved float to planar FLTP audioFrame
                av_frame_make_writable(audioFrame);
                const uint8_t *inPlanes[2] = { reinterpret_cast<const uint8_t*>(audioMixBuffer.data()), nullptr };
                swr_convert(audioSwrCtx, audioFrame->data, audioFrame->nb_samples, inPlanes, audioFrameSize);

                audioFrame->pts = audioSamplesWritten;

                if (avcodec_send_frame(audioEncoderCtx, audioFrame) >= 0) {
                    while (avcodec_receive_packet(audioEncoderCtx, outPacket) == 0) {
                        av_packet_rescale_ts(outPacket, audioEncoderCtx->time_base, audioStream->time_base);
                        outPacket->stream_index = audioStream->index;
                        av_interleaved_write_frame(outFormatCtx, outPacket);
                        av_packet_unref(outPacket);
                    }
                }

                audioSamplesWritten += audioFrameSize;
            }
        }

        // --- B. Render Video Frame Canvas ---
        QImage canvas(settings.width, settings.height, QImage::Format_RGBA8888);
        canvas.fill(Qt::black);

        for (int tr = static_cast<int>(tracks.size()) - 1; tr >= 0; --tr) {
            if (tracks[tr].isAudio || tracks[tr].isMuted) continue;

            for (const auto &c : clips) {
                if (c.trackIndex == tr && t >= c.startTimeSec && t < c.startTimeSec + c.durationSec) {
                    VideoSourceDecoder *dec = getVideoDecoder(c.filePath);
                    if (!dec) continue;

                    TimelineClip interpClip = c;
                    double localTime = t - c.startTimeSec;

                    // 1. Keyframe interpolation
                    if (c.hasKeyframes && !c.keyframes.empty()) {
                        if (c.keyframes.size() == 1 || localTime <= c.keyframes.front().timeOffsetSec) {
                            const auto &kf = c.keyframes.front();
                            interpClip.posX = kf.posX; interpClip.posY = kf.posY;
                            interpClip.scale = kf.scale; interpClip.rotation = kf.rotation;
                            interpClip.opacity = kf.opacity; interpClip.volumeDb = kf.volumeDb;
                        } else if (localTime >= c.keyframes.back().timeOffsetSec) {
                            const auto &kf = c.keyframes.back();
                            interpClip.posX = kf.posX; interpClip.posY = kf.posY;
                            interpClip.scale = kf.scale; interpClip.rotation = kf.rotation;
                            interpClip.opacity = kf.opacity; interpClip.volumeDb = kf.volumeDb;
                        } else {
                            for (size_t i = 0; i < c.keyframes.size() - 1; ++i) {
                                const auto &k0 = c.keyframes[i]; const auto &k1 = c.keyframes[i + 1];
                                if (localTime >= k0.timeOffsetSec && localTime <= k1.timeOffsetSec) {
                                    double span = k1.timeOffsetSec - k0.timeOffsetSec;
                                    double factor = (span > 1e-5) ? ((localTime - k0.timeOffsetSec) / span) : 0.0;
                                    double smoothT = factor * factor * (3.0 - 2.0 * factor);
                                    interpClip.posX = k0.posX + (k1.posX - k0.posX) * smoothT;
                                    interpClip.posY = k0.posY + (k1.posY - k0.posY) * smoothT;
                                    interpClip.scale = k0.scale + (k1.scale - k0.scale) * smoothT;
                                    interpClip.rotation = k0.rotation + (k1.rotation - k0.rotation) * smoothT;
                                    interpClip.opacity = k0.opacity + (k1.opacity - k0.opacity) * smoothT;
                                    break;
                                }
                            }
                        }
                    }

                    // 2. Transitions
                    double transitionOpacity = 1.0;
                    if (c.fadeInDurationSec > 0.0 && localTime < c.fadeInDurationSec) {
                        double progress = std::clamp(localTime / c.fadeInDurationSec, 0.0, 1.0);
                        if (c.fadeInType == TransitionType::CrossDissolve || c.fadeInType == TransitionType::DipToBlack) transitionOpacity *= progress;
                        else if (c.fadeInType == TransitionType::DipToWhite) { transitionOpacity *= progress; interpClip.exposure = std::clamp(interpClip.exposure + (1.0 - progress) * 1.5, -1.0, 1.0); }
                    }
                    if (c.fadeOutDurationSec > 0.0 && localTime > (c.durationSec - c.fadeOutDurationSec)) {
                        double remainingSec = c.durationSec - localTime;
                        double progress = std::clamp(remainingSec / c.fadeOutDurationSec, 0.0, 1.0);
                        if (c.fadeOutType == TransitionType::CrossDissolve || c.fadeOutType == TransitionType::DipToBlack) transitionOpacity *= progress;
                        else if (c.fadeOutType == TransitionType::DipToWhite) { transitionOpacity *= progress; interpClip.exposure = std::clamp(interpClip.exposure + (1.0 - progress) * 1.5, -1.0, 1.0); }
                    }
                    interpClip.opacity *= transitionOpacity;

                    // 3. Extract decoded frame with PTS tracking
                    double clipProgress = localTime / std::max(0.001, c.durationSec);
                    if (c.isReversed) clipProgress = 1.0 - clipProgress;
                    double sourceTime = c.mediaStartOffsetSec + clipProgress * (c.durationSec * c.speedMultiplier);

                    QImage clipFrame = dec->getFrameAt(sourceTime);
                    if (clipFrame.isNull()) continue;

                    // 4. Primary Color Grading & Exposure
                    if (std::abs(interpClip.exposure) > 0.01 || std::abs(interpClip.contrast - 1.0) > 0.01 ||
                        std::abs(interpClip.saturation - 1.0) > 0.01 || std::abs(interpClip.temperature) > 0.01 ||
                        std::abs(interpClip.tint) > 0.01) {

                        QImage gradedImg = clipFrame.copy();
                        float expFactor = std::pow(2.0f, static_cast<float>(interpClip.exposure));
                        float contrast = static_cast<float>(interpClip.contrast);
                        float sat = static_cast<float>(interpClip.saturation);
                        float tempR = 1.0f + static_cast<float>(interpClip.temperature) * 0.3f;
                        float tempB = 1.0f - static_cast<float>(interpClip.temperature) * 0.3f;
                        float tintG = 1.0f - static_cast<float>(interpClip.tint) * 0.3f;
                        float tintM = 1.0f + static_cast<float>(interpClip.tint) * 0.3f;

                        for (int y = 0; y < gradedImg.height(); ++y) {
                            uchar *scanline = gradedImg.scanLine(y);
                            for (int x = 0; x < gradedImg.width(); ++x) {
                                int offset = x * 4;
                                float r = scanline[offset]     / 255.0f;
                                float g = scanline[offset + 1] / 255.0f;
                                float b = scanline[offset + 2] / 255.0f;

                                // Exposure
                                r *= expFactor; g *= expFactor; b *= expFactor;

                                // Temperature / Tint
                                r *= tempR; g *= tintG; b *= (tempB * tintM);

                                // Contrast
                                r = (r - 0.5f) * contrast + 0.5f;
                                g = (g - 0.5f) * contrast + 0.5f;
                                b = (b - 0.5f) * contrast + 0.5f;

                                // Rec.709 Saturation
                                float luma = 0.2126f * r + 0.7152f * g + 0.0722f * b;
                                r = luma + sat * (r - luma);
                                g = luma + sat * (g - luma);
                                b = luma + sat * (b - luma);

                                scanline[offset]     = static_cast<uchar>(std::clamp(r * 255.0f, 0.0f, 255.0f));
                                scanline[offset + 1] = static_cast<uchar>(std::clamp(g * 255.0f, 0.0f, 255.0f));
                                scanline[offset + 2] = static_cast<uchar>(std::clamp(b * 255.0f, 0.0f, 255.0f));
                            }
                        }
                        clipFrame = gradedImg;
                    }

                    // 5. Transform & Composite onto timeline canvas
                    QPainter painter(&canvas);
                    painter.setRenderHint(QPainter::Antialiasing);
                    painter.setRenderHint(QPainter::SmoothPixmapTransform);

                    double baseW = settings.width;
                    double baseH = settings.height;
                    float targetAspect = static_cast<float>(settings.width) / static_cast<float>(settings.height);
                    float clipAspect = static_cast<float>(clipFrame.width()) / static_cast<float>(clipFrame.height());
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
            swsCtx = sws_getContext(settings.width, settings.height, AV_PIX_FMT_RGBA, settings.width, settings.height, AV_PIX_FMT_YUV420P, SWS_BICUBIC, nullptr, nullptr, nullptr);
        }
        const uint8_t *srcData[4] = { canvas.constBits(), nullptr, nullptr, nullptr };
        int srcLinesize[4] = { static_cast<int>(canvas.bytesPerLine()), 0, 0, 0 };
        sws_scale(swsCtx, srcData, srcLinesize, 0, settings.height, yuvFrame->data, yuvFrame->linesize);

        yuvFrame->pts = static_cast<int64_t>(frameIdx) * frameDurationPts;

        // Encode Video Frame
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

    // 8. Flush Video Encoder
    avcodec_send_frame(encoderCtx, nullptr);
    while (avcodec_receive_packet(encoderCtx, outPacket) == 0) {
        av_packet_rescale_ts(outPacket, encoderCtx->time_base, videoStream->time_base);
        outPacket->stream_index = videoStream->index;
        av_interleaved_write_frame(outFormatCtx, outPacket);
        av_packet_unref(outPacket);
    }

    // 8b. Flush Audio Encoder
    if (audioEncoderCtx && audioStream) {
        avcodec_send_frame(audioEncoderCtx, nullptr);
        while (avcodec_receive_packet(audioEncoderCtx, outPacket) == 0) {
            av_packet_rescale_ts(outPacket, audioEncoderCtx->time_base, audioStream->time_base);
            outPacket->stream_index = audioStream->index;
            av_interleaved_write_frame(outFormatCtx, outPacket);
            av_packet_unref(outPacket);
        }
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

    videoDecoders.clear();
    audioDecoders.clear();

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
