#pragma once

// Per-game play time, kept by the client (StreamLight 5.7.0).
//
// How long you have streamed each game, and how the last session on it went. Everything
// here is measured on this side and stored on this machine: no bridge verb, no StreamTweak,
// nothing fetched. It is what the host card's "Last played" block and the host page's
// "Continue" row are drawn from, and what the per-game panel reports and can reset.
//
// ── The key ──────────────────────────────────────────────────────────────────────────────
// Records are keyed by host uuid + the *name* of the game, not by app id.
//
// ⚠️ The name is what survives a reinstall, which is the whole requirement. App ids do not:
// for the games StreamTweak manages, the id is derived from the lowercased name
// (SunshineSync.StableAppId), so it moves when the name is corrected; for entries added by
// hand in the streaming server's own UI, the server assigns it however it likes, and Apollo
// or Vibepollo may not agree with Sunshine.
//
// ⚠️ The uuid, and NOT NvComputer::storageKey(). That is how per-game overrides, host
// profiles and the box art cache are already keyed — so a Tailscale clone and the LAN tile
// it was cloned from share one set of hours, which is right: it is the same PC reached by
// another road. Keying on the storage key would split them in two and restart the count the
// first time you streamed over Tailscale.
//
// ⚠️ The name cannot BE the settings key. On Windows these live in the registry, where
// QSettings treats '/' as a group separator and rejects '\' outright — so a title like
// "Marvel's Spider-Man: Miles Morales" is not a legal key name. The group is a hex digest of
// the normalised name, and the readable name is stored as a value inside it.

#include <QDateTime>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>

/**
 * What one game on one host looks like on disk.
 *
 * -1 in a metric means "never measured", which is not zero: a card that printed 0 % drops
 * for a session that never reported any would be inventing a result. Same convention as the
 * bridge's own STATS and LASTSESSION payloads.
 */
struct PlaytimeRecord
{
    bool      valid = false;

    QString   name;                     // as launched, for display
    int       appId = 0;                // last known id on this host — a hint, never the key

    qint64    totalSeconds = 0;         // every session ever, on this host
    int       sessionCount = 0;         // how many of them there were
    QDateTime lastPlayed;               // UTC; invalid until a session passes the threshold
    qint64    lastSessionSeconds = 0;

    // The last session's numbers. The card shows the first two; the rest is for the
    // per-game panel, which is the only place with room for them.
    float     lastFpsAvg      = -1.0f;
    int       lastTargetFps   = 0;
    float     lastDropsPct    = -1.0f;  // network drops, the common cause
    float     lastJitterDropsPct = -1.0f;
    float     lastRttMs       = -1.0f;
    float     lastHostLatencyMs = -1.0f;
    float     lastDecodeMs    = -1.0f;
    float     lastBitrateMbps = -1.0f;
};

/**
 * What a finished session measured. Filled from the decoder's whole-session totals right
 * before it is torn down — see FFmpegVideoDecoder::getSessionStats().
 */
struct PlaytimeSessionStats
{
    float fpsAvg          = -1.0f;
    int   targetFps       = 0;
    float dropsPct        = -1.0f;
    float jitterDropsPct  = -1.0f;
    float rttMs           = -1.0f;
    float hostLatencyMs   = -1.0f;
    float decodeMs        = -1.0f;
    float bitrateMbps     = -1.0f;
};

class PlaytimeManager
{
public:
    static PlaytimeManager* get();

    /**
     * Adds time to a game's total. Called every 60 s during a session and once at the end,
     * so a session that ends by the process being killed still keeps all but its last
     * minute — no destructor runs in that case, and nothing else would save it.
     *
     * Only the *hours* move here. Nothing about "the last session" is written, because
     * mid-session there is no such thing yet.
     */
    void addSeconds(const QString& hostUuid, const QString& appName, int appId, qint64 seconds);

