#include "MediaPoolWidget.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QMenu>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QUrl>
#include <QFileInfo>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QDesktopServices>
#include <QProcess>
#include <QImageReader>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QApplication>
#include <cmath>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
}

// -----------------------------------------------------------------------------
// MediaPoolListWidget Implementation
// -----------------------------------------------------------------------------
MediaPoolListWidget::MediaPoolListWidget(QWidget *parent)
    : QListWidget(parent)
{
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    viewport()->setAcceptDrops(true);
}

void MediaPoolListWidget::dragEnterEvent(QDragEnterEvent *event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    } else {
        QListWidget::dragEnterEvent(event);
    }
}

void MediaPoolListWidget::dragMoveEvent(QDragMoveEvent *event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    } else {
        QListWidget::dragMoveEvent(event);
    }
}

void MediaPoolListWidget::dropEvent(QDropEvent *event) {
    if (event->mimeData()->hasUrls()) {
        QStringList paths;
        for (const auto &url : event->mimeData()->urls()) {
            QString localPath = url.toLocalFile();
            if (!localPath.isEmpty()) {
                paths.append(localPath);
            }
        }
        if (!paths.isEmpty()) {
            emit filesDropped(paths);
            event->acceptProposedAction();
            return;
        }
    }
    QListWidget::dropEvent(event);
}

QMimeData* MediaPoolListWidget::mimeData(const QList<QListWidgetItem *> &items) const {
    QMimeData *mime = new QMimeData();
    QList<QUrl> urls;
    for (const auto *item : items) {
        QString path = item->data(Qt::UserRole).toString();
        if (!path.isEmpty()) {
            urls.append(QUrl::fromLocalFile(path));
        }
    }
    mime->setUrls(urls);
    if (!urls.isEmpty()) {
        mime->setText(urls.first().toLocalFile());
    }
    return mime;
}

void MediaPoolListWidget::contextMenuEvent(QContextMenuEvent *event) {
    emit contextMenuRequested(event->globalPos());
}

// -----------------------------------------------------------------------------
// IngestionWorker Implementation (Async Background Metadata & Thumbnails)
// -----------------------------------------------------------------------------
IngestionWorker::IngestionWorker(QObject *parent)
    : QThread(parent)
{
}

void IngestionWorker::addFiles(const QStringList &filePaths) {
    QMutexLocker locker(&m_mutex);
    for (const auto &p : filePaths) {
        if (!m_queue.contains(p)) {
            m_queue.append(p);
        }
    }
    if (!isRunning()) {
        m_stopRequested = false;
        start();
    }
}

void IngestionWorker::stop() {
    m_stopRequested = true;
    wait();
}

void IngestionWorker::run() {
    int total = 0;
    int current = 0;

    while (!m_stopRequested) {
        QString nextFile;
        {
            QMutexLocker locker(&m_mutex);
            if (m_queue.isEmpty()) {
                break;
            }
            if (total == 0) total = m_queue.size() + current;
            nextFile = m_queue.takeFirst();
        }

        current++;
        emit progressUpdated(current, total);

        MediaAsset asset = processSingleFile(nextFile);
        emit assetProcessed(asset);
    }

    emit allCompleted();
}

