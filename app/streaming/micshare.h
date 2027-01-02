#pragma once

#include <QObject>
#include <QString>

#include "../StreamTweakBridge.h"
#include "micsender.h"

/**
 * This device's microphone in the host's games and voice apps, for one stream (9.5.0, issue #68).
 * Needs StreamTweak 10.8.0 on the host. This half asks for the session (MICSTART), follows what
 * becomes of it and ends it; MicSender records and sends.
 *
 * The host reports the session in use in every STATS reply. When it is no longer ours:
 * - another device's: it took the microphone over, and has it until the user asks for it back;
 * - none: StreamTweak was restarted, or sharing was switched off. Asked for again, a few times at
 *   most, and the answer says which. The host also closes one it hears nothing of for 30 s: when that
 *   is what happened time after time, the user is pointed to the network and the firewall (9.5.1).
 * And when it is not said at all:
 * - refused, because this device is no longer approved there: closed at once, until asked for again;
 * - no confirmation for ten seconds: closed, and asked for again when StreamTweak answers.
 * In both the microphone opens only on a new MICSTART, muted if it was.
 *
 * Lives on the main thread, created once the stream is up. Nothing here waits for anything.
 */
class MicShare : public QObject
{
    Q_OBJECT

public:
    MicShare(const QString& hostAddress, const QString& hostName, const QString& device, bool muted, QObject* parent);
    ~MicShare() override;

    void start();

    /** From the session's event loop, on every wake: at least once a second. */
    void poll();

    /** Mute and unmute, also before it has started. Where it could not start, tries again. */
    void toggleMuted();

    bool isMuted() const { return m_Muted; }

    /** Starting also while it asks again; Failed until the shortcut or the tile ask for it again. */
    enum Status { Starting, On, Muted, Failed };
    Status status() const { return m_Active ? (m_Muted ? Muted : On) : m_Reason.isEmpty() ? Starting : Failed; }

    /** Why it is not heard, in two or three words for the Stream Settings tile; "" when it is. */
    QString reason() const { return m_Reason; }

    /** Failed for something only the host can put right. */
    bool needsHost() const { return m_NeedsHost; }

    /** How long the host waits for a packet. Only the tests change it. */
    static quint64 s_HostIdleMs;

    /** As soon as the event loop has returned: not one more sound is sent, and nothing starts any
     *  more. Waits for nothing, so it comes before whatever waits for the network there. */
    void stopCapture();

    /** After it: the microphone closed for certain, then MICEND. Waits for both. */
    void finish();

public slots:
    /** The "mic" of every STATS reply: the session in use on the host, or "". */
    void onHostSession(const QString& sid);

    /** STATS refused: this device is not approved on the host, or no longer. Ends what is open, and what
     *  was asked for before it: an answer still on its way opens nothing any more. */
    void onHostRefused();

signals:
    /** The status or the reason is another: for what shows them. Before the three below. */
    void changed();
    /** What the user should know, once: `muted` and `live` carry the way to change it. */
    void muted();
    void live();
    void problem(const QString& text);

private:
    void ask();
    void fail(const QString& reason, bool needsHost, const QString& detail, const QString& title = QString());
    void failInterrupted();
    QString notReachable() const;
    void failNotApproved();
    void onStartReply(const QString& reply);
    bool openSession(const QString& json);
    void stopLocal();
    void retryIn(quint64 ms);

    QString m_Host, m_HostName, m_Device;
    StreamTweakBridge m_Bridge;
    MicSender m_Sender;

    bool m_Asking = false;
    int  m_Ask = 0;                 // the MICSTART whose answer counts: a refusal leaves the ones before behind
    bool m_Active = false;          // the host gave us a session, and it is running
    bool m_Lost = false;            // closed here for want of confirmations; the next one asks again
    bool m_Finishing = false;
    bool m_EndOwed = false;         // the host may hold a session of ours at the end: MICEND, once
    bool m_Muted = false;           // the user's choice, kept across sessions of this stream
    QString m_Sid;
    int m_Port = 0;

    quint64 m_RetryAtMs = 0;
    int m_Silences = 0;             // MICSTARTs without an answer, or too early
    int m_Restarts = 0;             // sessions the host lost
    int m_Unheard = 0;              // the last ones in a row it closed without hearing a packet (9.5.1)
    quint64 m_StartedAtMs = 0;
    quint64 m_ConfirmedAtMs = 0;    // the last STATS reply naming our session
    int m_NotOurs = 0;              // STATS replies in a row naming another session
    bool m_SaidNoMicrophone = false;
    QString m_Reason;
    bool m_NeedsHost = false;
};