    /**
     * Closes a session: banks the time not yet flushed, then records it as the last one
     * played.
     *
     * ⚠️ Two durations, and they are not interchangeable. `unbankedSeconds` is what
     * addSeconds() has not already taken during the session — passing the full length here
     * would count every flushed minute twice. `sessionSeconds` is the session's real
     * length, which is what gets stored as "last session" and what the threshold is judged
     * against.
     *
     * ⚠️ A session under kMinSessionSeconds still counts towards the total — those minutes
     * were real — but does NOT become the host's last played game. A launch corrected ten
     * seconds later must not take the Resume button away from what you were actually
     * playing.
     */
    void endSession(const QString& hostUuid, const QString& appName, int appId,
                    qint64 unbankedSeconds, qint64 sessionSeconds,
                    const PlaytimeSessionStats& stats);

    PlaytimeRecord recordFor(const QString& hostUuid, const QString& appName) const;

    /// The game this host was last played on, or an invalid record when there is none.
    /// When it returns invalid the UI draws nothing at all — no empty state, no greyed row.
    PlaytimeRecord lastPlayedOn(const QString& hostUuid) const;

    /// Clears one game's record. Offered in the per-game panel: a total that cannot be
    /// corrected is a total that is eventually wrong (a session left running overnight).
    void reset(const QString& hostUuid, const QString& appName);

    /**
     * Drops every record belonging to a host. Same reasoning as
     * AppSettingsManager::forgetHost: keyed by uuid, so once the host is gone nothing can
     * reach them again.
     */
    void forgetHost(const QString& hostUuid);

    // ── Pinned games (6.0.0) ─────────────────────────────────────────────────────────────
    /*
     * The games the user pinned on this host, which the host page lists under PINNED, right
     * after Last played. They live here, beside the play time, because they are keyed exactly
     * the same way and for the same reason: host uuid + the game's NAME, so a pin survives a
     * reinstall and an apps.json rebuilt with new ids, and a Tailscale clone shares the pins
     * of the LAN tile it came from.
     *
     * ⚠️ One value per host holding the readable names, not a group per game: pins are read
     * whole on every sort, and a list is one read. It sits in the host node, so forgetHost()
     * takes it along, and reset() — which clears one game's HOURS — deliberately does not.
     */
    /*
     * ⚠️ 9.0.0 (plan phase 5): there are no pins any more — the host page orders each section
     * itself (below). migratePins() turns the pins of a host into the first entries of its
     * GAMES Custom order, once, and removes them; nothing else reads them.
     */
    void migratePins(const QString& hostUuid);

    // ── The host page's order, per section (9.0.0, plan phase 5) ─────────────────────────
    /*
     * GAMES and APPS each have their own order on each host: A-Z, Custom (the user's own, by
     * name) or Last launched (from the play-time record). In the host node like everything
     * here, so forgetHost() takes it along and a Tailscale clone shares it.
     * `section` is "games" or "apps".
     */
    enum SortMode { SortAZ = 0, SortCustom = 1, SortLastLaunched = 2 };
    /// The mode, or -1 when it was never chosen on this host.
    int sortModeOn(const QString& hostUuid, const QString& section) const;
    void setSortMode(const QString& hostUuid, const QString& section, int mode);
    /// The Custom order as readable names, first first; empty when there is none.
    QStringList customOrderOn(const QString& hostUuid, const QString& section) const;
    void setCustomOrder(const QString& hostUuid, const QString& section, const QStringList& names);
    /// Everything the host page's order is made of (both modes, both Custom orders, the
    /// GAMES / APPS moves), to put back when a move with the right stick is cancelled.
    QVariantMap pageOrderSnapshot(const QString& hostUuid) const;
    void restorePageOrder(const QString& hostUuid, const QVariantMap& snapshot);

    // ── GAMES / APPS moved by hand (6.1.0) ───────────────────────────────────────────────
    /*
     * The entries the user moved to the other tab on this host, which win over the automatic
     * GAMES / APPS split (isAppsCategory() in nvapp.h). Kept like the pins and for the same
     * reasons: host uuid + NAME, one list per direction in the host node, so forgetHost()
     * takes them along.
     *
     * Only a departure from the automatic answer is stored: moving an entry back to where it
     * would land by itself removes it, so a later change to the automatic split still reaches
     * every entry the user never touched.
     */
    /// Normalised name → true when the user put it under APPS, false when under GAMES.
    QHash<QString, bool> categoryOverridesOn(const QString& hostUuid) const;
    /// `asApp` is where it goes; `automatic` is where it would go by itself.
    void setCategoryOverride(const QString& hostUuid, const QString& appName,
                             bool asApp, bool automatic);

