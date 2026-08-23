#pragma once

#include <QWidget>
#include <QListWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QProgressBar>
#include <QLabel>
#include <QButtonGroup>
#include <QVector>
#include <QMap>
#include <QPixmap>
#include <QThread>
#include <QMutex>
#include <memory>

enum class MediaAssetType {
    Video,
    Audio,
    Image,
    Unknown
};

struct MediaAsset {
    QString filePath;
    QString fileName;
    MediaAssetType type = MediaAssetType::Unknown;
    double durationSec = 0.0;
    int width = 0;
    int height = 0;
    double fps = 0.0;
    int sampleRate = 0;
    int channels = 0;
    qint64 fileSizeBytes = 0;
    QPixmap thumbnail;
    bool isMissing = false;
};

class MediaPoolListWidget : public QListWidget {
    Q_OBJECT
public:
    explicit MediaPoolListWidget(QWidget *parent = nullptr);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    QMimeData* mimeData(const QList<QListWidgetItem *> &items) const override;
    void contextMenuEvent(QContextMenuEvent *event) override;

signals:
    void filesDropped(const QStringList &filePaths);
    void contextMenuRequested(const QPoint &pos);
};

class IngestionWorker : public QThread {
    Q_OBJECT
public:
    explicit IngestionWorker(QObject *parent = nullptr);
    void addFiles(const QStringList &filePaths);
    void stop();

signals:
    void assetProcessed(const MediaAsset &asset);
    void progressUpdated(int current, int total);
    void allCompleted();

protected:
    void run() override;

private:
    MediaAsset processSingleFile(const QString &filePath);
    QPixmap generateVideoThumbnail(const QString &filePath);
    QPixmap generateAudioThumbnail(const QString &filePath);
    QPixmap generateImageThumbnail(const QString &filePath);

    QStringList m_queue;
    QMutex m_mutex;
    std::atomic<bool> m_stopRequested{false};
};

/**
 * @brief High-performance Media Pool dock widget with Grid/List view modes,
 * background async metadata decoding, search/type filters, and relinking support.
 */
class MediaPoolWidget : public QWidget {
    Q_OBJECT

public:
    explicit MediaPoolWidget(QWidget *parent = nullptr);
    ~MediaPoolWidget() override;

    void addMediaFiles(const QStringList &filePaths, bool notifyInsert = false);
    void addMediaFile(const QString &filePath, bool notifyInsert = false);
    void clearMediaPool();
    void setProjectMedia(const QStringList &filePaths);
    [[nodiscard]] QStringList allMediaFilePaths() const;
    [[nodiscard]] std::optional<MediaAsset> getAsset(const QString &filePath) const;

signals:
    void mediaInsertRequested(const QString &filePath);
    void mediaRelinked(const QString &oldPath, const QString &newPath);
    void mediaRemoved(const QString &filePath);
    void mediaImportClicked();

private slots:
    void onImportButtonClicked();
    void onSearchTextChanged(const QString &text);
    void onFilterTypeChanged(int id);
    void onViewModeToggled(bool isGrid);
    void onItemDoubleClicked(QListWidgetItem *item);
    void onCustomContextMenu(const QPoint &pos);
    void onAssetProcessed(const MediaAsset &asset);
    void onIngestionProgress(int current, int total);
    void onIngestionCompleted();

    // Context Menu Actions
    void onActionInsertAtPlayhead();
    void onActionRevealInExplorer();
    void onActionRelinkMedia();
    void onActionRemoveFromPool();
    void onActionProperties();

private:
    void setupUi();
    void updateItemVisual(QListWidgetItem *item, const MediaAsset &asset);
    void applyFilter();
    QString formatDuration(double seconds) const;
    QString formatFileSize(qint64 bytes) const;
    static QStringList scanDirectoryForMedia(const QString &dirPath);

    // UI Elements
    QLineEdit          *m_searchEdit = nullptr;
    QButtonGroup       *m_filterGroup = nullptr;
    QPushButton        *m_filterAllBtn = nullptr;
    QPushButton        *m_filterVideoBtn = nullptr;
    QPushButton        *m_filterAudioBtn = nullptr;
    QPushButton        *m_filterImageBtn = nullptr;
    QPushButton        *m_gridViewBtn = nullptr;
    QPushButton        *m_listViewBtn = nullptr;
    QPushButton        *m_importBtn = nullptr;

    MediaPoolListWidget *m_listWidget = nullptr;
    QProgressBar        *m_progressBar = nullptr;
    QLabel              *m_statusLabel = nullptr;

    // Data
    QMap<QString, MediaAsset> m_assets; // filePath -> MediaAsset
    bool m_isGridView = true;
    MediaAssetType m_currentTypeFilter = MediaAssetType::Unknown; // Unknown = All
    QString m_currentSearchText;

    // Background Worker
    IngestionWorker *m_worker = nullptr;
};