MediaAsset IngestionWorker::processSingleFile(const QString &filePath) {
    MediaAsset asset;
    asset.filePath = filePath;
    QFileInfo info(filePath);
    asset.fileName = info.fileName();

    if (!info.exists()) {
        asset.isMissing = true;
        asset.type = MediaAssetType::Unknown;
        QPixmap offPixmap(160, 90);
        offPixmap.fill(QColor(40, 15, 15));
        QPainter p(&offPixmap);
        p.setPen(QColor(239, 68, 68));
        p.drawText(offPixmap.rect(), Qt::AlignCenter, "OFFLINE");
        asset.thumbnail = offPixmap;
        return asset;
    }

    asset.fileSizeBytes = info.size();
    QString ext = info.suffix().toLower();

    static const QStringList videoExts = {"mp4", "mov", "mkv", "avi", "webm", "m4v", "flv", "wmv"};
    static const QStringList audioExts = {"wav", "mp3", "aac", "m4a", "flac", "ogg", "aiff", "wma"};
    static const QStringList imageExts = {"png", "jpg", "jpeg", "webp", "bmp", "tiff", "tif", "gif", "ico", "svg"};

    if (videoExts.contains(ext)) {
        asset.type = MediaAssetType::Video;
        asset.thumbnail = generateVideoThumbnail(filePath);
    } else if (audioExts.contains(ext)) {
        asset.type = MediaAssetType::Audio;
        asset.thumbnail = generateAudioThumbnail(filePath);
    } else if (imageExts.contains(ext)) {
        asset.type = MediaAssetType::Image;
        asset.thumbnail = generateImageThumbnail(filePath);
    } else {
        asset.type = MediaAssetType::Unknown;
        asset.thumbnail = generateImageThumbnail(filePath);
    }

    // Inspect stream metadata with FFmpeg
    AVFormatContext *fmtCtx = nullptr;
    if (avformat_open_input(&fmtCtx, filePath.toUtf8().constData(), nullptr, nullptr) == 0) {
        if (avformat_find_stream_info(fmtCtx, nullptr) >= 0) {
            if (fmtCtx->duration != AV_NOPTS_VALUE) {
                asset.durationSec = static_cast<double>(fmtCtx->duration) / AV_TIME_BASE;
            }

            for (unsigned int i = 0; i < fmtCtx->nb_streams; ++i) {
                AVStream *st = fmtCtx->streams[i];
                if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && asset.width == 0) {
                    asset.width = st->codecpar->width;
                    asset.height = st->codecpar->height;
                    if (st->avg_frame_rate.num > 0 && st->avg_frame_rate.den > 0) {
                        asset.fps = av_q2d(st->avg_frame_rate);
                    } else if (st->r_frame_rate.num > 0 && st->r_frame_rate.den > 0) {
                        asset.fps = av_q2d(st->r_frame_rate);
                    }
                    if (asset.durationSec <= 0.0 && st->duration != AV_NOPTS_VALUE) {
                        asset.durationSec = st->duration * av_q2d(st->time_base);
                    }
                } else if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && asset.sampleRate == 0) {
                    asset.sampleRate = st->codecpar->sample_rate;
                    asset.channels = st->codecpar->ch_layout.nb_channels;
                    if (asset.durationSec <= 0.0 && st->duration != AV_NOPTS_VALUE) {
                        asset.durationSec = st->duration * av_q2d(st->time_base);
                    }
                }
            }
        }
        avformat_close_input(&fmtCtx);
    }

    if (asset.type == MediaAssetType::Image && asset.durationSec <= 0.0) {
        asset.durationSec = 5.0; // standard default image duration
    }

    return asset;
}

QPixmap IngestionWorker::generateVideoThumbnail(const QString &filePath) {
    const int targetW = 160;
    const int targetH = 90;

    AVFormatContext *fmtCtx = nullptr;
    if (avformat_open_input(&fmtCtx, filePath.toUtf8().constData(), nullptr, nullptr) != 0) {
        return generateImageThumbnail(filePath);
    }
    if (avformat_find_stream_info(fmtCtx, nullptr) < 0) {
        avformat_close_input(&fmtCtx);
        return generateImageThumbnail(filePath);
    }

    int vIdx = -1;
    for (unsigned int i = 0; i < fmtCtx->nb_streams; ++i) {
        if (fmtCtx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            vIdx = static_cast<int>(i);
            break;
        }
    }

    if (vIdx == -1) {
        avformat_close_input(&fmtCtx);
        return generateImageThumbnail(filePath);
    }

    AVStream *st = fmtCtx->streams[vIdx];
    const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec) {
        avformat_close_input(&fmtCtx);
        return generateImageThumbnail(filePath);
    }

    AVCodecContext *cCtx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(cCtx, st->codecpar);
    if (avcodec_open2(cCtx, codec, nullptr) < 0) {
        avcodec_free_context(&cCtx);
        avformat_close_input(&fmtCtx);
        return generateImageThumbnail(filePath);
    }

    // Seek ~1.0s or 10% into the file to avoid empty/black intro frame
    int64_t seekPts = static_cast<int64_t>(1.0 / av_q2d(st->time_base));
    av_seek_frame(fmtCtx, vIdx, seekPts, AVSEEK_FLAG_BACKWARD);
    avcodec_flush_buffers(cCtx);

    AVFrame *rawFrame = av_frame_alloc();
    AVFrame *rgbFrame = av_frame_alloc();
    AVPacket *pkt = av_packet_alloc();

    int bufSz = av_image_get_buffer_size(AV_PIX_FMT_RGBA, targetW, targetH, 1);
    uint8_t *buf = static_cast<uint8_t *>(av_malloc(bufSz));
    av_image_fill_arrays(rgbFrame->data, rgbFrame->linesize, buf, AV_PIX_FMT_RGBA, targetW, targetH, 1);

    SwsContext *sws = sws_getContext(
        cCtx->width, cCtx->height, cCtx->pix_fmt,
        targetW, targetH, AV_PIX_FMT_RGBA,
        SWS_BILINEAR, nullptr, nullptr, nullptr
    );

    QPixmap result;
    int attempts = 80;
    while (attempts-- > 0) {
        if (avcodec_receive_frame(cCtx, rawFrame) == 0) {
            sws_scale(sws, rawFrame->data, rawFrame->linesize, 0, cCtx->height, rgbFrame->data, rgbFrame->linesize);
            QImage img(rgbFrame->data[0], targetW, targetH, rgbFrame->linesize[0], QImage::Format_RGBA8888);
            result = QPixmap::fromImage(img);
            break;
        } else {
            if (av_read_frame(fmtCtx, pkt) >= 0) {
                if (pkt->stream_index == vIdx) {
                    avcodec_send_packet(cCtx, pkt);
                }
                av_packet_unref(pkt);
            } else {
                break;
            }
        }
    }

    sws_freeContext(sws);
    av_freep(&buf);
    av_frame_free(&rgbFrame);
    av_frame_free(&rawFrame);
    av_packet_free(&pkt);
    avcodec_free_context(&cCtx);
    avformat_close_input(&fmtCtx);

    if (result.isNull()) {
        return generateImageThumbnail(filePath);
    }
    return result;
}

