#include "appmodel.h"
#include "computermodel.h"

#include "backend/librarysearch.h"
#include "settings/appsettings.h"
#include "settings/playtime.h"
#include "settings/streamingpreferences.h"

AppModel::AppModel(QObject *parent)
    : QAbstractListModel(parent)
{
    connect(&m_BoxArtManager, &BoxArtManager::boxArtLoadComplete,
            this, &AppModel::handleBoxArtLoaded);
}

void AppModel::initialize(ComputerManager* computerManager, int computerIndex, bool showHiddenGames)
{
    // Re-initialising is legitimate (the unlock flow reuses one model across wakes) and used
    // to stack a second connection on top of the first, so every state change was handled
    // twice. AppsScreen never hit it because it builds a fresh model each time.
    if (m_ComputerManager != nullptr) {
        disconnect(m_ComputerManager, &ComputerManager::computerStateChanged,
                   this, &AppModel::handleComputerStateChanged);
    }

    m_ComputerManager = computerManager;
    connect(m_ComputerManager, &ComputerManager::computerStateChanged,
            this, &AppModel::handleComputerStateChanged);

    Q_ASSERT(computerIndex < m_ComputerManager->getComputers().count());
    m_Computer = m_ComputerManager->getComputers().at(computerIndex);
    m_CurrentGameId = m_Computer->currentGameId;
    m_ShowHiddenGames = showHiddenGames;
    // 9.0.0: the pins of 8.8.4 become the first entries of GAMES' Custom order, once.
    PlaytimeManager::get()->migratePins(m_Computer->uuid);
    m_CategoryOverrides = PlaytimeManager::get()->categoryOverridesOn(m_Computer->uuid);

    updateAppList(m_Computer->appList);
}

int AppModel::getRunningAppId()
{
    return m_CurrentGameId;
}

QString AppModel::getRunningAppName()
{
    if (m_CurrentGameId != 0) {
        for (int i = 0; i < m_AllApps.count(); i++) {
            if (m_AllApps[i].id == m_CurrentGameId) {
                return m_AllApps[i].name;
            }
        }
    }

    return nullptr;
}

// The artwork for the app currently running on the host, so the screens that close it can
// stand on the same picture the rest of the app uses. Looks in the full list rather than
// the visible one for the same reason getRunningAppName() does: a hidden game is still the
// one that is running.
QUrl AppModel::getRunningAppBoxArt()
{
    if (m_CurrentGameId != 0) {
        for (int i = 0; i < m_AllApps.count(); i++) {
            if (m_AllApps[i].id == m_CurrentGameId) {
                return m_BoxArtManager.loadBoxArt(m_Computer, m_AllApps[i]);
            }
        }
    }

    return QUrl();
}

