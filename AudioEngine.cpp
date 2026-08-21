#include "AudioEngine.h"
#include <QDebug>
#include <algorithm>
#include <cmath>

AudioSourceContext::~AudioSourceContext() {
    cleanup();
}

void AudioSourceContext::cleanup() {
    sampleQueue.clear();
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
    currentPts = -1.0;
}

void AudioSourceContext::getSamples(double sourceTimeSec, int numFrames, float *outStereo) {
    int neededFloats = numFrames * 2;
    std::fill(outStereo, outStereo + neededFloats, 0.0f);

    if (!formatCtx || !codecCtx || !swrCtx) return;

    // Check if we need to seek (first read or jump > 0.3s)
    bool needsSeek = (currentPts < 0.0 || std::abs(sourceTimeSec - currentPts) > 0.3);
    if (needsSeek) {
        sampleQueue.clear();
        int64_t targetPts = static_cast<int64_t>(sourceTimeSec / av_q2d(timeBase));
        av_seek_frame(formatCtx, audioStreamIdx, targetPts, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(codecCtx);
        currentPts = sourceTimeSec;

        // Discard pre-roll frames before sourceTimeSec
        bool aligned = false;
        int seekAttempts = 60;
        while (!aligned && seekAttempts-- > 0) {
            int res = avcodec_receive_frame(codecCtx, rawFrame);
            if (res == 0) {
                int64_t fPts = rawFrame->best_effort_timestamp;
                if (fPts == AV_NOPTS_VALUE) fPts = rawFrame->pts;
                double frameStartSec = (fPts != AV_NOPTS_VALUE) ? (fPts * av_q2d(timeBase)) : sourceTimeSec;
                double frameDurSec = static_cast<double>(rawFrame->nb_samples) / (sampleRate > 0 ? sampleRate : 48000);
                double frameEndSec = frameStartSec + frameDurSec;

                if (frameEndSec < sourceTimeSec - 0.02) {
                    // Frame is completely before target, discard
                    continue;
                }

                // Resample this frame
                int outSamplesEstimate = av_rescale_rnd(
                    swr_get_delay(swrCtx, 48000) + rawFrame->nb_samples,
                    48000,
                    sampleRate > 0 ? sampleRate : 48000,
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
                    int skipSamples = 0;
                    if (sourceTimeSec > frameStartSec) {
                        skipSamples = std::clamp(static_cast<int>((sourceTimeSec - frameStartSec) * 48000.0), 0, convertedCount);
                    }
                    for (int i = skipSamples * 2; i < convertedCount * 2; ++i) {
                        sampleQueue.push_back(resampled[i]);
                    }
                    aligned = true;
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
    }

    // Decode until sampleQueue has enough frames
    int attempts = 40;
    while (sampleQueue.size() < static_cast<size_t>(neededFloats) && attempts-- > 0) {
        int res = avcodec_receive_frame(codecCtx, rawFrame);
        if (res == 0) {
            int outSamplesEstimate = av_rescale_rnd(
                swr_get_delay(swrCtx, 48000) + rawFrame->nb_samples,
                48000,
                sampleRate > 0 ? sampleRate : 48000,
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
                for (int i = 0; i < convertedCount * 2; ++i) {
                    sampleQueue.push_back(resampled[i]);
                }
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

    for (int i = 0; i < neededFloats; ++i) {
        if (!sampleQueue.empty()) {
            outStereo[i] = sampleQueue.front();
            sampleQueue.pop_front();
        } else {
            outStereo[i] = 0.0f;
        }
    }

    currentPts = sourceTimeSec + (numFrames / 48000.0);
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

void AudioEngine::startPlayback(double startTimelineSec) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_playbackStartTimelineSec = startTimelineSec;
    m_currentTimelineSec = startTimelineSec;
    m_audioBaseUSecs = m_audioSink ? m_audioSink->processedUSecs() : 0;
    for (auto &pair : m_contexts) {
        pair.second->currentPts = -1.0;
        pair.second->sampleQueue.clear();
    }
    m_isPlaying = true;
}

void AudioEngine::pausePlayback() {
    m_isPlaying = false;
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto &pair : m_contexts) {
        pair.second->sampleQueue.clear();
    }
}

void AudioEngine::seekPlayback(double timelineSec) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_playbackStartTimelineSec = timelineSec;
    m_currentTimelineSec = timelineSec;
    m_audioBaseUSecs = m_audioSink ? m_audioSink->processedUSecs() : 0;
    for (auto &pair : m_contexts) {
        pair.second->currentPts = -1.0;
        pair.second->sampleQueue.clear();
    }
}

double AudioEngine::currentPlaybackTime() const {
    if (!m_isPlaying.load()) {
        return m_currentTimelineSec.load();
    }
    if (m_audioSink) {
        qint64 processed = m_audioSink->processedUSecs() - m_audioBaseUSecs.load();
        if (processed >= 0) {
            return m_playbackStartTimelineSec.load() + (processed / 1000000.0);
        }
    }
    return m_currentTimelineSec.load();
}

qint64 AudioEngine::readData(char *data, qint64 maxlen) {
    int totalSamples = static_cast<int>(maxlen / sizeof(float));
    int framesToRead = totalSamples / 2; // Stereo

    float *outBuffer = reinterpret_cast<float *>(data);
    std::fill(outBuffer, outBuffer + totalSamples, 0.0f);

    if (!m_isPlaying.load() || framesToRead <= 0) {
        return maxlen;
    }

    double currentSec = m_currentTimelineSec.load();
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

            double sourceOffset = clip.mediaStartOffsetSec + std::max(0.0, currentSec - clipStart);
            ctx->getSamples(sourceOffset, framesToRead, clipDecodedBuffer.data());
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

    m_currentTimelineSec = currentSec + durationChunk;

    // Calculate RMS dB
    float rmsL = std::sqrt(sumSqL / std::max(1, framesToRead));
    float rmsR = std::sqrt(sumSqR / std::max(1, framesToRead));

    double dbL = 20.0 * std::log10(std::max(1e-4f, rmsL));
    double dbR = 20.0 * std::log10(std::max(1e-4f, rmsR));

    emit levelsUpdated(dbL, dbR);

    return maxlen;
}
