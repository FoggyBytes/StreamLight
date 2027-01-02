#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QQmlEngine;

/**
 * A game's wallpaper and logo (9.0.0, plan phase 4) — QML singleton `GameArt`.
 *
 * Where they come from, in order:
 *   1. StreamTweak 10.5.0 (`GAMEART`): the host knows the game's store and its id there, looks
 *      the pictures up and hands back their addresses — ComputerModel::requestGameArt asks it and
 *      passes the reply to fromHost(). A host that answers for the game is final, even with
 *      nothing: it has already tried Steam by name.
 *   2. No StreamTweak, an older host, a game the host does not list, no answer: Steam's store
 *      search by the game's exact name (letters and digits, case aside), only with Settings →
 *      Interface → *Game art from the internet* on (§9.1: it sends game names to Valve).
 *   3. Nothing: the page falls back on the blurred cover, then the host's picture; Continue writes
 *      the name.
 *
 * ⚠️ Epic's picture (StreamTweak's source "epic", for a game Steam does not have) has the game's
 * title printed in it, so while it is the wallpaper there is NEVER a logo (Marcello, 02/01/2027).
 * It is kept as a kind of its own, "epichero": hero() gives it only when there is no other
 * wallpaper, and logo() then gives nothing, whatever lies on disk from another day or host.
 *
 * The pictures are downloaded HERE, from a short list of image servers only (Steam, GOG,
 * Microsoft, Epic) — an address from the host is never fetched otherwise — and kept beside the covers,
 * in `<box art cache>\art\`, so About's *Cover cache* counts and clears them. A game is looked up
 * until its logo is here: again an hour after any answer without one, and a week after the last
 * one with it (k_RetryEmptySecs, k_RefreshSecs in gameart.cpp), or after the cache is cleared.
 *
 * Asked only for what is on screen: Home asks for its Continue game (the host page will ask for
 * the focused game and its two neighbours).
 */
class GameArtStore : public QObject
{
    Q_OBJECT

    // Bumped whenever a picture arrives or the cache is cleared: read it in a binding over
    // logo()/hero(), which QML cannot see into.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    // Settings → Interface → Game art from the internet (default on).
    Q_PROPERTY(bool online READ online WRITE setOnline NOTIFY onlineChanged)

public:
    static GameArtStore* get(QQmlEngine* engine = nullptr);

    int revision() const { return m_Revision; }
    bool online() const { return m_Online; }
    void setOnline(bool on);

    // "file:///…" of the downloaded picture, or "" when there is none (yet).
    Q_INVOKABLE QString logo(const QString& gameName) const;
    Q_INVOKABLE QString hero(const QString& gameName) const;

    // ── For ComputerModel ────────────────────────────────────────────────────
    // True when the game needs a lookup and none is running; it is then marked busy and the
    // caller must end it with fromHost() or cancel().
    bool begin(const QString& gameName);
    // The host's GAMEART reply; an empty object = no usable answer (older host, ERR, timeout,
    // not in its library), which falls through to Steam by name.
    void fromHost(const QString& gameName, const QJsonObject& reply);
    // Not now (the host is held asleep): nothing is recorded, a later ask tries again.
    void cancel(const QString& gameName);

    // The 16 hex StreamTweak names a game by (LIBRARY, GAMEART): SHA-256 of the trimmed,
    // lower-cased name.
    static QString hostGameId(const QString& gameName);

    // About → Cover cache cleared the folder: forget what is running and redraw.
    void forgetAll();

signals:
    void changed();
    void onlineChanged();

private:
    explicit GameArtStore(QObject* parent = nullptr);

    QString keyOf(const QString& gameName) const;
    QString artDir() const;
    QString findFile(const QString& key, const QString& kind) const;
    bool needsLookup(const QString& key) const;
    void finish(const QString& gameName, const QString& source);

    void searchSteamByName(const QString& gameName);
    void steamSearch(const QString& term, std::function<void(QList<QPair<int, QString>>)> done);
    void pickSteamMatch(const QString& gameName, QList<QPair<int, QString>> found);
    void fetchSteam(const QString& gameName, int appId);
    void fetchPictures(const QString& gameName, const QStringList& heroes,
                       const QStringList& logos, const QString& source);
    void fetchFirst(const QStringList& urls, const QString& destBase,
                    std::function<void(bool)> done);

    static bool allowedImageUrl(const QUrl& url);
    static QString normalised(const QString& name);
    // The name without its edition ("… - Game of the Year Edition", "GOTY", "(Remastered)") and
    // without ™ ® ©. ⚠️ The same rules as StreamTweak's GameArt.WithoutEdition (10.5.0).
    static QString withoutEdition(const QString& name);

    QNetworkAccessManager* m_Nam;
    QSet<QString> m_Busy;           // keys being looked up
    // When a lookup last found nothing, by key — in memory only (26/11/2026): a "nothing" written
    // to disk outlived the host learning the game, so every start of the app asks again.
    QHash<QString, qint64> m_NothingAt;
    int m_Revision = 0;
    bool m_Online = true;
};