QPixmap IngestionWorker::generateAudioThumbnail(const QString &filePath) {
    Q_UNUSED(filePath);
    const int w = 160;
    const int h = 90;
    QPixmap pixmap(w, h);
    pixmap.fill(QColor(18, 20, 26));

    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);

    // Stylish gradient background
    QLinearGradient bgGrad(0, 0, w, h);
    bgGrad.setColorAt(0.0, QColor(16, 28, 45));
    bgGrad.setColorAt(1.0, QColor(10, 18, 28));
    p.fillRect(0, 0, w, h, bgGrad);

    // Draw stylized audio waveform bars
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(56, 189, 248, 200));

    int barCount = 28;
    int barWidth = 3;
    int spacing = 2;
    int startX = (w - (barCount * (barWidth + spacing))) / 2;

    for (int i = 0; i < barCount; ++i) {
        double factor = std::sin(i * 0.35) * 0.5 + std::sin(i * 0.7) * 0.3 + 0.2;
        int barH = std::max(6, static_cast<int>(std::abs(factor) * 55.0));
        int x = startX + i * (barWidth + spacing);
        int y = (h - barH) / 2;
        p.drawRoundedRect(x, y, barWidth, barH, 1.5, 1.5);
    }

    // Audio icon tag
    p.setPen(QColor(147, 197, 253));
    QFont f = p.font();
    f.setPointSize(10);
    f.setBold(true);
    p.setFont(f);
    p.drawText(QRect(8, 6, 40, 20), Qt::AlignLeft, "AUDIO");

    return pixmap;
}

