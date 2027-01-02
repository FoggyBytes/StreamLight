#include "steamartwork.h"
#include "steamvdf.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>

#include <utility>
#include <vector>

namespace {

// The four pictures, and the suffix Steam expects after the appid for each.
struct Slot {
    const char* resource;
    const char* suffix;
};
const Slot k_Slots[] = {
    { ":/steam/capsule.png", "p" },
    { ":/steam/header.png",  "" },
    { ":/steam/hero.png",    "_hero" },
    { ":/steam/logo.png",    "_logo" },
};
constexpr int k_SlotCount = int(sizeof(k_Slots) / sizeof(k_Slots[0]));

// SHA-256 (hex) of every official picture shipped BEFORE the ones in the build, so that a
// newer release replaces them as its own. ⚠️ When the pictures change, add the outgoing
// four here — otherwise the old ones read as the user's and are never updated.
const QList<QByteArray> k_OlderOfficial = {
};

// Steam stores a picture the user set by hand as .png or .jpg; either means "theirs".
const char* const k_OtherExtensions[] = { ".jpg", ".jpeg" };

enum SlotState { SlotMissing, SlotOurs, SlotOlder, SlotCustom };

QByteArray sha256(const QByteArray& data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

QString steamDir()
{
    // Written by Steam itself for the user who installed or ran it, with forward slashes.
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"), QSettings::NativeFormat);
    const QString path = reg.value(QStringLiteral("SteamPath")).toString();
    return path.isEmpty() || !QDir(path).exists() ? QString() : QDir::cleanPath(path);
}

SlotState slotState(const QString& base, const QByteArray& current)
{
    for (const char* ext : k_OtherExtensions) {
        if (QFileInfo::exists(base + QLatin1String(ext))) return SlotCustom;
    }
    QFile png(base + QStringLiteral(".png"));
    if (!png.exists()) return SlotMissing;
    if (!png.open(QIODevice::ReadOnly)) return SlotCustom;   // cannot tell: leave it alone
    const QByteArray hash = sha256(png.readAll());
    if (hash == current) return SlotOurs;
    if (k_OlderOfficial.contains(hash.toHex())) return SlotOlder;
    return SlotCustom;
}

QString slotBase(const QString& gridDir, quint32 appId, int slot)
{
    return gridDir + QLatin1Char('/') + QString::number(appId) + QLatin1String(k_Slots[slot].suffix);
}

} // namespace

SteamArtwork* SteamArtwork::get(QQmlEngine*)
{
    static SteamArtwork* instance = new SteamArtwork();
    return instance;
}

SteamArtwork::SteamArtwork(QObject* parent)
    : QObject(parent)
{
    for (const Slot& s : k_Slots) {
        QFile f(QLatin1String(s.resource));
        const QByteArray data = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        if (data.isEmpty()) qWarning() << "SteamArtwork: missing resource" << s.resource;
        m_Images.append(data);
        m_Hashes.append(sha256(data));
    }
}

QList<SteamArtwork::Target> SteamArtwork::findTargets(bool* steamFound) const
{
    QList<Target> targets;
    const QString steam = steamDir();
    const QDir userdata(steam + QStringLiteral("/userdata"));
    *steamFound = !steam.isEmpty() && userdata.exists();
    if (!*steamFound) return targets;

    // Ours by file name, not by full path: a shortcut made to the installed copy still
    // counts when a build elsewhere is running, and the other way round.
    const QString ownName = QFileInfo(QCoreApplication::applicationFilePath()).fileName();

    const QStringList accounts = userdata.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& account : accounts) {
        const QString configDir = userdata.filePath(account) + QStringLiteral("/config");
        QFile vdf(configDir + QStringLiteral("/shortcuts.vdf"));
        if (!vdf.open(QIODevice::ReadOnly)) continue;

        if (vdf.size() > static_cast<qint64>(SteamVdf::kMaxVdfBytes)) {
            qWarning() << "SteamArtwork: skipping oversized" << vdf.fileName();
            continue;
        }
        const QByteArray data = vdf.readAll();
        std::vector<SteamVdf::Shortcut> shortcuts;
        if (!SteamVdf::parseShortcuts(data.constData(), static_cast<size_t>(data.size()), shortcuts)) {
            qWarning() << "SteamArtwork: could not read" << vdf.fileName();
            continue;
        }
        for (const SteamVdf::Shortcut& s : shortcuts) {
            const std::string_view rawExe = SteamVdf::extractExecutablePath(s.exe);
            const QString exe = QString::fromUtf8(rawExe.data(), static_cast<int>(rawExe.size()));
            if (QFileInfo(exe).fileName().compare(ownName, Qt::CaseInsensitive) != 0) continue;
            if (!s.hasAppId) {
                qInfo() << "SteamArtwork: shortcut to" << exe << "in account" << account
                        << "has no appid, skipped";
                continue;
            }
            targets.append({ configDir + QStringLiteral("/grid"), s.appId });
        }
    }
    return targets;
}

void SteamArtwork::refresh()
{
    bool steamFound = false;
    m_Targets = findTargets(&steamFound);
    m_Writable = 0;
    m_Custom = 0;

    for (const Target& t : std::as_const(m_Targets)) {
        for (int i = 0; i < k_SlotCount; ++i) {
            switch (slotState(slotBase(t.gridDir, t.appId, i), m_Hashes[i])) {
            case SlotMissing:
            case SlotOlder:  ++m_Writable; break;
            case SlotCustom: ++m_Custom;   break;
            case SlotOurs:                 break;
            }
        }
    }

    m_State = !steamFound          ? NoSteam
            : m_Targets.isEmpty()  ? NoShortcut
            : m_Writable > 0       ? Ready
            :                        Applied;
    qInfo() << "SteamArtwork:" << m_Targets.size() << "shortcut(s)," << m_Writable
            << "picture(s) to write," << m_Custom << "of the user's own";
    emit changed();
}

QString SteamArtwork::summary() const
{
    switch (m_State) {
    case NoSteam:    return tr("Steam is not installed");
    case NoShortcut: return tr("Add StreamLight to Steam as a non-Steam game first");
    case Ready:      return tr("Library and Big Picture images for the StreamLight shortcut");
    default:         return m_Custom > 0 ? tr("Applied · your own images are kept") : tr("Applied");
    }
}

QString SteamArtwork::apply()
{
    refresh();
    if (m_State == NoShortcut) return summary();
    if (m_State != Ready) return tr("Nothing to change");

    int written = 0;
    int failed = 0;
    for (const Target& t : std::as_const(m_Targets)) {
        QDir().mkpath(t.gridDir);
        for (int i = 0; i < k_SlotCount; ++i) {
            const QString base = slotBase(t.gridDir, t.appId, i);
            const SlotState st = slotState(base, m_Hashes[i]);
            if (st != SlotMissing && st != SlotOlder) continue;

            QSaveFile out(base + QStringLiteral(".png"));
            if (out.open(QIODevice::WriteOnly) && out.write(m_Images[i]) == m_Images[i].size() && out.commit()) {
                ++written;
            }
            else {
                ++failed;
                qWarning() << "SteamArtwork: could not write" << out.fileName();
            }
        }
    }
    refresh();

    if (failed > 0) return tr("Couldn't write to Steam's folder");
    return written > 0 ? tr("Done · restart Steam if the images don't show") : tr("Nothing to change");
}
