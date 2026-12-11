#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

/**
 * Everything the launch curtain shows, in one place.
 *
 * <p>There is one curtain and QML draws all of it, because the stream window stays hidden
 * until the launch is over. This class is what it reads: the state, and the wording with it.
 * The wording is English here rather than qsTr in QML because it is composed alongside the
 * state that produces it — and StreamLight ships English-only, so nothing is lost.</p>
 */
class LaunchCurtain : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool         active   READ active   NOTIFY changed)
    Q_PROPERTY(QString      gameName READ gameName NOTIFY changed)
    Q_PROPERTY(QString      title    READ title    NOTIFY changed)
    Q_PROPERTY(QString      detail   READ detail   NOTIFY changed)
    Q_PROPERTY(QString      warning  READ warning  NOTIFY changed)
    Q_PROPERTY(qreal        progress READ progress NOTIFY changed)
    // No `steps` property: the QML used to draw a checklist of them and no longer does — one
    // line and a prompt replaced it. ⚠️ m_Steps itself stays, and is not dead: `progress` is
    // computed from how many have completed.

    /**
     * Where the launch is, for the bar under the curtain (7.0.0): 0 Connect, 1 Launch, 2 Load,
     * 3 everything done. Only ever moves forward. A launch that does not wait for the game
     * draws two segments, Connect and Launch, and is done at 2 — see onStreamStarted().
     */
    Q_PROPERTY(int          stage    READ stage    NOTIFY changed)
    /** The host's launch watcher gave up (its 90-second cap): the line turns red. */
    Q_PROPERTY(bool         stalled  READ stalled  NOTIFY changed)

public:
    explicit LaunchCurtain(QObject* parent = nullptr);

    bool         active()   const { return m_Active; }
    QString      gameName() const { return m_GameName; }
    QString      title()    const { return m_Title; }
    QString      detail()   const { return m_Detail; }
    QString      warning()  const { return m_Warning; }
    qreal        progress() const { return m_Progress; }
    int          stage()    const { return m_Stage; }
    bool         stalled()  const { return m_Stalled; }

    /** The launch is starting. Called once, before anything else. */
    void begin(const QString& gameName, const QString& hostName = QString());

    /**
     * The box art, which only QML knows: it comes from the app model, and NvApp itself
     * carries no artwork. Safe to call before or after begin(); the colours are derived the
     * moment it arrives.
     */
    Q_INVOKABLE void setCover(const QUrl& coverUrl);

    /** The host is renegotiating its link; `detail` is "2.5 Gbps → 1 Gbps". */
    void onLinkStage(const QString& detail);

    /** The link handshake ended, one way or another. */
    void onLinkFinished(bool changed, const QString& warning);

    /** A new phase from the host's launch watcher (values of LaunchPhase). */
    void onLaunchPhase(int phase, const QString& foreground, qint64 elapsedMs);

    /**
     * The host is being asked to start (or resume) the app: Connect is over, Launch begins.
     * The one milestone every launch has, with or without the wait for the game.
     */
    void onLaunchRequested(bool resume);

    /**
     * The stream is up. Without the wait for the game that is the end of the launch, so both
     * segments are done; with it, the host's watcher carries on and this does nothing.
     */
    void onStreamStarted(bool waitsForGame);

    /** The curtain comes down. */
    void finish();

signals:
    void changed();

private:
    struct Step
    {
        QString label;
        int     limitSec;      ///< when the app stops waiting — real behaviour
        int     expectedSec;   ///< only paces the colour ramp; decides nothing
        int     state = 0;     ///< 0 pending, 1 active, 2 done, 3 failed
        qint64  startedMs = -1;
        qint64  endedMs = -1;
    };

    void  tick();
    void  setStepActive(int index);
    void  completeStep(int index, int state);
    void  recompute();
    qint64 nowMs() const;

    void ensureLaunchSteps();
    QString connectingTitle() const;
    QString startingTitle() const;
    void advanceTo(int stage);

    QList<Step>  m_Steps;
    QTimer       m_Ticker;
    qint64       m_StartedMs = 0;

    // Which slot each step landed in, or -1 while it doesn't exist. A step is only created
    // once there is something real to report about it — the Desktop entry launches nothing,
    // so it must never be told a game is being waited for.
    int m_LinkIdx   = -1;
    // Target speed pulled out of the matcher's "<from> → <to>" stage line, so the line that
    // follows can name the speed the link settled on. Empty when there was no renegotiation.
    QString m_LinkTarget;
    int m_LaunchIdx = -1;
    int m_WindowIdx = -1;

    bool     m_Active = false;
    QString  m_GameName;
    QString  m_HostName;
    QString  m_Title;
    QString  m_Detail;
    QString  m_Warning;
    qreal    m_Progress = 0.0;
    int      m_Stage = 0;
    bool     m_Stalled = false;
};