QPixmap IngestionWorker::generateImageThumbnail(const QString &filePath) {
    const int targetW = 160;
    const int targetH = 90;
    QPixmap result(targetW, targetH);
    result.fill(QColor(18, 20, 26));

    QImageReader reader(filePath);
    reader.setAutoTransform(true);
    QImage img = reader.read();

    if (!img.isNull()) {
        QImage scaled = img.scaled(targetW, targetH, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QPainter p(&result);
        int x = (targetW - scaled.width()) / 2;
        int y = (targetH - scaled.height()) / 2;
        p.drawImage(x, y, scaled);
    } else {
        QPainter p(&result);
        p.setPen(QColor(156, 163, 175));
        p.drawText(result.rect(), Qt::AlignCenter, "MEDIA");
    }

    return result;
}

// -----------------------------------------------------------------------------
// MediaPoolWidget Implementation
// -----------------------------------------------------------------------------
MediaPoolWidget::MediaPoolWidget(QWidget *parent)
    : QWidget(parent)
    , m_worker(new IngestionWorker(this))
{
    setupUi();

    connect(m_worker, &IngestionWorker::assetProcessed, this, &MediaPoolWidget::onAssetProcessed);
    connect(m_worker, &IngestionWorker::progressUpdated, this, &MediaPoolWidget::onIngestionProgress);
    connect(m_worker, &IngestionWorker::allCompleted, this, &MediaPoolWidget::onIngestionCompleted);
}

MediaPoolWidget::~MediaPoolWidget() {
    if (m_worker) {
        m_worker->stop();
    }
}

void MediaPoolWidget::setupUi() {
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(6, 6, 6, 6);
    mainLayout->setSpacing(6);

    // 1. Top Action Toolbar: Import + View Toggle
    QHBoxLayout *topToolbar = new QHBoxLayout();
    topToolbar->setSpacing(6);

    m_importBtn = new QPushButton("Import Media...", this);
    m_importBtn->setFixedHeight(28);
    m_importBtn->setStyleSheet("font-weight: bold; background-color: #2563eb; color: white; border: none; border-radius: 4px; padding: 0 12px;");
    connect(m_importBtn, &QPushButton::clicked, this, &MediaPoolWidget::onImportButtonClicked);
    topToolbar->addWidget(m_importBtn);

    topToolbar->addStretch(1);

    m_gridViewBtn = new QPushButton("Grid", this);
    m_gridViewBtn->setCheckable(true);
    m_gridViewBtn->setChecked(true);
    m_gridViewBtn->setFixedHeight(28);

    m_listViewBtn = new QPushButton("List", this);
    m_listViewBtn->setCheckable(true);
    m_listViewBtn->setFixedHeight(28);

    QButtonGroup *viewModeGroup = new QButtonGroup(this);
    viewModeGroup->addButton(m_gridViewBtn);
    viewModeGroup->addButton(m_listViewBtn);
    viewModeGroup->setExclusive(true);

    connect(m_gridViewBtn, &QPushButton::clicked, this, [this]() { onViewModeToggled(true); });
    connect(m_listViewBtn, &QPushButton::clicked, this, [this]() { onViewModeToggled(false); });

    topToolbar->addWidget(m_gridViewBtn);
    topToolbar->addWidget(m_listViewBtn);
    mainLayout->addLayout(topToolbar);

    // 2. Search & Type Filter Bar
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText("Search media assets...");
    m_searchEdit->setFixedHeight(26);
    m_searchEdit->setClearButtonEnabled(true);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &MediaPoolWidget::onSearchTextChanged);
    mainLayout->addWidget(m_searchEdit);

    QHBoxLayout *filterLayout = new QHBoxLayout();
    filterLayout->setSpacing(4);

    m_filterGroup = new QButtonGroup(this);
    m_filterGroup->setExclusive(true);

    auto createFilterBtn = [this, filterLayout](const QString &text, int id, bool checked) {
        QPushButton *btn = new QPushButton(text, this);
        btn->setCheckable(true);
        btn->setChecked(checked);
        btn->setFixedHeight(24);
        btn->setStyleSheet("font-size: 11px; padding: 2px 8px;");
        m_filterGroup->addButton(btn, id);
        filterLayout->addWidget(btn);
        return btn;
    };

    m_filterAllBtn   = createFilterBtn("All", 0, true);
    m_filterVideoBtn = createFilterBtn("Video", 1, false);
    m_filterAudioBtn = createFilterBtn("Audio", 2, false);
    m_filterImageBtn = createFilterBtn("Images", 3, false);

    connect(m_filterGroup, &QButtonGroup::idClicked, this, &MediaPoolWidget::onFilterTypeChanged);
    mainLayout->addLayout(filterLayout);

    // 3. Central Media Asset View
    m_listWidget = new MediaPoolListWidget(this);
    m_listWidget->setViewMode(QListView::IconMode);
    m_listWidget->setIconSize(QSize(130, 75));
    m_listWidget->setGridSize(QSize(140, 115));
    m_listWidget->setResizeMode(QListWidget::Adjust);
    m_listWidget->setWordWrap(true);
    m_listWidget->setMovement(QListView::Static);
    m_listWidget->setSpacing(6);
    m_listWidget->setStyleSheet(R"(
        QListWidget {
            background-color: #121316;
            border: 1px solid #23252d;
            border-radius: 6px;
            padding: 6px;
        }
        QListWidget::item {
            background-color: #1a1b20;
            border: 1px solid #282a36;
            border-radius: 6px;
            padding: 4px;
            color: #e5e7eb;
        }
        QListWidget::item:hover {
            background-color: #262832;
            border-color: #3b82f6;
        }
        QListWidget::item:selected {
            background-color: #1e3a8a;
            border: 1px solid #60a5fa;
            color: #ffffff;
        }
    )");

    connect(m_listWidget, &MediaPoolListWidget::filesDropped, this, [this](const QStringList &files) {
        addMediaFiles(files, false);
    });
    connect(m_listWidget, &QListWidget::itemDoubleClicked, this, &MediaPoolWidget::onItemDoubleClicked);
    connect(m_listWidget, &MediaPoolListWidget::contextMenuRequested, this, &MediaPoolWidget::onCustomContextMenu);

    mainLayout->addWidget(m_listWidget, 1);

    // 4. Status and Background Ingestion Progress Bar
    m_statusLabel = new QLabel("0 media items", this);
    m_statusLabel->setStyleSheet("color: #6b7280; font-size: 11px;");
    mainLayout->addWidget(m_statusLabel);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setFixedHeight(6);
    m_progressBar->setTextVisible(false);
    m_progressBar->setStyleSheet(R"(
        QProgressBar {
            background-color: #1f2937;
            border-radius: 3px;
            border: none;
        }
        QProgressBar::chunk {
            background-color: #38bdf8;
            border-radius: 3px;
        }
    )");
    m_progressBar->hide();
    mainLayout->addWidget(m_progressBar);
}