    // ── The host page's last tab (6.3.0) ─────────────────────────────────────────────────
    /*
     * ALL, GAMES or APPS — the one the user last chose on this host's page, so the page
     * reopens there, after Home and after a restart alike. In the host node beside the pins
     * and the moves, so forgetHost() takes it along and a Tailscale clone shares it.
     * Only a choice made by hand is stored: the page's own fallbacks (an empty tab, a Remote
     * Monitor still held) never overwrite it.
     */
    /// "all", "games" or "apps"; empty when nothing was ever chosen on this host.
    QString lastTabOn(const QString& hostUuid) const;
    void setLastTab(const QString& hostUuid, const QString& tab);

    // ── The Power popup's last choice (8.5.1, issue #51) ─────────────────────────────────
    /*
     * What the user last CONFIRMED in the Power popup opened on this host: one mode for the
     * host and one for this device ("keep", "sleep", "restart", "shutdown"), so the popup
     * reopens on it instead of "Keep on / Shut down" every time. A pair per host, because what
     * this device does depends on the host: "host sleeps, this device stays on" is a choice
     * made about THAT host, and the popup opened with no host (host offline, "+ Add") is there
     * to switch this device off, so it never reads this. The update boxes are not kept: they
     * depend on what is pending at that moment. In the host node, so forgetHost() takes it.
     */
    /// { host, client }; both empty when nothing was ever confirmed on this host.
    QStringList powerChoiceOn(const QString& hostUuid) const;
    void setPowerChoice(const QString& hostUuid, const QString& hostMode, const QString& clientMode);

    // ── How long each game takes to come on screen (7.0.2) ───────────────────────────────
    /*
     * The launch screen says "Taking longer than usual" when the game is late. Until 7.0.2
     * "late" was 20 s for every game, so a title with a slow start — Gears of War: E-Day's
     * anti-cheat takes ~71 s — got the warning on every launch that was going fine.
     *
     * The time is the host's own (GAMESTATE's elapsed_ms when it reports the game ready), kept
     * for the last kLaunchesKept launches that reached the game, per host uuid + NAME like
     * everything else here. Its own group per game, not the hours group: reset() clears hours,
     * not this. A Tailscale clone shares it; forgetHost() takes it along.
     */
    void recordLaunchTime(const QString& hostUuid, const QString& appName, qint64 ms);
    /// When the launch screen should call this game late: the slowest recent launch plus a
    /// quarter, never earlier than kDefaultSlowLaunchMs (which is also the answer with no history).
    qint64 slowLaunchAfterMs(const QString& hostUuid, const QString& appName) const;

    static constexpr int    kLaunchesKept        = 5;
    static constexpr qint64 kDefaultSlowLaunchMs = 20000;
    /// The host's own wait for a game (StreamTweak's LaunchWatcher). A launch past it timed out.
    static constexpr qint64 kLaunchCeilingMs     = 90000;

    /**
     * Desktop and Steam Big Picture are not games and never accumulate hours.
     *
     * Delegates to isSystemApp() in nvapp.h — the single place those two names are spelled,
     * shared with the two app-list sort orders. A fourth copy here is exactly how one of
     * them ends up spelled differently.
     */
    static bool isTracked(const QString& appName);

    /// "18 h 42 m", "42 m", "124 h 05 m". One spelling for every screen that shows it.
    static QString formatDuration(qint64 seconds);

    /// A session shorter than this does not become the host's last played game.
    static constexpr qint64 kMinSessionSeconds = 60;

private:
    PlaytimeManager() = default;

    static QString normalise(const QString& appName);
    static QString digest(const QString& normalisedName);
    static QString gameGroup(const QString& hostUuid, const QString& appName);
    static QString launchGroup(const QString& hostUuid, const QString& appName);
    static QString hostGroup(const QString& hostUuid);
};
