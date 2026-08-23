#include "ProjectManager.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

bool ProjectManager::saveProject(const QString &filePath,
                                const QVector<TimelineTrack> &tracks,
                                const QVector<TimelineClip> &clips,
                                const QVector<TimelineMarker> &markers,
                                double duration,
                                double inPoint,
                                double outPoint,
                                const QStringList &mediaPoolFiles)
{
    QJsonObject root;
    root["version"] = "1.0";
    root["duration"] = duration;
    root["inPoint"] = inPoint;
    root["outPoint"] = outPoint;

    // 0. Media Pool Assets
    QJsonArray mediaPoolArray;
    QSet<QString> uniqueFiles;
    for (const auto &p : mediaPoolFiles) {
        if (!p.isEmpty() && !uniqueFiles.contains(p)) {
            uniqueFiles.insert(p);
            mediaPoolArray.append(p);
        }
    }
    for (const auto &c : clips) {
        if (!c.filePath.isEmpty() && !uniqueFiles.contains(c.filePath)) {
            uniqueFiles.insert(c.filePath);
            mediaPoolArray.append(c.filePath);
        }
    }
    root["mediaPool"] = mediaPoolArray;

    // 1. Tracks
    QJsonArray tracksArray;
    for (const auto &t : tracks) {
        QJsonObject tobj;
        tobj["id"] = t.id;
        tobj["name"] = t.name;
        tobj["label"] = t.label;
        tobj["isAudio"] = t.isAudio;
        tobj["isMuted"] = t.isMuted;
        tobj["isLocked"] = t.isLocked;
        tobj["isSolo"] = t.isSolo;
        tracksArray.append(tobj);
    }
    root["tracks"] = tracksArray;

    // 2. Clips
    QJsonArray clipsArray;
    for (const auto &c : clips) {
        QJsonObject cobj;
        cobj["id"] = c.id;
        cobj["name"] = c.name;
        cobj["trackIndex"] = c.trackIndex;
        cobj["startTime"] = c.startTimeSec;
        cobj["duration"] = c.durationSec;
        cobj["mediaOffset"] = c.mediaStartOffsetSec;
        cobj["sourceDuration"] = c.sourceMediaDurationSec;
        cobj["filePath"] = c.filePath;
        cobj["isAudio"] = c.isAudio;
        cobj["color"] = c.color.name();

        // Transform
        cobj["posX"] = c.posX;
        cobj["posY"] = c.posY;
        cobj["scale"] = c.scale;
        cobj["rotation"] = c.rotation;
        cobj["opacity"] = c.opacity;

        // Color Grade
        cobj["exposure"] = c.exposure;
        cobj["contrast"] = c.contrast;
        cobj["saturation"] = c.saturation;
        cobj["temperature"] = c.temperature;
        cobj["tint"] = c.tint;

        // Audio
        cobj["volumeDb"] = c.volumeDb;
        cobj["pan"] = c.pan;

        // Speed & Retiming
        cobj["speedMultiplier"] = c.speedMultiplier;
        cobj["isReversed"] = c.isReversed;

        // Transitions
        cobj["fadeInDurationSec"]  = c.fadeInDurationSec;
        cobj["fadeOutDurationSec"] = c.fadeOutDurationSec;
        cobj["fadeInType"]  = static_cast<int>(c.fadeInType);
        cobj["fadeOutType"] = static_cast<int>(c.fadeOutType);

        // Linking
        cobj["linkedGroupId"] = c.linkedGroupId;

        clipsArray.append(cobj);
    }
    root["clips"] = clipsArray;

    // 3. Markers
    QJsonArray markersArray;
    for (const auto &m : markers) {
        QJsonObject mobj;
        mobj["time"] = m.timeSec;
        mobj["name"] = m.name;
        mobj["color"] = m.color.name();
        markersArray.append(mobj);
    }
    root["markers"] = markersArray;

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }

    QJsonDocument doc(root);
    file.write(doc.toJson(QJsonDocument::Indented));
    return true;
}