void MediaPoolWidget::onImportButtonClicked() {
    QStringList files = QFileDialog::getOpenFileNames(
        this,
        "Import Media Files",
        QString(),
        "All Supported Media (*.mp4 *.mov *.mkv *.avi *.webm *.png *.jpg *.jpeg *.webp *.bmp *.tiff *.gif *.wav *.mp3 *.aac *.m4a *.flac);;"
        "Video Files (*.mp4 *.mov *.mkv *.avi *.webm *.m4v);;"
        "Audio Files (*.wav *.mp3 *.aac *.m4a *.flac *.ogg);;"
        "Image Files (*.png *.jpg *.jpeg *.webp *.bmp *.tiff *.gif);;"
        "All Files (*)"
    );
    if (!files.isEmpty()) {
        addMediaFiles(files, false);
    }
}

void MediaPoolWidget::addMediaFile(const QString &filePath, bool notifyInsert) {
    addMediaFiles({filePath}, notifyInsert);
}

void MediaPoolWidget::addMediaFiles(const QStringList &filePaths, bool notifyInsert) {
    QStringList expandedFiles;

    for (const auto &p : filePaths) {
        QFileInfo info(p);
        if (info.isDir()) {
            expandedFiles.append(scanDirectoryForMedia(p));
        } else if (info.exists()) {
            expandedFiles.append(p);
        }
    }

    if (expandedFiles.isEmpty()) return;

    for (const auto &p : expandedFiles) {
        if (!m_assets.contains(p)) {
            MediaAsset asset;
            asset.filePath = p;
            asset.fileName = QFileInfo(p).fileName();

            // Create initial placeholder list item immediately
            QListWidgetItem *item = new QListWidgetItem(m_listWidget);
            item->setData(Qt::UserRole, p);
            item->setText(asset.fileName);

            QPixmap placeholder(160, 90);
            placeholder.fill(QColor(24, 26, 32));
            QPainter pnt(&placeholder);
            pnt.setPen(QColor(100, 105, 115));
            pnt.drawText(placeholder.rect(), Qt::AlignCenter, "Loading...");
            item->setIcon(QIcon(placeholder));

            asset.thumbnail = placeholder;
            m_assets[p] = asset;

            if (notifyInsert) {
                emit mediaInsertRequested(p);
            }
        }
    }

    m_statusLabel->setText(QString("%1 media item%2").arg(m_assets.size()).arg(m_assets.size() == 1 ? "" : "s"));
    m_worker->addFiles(expandedFiles);
}

QStringList MediaPoolWidget::scanDirectoryForMedia(const QString &dirPath) {
    QStringList result;
    static const QStringList nameFilters = {
        "*.mp4", "*.mov", "*.mkv", "*.avi", "*.webm", "*.m4v",
        "*.png", "*.jpg", "*.jpeg", "*.webp", "*.bmp", "*.tiff", "*.gif",
        "*.wav", "*.mp3", "*.aac", "*.m4a", "*.flac", "*.ogg"
    };

    QDirIterator it(dirPath, nameFilters, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        result.append(it.next());
    }
    return result;
}

void MediaPoolWidget::setProjectMedia(const QStringList &filePaths) {
    clearMediaPool();
    addMediaFiles(filePaths, false);
}

