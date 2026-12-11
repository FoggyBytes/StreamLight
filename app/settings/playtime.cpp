#include "settings/playtime.h"
#include "backend/nvapp.h"

#include <QSettings>
#include <QStringList>
#include <QTimeZone>

#define PLAYTIME_PREFIX "playtime/"

// Values inside a game's group.
#define SER_NAME        "name"
#define SER_APPID       "appid"
#define SER_TOTAL       "totalSeconds"
#define SER_COUNT       "sessionCount"
#define SER_LASTPLAYED  "lastPlayed"
#define SER_LASTSECONDS "lastSessionSeconds"
#define SER_FPS         "lastFpsAvg"
#define SER_TARGETFPS   "lastTargetFps"
#define SER_DROPS       "lastDropsPct"
#define SER_JITTERDROPS "lastJitterDropsPct"
#define SER_RTT         "lastRttMs"
#define SER_HOSTLAT     "lastHostLatencyMs"
#define SER_DECODE      "lastDecodeMs"
#define SER_BITRATE     "lastBitrateMbps"

// Which game this host was last played on, stored beside the game groups rather than found
// by walking them: with the pointer written once per session, "what do I resume here" is one
// read instead of loading every record and sorting it by date on every repaint of the card.
#define SER_LASTGAME    "lastGame"

// The games pinned on this host (6.0.0), as a list of readable names in the host node.
#define SER_PINNED      "pinned"

// Entries moved by hand to the other tab (6.1.0), one list of readable names per direction.
#define SER_ASAPPS      "movedToApps"
#define SER_ASGAMES     "movedToGames"

// The host page's tab the user last chose (6.3.0).
#define SER_LASTTAB     "lastTab"

// The host page's order per section (9.0.0): the mode, and the Custom order as readable names.
#define SER_SORTGAMES   "sortGames"
#define SER_SORTAPPS    "sortApps"
#define SER_ORDERGAMES  "orderGames"
#define SER_ORDERAPPS   "orderApps"

// The Power popup's last confirmed choice (8.5.1): the host's mode, then this device's.
#define SER_POWERHOST   "powerHost"
#define SER_POWERCLIENT "powerClient"

// How long each game took to come on screen (7.0.2), in its own group per game ('l' prefix):
// reset() clears a game's HOURS by removing its 'g' group, and a start-up time is not hours.
#define SER_LAUNCHMS    "launchMs"

PlaytimeManager* PlaytimeManager::get()
{
    static PlaytimeManager instance;
    return &instance;
}

bool PlaytimeManager::isTracked(const QString& appName)
{
    return !appName.isEmpty() && !isSystemApp(appName);
}

QString PlaytimeManager::normalise(const QString& appName)
{
    // simplified() rather than trimmed(): it also collapses runs of inner whitespace, so
    // "Hollow  Knight" and "Hollow Knight" are one game. Case folding on top of that, since
    // the streaming server's entry and the library's copy of a title do not always agree on
    // capitalisation.
    //
    // ⚠️ Spelled in nvapp.h (6.0.0), because the list's sort now compares pinned names too
    // and must agree with this store about what counts as the same game.
    return normaliseGameName(appName);
}

QString PlaytimeManager::digest(const QString& normalisedName)
{
    // FNV-1a, 64-bit, over the UTF-8 of the normalised name.
    //
    // A hash rather than the name itself because the name cannot be a settings key at all on
    // Windows — see the header. 64 bits is far more than a library of a few hundred titles
    // needs, and the readable name is stored inside the group anyway, so a collision would
    // be visible rather than silent.
    const QByteArray utf8 = normalisedName.toUtf8();
    quint64 hash = 14695981039346656037ULL;
    for (char c : utf8) {
        hash ^= static_cast<quint8>(c);
        hash *= 1099511628211ULL;
    }
    return QString::number(hash, 16).rightJustified(16, QLatin1Char('0'));
}

QString PlaytimeManager::hostGroup(const QString& hostUuid)
{
    return QStringLiteral(PLAYTIME_PREFIX) + hostUuid;
}

QString PlaytimeManager::gameGroup(const QString& hostUuid, const QString& appName)
{
    // The 'g' prefix keeps a game group from ever colliding with a plain value written at
    // the host level — SER_LASTGAME lives in the same node.
    return hostGroup(hostUuid) + QStringLiteral("/g") + digest(normalise(appName));
}

