#pragma once

#include "backend/boxartmanager.h"
#include "backend/computermanager.h"
#include "streaming/session.h"

#include <QAbstractListModel>
#include <QHash>
#include <QStringList>
#include <QVariant>

class AppModel : public QAbstractListModel
{
    Q_OBJECT

    /**
     * Which part of the host's list the rows show (5.9.0): "games", "apps", "all" (6.1.0 —
     * everything but the host controls, see isAllCategory()), or
     * "" for the whole list unfiltered. Empty by default, so every model built before the tabs
     * existed — the unlock flow looking for Desktop, the host stage — still sees everything.
     * ⚠️ "all" is NOT "": the ALL tab leaves out the 2.0 host controls.
     */
    Q_PROPERTY(QString category READ category WRITE setCategory NOTIFY categoryChanged)
    /// How many entries each tab would show, hidden ones filtered exactly as the rows are.
    Q_PROPERTY(int gamesCount READ gamesCount NOTIFY countsChanged)
    Q_PROPERTY(int appsCount READ appsCount NOTIFY countsChanged)
    Q_PROPERTY(int allCount READ allCount NOTIFY countsChanged)
    /**
     * This client holds a Remote Monitor the server kept after its stream ended. The 2.0
     * servers then send only Resume and Disconnect Monitor, which is the whole app list — so
     * the host page opens on APPS, where those two are.
     */
    Q_PROPERTY(bool remoteMonitorActive READ remoteMonitorActive NOTIFY countsChanged)
    /**
     * The search typed on the host page, applied on top of the category: only rows whose title
     * matches every word stay (LibrarySearch::matchesSearch). Empty shows everything.
     *
     * Read-only here; set through setFilterText(), which tells the page whether the rows moved.
     * ⚠️ The counts above ignore it. The page picks its fallback tab from them, and a search
     * that matches no games must not send it to APPS.
     */
    Q_PROPERTY(QString filterText READ filterText NOTIFY filterTextChanged)
    /**
     * 9.0.0 (plan phase 5): how GAMES or APPS is ordered on this host — PlaytimeManager::SortMode,
     * 0 A-Z, 1 Custom, 2 Last launched. Per section and per host, stored there. With any other
     * category (the search's "all", "" for the unlock flow) the rows are A-Z and this reads 0.
     */
    Q_PROPERTY(int sortMode READ sortMode WRITE setSortMode NOTIFY sortModeChanged)

    enum Roles
    {
        NameRole = Qt::UserRole,
        RunningRole,
        BoxArtRole,
        HiddenRole,
        AppIdRole,
        DirectLaunchRole,
        AppCollectorGameRole,
        OverriddenRole,
        PlaytimeRole,
        IsAppRole,
        ControlRole,
        MovableRole,
        LastPlayedRole,
        AgoRole,
    };

public:
    explicit AppModel(QObject *parent = nullptr);

    QString category() const { return m_Category; }
    void setCategory(const QString& category);
    int gamesCount() const { return m_GamesCount; }
    int appsCount() const { return m_AppsCount; }
    int allCount() const { return m_AllCount; }
    bool remoteMonitorActive() const { return m_RemoteMonitorActive; }
    QString filterText() const { return m_FilterText; }
    int sortMode() const;
    void setSortMode(int mode);

    /**
     * Sets the search. Returns true when the rows were rebuilt (a model reset, so the caller
     * moves the cursor back to the first result), false when the text changed but its words
     * did not — a trailing space, a capital — and the rows, with the cursor on them, stayed.
     */
    Q_INVOKABLE bool setFilterText(const QString& text);

    /// Index of a visible app by id, or -1. Used to relaunch the same entry after a host
    /// confirmation — by id, because the running-game copy shares its name with the game.
    Q_INVOKABLE int indexOfAppId(int appId) const;

    // Must be called before any QAbstractListModel functions
    Q_INVOKABLE void initialize(ComputerManager* computerManager, int computerIndex, bool showHiddenGames);

    Q_INVOKABLE Session* createSessionForApp(int appIndex);

    // Index of a visible app by name, or -1. Used by the remote-unlock flow to find the
    // Desktop app, which is the only thing worth launching on a host where nobody has
    // logged in yet.
    Q_INVOKABLE int indexOfAppNamed(const QString& name) const;