void MediaPoolWidget::clearMediaPool() {
    m_assets.clear();
    m_listWidget->clear();
    m_statusLabel->setText("0 media items");
}

QStringList MediaPoolWidget::allMediaFilePaths() const {
    return m_assets.keys();
}

std::optional<MediaAsset> MediaPoolWidget::getAsset(const QString &filePath) const {
    auto it = m_assets.find(filePath);
    if (it != m_assets.end()) {
        return it.value();
    }
    return std::nullopt;
}

void MediaPoolWidget::onAssetProcessed(const MediaAsset &asset) {
    m_assets[asset.filePath] = asset;

    for (int i = 0; i < m_listWidget->count(); ++i) {
        QListWidgetItem *item = m_listWidget->item(i);
        if (item->data(Qt::UserRole).toString() == asset.filePath) {
            updateItemVisual(item, asset);
            break;
        }
    }
    applyFilter();
}

void MediaPoolWidget::updateItemVisual(QListWidgetItem *item, const MediaAsset &asset) {
    QPixmap thumb = asset.thumbnail;
    if (thumb.isNull()) {
        thumb = QPixmap(160, 90);
        thumb.fill(QColor(24, 26, 32));
    }

    // Render duration and type badge directly on thumbnail
    QPixmap badgedThumb = thumb.copy();
    QPainter p(&badgedThumb);
    p.setRenderHint(QPainter::Antialiasing);

    if (asset.isMissing) {
        p.fillRect(badgedThumb.rect(), QColor(220, 38, 38, 160));
        p.setPen(Qt::white);
        QFont f = p.font();
        f.setBold(true);
        f.setPointSize(11);
        p.setFont(f);
        p.drawText(badgedThumb.rect(), Qt::AlignCenter, "OFFLINE");
    } else {
        // Draw Duration Badge at bottom-right
        if (asset.durationSec > 0.0) {
            QString durStr = formatDuration(asset.durationSec);
            QFont f = p.font();
            f.setPointSize(9);
            f.setBold(true);
            p.setFont(f);

            QFontMetrics fm(f);
            int textW = fm.horizontalAdvance(durStr);
            QRect badgeRect(badgedThumb.width() - textW - 12, badgedThumb.height() - 20, textW + 8, 16);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 180));
            p.drawRoundedRect(badgeRect, 3, 3);
            p.setPen(Qt::white);
            p.drawText(badgeRect, Qt::AlignCenter, durStr);
        }

        // Draw Type Badge at top-left
        QString typeIcon = "🎬";
        if (asset.type == MediaAssetType::Audio) typeIcon = "🎵";
        else if (asset.type == MediaAssetType::Image) typeIcon = "🖼️";

        QRect typeRect(4, 4, 20, 20);
        p.setBrush(QColor(0, 0, 0, 160));
        p.drawRoundedRect(typeRect, 3, 3);
        p.setPen(Qt::white);
        p.drawText(typeRect, Qt::AlignCenter, typeIcon);
    }
    p.end();

    item->setIcon(QIcon(badgedThumb));

    if (m_isGridView) {
        item->setText(asset.fileName);
        item->setToolTip(QString("%1\nDuration: %2\nSize: %3")
            .arg(asset.filePath)
            .arg(formatDuration(asset.durationSec))
            .arg(formatFileSize(asset.fileSizeBytes)));
    } else {
        QString details = QString("%1  •  %2  •  %3")
            .arg(asset.fileName)
            .arg(formatDuration(asset.durationSec))
            .arg(formatFileSize(asset.fileSizeBytes));
        if (asset.width > 0 && asset.height > 0) {
            details += QString("  •  %1x%2").arg(asset.width).arg(asset.height);
        }
        item->setText(details);
    }
}

void MediaPoolWidget::onIngestionProgress(int current, int total) {
    m_progressBar->show();
    m_progressBar->setMaximum(total);
    m_progressBar->setValue(current);
    m_statusLabel->setText(QString("Ingesting %1 of %2 media assets...").arg(current).arg(total));
}

void MediaPoolWidget::onIngestionCompleted() {
    m_progressBar->hide();
    m_statusLabel->setText(QString("%1 media item%2").arg(m_assets.size()).arg(m_assets.size() == 1 ? "" : "s"));
}

void MediaPoolWidget::onSearchTextChanged(const QString &text) {
    m_currentSearchText = text.trimmed();
    applyFilter();
}

