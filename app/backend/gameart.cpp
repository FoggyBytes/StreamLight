#include "gameart.h"

#include "path.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>
#include <QUrlQuery>

#include <memory>

namespace {

const char* k_OnlineKey = "gameart/online";
const char* k_SteamCdn = "https://shared.fastly.steamstatic.com/store_item_assets/";
// A Steam library_hero_2x is ~0.8-1.5 MB, an Xbox SuperHeroArt ~2 MB; anything this big is not
// a picture we asked for.
constexpr qint64 k_MaxBytes = 12 * 1024 * 1024;
// Nothing found: ask again after an hour, and at every start of the app (it is remembered in
// memory only); the logo found: again after a week (k_RefreshSecs). ⚠️ 04/12/2026: «something
// found» used to be enough, so a game with its wallpaper but no logo never asked again — and when
// StreamTweak 10.5.0 learnt the logos of newer Steam games (under a hash of their own), Rayman,
// Phantom Blade Zero and Zero Parades kept their names on Home. A wallpaper without a logo now
// counts as «not done»: asked again like nothing, and the wallpaper is not downloaded twice. ⚠️ 26/11/2026: a host
// asked right after it started answers before its library is loaded, and The Witcher 3 (GOG)
// stayed without its logo on the SER9 although the host had found it on GOG a quarter of an hour
// later — the "nothing" was a file on disk, kept for a day.
constexpr qint64 k_RetryEmptySecs = 3600;
// And even a game with both pictures is asked again after a week (04/12/2026, Marcello: «a volte le
// cover vengono aggiornate, per un'espansione o una nuova versione») — StreamTweak looks its own
// answers up again after the same 7 days (GameArt.Fresh).
constexpr qint64 k_RefreshSecs = 7 * 24 * 3600;
// The kinds of wallpaper on disk (gameart.h): Epic's, with the title printed in it, is apart.
const QString k_Hero = QStringLiteral("hero");
const QString k_EpicHero = QStringLiteral("epichero");

qint64 ageSecs(const QString& file)
{
    return QFileInfo(file).lastModified().secsTo(QDateTime::currentDateTime());
}

QNetworkRequest makeRequest(const QUrl& url)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("StreamLight"));
    req.setTransferTimeout(15000);
    // Only within the same server: an image server that redirected elsewhere is not followed.
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    return req;
}

/*
 * Is this picture a logo? (26/11/2026, review of the 9.0.0 UI.) The stores call many things a
 * "logo": measured that day, gamesdb.gog.com's is a 1600 × 740 banner with its background and 0 %
 * transparent pixels (seven games out of seven — The Witcher 3 showed on Home as a second cover),
 * Xbox's is the Store's square icon (50-300 px, sometimes a JPEG); Steam's eight out of eight are
 * transparent, 82-100 % of the border clear. So a picture is drawn as a logo only if:
 *   • it has an alpha channel;
 *   • at least 60 % of its border is transparent (a logotype floats; a banner touches its edges);
 *   • at least 20 % of it is transparent (not a filled box), and at most 95 % of what is drawn
 *     — its transparent margins cut away — is (not an empty file). ⚠️ 04/12/2026: the 95 % was
 *     on the whole canvas, and Phantom Blade Zero's logo, a thin line of letters on a 1280 × 720
 *     canvas, is 98.9 % transparent there and 91 % inside what it draws: it was taken for empty;
 *   • what is drawn, its transparent margins cut away, is at least 200 px wide.
 * Anything else: a null image and the reason, and the game shows its name — better the name than a
 * wrong logo. The picture comes back cut to what is drawn (as Playnite's logo processor does), so
 * every logo starts at the left edge and its height means the same thing from game to game.
 */