QString PlaytimeManager::formatDuration(qint64 seconds)
{
    if (seconds < 0) seconds = 0;

    const qint64 hours   = seconds / 3600;
    const qint64 minutes = (seconds % 3600) / 60;

    // A few seconds read "< 1 m", never "0 m" (review 26/11/2026: "0 m total" on a game
    // started once and closed at once looked like a game never played).
    if (seconds > 0 && seconds < 60)
        return QStringLiteral("< 1 m");

    // Under an hour there is no point printing "0 h": the minutes are the whole answer.
    if (hours == 0)
        return QStringLiteral("%1 m").arg(minutes);

    // Two digits on the minutes past the first hour so the numbers line up in a column of
    // rows — the host page prints one of these per game.
    return QStringLiteral("%1 h %2 m")
            .arg(hours)
            .arg(minutes, 2, 10, QLatin1Char('0'));
}

void PlaytimeManager::addSeconds(const QString& hostUuid, const QString& appName,
                                 int appId, qint64 seconds)
{
    if (seconds <= 0 || hostUuid.isEmpty() || !isTracked(appName))
        return;

    QSettings settings;
    settings.beginGroup(gameGroup(hostUuid, appName));

    const qint64 total = settings.value(QStringLiteral(SER_TOTAL), 0).toLongLong() + seconds;
    settings.setValue(QStringLiteral(SER_TOTAL), total);

    // Rewritten every time rather than only on creation: the display name follows the
    // library when a title is corrected (the normalised key is what has to stay put, and a
    // rename that changes the key starts a new record by design), and the id follows the
    // host when apps.json is rebuilt.
    settings.setValue(QStringLiteral(SER_NAME), appName);
    settings.setValue(QStringLiteral(SER_APPID), appId);

    settings.endGroup();
}