void MediaPoolWidget::onFilterTypeChanged(int id) {
    if (id == 1) m_currentTypeFilter = MediaAssetType::Video;
    else if (id == 2) m_currentTypeFilter = MediaAssetType::Audio;
    else if (id == 3) m_currentTypeFilter = MediaAssetType::Image;
    else m_currentTypeFilter = MediaAssetType::Unknown; // All
    applyFilter();
}

void MediaPoolWidget::applyFilter() {
    for (int i = 0; i < m_listWidget->count(); ++i) {
        QListWidgetItem *item = m_listWidget->item(i);
        QString path = item->data(Qt::UserRole).toString();
        bool matchSearch = true;
        bool matchType = true;

        if (m_assets.contains(path)) {
            const auto &asset = m_assets[path];

            if (!m_currentSearchText.isEmpty()) {
                matchSearch = asset.fileName.contains(m_currentSearchText, Qt::CaseInsensitive) ||
                              asset.filePath.contains(m_currentSearchText, Qt::CaseInsensitive);
            }

            if (m_currentTypeFilter != MediaAssetType::Unknown) {
                matchType = (asset.type == m_currentTypeFilter);
            }
        }

        item->setHidden(!(matchSearch && matchType));
    }
}

void MediaPoolWidget::onViewModeToggled(bool isGrid) {
    m_isGridView = isGrid;
    if (m_isGridView) {
        m_listWidget->setViewMode(QListView::IconMode);
        m_listWidget->setIconSize(QSize(130, 75));
        m_listWidget->setGridSize(QSize(140, 115));
    } else {
        m_listWidget->setViewMode(QListView::ListMode);
        m_listWidget->setIconSize(QSize(48, 28));
        m_listWidget->setGridSize(QSize());
    }

    for (int i = 0; i < m_listWidget->count(); ++i) {
        QListWidgetItem *item = m_listWidget->item(i);
        QString path = item->data(Qt::UserRole).toString();
        if (m_assets.contains(path)) {
            updateItemVisual(item, m_assets[path]);
        }
    }
}

void MediaPoolWidget::onItemDoubleClicked(QListWidgetItem *item) {
    if (!item) return;
    QString path = item->data(Qt::UserRole).toString();
    if (!path.isEmpty()) {
        emit mediaInsertRequested(path);
    }
}

void MediaPoolWidget::onCustomContextMenu(const QPoint &pos) {
    QListWidgetItem *curItem = m_listWidget->itemAt(m_listWidget->viewport()->mapFromGlobal(pos));
    QMenu menu(this);

    if (curItem) {
        QString filePath = curItem->data(Qt::UserRole).toString();
        menu.addAction("Insert at Playhead (W)", this, &MediaPoolWidget::onActionInsertAtPlayhead);
        menu.addSeparator();
        menu.addAction("Reveal in Finder / Explorer", this, &MediaPoolWidget::onActionRevealInExplorer);
        menu.addAction("Relink Media...", this, &MediaPoolWidget::onActionRelinkMedia);
        menu.addSeparator();
        menu.addAction("Clip Properties...", this, &MediaPoolWidget::onActionProperties);
        menu.addSeparator();
        menu.addAction("Remove from Media Pool", this, &MediaPoolWidget::onActionRemoveFromPool);
    } else {
        menu.addAction("Import Media...", this, &MediaPoolWidget::onImportButtonClicked);
    }

    menu.exec(pos);
}

void MediaPoolWidget::onActionInsertAtPlayhead() {
    QListWidgetItem *item = m_listWidget->currentItem();
    if (!item) return;
    QString path = item->data(Qt::UserRole).toString();
    emit mediaInsertRequested(path);
}

void MediaPoolWidget::onActionRevealInExplorer() {
    QListWidgetItem *item = m_listWidget->currentItem();
    if (!item) return;
    QString path = item->data(Qt::UserRole).toString();
    QFileInfo info(path);
    if (info.exists()) {
#if defined(Q_OS_MAC)
        QStringList args;
        args << "-e" << QString("tell application \"Finder\" to reveal POSIX file \"%1\"").arg(path);
        args << "-e" << "tell application \"Finder\" to activate";
        QProcess::execute("/usr/bin/osascript", args);
#elif defined(Q_OS_WIN)
        QStringList args;
        args << "/select," << QDir::toNativeSeparators(path);
        QProcess::startDetached("explorer.exe", args);
#else
        QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
#endif
    } else {
        QMessageBox::warning(this, "Reveal File", "The media file does not exist on disk.");
    }
}