QImage checkedLogo(const QImage& src, QString* why)
{
    if (src.isNull()) { *why = QStringLiteral("unreadable"); return QImage(); }
    if (!src.hasAlphaChannel()) { *why = QStringLiteral("no alpha channel"); return QImage(); }

    const QImage img = src.convertToFormat(QImage::Format_ARGB32);
    const int w = img.width(), h = img.height();
    constexpr int k_Clear = 16;

    qint64 all = 0, clear = 0, edge = 0, edgeClear = 0;
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; ++y) {
        const QRgb* line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        const bool rowEdge = (y == 0 || y == h - 1);
        for (int x = 0; x < w; ++x) {
            const bool isClear = qAlpha(line[x]) < k_Clear;
            ++all;
            if (isClear) ++clear;
            if (rowEdge || x == 0 || x == w - 1) {
                ++edge;
                if (isClear) ++edgeClear;
            }
            if (!isClear) {
                x0 = qMin(x0, x); x1 = qMax(x1, x);
                y0 = qMin(y0, y); y1 = qMax(y1, y);
            }
        }
    }

    const double clearShare = all > 0 ? double(clear) / all : 0.0;
    const double edgeShare = edge > 0 ? double(edgeClear) / edge : 0.0;
    if (edgeShare < 0.60) {
        *why = QStringLiteral("border %1 % transparent").arg(qRound(edgeShare * 100));
        return QImage();
    }
    if (clearShare < 0.20 || x1 < 0) {
        *why = QStringLiteral("%1 % transparent").arg(qRound(clearShare * 100));
        return QImage();
    }
    // Empty: judged inside what is drawn, not on the whole canvas (see above).
    const double drawnArea = double(x1 - x0 + 1) * double(y1 - y0 + 1);
    const double clearInDrawn = 1.0 - double(all - clear) / drawnArea;
    if (clearInDrawn > 0.95) {
        *why = QStringLiteral("%1 % transparent inside what it draws").arg(qRound(clearInDrawn * 100));
        return QImage();
    }
    if (x1 - x0 + 1 < 200) {
        *why = QStringLiteral("%1 px wide once trimmed").arg(x1 - x0 + 1);
        return QImage();
    }
    return img.copy(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

}

GameArtStore* GameArtStore::get(QQmlEngine*)
{
    static GameArtStore* instance = new GameArtStore();
    return instance;
}

GameArtStore::GameArtStore(QObject* parent)
    : QObject(parent),
      m_Nam(new QNetworkAccessManager(this))
{
    m_Online = QSettings().value(k_OnlineKey, true).toBool();

    // ⚠️ Once (26/11/2026): the pictures saved before logos were checked (checkedLogo) may hold
    // GOG's opaque banner as a "logo", and a game with any picture on disk is never looked up
    // again — so the whole folder goes, and each game is fetched anew the next time it is shown.
    // The mark is a setting, not a file there: About counts every file in that folder as a picture.
    QSettings settings;
    if (!settings.value(QStringLiteral("gameart/logosChecked"), false).toBool()) {
        const QDir dir(artDir());
        if (dir.exists()) {
            for (const QString& name : dir.entryList(QDir::Files))
                QFile::remove(dir.filePath(name));
            qInfo() << "[gameart] pictures saved before logos were checked: cleared";
        }
        settings.setValue(QStringLiteral("gameart/logosChecked"), true);
    }
}

void GameArtStore::setOnline(bool on)
{
    if (on == m_Online) return;
    m_Online = on;
    QSettings().setValue(k_OnlineKey, on);
    emit onlineChanged();
}

QString GameArtStore::hostGameId(const QString& gameName)
{
    // As StreamTweak's GameId(): SHA-256 over the trimmed, lower-cased name, 16 hex, upper case.
    return QString::fromLatin1(QCryptographicHash::hash(gameName.trimmed().toLower().toUtf8(),
                                                        QCryptographicHash::Sha256).toHex().left(16)).toUpper();
}

QString GameArtStore::normalised(const QString& name)
{
    QString out;
    out.reserve(name.size());
    for (const QChar c : name.toLower()) {
        if (c.isLetterOrNumber()) out.append(c);
    }
    return out;
}

QString GameArtStore::keyOf(const QString& gameName) const
{
    return QString::fromLatin1(QCryptographicHash::hash(gameName.simplified().toLower().toUtf8(),
                                                        QCryptographicHash::Sha1).toHex().left(20));
}