bool ProjectManager::loadProject(const QString &filePath,
                                QVector<TimelineTrack> &tracks,
                                QVector<TimelineClip> &clips,
                                QVector<TimelineMarker> &markers,
                                double &duration,
                                double &inPoint,
                                double &outPoint,
                                QStringList *outMediaPoolFiles)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    QByteArray data = file.readAll();
    QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject()) return false;

    QJsonObject root = doc.object();
    duration = root["duration"].toDouble(60.0);
    inPoint = root["inPoint"].toDouble(-1.0);
    outPoint = root["outPoint"].toDouble(-1.0);

    // 0. Media Pool Assets
    if (outMediaPoolFiles) {
        outMediaPoolFiles->clear();
        if (root.contains("mediaPool") && root["mediaPool"].isArray()) {
            QJsonArray poolArray = root["mediaPool"].toArray();
            for (const auto &val : poolArray) {
                QString path = val.toString();
                if (!path.isEmpty() && !outMediaPoolFiles->contains(path)) {
                    outMediaPoolFiles->append(path);
                }
            }
        }
    }

    // 1. Tracks
    tracks.clear();
    QJsonArray tracksArray = root["tracks"].toArray();
    for (const auto &val : tracksArray) {
        QJsonObject obj = val.toObject();
        TimelineTrack t;
        t.id = obj["id"].toInt();
        t.name = obj["name"].toString();
        t.label = obj["label"].toString();
        t.isAudio = obj["isAudio"].toBool();
        t.isMuted = obj["isMuted"].toBool();
        t.isLocked = obj["isLocked"].toBool();
        t.isSolo = obj["isSolo"].toBool();
        tracks.push_back(t);
    }

    // 2. Clips
    clips.clear();
    QJsonArray clipsArray = root["clips"].toArray();
    for (const auto &val : clipsArray) {
        QJsonObject obj = val.toObject();
        TimelineClip c;
        c.id = obj["id"].toInt();
        c.name = obj["name"].toString();
        c.trackIndex = obj["trackIndex"].toInt();
        c.startTimeSec = obj["startTime"].toDouble();
        c.durationSec = obj["duration"].toDouble();
        c.mediaStartOffsetSec = obj["mediaOffset"].toDouble();
        c.sourceMediaDurationSec = obj["sourceDuration"].toDouble();
        c.filePath = obj["filePath"].toString();
        c.isAudio = obj["isAudio"].toBool();
        c.color = QColor(obj["color"].toString("#3b82f6"));

        c.posX = obj["posX"].toDouble(0.0);
        c.posY = obj["posY"].toDouble(0.0);
        c.scale = obj["scale"].toDouble(1.0);
        c.rotation = obj["rotation"].toDouble(0.0);
        c.opacity = obj["opacity"].toDouble(1.0);

        c.exposure = obj["exposure"].toDouble(0.0);
        c.contrast = obj["contrast"].toDouble(1.0);
        c.saturation = obj["saturation"].toDouble(1.0);
        c.temperature = obj["temperature"].toDouble(0.0);
        c.tint = obj["tint"].toDouble(0.0);

        c.volumeDb = obj["volumeDb"].toDouble(0.0);
        c.pan = obj["pan"].toDouble(0.0);

        c.speedMultiplier = obj["speedMultiplier"].toDouble(1.0);
        c.isReversed = obj["isReversed"].toBool(false);

        c.fadeInDurationSec  = obj["fadeInDurationSec"].toDouble(0.0);
        c.fadeOutDurationSec = obj["fadeOutDurationSec"].toDouble(0.0);
        c.fadeInType  = static_cast<TransitionType>(obj["fadeInType"].toInt(0));
        c.fadeOutType = static_cast<TransitionType>(obj["fadeOutType"].toInt(0));

        c.linkedGroupId = obj["linkedGroupId"].toInt(-1);

        clips.push_back(c);
    }

    // 3. Markers
    markers.clear();
    QJsonArray markersArray = root["markers"].toArray();
    for (const auto &val : markersArray) {
        QJsonObject obj = val.toObject();
        TimelineMarker m;
        m.timeSec = obj["time"].toDouble();
        m.name = obj["name"].toString();
        m.color = QColor(obj["color"].toString("#ef4444"));
        markers.push_back(m);
    }

    // 4. Ensure all clip media paths are present in outMediaPoolFiles
    if (outMediaPoolFiles) {
        for (const auto &c : clips) {
            if (!c.filePath.isEmpty() && !outMediaPoolFiles->contains(c.filePath)) {
                outMediaPoolFiles->append(c.filePath);
            }
        }
    }

    return true;
}