int AppModel::indexOfAppNamed(const QString& name) const
{
    for (int i = 0; i < m_VisibleApps.count(); i++) {
        if (m_VisibleApps.at(i).name.compare(name, Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return -1;
}

int AppModel::indexOfDesktop() const
{
    // "Desktop" first: a host whose apps.json lists it and also shows a fallback copy should
    // unlock through the real one.
    const int i = indexOfAppNamed(QStringLiteral("Desktop"));
    if (i >= 0) {
        return i;
    }
    for (int j = 0; j < m_VisibleApps.count(); j++) {
        if (isDesktopName(m_VisibleApps.at(j).name)) {
            return j;
        }
    }
    return -1;
}

int AppModel::indexOfAppId(int appId) const
{
    for (int i = 0; i < m_VisibleApps.count(); i++) {
        if (m_VisibleApps.at(i).id == appId) {
            return i;
        }
    }
    return -1;
}

void AppModel::setCategory(const QString& category)
{
    if (category == m_Category) {
        return;
    }
    m_Category = category;
    rebuildVisibleApps();
    emit categoryChanged();
    emit sortModeChanged();
}

bool AppModel::setFilterText(const QString& text)
{
    if (text == m_FilterText) {
        return false;
    }
    m_FilterText = text;

    // Text that changes no word leaves the rows alone. A reset would put the cursor back on
    // the first result in the middle of typing "half life".
    const QStringList tokens = LibrarySearch::searchTokens(text);
    const bool rebuilt = tokens != m_FilterTokens;
    if (rebuilt) {
        m_FilterTokens = tokens;
        rebuildVisibleApps();
    }
    emit filterTextChanged();
    return rebuilt;
}

void AppModel::rebuildVisibleApps()
{
    // A reset, and the visible list rebuilt from scratch: switching tabs replaces every row,
    // and getVisibleApps() keeps a hidden app only while it is already on screen, which after
    // a switch it never is.
    beginResetModel();
    m_VisibleApps.clear();
    m_VisibleApps = ordered(getVisibleApps(m_AllApps));
    m_PlaytimeLabels.clear();
    m_AgoLabels.clear();
    m_LastPlayedKnown = false;
    endResetModel();
}

bool AppModel::matchesCategory(const NvApp& app) const
{
    if (m_Category.isEmpty()) {
        return true;
    }
    if (m_Category == QLatin1String("all")) {
        return isAllCategory(app);
    }
    return isApp(app) == (m_Category == QLatin1String("apps"));
}

bool AppModel::matchesFilter(const NvApp& app) const
{
    return LibrarySearch::matchesSearch(app.name, m_FilterTokens);
}

bool AppModel::isApp(const NvApp& app) const
{
    // The host controls never leave APPS, whatever a stale entry in the store says.
    if (!m_CategoryOverrides.isEmpty() && !isHostControlEntry(app)) {
        auto it = m_CategoryOverrides.constFind(normaliseGameName(app.name));
        if (it != m_CategoryOverrides.constEnd())
            return *it;
    }
    return isAppsCategory(app);
}

QString AppModel::lastPlayedForSort() const
{
    if (m_Computer == nullptr || m_Category == QLatin1String("apps")) {
        return QString();
    }
    return PlaytimeManager::get()->lastPlayedOn(m_Computer->uuid).name;
}

QString AppModel::orderSection() const
{
    if (m_Category == QLatin1String("games") || m_Category == QLatin1String("apps"))
        return m_Category;
    return QString();
}

int AppModel::sortMode() const
{
    const QString section = orderSection();
    if (m_Computer == nullptr || section.isEmpty())
        return PlaytimeManager::SortAZ;
    const int mode = PlaytimeManager::get()->sortModeOn(m_Computer->uuid, section);
    if (mode >= 0)
        return mode;
    // Never chosen: GAMES by what was played last — the nearest to 8.8.4, which put the last
    // played game first — and APPS A-Z, Desktop leading.
    return section == QLatin1String("games") ? PlaytimeManager::SortLastLaunched : PlaytimeManager::SortAZ;
}

void AppModel::setSortMode(int mode)
{
    const QString section = orderSection();
    if (m_Computer == nullptr || section.isEmpty() || mode == sortMode())
        return;
    // A first visit to Custom starts from the order on screen, not from A-Z.
    if (mode == PlaytimeManager::SortCustom
            && PlaytimeManager::get()->customOrderOn(m_Computer->uuid, section).isEmpty())
        PlaytimeManager::get()->setCustomOrder(m_Computer->uuid, section, visibleNames());
    PlaytimeManager::get()->setSortMode(m_Computer->uuid, section, mode);
    sortVisibleApps();
    emit sortModeChanged();
}

QStringList AppModel::visibleNames() const
{
    QStringList out;
    for (const NvApp& app : m_VisibleApps)
        out.append(app.name);
    return out;
}

QVector<NvApp> AppModel::ordered(const QVector<NvApp>& apps) const
{
    QVector<NvApp> out = apps;
    const int mode = sortMode();

    // The A-Z part, used by every mode for whatever it does not place itself.
    auto azLess = [](const NvApp& a, const NvApp& b) {
        const int oa = appSortOrder(a.name), ob = appSortOrder(b.name);
        if (oa != ob) return oa < ob;
        return a.name.toLower() < b.name.toLower();
    };

    if (m_Computer == nullptr || mode == PlaytimeManager::SortAZ) {
        std::stable_sort(out.begin(), out.end(), azLess);
        return out;
    }

    // One rank per row, read once: the comparator runs O(n log n) times and each read here is
    // a settings read. Lower first; -1 = not placed by this mode, after the placed ones.
    QHash<int, qint64> rank;
    if (mode == PlaytimeManager::SortCustom) {
        const QStringList names = PlaytimeManager::get()->customOrderOn(m_Computer->uuid, orderSection());
        QHash<QString, int> at;
        for (int i = 0; i < names.size(); i++) {
            const QString key = normaliseGameName(names.at(i));
            if (!at.contains(key)) at.insert(key, i);
        }
        for (const NvApp& app : std::as_const(out))
            rank.insert(app.id, at.value(normaliseGameName(app.name), -1));
    }
    else {
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        for (const NvApp& app : std::as_const(out)) {
            qint64 r = -1;
            // A host control is never "played"; the running-game copy shares the game's name.
            if (!isHostControlEntry(app) && PlaytimeManager::isTracked(app.name)) {
                const PlaytimeRecord rec = PlaytimeManager::get()->recordFor(m_Computer->uuid, app.name);
                if (rec.valid && rec.lastPlayed.isValid())
                    r = qMax<qint64>(0, now - rec.lastPlayed.toSecsSinceEpoch());   // newest first
            }
            rank.insert(app.id, r);
        }
    }

    std::stable_sort(out.begin(), out.end(), [&rank, &azLess](const NvApp& a, const NvApp& b) {
        const qint64 ra = rank.value(a.id, -1), rb = rank.value(b.id, -1);
        if ((ra >= 0) != (rb >= 0)) return ra >= 0;
        if (ra >= 0 && ra != rb) return ra < rb;
        return azLess(a, b);
    });
    return out;
}

// The order on screen with this one change, then the names the store had and the screen does
// not show (hidden entries, a search) kept at the end — written as the section's Custom order.
static QStringList withStoredTail(QStringList names, const QStringList& stored)
{
    QSet<QString> seen;
    for (const QString& n : std::as_const(names)) seen.insert(normaliseGameName(n));
    for (const QString& n : stored) {
        if (!seen.contains(normaliseGameName(n))) names.append(n);
    }
    return names;
}

bool AppModel::moveInOrder(int appIndex, int delta)
{
    const QString section = orderSection();
    if (m_Computer == nullptr || section.isEmpty() || sortMode() != PlaytimeManager::SortCustom
            || appIndex < 0 || appIndex >= m_VisibleApps.count())
        return false;
    const int to = appIndex + (delta < 0 ? -1 : 1);
    if (to < 0 || to >= m_VisibleApps.count())
        return false;

    QStringList names = visibleNames();
    names.swapItemsAt(appIndex, to);
    PlaytimeManager::get()->setCustomOrder(m_Computer->uuid, section,
        withStoredTail(names, PlaytimeManager::get()->customOrderOn(m_Computer->uuid, section)));
    sortVisibleApps();
    return true;
}

void AppModel::placeAt(int appId, int pos)
{
    const QString section = orderSection();
    if (m_Computer == nullptr || section.isEmpty() || sortMode() != PlaytimeManager::SortCustom)
        return;
    const int from = indexOfAppId(appId);
    if (from < 0)
        return;
    QStringList names = visibleNames();
    const QString name = names.takeAt(from);
    names.insert(qBound(0, pos, int(names.size())), name);
    PlaytimeManager::get()->setCustomOrder(m_Computer->uuid, section,
        withStoredTail(names, PlaytimeManager::get()->customOrderOn(m_Computer->uuid, section)));
    sortVisibleApps();
}

void AppModel::reload()
{
    if (m_Computer == nullptr)
        return;
    m_CategoryOverrides = PlaytimeManager::get()->categoryOverridesOn(m_Computer->uuid);
    rebuildVisibleApps();
    updateCounts();
    emit sortModeChanged();
}

QVariantMap AppModel::orderSnapshot() const
{
    return m_Computer ? PlaytimeManager::get()->pageOrderSnapshot(m_Computer->uuid) : QVariantMap();
}

void AppModel::restoreOrder(const QVariantMap& snapshot)
{
    if (m_Computer == nullptr)
        return;
    PlaytimeManager::get()->restorePageOrder(m_Computer->uuid, snapshot);
    reload();
}

void AppModel::updateCounts()
{
    int games = 0, apps = 0, all = 0;
    bool monitor = false;
    for (const NvApp& app : std::as_const(m_AllApps)) {
        if (hostControlKind(app.id, app.uuid, app.name) == HostControl::DisconnectMonitor) {
            monitor = true;
        }
        if (!m_ShowHiddenGames && app.hidden) {
            continue;
        }
        if (isApp(app))          apps++;
        else                     games++;
        if (isAllCategory(app))  all++;
    }

    if (games != m_GamesCount || apps != m_AppsCount || all != m_AllCount
            || monitor != m_RemoteMonitorActive) {
        m_GamesCount = games;
        m_AppsCount = apps;
        m_AllCount = all;
        m_RemoteMonitorActive = monitor;
        emit countsChanged();
    }
}

Session* AppModel::createSessionForApp(int appIndex)
{
    // A real check, not only the Q_ASSERT that used to stand here: that is compiled out of a
    // release build, and at() past the end is then undefined behaviour — the crash lands in
    // whatever the stale row pointed at. Every sibling taking an appIndex guards like this;
    // callers already treat null as "no session".
    if (appIndex < 0 || appIndex >= m_VisibleApps.count()) {
        qWarning() << "createSessionForApp: no app at row" << appIndex
                   << "of" << m_VisibleApps.count();
        return nullptr;
    }
    NvApp app = m_VisibleApps.at(appIndex);

    // Apply this game's per-app overrides on top of a clone of the global
    // preferences (the global object is never mutated). The clone is owned by
    // the Session.
    StreamingPreferences* prefs = AppSettingsManager::get()->buildPrefs(
        StreamingPreferences::get(), m_Computer->uuid, app.id);
    Session* session = new Session(m_Computer, app, prefs);
    prefs->setParent(session);
    return session;
}

QVariantMap AppModel::getAppOverride(int appIndex)
{
    QVariantMap m;
    if (appIndex < 0 || appIndex >= m_VisibleApps.count()) {
        return m;
    }
    // ⚠️ Through the shared helpers, never a copy of them. These two functions used to
    // convert by hand and had fallen a release behind: "hue" was missing from both, so the
    // dialog's Philips Hue row wrote a key nobody read and always came back reading Global.
    // A per-game override is stored, cascaded and displayed by three different call sites,
    // and a fourth private idea of which keys exist is how one of them quietly stops working.
    return appOverrideToMap(
        AppSettingsManager::get()->getOverride(m_Computer->uuid, m_VisibleApps.at(appIndex).id));
}

QVariantMap AppModel::inheritedValues() const
{
    if (m_Computer == nullptr) {
        return QVariantMap();
    }
    // Same two steps buildPrefs() takes, minus the third: global, then the host's active
    // profile. Reusing buildPrefs() itself would fold the game's own overrides in and the
    // dialog would end up quoting the user their own answer back as what they inherit.
    QScopedPointer<StreamingPreferences> p(StreamingPreferences::get()->clone());
    applyAppOverride(p.data(), HostProfileManager::get()->activeOverride(m_Computer->uuid));
    // ::inheritedValues, the free function in settings/appsettings.h, not this member.
    return ::inheritedValues(p.data());
}

void AppModel::setAppOverride(int appIndex, const QVariantMap& src)
{
    if (appIndex < 0 || appIndex >= m_VisibleApps.count()) {
        return;
    }
    // Same shared helpers as the read above. The caller rebuilds the whole map from its
    // controls on every change, so a key it does not offer is an override being dropped —
    // which is correct here, because the per-game dialog is the only thing that writes this.
    AppSettingsManager::get()->setOverride(m_Computer->uuid, m_VisibleApps.at(appIndex).id,
                                           appOverrideFromMap(src));
    QModelIndex idx = index(appIndex, 0);
    emit dataChanged(idx, idx, { OverriddenRole });
}

void AppModel::clearAppOverride(int appIndex)
{
    if (appIndex < 0 || appIndex >= m_VisibleApps.count()) {
        return;
    }
    AppSettingsManager::get()->clearOverride(m_Computer->uuid, m_VisibleApps.at(appIndex).id);
    QModelIndex idx = index(appIndex, 0);
    emit dataChanged(idx, idx, { OverriddenRole });
}

int AppModel::getDirectLaunchAppIndex()
{
    for (int i = 0; i < m_VisibleApps.count(); i++) {
        if (m_VisibleApps[i].directLaunch) {
            return i;
        }
    }

    return -1;
}

int AppModel::rowCount(const QModelIndex &parent) const
{
    // For list models only the root node (an invalid parent) should return the list's size. For all
    // other (valid) parents, rowCount() should return 0 so that it does not become a tree model.
    if (parent.isValid())
        return 0;

    return m_VisibleApps.count();
}

QVariant AppModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return QVariant();

    Q_ASSERT(index.row() < m_VisibleApps.count());
    NvApp app = m_VisibleApps.at(index.row());

    switch (role)
    {
    case NameRole:
        return app.name;
    case RunningRole:
        return m_Computer->currentGameId == app.id;
    case BoxArtRole:
        // FIXME: const-correctness
        return const_cast<BoxArtManager&>(m_BoxArtManager).loadBoxArt(m_Computer, app);
    case HiddenRole:
        return app.hidden;
    case AppIdRole:
        return app.id;
    case DirectLaunchRole:
        return app.directLaunch;
    case AppCollectorGameRole:
        return app.isAppCollectorGame;
    case OverriddenRole:
        return AppSettingsManager::get()->hasOverride(m_Computer->uuid, app.id);
    case PlaytimeRole: {
        // Empty string, not "0 m", when there is nothing to say: the row's subtitle appends
        // this after the store name, and a game never streamed should read "Steam", not
        // "Steam · 0 m". Desktop and Steam Big Picture never get one at all.
        auto it = m_PlaytimeLabels.constFind(app.id);
        if (it != m_PlaytimeLabels.constEnd())
            return *it;

        QString label;
        if (PlaytimeManager::isTracked(app.name)) {
            PlaytimeRecord rec = PlaytimeManager::get()->recordFor(m_Computer->uuid, app.name);
            if (rec.valid && rec.totalSeconds > 0)
                label = PlaytimeManager::formatDuration(rec.totalSeconds);
        }
        m_PlaytimeLabels.insert(app.id, label);
        return label;
    }
    case LastPlayedRole: {
        // The game this client last played on this host: LAST PLAYED on its cover (9.0.0).
        // Never an entry of APPS — see lastPlayedForSort().
        if (m_Computer == nullptr || isApp(app) || isHostControlEntry(app))
            return false;
        if (!m_LastPlayedKnown) {
            m_LastPlayedName = lastPlayedForSort();
            m_LastPlayedKnown = true;
        }
        return !m_LastPlayedName.isEmpty() && app.name.compare(m_LastPlayedName, Qt::CaseInsensitive) == 0;
    }
    case AgoRole: {
        // "3 days ago" for the line under the focused game (9.0.0); empty when never launched.
        auto it = m_AgoLabels.constFind(app.id);
        if (it != m_AgoLabels.constEnd())
            return *it;
        QString label;
        if (m_Computer != nullptr && !isHostControlEntry(app) && PlaytimeManager::isTracked(app.name)) {
            const PlaytimeRecord rec = PlaytimeManager::get()->recordFor(m_Computer->uuid, app.name);
            if (rec.valid && rec.lastPlayed.isValid())
                label = ComputerModel::formatAgo(rec.lastPlayed);
        }
        m_AgoLabels.insert(app.id, label);
        return label;
    }
    case IsAppRole:
        return isApp(app);
    case MovableRole:
        return !isHostControlEntry(app);
    case ControlRole:
        return hostControlName(hostControlKind(app.id, app.uuid, app.name));
    default:
        return QVariant();
    }
}

QVariantMap AppModel::playtimeFor(int appIndex) const
{
    QVariantMap out;
    if (appIndex < 0 || appIndex >= m_VisibleApps.count())
        return out;

    const NvApp& app = m_VisibleApps.at(appIndex);
    if (!PlaytimeManager::isTracked(app.name))
        return out;

    PlaytimeRecord rec = PlaytimeManager::get()->recordFor(m_Computer->uuid, app.name);
    if (!rec.valid)
        return out;

    out[QStringLiteral("totalSeconds")]  = (qint64)rec.totalSeconds;
    out[QStringLiteral("total")]         = PlaytimeManager::formatDuration(rec.totalSeconds);
    out[QStringLiteral("sessions")]      = rec.sessionCount;
    out[QStringLiteral("lastSeconds")]   = (qint64)rec.lastSessionSeconds;
    out[QStringLiteral("lastSession")]   = rec.lastSessionSeconds > 0
                                           ? PlaytimeManager::formatDuration(rec.lastSessionSeconds)
                                           : QString();
    // Handed over as a local-time ISO string: QML formats it, because the date format is a
    // user setting and this file has no business knowing which one is picked.
    out[QStringLiteral("lastPlayed")]    = rec.lastPlayed.isValid()
                                           ? rec.lastPlayed.toLocalTime().toString(Qt::ISODate)
                                           : QString();
    // "3 days ago", for the game page (9.0.0) — the wording of Home's Continue.
    out[QStringLiteral("ago")]           = ComputerModel::formatAgo(rec.lastPlayed);

    // Metrics stay raw, -1 included: QML draws a dash for those, and rounding a "never
    // measured" into a number here would throw the distinction away at the only point that
    // still has it.
    out[QStringLiteral("fpsAvg")]        = rec.lastFpsAvg;
    out[QStringLiteral("targetFps")]     = rec.lastTargetFps;
    out[QStringLiteral("dropsPct")]      = rec.lastDropsPct;
    out[QStringLiteral("jitterDropsPct")]= rec.lastJitterDropsPct;
    out[QStringLiteral("rttMs")]         = rec.lastRttMs;
    out[QStringLiteral("hostLatencyMs")] = rec.lastHostLatencyMs;
    out[QStringLiteral("decodeMs")]      = rec.lastDecodeMs;
    out[QStringLiteral("bitrateMbps")]   = rec.lastBitrateMbps;

    return out;
}

void AppModel::resetPlaytime(int appIndex)
{
    if (appIndex < 0 || appIndex >= m_VisibleApps.count())
        return;

    const NvApp& app = m_VisibleApps.at(appIndex);
    PlaytimeManager::get()->reset(m_Computer->uuid, app.name);

    /*
     * ⚠️ Clears the labels but does NOT re-sort, and that is deliberate.
     *
     * Clearing a game can also clear the host's "last played" pointer, which changes the
     * order — and the only caller is the per-game panel, which is open on THIS appIndex while
     * this runs. Re-sorting under it would leave the dialog holding an index that now points
     * at a different game, and every setting it wrote afterwards would land on the wrong one.
     *
     * The order is put right when the panel closes, which is the first moment the index stops
     * mattering: AppsScreen calls refreshPlaytime() from onClosedByUser.
     */
    m_PlaytimeLabels.clear();
    m_AgoLabels.clear();
    m_LastPlayedKnown = false;
    if (!m_VisibleApps.isEmpty()) {
        emit dataChanged(createIndex(0, 0), createIndex(m_VisibleApps.count() - 1, 0),
                         { PlaytimeRole, LastPlayedRole, AgoRole });
    }
}

void AppModel::refreshPlaytime()
{
    m_PlaytimeLabels.clear();
    m_AgoLabels.clear();
    m_LastPlayedKnown = false;
    if (m_VisibleApps.isEmpty() || m_Computer == nullptr)
        return;

    /*
     * ⚠️ A full reset, not a dataChanged() over the play-time role, because the ORDER can
     * have moved: under Last launched the game that just ended is now the first.
     *
     * This is the moment that needs it. A session does not rebuild the host page — it stays
     * alive behind the stream and comes back with the same model — so nothing else would ever
     * re-sort, and the row would go on sitting wherever it was alphabetically while the
     * Continue section named it.
     */
    if (sortVisibleApps())
        return;   // the reset already redrew every row, labels included

    emit dataChanged(createIndex(0, 0), createIndex(m_VisibleApps.count() - 1, 0),
                     { PlaytimeRole, LastPlayedRole, AgoRole });
}

bool AppModel::moveToOtherTab(int appIndex)
{
    if (m_Computer == nullptr || appIndex < 0 || appIndex >= m_VisibleApps.count())
        return false;

    const NvApp app = m_VisibleApps.at(appIndex);
    if (isHostControlEntry(app))
        return false;

    const bool toApps = !isApp(app);
    PlaytimeManager::get()->setCategoryOverride(m_Computer->uuid, app.name, toApps,
                                                isAppsCategory(app));
    m_CategoryOverrides = PlaytimeManager::get()->categoryOverridesOn(m_Computer->uuid);

    // The row leaves GAMES or APPS — the list rebuilt and sorted again. The other section's
    // model learns of it through reload().
    rebuildVisibleApps();
    updateCounts();
    return toApps;
}

QString AppModel::savedTab() const
{
    return m_Computer ? PlaytimeManager::get()->lastTabOn(m_Computer->uuid) : QString();
}

void AppModel::saveTab(const QString& tab)
{
    if (m_Computer)
        PlaytimeManager::get()->setLastTab(m_Computer->uuid, tab);
}

QHash<int, QByteArray> AppModel::roleNames() const
{
    QHash<int, QByteArray> names;

    names[NameRole] = "name";
    names[RunningRole] = "running";
    names[BoxArtRole] = "boxart";
    names[HiddenRole] = "hidden";
    names[AppIdRole] = "appid";
    names[DirectLaunchRole] = "directLaunch";
    names[AppCollectorGameRole] = "appCollectorGame";
    names[OverriddenRole] = "overridden";
    names[PlaytimeRole] = "playtime";
    names[IsAppRole] = "isApp";
    names[ControlRole] = "control";
    names[MovableRole] = "movable";
    names[LastPlayedRole] = "lastPlayed";
    names[AgoRole] = "ago";

    return names;
}

void AppModel::quitRunningApp()
{
    m_ComputerManager->quitRunningApp(m_Computer);
}

void AppModel::quitUnlockSession()
{
    m_ComputerManager->quitRunningApp(m_Computer, true);
}

bool AppModel::isAppCurrentlyVisible(const NvApp& app)
{
    for (const NvApp& visibleApp : std::as_const(m_VisibleApps)) {
        if (app.id == visibleApp.id) {
            return true;
        }
    }

    return false;
}

QVector<NvApp> AppModel::getVisibleApps(const QVector<NvApp>& appList)
{
    QVector<NvApp> visibleApps;

    for (const NvApp& app : appList) {
        // Don't immediately hide games that were previously visible. This
        // allows users to easily uncheck the "Hide App" checkbox if they
        // check it by mistake.
        // The search applies here, not only on a rebuild, so a poll during a search inserts
        // only what matches.
        if (!matchesCategory(app) || !matchesFilter(app)) {
            continue;
        }
        if (m_ShowHiddenGames || !app.hidden || isAppCurrentlyVisible(app)) {
            visibleApps.append(app);
        }
    }

    return visibleApps;
}

void AppModel::updateAppList(QVector<NvApp> newList)
{
    m_AllApps = newList;

    QVector<NvApp> newVisibleList = getVisibleApps(newList);

    // Process removals and updates first
    for (int i = 0; i < m_VisibleApps.count(); i++) {
        const NvApp& existingApp = m_VisibleApps.at(i);

        bool found = false;
        for (const NvApp& newApp : std::as_const(newVisibleList)) {
            if (existingApp.id == newApp.id) {
                // If the data changed, update it in our list
                if (existingApp != newApp) {
                    m_VisibleApps.replace(i, newApp);
                    emit dataChanged(createIndex(i, 0), createIndex(i, 0));
                }

                found = true;
                break;
            }
        }

        if (!found) {
            beginRemoveRows(QModelIndex(), i, i);
            m_VisibleApps.removeAt(i);
            endRemoveRows();
            i--;
        }
    }

    // Process additions now: each at the end, then sortVisibleApps() below puts them in the
    // section's order (9.0.0 — the order is no longer one fixed rule an insertion can follow).
    for (const NvApp& newApp : std::as_const(newVisibleList)) {
        bool found = false;
        for (const NvApp& existingApp : std::as_const(m_VisibleApps)) {
            if (existingApp.id == newApp.id) {
                found = true;
                break;
            }
        }
        if (!found) {
            const int at = m_VisibleApps.size();
            beginInsertRows(QModelIndex(), at, at);
            m_VisibleApps.append(newApp);
            endInsertRows();
        }
    }

    /*
     * ⚠️ This replaces a `Q_ASSERT(newVisibleList == m_VisibleApps)`, and the change is
     * deliberate rather than a way of silencing it.
     *
     * The assert held because the incoming list was already sorted the same way this loop
     * inserts. That stopped being guaranteed the moment the order started depending on which
     * game was played last: NvComputer::sortAppList() only runs when the app list itself
     * changes, so after a session ends the model has re-sorted (refreshPlaytime) while the
     * host's copy still carries the old order — and the next poll would hand it back that way.
     *
     * Reconciling is strictly better than asserting: it fixes the order instead of complaining
     * about it in debug builds and doing nothing in release ones. And it costs nothing in the
     * ordinary case, where the list is already in order and sortVisibleApps() returns false
     * without touching the model.
     */
    sortVisibleApps();

    updateCounts();
}

bool AppModel::sortVisibleApps()
{
    if (m_VisibleApps.isEmpty() || m_Computer == nullptr)
        return false;

    const QVector<NvApp> sorted = ordered(m_VisibleApps);
    if (sorted == m_VisibleApps)
        return false;

    // A reset rather than moveRows: it fires after a session, a change of mode and a step of
    // a move — the page finds its row again by id each time.
    beginResetModel();
    m_VisibleApps = sorted;
    endResetModel();
    return true;
}

void AppModel::handleComputerStateChanged(NvComputer* computer)
{
    // Ignore updates for computers that aren't ours
    if (computer != m_Computer) {
        return;
    }

    // If the computer has gone offline or we've been unpaired,
    // signal the UI so we can go back to the PC view.
    if (m_Computer->state == NvComputer::CS_OFFLINE ||
            m_Computer->pairState == NvComputer::PS_NOT_PAIRED) {
        emit computerLost();
        return;
    }

    // First, process additions/removals from the app list. This
    // is required because the new game may now be running, so
    // we can't check that first.
    if (computer->appList != m_AllApps) {
        updateAppList(computer->appList);
    }

    // Finally, process changes to the active app
    if (computer->currentGameId != m_CurrentGameId) {
        // First, invalidate the running state of newly running game
        for (int i = 0; i < m_VisibleApps.count(); i++) {
            if (m_VisibleApps[i].id == computer->currentGameId) {
                emit dataChanged(createIndex(i, 0),
                                 createIndex(i, 0),
                                 QVector<int>() << RunningRole);
                break;
            }
        }

        // Next, invalidate the running state of the old game (if it exists)
        if (m_CurrentGameId != 0) {
            for (int i = 0; i < m_VisibleApps.count(); i++) {
                if (m_VisibleApps[i].id == m_CurrentGameId) {
                    emit dataChanged(createIndex(i, 0),
                                     createIndex(i, 0),
                                     QVector<int>() << RunningRole);
                    break;
                }
            }
        }

        // Now update our internal state
        m_CurrentGameId = m_Computer->currentGameId;
    }
}

void AppModel::handleBoxArtLoaded(NvComputer* computer, NvApp app, QUrl /* image */)
{
    Q_ASSERT(computer == m_Computer);

    int index = m_VisibleApps.indexOf(app);

    // Make sure we're not delivering a callback to an app that's already been removed
    if (index >= 0) {
        // Let our view know the box art data has changed for this app
        emit dataChanged(createIndex(index, 0),
                         createIndex(index, 0),
                         QVector<int>() << BoxArtRole);
    }
    else {
        qWarning() << "App not found for box art callback:" << app.name;
    }
}