QString GameArtStore::artDir() const
{
    return Path::getBoxArtCacheDir() + QStringLiteral("/art");
}

QString GameArtStore::findFile(const QString& key, const QString& kind) const
{
    const QDir dir(artDir());
    const QString prefix = key + QLatin1Char('.') + kind + QLatin1Char('.');
    // Only "<key>.<kind>.<ext>": QSaveFile writes beside the file as "<key>.<kind>.<ext>.XXXXXX"
    // while a download lands (and leaves it behind if the app stops then), and that is not a
    // picture to show (26/11/2026).
    for (const QString& name : dir.entryList({ prefix + QLatin1Char('*') }, QDir::Files)) {
        if (!name.mid(prefix.size()).contains(QLatin1Char('.')))
            return dir.filePath(name);
    }
    return QString();
}

QString GameArtStore::logo(const QString& gameName) const
{
    if (gameName.trimmed().isEmpty()) return QString();
    const QString key = keyOf(gameName);
    // Epic's picture is the wallpaper: the title is already in it (gameart.h).
    if (findFile(key, k_Hero).isEmpty() && !findFile(key, k_EpicHero).isEmpty()) return QString();
    const QString f = findFile(key, QStringLiteral("logo"));
    return f.isEmpty() ? QString() : QUrl::fromLocalFile(f).toString();
}

QString GameArtStore::hero(const QString& gameName) const
{
    if (gameName.trimmed().isEmpty()) return QString();
    const QString key = keyOf(gameName);
    QString f = findFile(key, k_Hero);
    if (f.isEmpty()) f = findFile(key, k_EpicHero);
    return f.isEmpty() ? QString() : QUrl::fromLocalFile(f).toString();
}

bool GameArtStore::needsLookup(const QString& key) const
{
    // Asked within the hour (m_NothingAt = when it was last asked): not again, whatever came back —
    // a failed refresh must not turn into a loop.
    const auto it = m_NothingAt.constFind(key);
    if (it != m_NothingAt.constEnd() && QDateTime::currentSecsSinceEpoch() - *it <= k_RetryEmptySecs)
        return false;
    // Done: the logo here, younger than a week.
    const QString logo = findFile(key, QStringLiteral("logo"));
    return logo.isEmpty() || ageSecs(logo) > k_RefreshSecs;
}

bool GameArtStore::begin(const QString& gameName)
{
    if (gameName.trimmed().isEmpty()) return false;
    const QString key = keyOf(gameName);
    if (m_Busy.contains(key) || !needsLookup(key)) return false;
    m_Busy.insert(key);
    return true;
}

void GameArtStore::cancel(const QString& gameName)
{
    m_Busy.remove(keyOf(gameName));
}

void GameArtStore::forgetAll()
{
    m_Busy.clear();
    m_NothingAt.clear();
    m_Revision++;
    emit changed();
}

void GameArtStore::fromHost(const QString& gameName, const QJsonObject& reply)
{
    if (reply.value(QStringLiteral("known")).toBool() && !reply.value(QStringLiteral("pending")).toBool()) {
        // The host answered for this game: its word is final, even an empty one.
        QStringList heroes, logos;
        const QString hero = reply.value(QStringLiteral("hero")).toString();
        const QString logo = reply.value(QStringLiteral("logo")).toString();
        if (!hero.isEmpty()) heroes << hero;
        if (!logo.isEmpty()) logos << logo;
        fetchPictures(gameName, heroes, logos, QStringLiteral("host · ") + reply.value(QStringLiteral("source")).toString());
        return;
    }
    if (m_Online) {
        searchSteamByName(gameName);
        return;
    }
    finish(gameName, QString());
}

