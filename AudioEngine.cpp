#include "AudioEngine.h"
#include <QDebug>
#include <algorithm>
#include <cmath>

AudioSourceContext::~AudioSourceContext() {
    cleanup();
}

void AudioSourceContext::cleanup() {
    decodedChunks.clear();
    if (filterGraph) { avfilter_graph_free(&filterGraph); filterGraph = nullptr; }
    if (swrCtx) {
        swr_free(&swrCtx);
        swrCtx = nullptr;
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
    audioStreamIdx = -1;
    lastDecodedPts = 0.0;
}

void AudioSourceContext::setupAtempoFilter(double speed) {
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

void AudioSourceContext::getSamples(double sourceTimeSec, int numFrames, float *outStereo, double speed) {
    int neededFloats = numFrames * 2;
    std::fill(outStereo, outStereo + neededFloats, 0.0f);

    if (!formatCtx || !codecCtx || !swrCtx) return;

    double requestStartPts = sourceTimeSec;
    double requestEndPts = sourceTimeSec + (static_cast<double>(numFrames) / 48000.0);

    // 1. Check if decodedChunks covers the requested PTS range
    bool needsSeek = false;
    if (decodedChunks.empty()) {
        needsSeek = true;
    } else {
        double bufferStart = decodedChunks.front().pts;
        double bufferEnd = decodedChunks.back().pts + decodedChunks.back().duration;
        if (requestStartPts < bufferStart - 0.05 || requestStartPts > bufferEnd + 0.15) {
            needsSeek = true;
        }
    }

    if (needsSeek) {
        decodedChunks.clear();
        int64_t targetPts = static_cast<int64_t>(requestStartPts / av_q2d(timeBase));
        if (av_seek_frame(formatCtx, audioStreamIdx, targetPts, AVSEEK_FLAG_BACKWARD) < 0) {
            av_seek_frame(formatCtx, -1, static_cast<int64_t>(requestStartPts * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD);
        }
        avcodec_flush_buffers(codecCtx);
        lastDecodedPts = requestStartPts;
    }

    // 2. Decode packets until decodedChunks covers through requestEndPts
    int attempts = 150;
    while (attempts-- > 0) {
        if (!decodedChunks.empty() && (decodedChunks.back().pts + decodedChunks.back().duration >= requestEndPts)) {
            break;
        }

        int res = avcodec_receive_frame(codecCtx, rawFrame);
        if (res == 0) {
            int64_t pts = rawFrame->best_effort_timestamp;
            if (pts == AV_NOPTS_VALUE) pts = rawFrame->pts;
            double framePts = (pts != AV_NOPTS_VALUE) ? (pts * av_q2d(timeBase)) : lastDecodedPts;

            int inSampleRate = sampleRate > 0 ? sampleRate : 48000;
            int outSamplesEstimate = av_rescale_rnd(
                swr_get_delay(swrCtx, 48000) + rawFrame->nb_samples,
                48000,
                inSampleRate,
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
                decodedChunks.push_back({std::move(resampled), framePts, chunkDur, ""});
                lastDecodedPts = framePts + chunkDur;
            }
        } else if (res == AVERROR(EAGAIN)) {
            if (av_read_frame(formatCtx, packet) >= 0) {
                if (packet->stream_index == audioStreamIdx) {
                    avcodec_send_packet(codecCtx, packet);
                }
                av_packet_unref(packet);
            } else {
                break; // EOF
            }
        } else {
            break;
        }
    }

    // 3. Extract exact PTS-stamped samples into output buffer
    if (std::abs(speed - 1.0) >= 0.001) {
        if (!filterGraph || std::abs(currentSpeed - speed) >= 0.001 || needsSeek) {
            setupAtempoFilter(speed);
        }

        int framesToFeed = static_cast<int>(numFrames * speed) + 2048; // enough to satisfy atempo
        std::vector<float> inBuf(framesToFeed * 2, 0.0f);
        
        for (int i = 0; i < framesToFeed; ++i) {
            double samplePts = requestStartPts + (static_cast<double>(i) / 48000.0);
            for (const auto &chunk : decodedChunks) {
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

        AVFrame *frame = av_frame_alloc();
        frame->nb_samples = framesToFeed;
        frame->format = AV_SAMPLE_FMT_FLT;
        av_channel_layout_default(&frame->ch_layout, 2);
        frame->sample_rate = 48000;
        av_frame_get_buffer(frame, 0);
        memcpy(frame->extended_data[0], inBuf.data(), framesToFeed * 2 * sizeof(float));

        if (av_buffersrc_add_frame(bufSrcCtx, frame) >= 0) {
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
        av_frame_free(&frame);
        
    } else {
        for (int i = 0; i < numFrames; ++i) {
            double samplePts = requestStartPts + (static_cast<double>(i) / 48000.0);
            for (const auto &chunk : decodedChunks) {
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

    // 4. Prune expired chunks (older than 0.2s before requestStartPts)
    while (!decodedChunks.empty() && (decodedChunks.front().pts + decodedChunks.front().duration < requestStartPts - 0.2)) {
        decodedChunks.pop_front();
    }
}

AudioEngine::AudioEngine(QObject *parent)
    : QIODevice(parent)
{
    open(QIODevice::ReadOnly);

    m_audioFormat.setSampleRate(48000);
    m_audioFormat.setChannelCount(2);
    m_audioFormat.setSampleFormat(QAudioFormat::Float);

    QAudioDevice defaultDevice = QMediaDevices::defaultAudioOutput();
    if (!defaultDevice.isNull()) {
        m_audioSink = std::make_unique<QAudioSink>(defaultDevice, m_audioFormat, this);
        m_audioSink->setBufferSize(48000 * 2 * sizeof(float) / 4); // ~250ms buffer
        m_audioSink->start(this);
    }
}

AudioEngine::~AudioEngine() {
    pausePlayback();
    if (m_audioSink) {
        m_audioSink->stop();
    }
    close();
    m_contexts.clear();
}

bool AudioEngine::hasAudioStream(const QString &filePath) {
    std::lock_guard<std::mutex> lock(m_mutex);
    AudioSourceContext *ctx = getOrCreateContext(filePath);
    return (ctx != nullptr && ctx->audioStreamIdx != -1);
}

bool AudioEngine::getAudioInfo(const QString &filePath, double &duration, int &sampleRate, int &channels) {
    std::lock_guard<std::mutex> lock(m_mutex);
    AudioSourceContext *ctx = getOrCreateContext(filePath);
    if (!ctx || ctx->audioStreamIdx == -1) return false;

    duration = ctx->duration;
    sampleRate = ctx->sampleRate;
    channels = ctx->channels;
    return true;
}

AudioSourceContext* AudioEngine::getOrCreateContext(const QString &filePath) {
    if (filePath.isEmpty()) return nullptr;

    if (m_contexts.find(filePath) != m_contexts.end()) {
        return m_contexts[filePath].get();
    }

    auto ctx = std::make_shared<AudioSourceContext>();

    if (avformat_open_input(&ctx->formatCtx, filePath.toUtf8().constData(), nullptr, nullptr) != 0) {
        return nullptr;
    }

    if (avformat_find_stream_info(ctx->formatCtx, nullptr) < 0) {
        return nullptr;
    }

    ctx->audioStreamIdx = -1;
    for (unsigned int i = 0; i < ctx->formatCtx->nb_streams; ++i) {
        if (ctx->formatCtx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            ctx->audioStreamIdx = static_cast<int>(i);
            break;
        }
    }

    if (ctx->audioStreamIdx == -1) {
        return nullptr;
    }

    AVStream *stream = ctx->formatCtx->streams[ctx->audioStreamIdx];
    ctx->timeBase = stream->time_base;

    const AVCodec *codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!codec) return nullptr;

    ctx->codecCtx = avcodec_alloc_context3(codec);
    if (!ctx->codecCtx) return nullptr;

    if (avcodec_parameters_to_context(ctx->codecCtx, stream->codecpar) < 0) {
        return nullptr;
    }

    if (avcodec_open2(ctx->codecCtx, codec, nullptr) < 0) {
        return nullptr;
    }

    ctx->sampleRate = ctx->codecCtx->sample_rate;
    ctx->channels = ctx->codecCtx->ch_layout.nb_channels > 0 ? ctx->codecCtx->ch_layout.nb_channels : 2;

    if (ctx->formatCtx->duration != AV_NOPTS_VALUE) {
        ctx->duration = static_cast<double>(ctx->formatCtx->duration) / AV_TIME_BASE;
    } else if (stream->duration != AV_NOPTS_VALUE) {
        ctx->duration = static_cast<double>(stream->duration) * av_q2d(ctx->timeBase);
    } else {
        ctx->duration = 0.0;
    }

    ctx->rawFrame = av_frame_alloc();
    ctx->packet = av_packet_alloc();

    AVChannelLayout outLayout;
    av_channel_layout_default(&outLayout, 2);

    swr_alloc_set_opts2(
        &ctx->swrCtx,
        &outLayout,
        AV_SAMPLE_FMT_FLT,
        48000,
        &ctx->codecCtx->ch_layout,
        ctx->codecCtx->sample_fmt,
        ctx->codecCtx->sample_rate,
        0,
        nullptr
    );

    if (ctx->swrCtx) {
        swr_init(ctx->swrCtx);
    }

    auto *ptr = ctx.get();
    m_contexts[filePath] = ctx;
    return ptr;
}

void AudioEngine::setTimelineComposition(const QVector<TimelineClip> &clips, const QVector<TimelineTrack> &tracks) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_clips = clips;
    m_tracks = tracks;
}

void AudioEngine::startPlayback(double startTimelineSec, double speed) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_clock.start(startTimelineSec, speed);
    m_audioStreamTimeSec = startTimelineSec;
    for (auto &pair : m_contexts) {
        pair.second->decodedChunks.clear();
    }
}

void AudioEngine::pausePlayback() {
    m_clock.pause();
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto &pair : m_contexts) {
        pair.second->decodedChunks.clear();
    }
}

void AudioEngine::seekPlayback(double timelineSec) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_clock.setTime(timelineSec);
    m_audioStreamTimeSec = timelineSec;
    for (auto &pair : m_contexts) {
        pair.second->decodedChunks.clear();
    }
}

double AudioEngine::currentPlaybackTime() const {
    return m_clock.currentTime();
}

qint64 AudioEngine::readData(char *data, qint64 maxlen) {
    int totalSamples = static_cast<int>(maxlen / sizeof(float));
    int framesToRead = totalSamples / 2; // Stereo

    float *outBuffer = reinterpret_cast<float *>(data);
    std::fill(outBuffer, outBuffer + totalSamples, 0.0f);

    if (!m_clock.isPlaying() || framesToRead <= 0) {
        return maxlen;
    }

    double currentSec = m_audioStreamTimeSec.load();
    double durationChunk = static_cast<double>(framesToRead) / 48000.0;

    std::unique_lock<std::mutex> lock(m_mutex);
    auto clips = m_clips;
    auto tracks = m_tracks;
    lock.unlock();

    // Check Solo track presence
    bool hasSolo = false;
    for (const auto &t : tracks) {
        if (t.isSolo && t.isAudio) { hasSolo = true; break; }
    }

    std::vector<float> mixBufferL(framesToRead, 0.0f);
    std::vector<float> mixBufferR(framesToRead, 0.0f);
    std::vector<float> clipDecodedBuffer(framesToRead * 2, 0.0f);

    for (const auto &clip : clips) {
        if (!clip.isAudio) continue;
        if (clip.trackIndex < 0 || clip.trackIndex >= tracks.size()) continue;
        if (tracks[clip.trackIndex].isMuted) continue;
        if (hasSolo && !tracks[clip.trackIndex].isSolo) continue;

        double clipStart = clip.startTimeSec;
        double clipEnd = clip.startTimeSec + clip.durationSec;

        if (currentSec + durationChunk > clipStart && currentSec < clipEnd) {
            std::unique_lock<std::mutex> lk(m_mutex);
            AudioSourceContext *ctx = getOrCreateContext(clip.filePath);
            if (!ctx) {
                lk.unlock();
                continue;
            }

            double sourceOffset = clip.mediaStartOffsetSec + (std::max(0.0, currentSec - clipStart) * clip.speedMultiplier);
            ctx->getSamples(sourceOffset, framesToRead, clipDecodedBuffer.data(), clip.speedMultiplier);
            lk.unlock();

            double gain = std::pow(10.0, clip.volumeDb / 20.0);
            float panL = (clip.pan > 0) ? (1.0f - static_cast<float>(clip.pan)) : 1.0f;
            float panR = (clip.pan < 0) ? (1.0f + static_cast<float>(clip.pan)) : 1.0f;

            for (int i = 0; i < framesToRead; ++i) {
                double tSample = currentSec + (i / 48000.0);
                if (tSample >= clipStart && tSample < clipEnd) {
                    mixBufferL[i] += clipDecodedBuffer[i * 2]     * static_cast<float>(gain) * panL;
                    mixBufferR[i] += clipDecodedBuffer[i * 2 + 1] * static_cast<float>(gain) * panR;
                }
            }
        }
    }

    float sumSqL = 0.0f;
    float sumSqR = 0.0f;

    for (int i = 0; i < framesToRead; ++i) {
        float l = std::clamp(mixBufferL[i], -1.0f, 1.0f);
        float r = std::clamp(mixBufferR[i], -1.0f, 1.0f);

        outBuffer[i * 2]     = l;
        outBuffer[i * 2 + 1] = r;

        sumSqL += l * l;
        sumSqR += r * r;
    }

    m_audioStreamTimeSec = currentSec + durationChunk;

    // Calculate RMS dB
    float rmsL = std::sqrt(sumSqL / std::max(1, framesToRead));
    float rmsR = std::sqrt(sumSqR / std::max(1, framesToRead));

    double dbL = 20.0 * std::log10(std::max(1e-4f, rmsL));
    double dbR = 20.0 * std::log10(std::max(1e-4f, rmsR));

    emit levelsUpdated(dbL, dbR);

    return maxlen;
}