void MediaPoolWidget::onActionRelinkMedia() {
    QListWidgetItem *item = m_listWidget->currentItem();
    if (!item) return;
    QString oldPath = item->data(Qt::UserRole).toString();

    QString newPath = QFileDialog::getOpenFileName(
        this,
        "Relink Missing Media File",
        QFileInfo(oldPath).absolutePath(),
        "All Files (*)"
    );

    if (!newPath.isEmpty() && newPath != oldPath) {
        m_assets.remove(oldPath);
        item->setData(Qt::UserRole, newPath);

        addMediaFiles({newPath}, false);
        emit mediaRelinked(oldPath, newPath);
    }
}

void MediaPoolWidget::onActionRemoveFromPool() {
    QListWidgetItem *item = m_listWidget->currentItem();
    if (!item) return;
    QString path = item->data(Qt::UserRole).toString();
    m_assets.remove(path);
    delete item;
    emit mediaRemoved(path);
    m_statusLabel->setText(QString("%1 media item%2").arg(m_assets.size()).arg(m_assets.size() == 1 ? "" : "s"));
}

void MediaPoolWidget::onActionProperties() {
    QListWidgetItem *item = m_listWidget->currentItem();
    if (!item) return;
    QString path = item->data(Qt::UserRole).toString();
    if (!m_assets.contains(path)) return;

    const auto &a = m_assets[path];

    QDialog dlg(this);
    dlg.setWindowTitle(QString("Clip Properties — %1").arg(a.fileName));
    dlg.setFixedWidth(460);

    QFormLayout *layout = new QFormLayout(&dlg);
    layout->setLabelAlignment(Qt::AlignRight);

    layout->addRow("File Name:", new QLabel(a.fileName, &dlg));
    layout->addRow("File Path:", new QLabel(a.filePath, &dlg));
    layout->addRow("File Size:", new QLabel(formatFileSize(a.fileSizeBytes), &dlg));
    layout->addRow("Status:", new QLabel(a.isMissing ? "<font color='#ef4444'>Offline / Missing</font>" : "<font color='#10b981'>Online</font>", &dlg));

    if (a.type == MediaAssetType::Video) {
        layout->addRow("Type:", new QLabel("Video Clip", &dlg));
        layout->addRow("Resolution:", new QLabel(QString("%1 x %2").arg(a.width).arg(a.height), &dlg));
        layout->addRow("Frame Rate:", new QLabel(QString("%1 fps").arg(QString::number(a.fps, 'f', 2)), &dlg));
        layout->addRow("Duration:", new QLabel(formatDuration(a.durationSec), &dlg));
    } else if (a.type == MediaAssetType::Audio) {
        layout->addRow("Type:", new QLabel("Audio Track", &dlg));
        layout->addRow("Sample Rate:", new QLabel(QString("%1 Hz").arg(a.sampleRate), &dlg));
        layout->addRow("Channels:", new QLabel(QString("%1 (%2)").arg(a.channels).arg(a.channels == 2 ? "Stereo" : "Mono"), &dlg));
        layout->addRow("Duration:", new QLabel(formatDuration(a.durationSec), &dlg));
    } else if (a.type == MediaAssetType::Image) {
        layout->addRow("Type:", new QLabel("Still Image / Photo", &dlg));
        if (a.width > 0 && a.height > 0) {
            layout->addRow("Dimensions:", new QLabel(QString("%1 x %2").arg(a.width).arg(a.height), &dlg));
        }
    }

    QDialogButtonBox *btnBox = new QDialogButtonBox(QDialogButtonBox::Ok, &dlg);
    connect(btnBox, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    layout->addRow(btnBox);

    dlg.exec();
}

QString MediaPoolWidget::formatDuration(double seconds) const {
    int totalSec = static_cast<int>(seconds);
    int h = totalSec / 3600;
    int m = (totalSec % 3600) / 60;
    int s = totalSec % 60;
    if (h > 0) {
        return QString("%1:%2:%3")
            .arg(h, 2, 10, QChar('0'))
            .arg(m, 2, 10, QChar('0'))
            .arg(s, 2, 10, QChar('0'));
    }
    return QString("%1:%2")
        .arg(m, 2, 10, QChar('0'))
        .arg(s, 2, 10, QChar('0'));
}

QString MediaPoolWidget::formatFileSize(qint64 bytes) const {
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    if (bytes < 1024 * 1024 * 1024) return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    return QString("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}