void GameArtStore::finish(const QString& gameName, const QString& source)
{
    const QString key = keyOf(gameName);
    m_Busy.remove(key);
    // The marker of 9.0.0 development, if one is left: no longer read.
    QFile::remove(artDir() + QLatin1Char('/') + key + QStringLiteral(".checked"));

    // What the pages will show, by the rule of logo() and hero().
    const bool hasHero = !hero(gameName).isEmpty();
    const bool hasLogo = !logo(gameName).isEmpty();
    // When it was last asked, whatever came back: needsLookup() waits an hour before asking again,
    // then only for a game without its logo or with one older than a week.
    m_NothingAt.insert(key, QDateTime::currentSecsSinceEpoch());
    qInfo().noquote() << "[gameart]" << gameName << "->" << (source.isEmpty() ? QStringLiteral("nothing") : source)
                      << (hasHero ? "· wallpaper" : "") << (hasLogo ? "· logo" : "");
    m_Revision++;
    emit changed();
}

// ── Steam ──────────────────────────────────────────────────────────────────

QString GameArtStore::withoutEdition(const QString& name)
{
    static const QString words = QStringLiteral(
        "game of the year|goty|definitive|complete|ultimate|deluxe|gold|enhanced|anniversary|"
        "special|premium|legendary|collector'?s|digital deluxe|director'?s cut|remaster(?:ed)?|edition");
    // ⚠️ Raw strings (26/11/2026, review): written as "\s", "\S" in plain literals the compiler
    // dropped the backslash (warning C4129) and the three patterns looked for the letters s and S —
    // so no edition was ever stripped on this side, and The Witcher 3 GOTY found nothing on Steam
    // by name. \x{…} for the dashes: PCRE2 does not read \u.
    static const QRegularExpression tails[] = {
        // "Name - Game of the Year Edition", "Name: Definitive Edition" — only edition words after
        // the separator: "Skyrim Special Edition" after the colon is a name, not an edition.
        QRegularExpression(QStringLiteral(R"re(^(.*\S)\s*(?:\s[-\x{2013}\x{2014}]\s|:\s)\s*(?:the\s+)?(?:(?:)re")
                               + words + QStringLiteral(R"re()\s*)+$)re"),
                           QRegularExpression::CaseInsensitiveOption),
        // "Name (Remastered)", "Name [GOTY]"
        QRegularExpression(QStringLiteral(R"re(^(.*\S)\s*[\(\[]\s*(?:(?:)re") + words
                               + QStringLiteral(R"re()\s*)+[\)\]]$)re"),
                           QRegularExpression::CaseInsensitiveOption),
        // "Name Gold Edition", "Name GOTY", "Name Remastered" — ending on a word that says edition,
        // so "Fool's Gold" stays whole.
        QRegularExpression(QStringLiteral(R"re(^(.*?\S)\s+(?:(?:)re") + words
                               + QStringLiteral(R"re()\s+)*(?:edition|goty|remaster(?:ed)?|director'?s cut|game of the year)$)re"),
                           QRegularExpression::CaseInsensitiveOption),
    };
    QString s = name;
    s.remove(QChar(0x2122)).remove(QChar(0x00AE)).remove(QChar(0x00A9));
    s = s.trimmed();
    for (int pass = 0; pass < 2; ++pass) {
        for (const QRegularExpression& re : tails) {
            const QRegularExpressionMatch m = re.match(s);
            if (m.hasMatch() && !m.captured(1).trimmed().isEmpty()) {
                s = m.captured(1).trimmed();
                break;
            }
        }
    }
    return s;
}

void GameArtStore::steamSearch(const QString& term, std::function<void(QList<QPair<int, QString>>)> done)
{
    QUrl url(QStringLiteral("https://store.steampowered.com/api/storesearch/"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("cc"), QStringLiteral("US"));
    q.addQueryItem(QStringLiteral("l"), QStringLiteral("english"));
    q.addQueryItem(QStringLiteral("term"), term.trimmed());
    url.setQuery(q);

    QNetworkReply* reply = m_Nam->get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, this, [reply, done]() {
        reply->deleteLater();
        QList<QPair<int, QString>> found;
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonArray items = QJsonDocument::fromJson(reply->readAll()).object()
                                         .value(QStringLiteral("items")).toArray();
            for (const QJsonValue& v : items) {
                const QJsonObject it = v.toObject();
                if (it.value(QStringLiteral("type")).toString() != QStringLiteral("app")) continue;
                const int id = it.value(QStringLiteral("id")).toInt();
                if (id > 0) found.append({ id, it.value(QStringLiteral("name")).toString() });
            }
        }
        done(found);
    });
}