void PlaytimeManager::endSession(const QString& hostUuid, const QString& appName, int appId,
                                 qint64 unbankedSeconds, qint64 sessionSeconds,
                                 const PlaytimeSessionStats& stats)
{
    if (hostUuid.isEmpty() || !isTracked(appName))
        return;

    // Only what the flushes have not already taken — see the header.
    addSeconds(hostUuid, appName, appId, unbankedSeconds);

    if (sessionSeconds < kMinSessionSeconds)
        return;

    QSettings settings;
    settings.beginGroup(gameGroup(hostUuid, appName));

    // Counted past the same threshold that decides "last played", and for the same reason:
    // a launch corrected ten seconds later was not a session you had.
    settings.setValue(QStringLiteral(SER_COUNT),
                      settings.value(QStringLiteral(SER_COUNT), 0).toInt() + 1);

    settings.setValue(QStringLiteral(SER_LASTPLAYED),
                      QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    settings.setValue(QStringLiteral(SER_LASTSECONDS), sessionSeconds);

    settings.setValue(QStringLiteral(SER_FPS),         stats.fpsAvg);
    settings.setValue(QStringLiteral(SER_TARGETFPS),   stats.targetFps);
    settings.setValue(QStringLiteral(SER_DROPS),       stats.dropsPct);
    settings.setValue(QStringLiteral(SER_JITTERDROPS), stats.jitterDropsPct);
    settings.setValue(QStringLiteral(SER_RTT),         stats.rttMs);
    settings.setValue(QStringLiteral(SER_HOSTLAT),     stats.hostLatencyMs);
    settings.setValue(QStringLiteral(SER_DECODE),      stats.decodeMs);
    settings.setValue(QStringLiteral(SER_BITRATE),     stats.bitrateMbps);

    settings.endGroup();

    settings.beginGroup(hostGroup(hostUuid));
    settings.setValue(QStringLiteral(SER_LASTGAME), appName);
    settings.endGroup();
}

PlaytimeRecord PlaytimeManager::recordFor(const QString& hostUuid, const QString& appName) const
{
    PlaytimeRecord r;
    if (hostUuid.isEmpty() || appName.isEmpty())
        return r;

    QSettings settings;
    settings.beginGroup(gameGroup(hostUuid, appName));

    // No total means no record: every write path sets it, so its absence is the one
    // reliable "nothing here" test. childKeys() would also answer, at the cost of building
    // a string list for a question a single value already settles.
    if (!settings.contains(QStringLiteral(SER_TOTAL))) {
        settings.endGroup();
        return r;
    }

    r.valid              = true;
    r.name               = settings.value(QStringLiteral(SER_NAME), appName).toString();
    r.appId              = settings.value(QStringLiteral(SER_APPID), 0).toInt();
    r.totalSeconds       = settings.value(QStringLiteral(SER_TOTAL), 0).toLongLong();
    r.sessionCount       = settings.value(QStringLiteral(SER_COUNT), 0).toInt();
    r.lastSessionSeconds = settings.value(QStringLiteral(SER_LASTSECONDS), 0).toLongLong();

    const QString stamp = settings.value(QStringLiteral(SER_LASTPLAYED)).toString();
    if (!stamp.isEmpty()) {
        r.lastPlayed = QDateTime::fromString(stamp, Qt::ISODate);
        r.lastPlayed.setTimeZone(QTimeZone::UTC);
    }

    r.lastFpsAvg          = settings.value(QStringLiteral(SER_FPS),         -1.0f).toFloat();
    r.lastTargetFps       = settings.value(QStringLiteral(SER_TARGETFPS),   0).toInt();
    r.lastDropsPct        = settings.value(QStringLiteral(SER_DROPS),       -1.0f).toFloat();
    r.lastJitterDropsPct  = settings.value(QStringLiteral(SER_JITTERDROPS), -1.0f).toFloat();
    r.lastRttMs           = settings.value(QStringLiteral(SER_RTT),         -1.0f).toFloat();
    r.lastHostLatencyMs   = settings.value(QStringLiteral(SER_HOSTLAT),     -1.0f).toFloat();
    r.lastDecodeMs        = settings.value(QStringLiteral(SER_DECODE),      -1.0f).toFloat();
    r.lastBitrateMbps     = settings.value(QStringLiteral(SER_BITRATE),     -1.0f).toFloat();

    settings.endGroup();
    return r;
}

PlaytimeRecord PlaytimeManager::lastPlayedOn(const QString& hostUuid) const
{
    if (hostUuid.isEmpty())
        return PlaytimeRecord();

    QSettings settings;
    settings.beginGroup(hostGroup(hostUuid));
    const QString name = settings.value(QStringLiteral(SER_LASTGAME)).toString();
    settings.endGroup();

    if (name.isEmpty())
        return PlaytimeRecord();

    // The pointer can outlive the record it names — reset() clears a game without knowing
    // whether it was the last one played. recordFor() returning invalid is the answer in
    // that case, and the caller draws nothing.
    return recordFor(hostUuid, name);
}

void PlaytimeManager::reset(const QString& hostUuid, const QString& appName)
{
    if (hostUuid.isEmpty() || appName.isEmpty())
        return;

    QSettings settings;
    settings.remove(gameGroup(hostUuid, appName));

    // Take the "last played here" pointer with it when it named this game, or the card
    // would go on offering a game with no record behind it.
    settings.beginGroup(hostGroup(hostUuid));
    if (normalise(settings.value(QStringLiteral(SER_LASTGAME)).toString()) == normalise(appName))
        settings.remove(QStringLiteral(SER_LASTGAME));
    settings.endGroup();
}

void PlaytimeManager::migratePins(const QString& hostUuid)
{
    if (hostUuid.isEmpty())
        return;

    QSettings settings;
    settings.beginGroup(hostGroup(hostUuid));
    if (!settings.contains(QStringLiteral(SER_PINNED))) {
        settings.endGroup();
        return;
    }

    // In the order PINNED showed them in 8.8.4: alphabetical (appSortOrder gave every pin the
    // same rank, then the name decided).
    QStringList pins = settings.value(QStringLiteral(SER_PINNED)).toStringList();
    pins.removeAll(QString());
    std::sort(pins.begin(), pins.end(), [](const QString& a, const QString& b) {
        return a.toLower() < b.toLower();
    });

    // In front of any Custom order already there, each name once.
    QStringList order = pins;
    QSet<QString> seen;
    for (const QString& p : std::as_const(pins))
        seen.insert(normalise(p));
    for (const QString& n : settings.value(QStringLiteral(SER_ORDERGAMES)).toStringList()) {
        if (!n.isEmpty() && !seen.contains(normalise(n))) {
            order.append(n);
            seen.insert(normalise(n));
        }
    }
    if (!order.isEmpty())
        settings.setValue(QStringLiteral(SER_ORDERGAMES), order);

    // Someone who pinned games wanted them first: GAMES opens on Custom, unless a mode was
    // already chosen there.
    if (!pins.isEmpty() && !settings.contains(QStringLiteral(SER_SORTGAMES)))
        settings.setValue(QStringLiteral(SER_SORTGAMES), int(SortCustom));

    settings.remove(QStringLiteral(SER_PINNED));
    settings.endGroup();
}

int PlaytimeManager::sortModeOn(const QString& hostUuid, const QString& section) const
{
    if (hostUuid.isEmpty())
        return -1;
    QSettings settings;
    const QString key = hostGroup(hostUuid) + QLatin1Char('/')
                        + QLatin1String(section == QLatin1String("apps") ? SER_SORTAPPS : SER_SORTGAMES);
    bool ok = false;
    const int mode = settings.value(key).toInt(&ok);
    return ok && mode >= SortAZ && mode <= SortLastLaunched ? mode : -1;
}

void PlaytimeManager::setSortMode(const QString& hostUuid, const QString& section, int mode)
{
    if (hostUuid.isEmpty() || mode < SortAZ || mode > SortLastLaunched)
        return;
    QSettings settings;
    settings.setValue(hostGroup(hostUuid) + QLatin1Char('/')
                      + QLatin1String(section == QLatin1String("apps") ? SER_SORTAPPS : SER_SORTGAMES), mode);
}

QStringList PlaytimeManager::customOrderOn(const QString& hostUuid, const QString& section) const
{
    if (hostUuid.isEmpty())
        return QStringList();
    QSettings settings;
    return settings.value(hostGroup(hostUuid) + QLatin1Char('/')
                          + QLatin1String(section == QLatin1String("apps") ? SER_ORDERAPPS : SER_ORDERGAMES))
        .toStringList();
}

void PlaytimeManager::setCustomOrder(const QString& hostUuid, const QString& section, const QStringList& names)
{
    if (hostUuid.isEmpty())
        return;
    QSettings settings;
    const QString key = hostGroup(hostUuid) + QLatin1Char('/')
                        + QLatin1String(section == QLatin1String("apps") ? SER_ORDERAPPS : SER_ORDERGAMES);
    if (names.isEmpty())
        settings.remove(key);
    else
        settings.setValue(key, names);
}

QVariantMap PlaytimeManager::pageOrderSnapshot(const QString& hostUuid) const
{
    QVariantMap out;
    if (hostUuid.isEmpty())
        return out;
    QSettings settings;
    settings.beginGroup(hostGroup(hostUuid));
    for (const char* key : { SER_SORTGAMES, SER_SORTAPPS, SER_ORDERGAMES, SER_ORDERAPPS, SER_ASAPPS, SER_ASGAMES }) {
        if (settings.contains(QLatin1String(key)))
            out.insert(QLatin1String(key), settings.value(QLatin1String(key)));
    }
    settings.endGroup();
    // Marks the map as a snapshot even when the host had nothing stored.
    out.insert(QStringLiteral("_taken"), true);
    return out;
}

void PlaytimeManager::restorePageOrder(const QString& hostUuid, const QVariantMap& snapshot)
{
    if (hostUuid.isEmpty() || !snapshot.value(QStringLiteral("_taken")).toBool())
        return;
    QSettings settings;
    settings.beginGroup(hostGroup(hostUuid));
    for (const char* key : { SER_SORTGAMES, SER_SORTAPPS, SER_ORDERGAMES, SER_ORDERAPPS, SER_ASAPPS, SER_ASGAMES }) {
        const QString k = QLatin1String(key);
        if (snapshot.contains(k)) settings.setValue(k, snapshot.value(k));
        else                      settings.remove(k);
    }
    settings.endGroup();
}

QHash<QString, bool> PlaytimeManager::categoryOverridesOn(const QString& hostUuid) const
{
    QHash<QString, bool> out;
    if (hostUuid.isEmpty())
        return out;

    QSettings settings;
    settings.beginGroup(hostGroup(hostUuid));
    const QStringList asGames = settings.value(QStringLiteral(SER_ASGAMES)).toStringList();
    const QStringList asApps  = settings.value(QStringLiteral(SER_ASAPPS)).toStringList();
    settings.endGroup();

    for (const QString& name : asGames) {
        if (!name.isEmpty())
            out.insert(normalise(name), false);
    }
    for (const QString& name : asApps) {
        if (!name.isEmpty())
            out.insert(normalise(name), true);
    }
    return out;
}

void PlaytimeManager::setCategoryOverride(const QString& hostUuid, const QString& appName,
                                          bool asApp, bool automatic)
{
    if (hostUuid.isEmpty() || appName.isEmpty())
        return;

    QSettings settings;
    settings.beginGroup(hostGroup(hostUuid));

    // Out of both lists first, whatever spelling it went in under — then into the one it now
    // belongs to, unless that is where it would land anyway.
    const QString key = normalise(appName);
    for (const char* list : { SER_ASAPPS, SER_ASGAMES }) {
        QStringList names = settings.value(QLatin1String(list)).toStringList();
        for (int i = names.size() - 1; i >= 0; i--) {
            if (normalise(names.at(i)) == key)
                names.removeAt(i);
        }
        if (asApp != automatic && QLatin1String(list) == QLatin1String(asApp ? SER_ASAPPS : SER_ASGAMES))
            names.append(appName);

        if (names.isEmpty())
            settings.remove(QLatin1String(list));
        else
            settings.setValue(QLatin1String(list), names);
    }
    settings.endGroup();
}

QString PlaytimeManager::lastTabOn(const QString& hostUuid) const
{
    if (hostUuid.isEmpty())
        return QString();

    QSettings settings;
    return settings.value(hostGroup(hostUuid) + QStringLiteral("/" SER_LASTTAB)).toString();
}

void PlaytimeManager::setLastTab(const QString& hostUuid, const QString& tab)
{
    if (hostUuid.isEmpty() || tab.isEmpty())
        return;

    QSettings settings;
    settings.setValue(hostGroup(hostUuid) + QStringLiteral("/" SER_LASTTAB), tab);
}

QStringList PlaytimeManager::powerChoiceOn(const QString& hostUuid) const
{
    if (hostUuid.isEmpty())
        return { QString(), QString() };

    QSettings settings;
    const QString group = hostGroup(hostUuid);
    return { settings.value(group + QStringLiteral("/" SER_POWERHOST)).toString(),
             settings.value(group + QStringLiteral("/" SER_POWERCLIENT)).toString() };
}

void PlaytimeManager::setPowerChoice(const QString& hostUuid, const QString& hostMode,
                                     const QString& clientMode)
{
    if (hostUuid.isEmpty() || hostMode.isEmpty() || clientMode.isEmpty())
        return;

    QSettings settings;
    const QString group = hostGroup(hostUuid);
    settings.setValue(group + QStringLiteral("/" SER_POWERHOST), hostMode);
    settings.setValue(group + QStringLiteral("/" SER_POWERCLIENT), clientMode);
}

QString PlaytimeManager::launchGroup(const QString& hostUuid, const QString& appName)
{
    return hostGroup(hostUuid) + QStringLiteral("/l") + digest(normalise(appName));
}

void PlaytimeManager::recordLaunchTime(const QString& hostUuid, const QString& appName, qint64 ms)
{
    // Zero or less is a host that never said how long it took; past the host's own ceiling it
    // is a launch that timed out rather than one that worked, and neither may set the bar.
    if (hostUuid.isEmpty() || appName.isEmpty() || ms <= 0 || ms > kLaunchCeilingMs)
        return;

    QSettings settings;
    const QString key = launchGroup(hostUuid, appName) + QStringLiteral("/" SER_LAUNCHMS);
    QStringList times = settings.value(key).toStringList();
    times.append(QString::number(ms));
    while (times.size() > kLaunchesKept)
        times.removeFirst();
    settings.setValue(key, times);
}

qint64 PlaytimeManager::slowLaunchAfterMs(const QString& hostUuid, const QString& appName) const
{
    qint64 longest = 0;
    if (!hostUuid.isEmpty() && !appName.isEmpty()) {
        QSettings settings;
        const QStringList times =
                settings.value(launchGroup(hostUuid, appName) + QStringLiteral("/" SER_LAUNCHMS)).toStringList();
        for (const QString& t : times)
            longest = qMax(longest, t.toLongLong());
    }

    // The slowest of the recent launches that worked, plus a quarter: a game that always
    // takes a minute and ten is not "taking longer than usual" at a minute and five. The
    // longest rather than an average, because one warm-cache launch must not make the next
    // cold one look like trouble. Never earlier than the bar every game had before 7.0.2.
    return qMax(kDefaultSlowLaunchMs, longest + longest / 4);
}

void PlaytimeManager::forgetHost(const QString& hostUuid)
{
    if (hostUuid.isEmpty())
        return;

    QSettings settings;
    settings.remove(hostGroup(hostUuid));
}
