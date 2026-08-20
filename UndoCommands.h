#pragma once

#include <QUndoCommand>
#include <QVector>
#include <QSet>
#include <QString>
#include "TimelineWidget.h"

class TimelineWidget;

/**
 * @brief High-performance undo/redo snapshot command capturing timeline state.
 */
class TimelineSnapshotCommand : public QUndoCommand {
public:
    TimelineSnapshotCommand(
        TimelineWidget *timeline,
        const QVector<TimelineClip> &oldClips,
        const QVector<TimelineClip> &newClips,
        const QVector<TimelineTrack> &oldTracks,
        const QVector<TimelineTrack> &newTracks,
        const QString &text,
        QUndoCommand *parent = nullptr
    );

    void undo() override;
    void redo() override;

private:
    TimelineWidget        *m_timeline = nullptr;
    QVector<TimelineClip>  m_oldClips;
    QVector<TimelineClip>  m_newClips;
    QVector<TimelineTrack> m_oldTracks;
    QVector<TimelineTrack> m_newTracks;
    bool                   m_isFirstRedo = true;
};