/*
 * Never "the closest": a wrong wallpaper is worse than none. The same name first (letters and
 * digits, case aside); then, when there is none, the same name without its edition on both sides,
 * and only when exactly one game matches (26/11/2026: the store names of other stores carry
 * editions Steam's often does not — "The Witcher 3: Wild Hunt - Game of the Year Edition").
 */
void GameArtStore::searchSteamByName(const QString& gameName)
{
    steamSearch(gameName, [this, gameName](QList<QPair<int, QString>> found) {
        const QString want = normalised(gameName);
        for (const auto& f : std::as_const(found)) {
            if (!want.isEmpty() && normalised(f.second) == want) {
                fetchSteam(gameName, f.first);
                return;
            }
        }
        const QString base = withoutEdition(gameName);
        if (base != gameName.trimmed()) {
            steamSearch(base, [this, gameName, found](QList<QPair<int, QString>> more) {
                pickSteamMatch(gameName, found + more);
            });
            return;
        }
        pickSteamMatch(gameName, found);
    });
}

void GameArtStore::pickSteamMatch(const QString& gameName, QList<QPair<int, QString>> found)
{
    const QString want = normalised(withoutEdition(gameName));
    QSet<int> ids;
    if (!want.isEmpty()) {
        for (const auto& f : std::as_const(found)) {
            if (normalised(withoutEdition(f.second)) == want) ids.insert(f.first);
        }
    }
    if (ids.size() == 1) fetchSteam(gameName, *ids.constBegin());
    else finish(gameName, QString());
}

void GameArtStore::fetchSteam(const QString& gameName, int appId)
{
    // The current pictures carry a hashed name, listed by IStoreBrowseService; the old unhashed
    // names still answer and are the fallback. The logo is not listed: only its old name.
    const QJsonObject body {
        { QStringLiteral("ids"), QJsonArray { QJsonObject { { QStringLiteral("appid"), appId } } } },
        { QStringLiteral("context"), QJsonObject { { QStringLiteral("country_code"), QStringLiteral("US") } } },
        { QStringLiteral("data_request"), QJsonObject { { QStringLiteral("include_assets"), true } } },
    };
    const QUrl url = QUrl::fromEncoded(
        QByteArrayLiteral("https://api.steampowered.com/IStoreBrowseService/GetItems/v1/?input_json=")
        + QUrl::toPercentEncoding(QString::fromUtf8(QJsonDocument(body).toJson(QJsonDocument::Compact))));

    QNetworkReply* reply = m_Nam->get(makeRequest(url));
    connect(reply, &QNetworkReply::finished, this, [this, reply, gameName, appId]() {
        reply->deleteLater();
        QStringList heroes;
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonArray items = QJsonDocument::fromJson(reply->readAll()).object()
                                         .value(QStringLiteral("response")).toObject()
                                         .value(QStringLiteral("store_items")).toArray();
            for (const QJsonValue& v : items) {
                const QJsonObject assets = v.toObject().value(QStringLiteral("assets")).toObject();
                const QString format = assets.value(QStringLiteral("asset_url_format")).toString();
                for (const char* field : { "library_hero_2x", "library_hero" }) {
                    const QString file = assets.value(QLatin1String(field)).toString();
                    if (!format.isEmpty() && !file.isEmpty())
                        heroes << QLatin1String(k_SteamCdn) + QString(format).replace(QStringLiteral("${FILENAME}"), file);
                }
            }
        }
        const QString folder = QLatin1String(k_SteamCdn) + QStringLiteral("steam/apps/%1/").arg(appId);
        heroes << folder + QStringLiteral("library_hero_2x.jpg") << folder + QStringLiteral("library_hero.jpg");
        const QStringList logos { folder + QStringLiteral("logo_2x.png"), folder + QStringLiteral("logo.png") };
        fetchPictures(gameName, heroes, logos, QStringLiteral("steam by name"));
    });
}

