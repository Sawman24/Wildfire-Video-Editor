#pragma once

#include <QString>
#include <QVector>
#include "TimelineWidget.h"

/**
 * @brief Handles JSON project serialization and deserialization for .wildfire projects.
 */
class ProjectManager {
public:
    static bool saveProject(const QString &filePath,
                            const QVector<TimelineTrack> &tracks,
                            const QVector<TimelineClip> &clips,
                            const QVector<TimelineMarker> &markers,
                            double duration,
                            double inPoint,
                            double outPoint);

    static bool loadProject(const QString &filePath,
                            QVector<TimelineTrack> &tracks,
                            QVector<TimelineClip> &clips,
                            QVector<TimelineMarker> &markers,
                            double &duration,
                            double &inPoint,
                            double &outPoint);
};