    /// Index of the host's desktop entry under either of its names (isDesktopName()), or -1.
    Q_INVOKABLE int indexOfDesktop() const;

    Q_INVOKABLE int getDirectLaunchAppIndex();

    Q_INVOKABLE int getRunningAppId();

    Q_INVOKABLE QString getRunningAppName();

    Q_INVOKABLE QUrl getRunningAppBoxArt();

    Q_INVOKABLE void quitRunningApp();
    // The PIN unlock's Desktop (9.0.0): quit even when no app was seen running — see
    // ComputerManager::quitRunningApp().
    Q_INVOKABLE void quitUnlockSession();

    // setAppHidden() and setAppDirectLaunch() were removed in 7.0.0: Moonlight's, with no caller
    // left in StreamLight. The two flags they set are still read from the store, so a game hidden
    // or marked for direct launch by an old build keeps behaving as it did.

    // Per-game settings overrides (see AppSettingsManager). The map keys are a
    // subset of: width, height, fps, bitrate, hdr, codec, framepacing, audio.
    // A missing key means "inherit the global setting".
    Q_INVOKABLE QVariantMap getAppOverride(int appIndex);
    Q_INVOKABLE void setAppOverride(int appIndex, const QVariantMap& ov);
    Q_INVOKABLE void clearAppOverride(int appIndex);

    // What a per-game row set to "inherit" will actually run at: the global settings with
    // this host's active profile applied on top — one level down, not the full cascade,
    // because the level above is the dialog the user is looking at. Keyed like an
    // override map (8.8.0); see inheritedValues() in settings/appsettings.h.
    Q_INVOKABLE QVariantMap inheritedValues() const;

    // ── Play time (5.7.0) ────────────────────────────────────────────────────────────────
    /**
     * Everything the per-game panel shows about time played: the total, the last session and
     * how it went. Empty map when this app has no record — a game never streamed, or one of
     * the two entries that are never counted.
     */
    Q_INVOKABLE QVariantMap playtimeFor(int appIndex) const;

    /// Clears one game's play time. The panel offers it because a total nobody can correct
    /// is a total that is eventually wrong.
    Q_INVOKABLE void resetPlaytime(int appIndex);

    /**
     * Drops the cached labels so the rows re-read them.
     *
     * ⚠️ Needed because a session does NOT rebuild this model: the host page stays alive
     * behind the stream and gets its rows back with the same model attached, so without this
     * every row would still be showing the total from before the session that just ended.
     */
    Q_INVOKABLE void refreshPlaytime();

    // ── The section's own order (9.0.0, plan phase 5) ────────────────────────────────────
    /**
     * Moves the row one step left (-1) or right (+1) in the Custom order. Only in Custom; the
     * whole visible order is written down first, so a section never ordered by hand gets an
     * order the moment it is touched. A model reset: the caller re-finds the row by id.
     */
    Q_INVOKABLE bool moveInOrder(int appIndex, int delta);
    /// Puts the entry with this id at this position of the Custom order (a move with the right
    /// stick that arrived from the other section). Nothing outside Custom.
    Q_INVOKABLE void placeAt(int appId, int pos);
    /// Re-reads the moves and the order from the store and rebuilds the rows — after the other
    /// section's model changed them.
    Q_INVOKABLE void reload();
    /// The host's whole page order, to put back when a move is cancelled (PlaytimeManager).
    Q_INVOKABLE QVariantMap orderSnapshot() const;
    Q_INVOKABLE void restoreOrder(const QVariantMap& snapshot);

    // ── GAMES / APPS by hand (6.1.0) ─────────────────────────────────────────────────────
    /**
     * Moves the entry at this row to the other of GAMES and APPS, stores the choice
     * (PlaytimeManager::setCategoryOverride) and rebuilds the rows. Returns true when it now
     * sits under APPS. Does nothing for a host control (role `movable` is false).
     *
     * ⚠️ A model reset: on GAMES or APPS the row leaves the list, so the index passed in is
     * stale afterwards.
     */
    Q_INVOKABLE bool moveToOtherTab(int appIndex);

    /// The tab the user last chose on this host's page, or empty (6.3.0) — stored by
    /// PlaytimeManager::setLastTab, read by the page when it opens.
    Q_INVOKABLE QString savedTab() const;
    Q_INVOKABLE void saveTab(const QString& tab);

