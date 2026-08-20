#include "UndoCommands.h"
#include "TimelineWidget.h"

TimelineSnapshotCommand::TimelineSnapshotCommand(
    TimelineWidget *timeline,
    const QVector<TimelineClip> &oldClips,
    const QVector<TimelineClip> &newClips,
    const QVector<TimelineTrack> &oldTracks,
    const QVector<TimelineTrack> &newTracks,
    const QString &text,
    QUndoCommand *parent
)
    : QUndoCommand(text, parent)
    , m_timeline(timeline)
    , m_oldClips(oldClips)
    , m_newClips(newClips)
    , m_oldTracks(oldTracks)
    , m_newTracks(newTracks)
{
}

void TimelineSnapshotCommand::undo() {
    if (!m_timeline) return;
    m_timeline->restoreSnapshot(m_oldClips, m_oldTracks);
}

void TimelineSnapshotCommand::redo() {
    if (m_isFirstRedo) {
        m_isFirstRedo = false;
        return; // Already in new state when command was pushed
    }
    if (!m_timeline) return;
    m_timeline->restoreSnapshot(m_newClips, m_newTracks);
}