// ── Downloads ──────────────────────────────────────────────────────────────

bool GameArtStore::allowedImageUrl(const QUrl& url)
{
    if (!url.isValid() || url.scheme() != QStringLiteral("https")) return false;
    const QString host = url.host().toLower();
    static const QStringList exact {
        QStringLiteral("steamcdn-a.akamaihd.net"),
        QStringLiteral("images.gog.com"),
        QStringLiteral("store-images.s-microsoft.com"),
        QStringLiteral("cdn1.epicgames.com"),
    };
    static const QStringList suffixes {
        QStringLiteral(".steamstatic.com"),
        QStringLiteral(".gog-statics.com"),
    };
    if (exact.contains(host)) return true;
    for (const QString& s : suffixes) {
        if (host.endsWith(s)) return true;
    }
    return false;
}

void GameArtStore::fetchPictures(const QString& gameName, const QStringList& heroes,
                                 const QStringList& logos, const QString& source)
{
    const QString base = artDir() + QLatin1Char('/') + keyOf(gameName);
    QDir().mkpath(artDir());
    // Asked again for the logo alone (04/12/2026): a wallpaper already here and younger than a week
    // is not downloaded again.
    const bool epic = source.endsWith(QStringLiteral(" epic"));
    const QString kind = epic ? k_EpicHero : k_Hero;
    const QString heroFile = findFile(keyOf(gameName), kind);
    const bool haveHero = !heroFile.isEmpty() && ageSecs(heroFile) <= k_RefreshSecs;

    auto pending = std::make_shared<int>(2);
    auto done = [this, gameName, source, pending](bool) {
        if (--*pending == 0) finish(gameName, source);
    };
    fetchFirst(haveHero ? QStringList() : heroes, base + QLatin1Char('.') + kind, done);
    fetchFirst(epic ? QStringList() : logos, base + QStringLiteral(".logo"), done);
}

void GameArtStore::fetchFirst(const QStringList& urls, const QString& destBase,
                              std::function<void(bool)> done)
{
    if (urls.isEmpty()) {
        done(false);
        return;
    }
    const QUrl url(urls.first());
    const QStringList rest = urls.mid(1);
    if (!allowedImageUrl(url)) {
        qWarning().noquote() << "[gameart] not an image server we fetch from:" << url.host();
        fetchFirst(rest, destBase, done);
        return;
    }

    QNetworkReply* reply = m_Nam->get(makeRequest(url));
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
        if (received > k_MaxBytes) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, rest, destBase, done]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            fetchFirst(rest, destBase, done);
            return;
        }
        QByteArray data = reply->readAll();
        QBuffer buffer(&data);
        buffer.open(QIODevice::ReadOnly);
        QImageReader probe(&buffer);
        QByteArray format = probe.format();
        if (format.isEmpty() || !probe.canRead()) {
            fetchFirst(rest, destBase, done);
            return;
        }
        if (format == "jpeg") format = "jpg";

        // A logo is kept only if it is one, and kept cut to what it draws (checkedLogo above).
        if (destBase.endsWith(QStringLiteral(".logo"))) {
            QString why;
            const QImage logo = checkedLogo(probe.read(), &why);
            if (logo.isNull()) {
                qInfo().noquote() << "[gameart] not a logo, skipped:" << why;
                fetchFirst(rest, destBase, done);
                return;
            }
            data.clear();
            QBuffer png(&data);
            png.open(QIODevice::WriteOnly);
            logo.save(&png, "PNG");
            format = "png";
        }

        // One file per kind: drop an older one in another format first.
        const QFileInfo baseInfo(destBase);
        QDir dir = baseInfo.dir();
        for (const QString& old : dir.entryList({ baseInfo.fileName() + QStringLiteral(".*") }, QDir::Files))
            dir.remove(old);

        QSaveFile out(destBase + QLatin1Char('.') + QString::fromLatin1(format));
        if (out.open(QIODevice::WriteOnly) && out.write(data) == data.size() && out.commit()) {
            done(true);
        }
        else {
            fetchFirst(rest, destBase, done);
        }
    });
}