    QVariant data(const QModelIndex &index, int role) const override;

    int rowCount(const QModelIndex &parent) const override;

    virtual QHash<int, QByteArray> roleNames() const override;

private slots:
    void handleComputerStateChanged(NvComputer* computer);

    void handleBoxArtLoaded(NvComputer* computer, NvApp app, QUrl image);

signals:
    void computerLost();
    void categoryChanged();
    void countsChanged();
    void filterTextChanged();
    void sortModeChanged();

private:
    void updateAppList(QVector<NvApp> newList);

    /// Does this app belong in the current tab? Always true with no category set.
    bool matchesCategory(const NvApp& app) const;

    /// Does this app's title match the search? Always true with no search set.
    bool matchesFilter(const NvApp& app) const;

    /// APPS rather than GAMES: the user's choice when there is one, isAppsCategory() otherwise.
    /// ⚠️ Use this, never isAppsCategory() directly, anywhere in the model.
    bool isApp(const NvApp& app) const;

    /// Rebuilds m_VisibleApps for the current tab and sorts it, as one model reset.
    void rebuildVisibleApps();

    /// The game last played on this host (LAST PLAYED on its cover) — empty on the APPS tab,
    /// where the running-game copy carries the game's own title and must not be marked.
    QString lastPlayedForSort() const;

    /// "games" or "apps" for a section's order, empty for every other category (A-Z).
    QString orderSection() const;

    /// The rows in the section's order (sortMode): Custom by the stored names, Last launched by
    /// the play-time record, A-Z otherwise; anything Custom does not name, and anything never
    /// launched, after the rest in A-Z. The host's own entries (Desktop, Virtual Display, Steam
    /// Big Picture) lead the A-Z part, as they always did (appSortOrder).
    QVector<NvApp> ordered(const QVector<NvApp>& apps) const;

    /// The visible rows' names, in order — what Custom writes down when first touched.
    QStringList visibleNames() const;

    /// Recounts both tabs and the retained-monitor flag; emits countsChanged when any moved.
    void updateCounts();

    /// Puts m_VisibleApps into the section's order (ordered()). Returns true when the order
    /// actually moved (and the model was reset), false when it was already right.
    bool sortVisibleApps();

    QVector<NvApp> getVisibleApps(const QVector<NvApp>& appList);

    bool isAppCurrentlyVisible(const NvApp& app);

    // Both were uninitialised until 04/08/2026 and read as garbage before initialize() ran.
    // Harmless while nothing looked at them first — and then the re-initialise guard in
    // initialize() did exactly that, and crashed on whatever the pointer happened to be.
    NvComputer* m_Computer = nullptr;
    BoxArtManager m_BoxArtManager;
    ComputerManager* m_ComputerManager = nullptr;
    QVector<NvApp> m_VisibleApps, m_AllApps;
    int m_CurrentGameId;
    bool m_ShowHiddenGames;

    QString m_Category;
    int m_GamesCount = 0;
    int m_AppsCount = 0;
    int m_AllCount = 0;
    bool m_RemoteMonitorActive = false;

    // The search as typed, and its words in LibrarySearch::searchKey() form. The words are
    // what filters; the text is kept so the property reads back what was set.
    QString m_FilterText;
    QStringList m_FilterTokens;

    // Formatted play time by app id, filled on first read of each row.
    //
    // ⚠️ A cache rather than a lookup per data() call, because a ListView asks for a role
    // many times per repaint and each miss would be a QSettings read. Cleared by
    // refreshPlaytime() and by resetPlaytime(), which are the only two ways the underlying
    // value can move while this model is alive.
    mutable QHash<int, QString> m_PlaytimeLabels;

    // "3 days ago" by app id, for the same reason as the labels above.
    mutable QHash<int, QString> m_AgoLabels;

    // The game LAST PLAYED goes on, read once and cleared with the labels above (26/11/2026: it
    // was two QSettings reads for every row LastPlayedRole was asked about).
    mutable QString m_LastPlayedName;
    mutable bool m_LastPlayedKnown = false;

    // The user's GAMES / APPS moves for this host (normalised name → under APPS), read at
    // initialize() and after every move; only this model writes them.
    QHash<QString, bool> m_CategoryOverrides;
};
