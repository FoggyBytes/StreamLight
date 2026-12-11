#include "devgrab.h"

#include "settings/theme.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QKeySequence>
#include <QColor>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSet>
#include <QSharedPointer>
#include <QTextStream>
#include <QTimer>

#include <functional>

namespace
{
    /*
     * ── lint <name> (28/11/2026) ─────────────────────────────────────────────────────────────
     * What a picture does not show at a glance, written to the log: every text that overlaps
     * another text or a picture that is not a background, every text cut by the window's edge,
     * every text elided. Marcello found overlaps and empty bands on 4K that small captures hid;
     * this is the check that runs before anything is handed over, at every window size.
     */
    bool isUnder(QQuickItem* item, QQuickItem* ancestor)
    {
        for (QQuickItem* p = item; p; p = p->parentItem())
            if (p == ancestor) return true;
        return false;
    }

    // The part of an item the user can see: its rect in the scene, cut by every clipping ancestor.
    QRectF visibleRect(QQuickItem* item, const QRectF& local)
    {
        QRectF r = item->mapRectToScene(local);
        for (QQuickItem* p = item->parentItem(); p; p = p->parentItem())
            if (p->clip()) r = r.intersected(p->mapRectToScene(p->boundingRect()));
        return r;
    }

    // A panel: anything that fills a rectangle with colour (cards, tiles, buttons, slabs) — not the
    // lines, rings and borders, which are transparent inside or thinner than a word.
    bool isPanel(QQuickItem* item)
    {
        if (!item->inherits("QQuickRectangle")) return false;
        // The glass of a selector's chosen pill: under its word by design, a sibling of it (S33).
        if (item->objectName() == QLatin1String("selection")) return false;
        if (item->width() < 24 || item->height() < 24) return false;
        const QColor c = item->property("color").value<QColor>();
        return c.isValid() && c.alphaF() > 0.03;
    }

    // Inside a popup (the overlay layer): a popup covers the page by design, so a popup and the
    // page under it are never a clash — only two things on the same layer are.
    bool inOverlay(QQuickItem* item)
    {
        for (QQuickItem* p = item; p; p = p->parentItem())
            if (p->inherits("QQuickOverlay")) return true;
        return false;
    }

    // The lowest item that holds both.
    QQuickItem* commonAncestor(QQuickItem* a, QQuickItem* b)
    {
        QSet<QQuickItem*> up;
        for (QQuickItem* p = a; p; p = p->parentItem()) up.insert(p);
        for (QQuickItem* p = b; p; p = p->parentItem()) if (up.contains(p)) return p;
        return nullptr;
    }

    void collect(QQuickItem* item, QList<QQuickItem*>& texts, QList<QQuickItem*>& images,
                 QList<QQuickItem*>& panels)
    {
        if (!item->isVisible() || item->opacity() < 0.05) return;
        if (isPanel(item)) panels.append(item);
        if (item->inherits("QQuickText") && !item->property("text").toString().trimmed().isEmpty())
            texts.append(item);
        // Not the veils drawn by an image provider (image://…): they lie under the words on purpose.
        else if (item->inherits("QQuickImage") && !item->property("source").toString().isEmpty()
                 && !item->property("source").toString().startsWith(QLatin1String("image://")))
            images.append(item);
        for (QQuickItem* c : item->childItems()) collect(c, texts, images, panels);
    }

    QString quoted(QQuickItem* t)
    {
        QString s = t->property("text").toString().simplified();
        if (s.size() > 40) s = s.left(37) + QStringLiteral("…");
        return QLatin1Char('\'') + s + QLatin1Char('\'');
    }

    void lint(QQuickWindow* w, const QString& name)
    {
        QList<QQuickItem*> texts, images, panels;
        collect(w->contentItem(), texts, images, panels);
        const QRectF win(0, 0, w->width(), w->height());
        const double bigImage = 0.25 * win.width() * win.height();
        int found = 0;

        QList<QRectF> tr;
        for (QQuickItem* t : texts) tr.append(visibleRect(t, t->boundingRect()));

        for (int i = 0; i < texts.size(); ++i) {
            const QRectF a = tr[i];
            if (a.isEmpty()) continue;
            if (a.left() < win.left() - 1 || a.top() < win.top() - 1 || a.right() > win.right() + 1 || a.bottom() > win.bottom() + 1) {
                qInfo().noquote() << "[lint]" << name << "off the window:" << quoted(texts[i]);
                ++found;
            }
            if (texts[i]->property("truncated").toBool()) {
                qInfo().noquote() << "[lint]" << name << "elided:" << quoted(texts[i]);
                ++found;
            }
            for (int j = i + 1; j < texts.size(); ++j) {
                const QRectF b = tr[j];
                if (b.isEmpty() || isUnder(texts[i], texts[j]) || isUnder(texts[j], texts[i])) continue;
                if (inOverlay(texts[i]) != inOverlay(texts[j])) continue;
                const QRectF x = a.intersected(b);
                if (x.width() <= 2 || x.height() <= 2) continue;
                // The same words twice, a little apart, read as one blurred text (the clock of
                // 28/11/2026): reported as doubled, not skipped.
                const bool same = texts[i]->property("text") == texts[j]->property("text");
                qInfo().noquote() << "[lint]" << name << (same ? "doubled:" : "texts overlap:") << quoted(texts[i])
                                  << (same ? QString() : QStringLiteral("x ") + quoted(texts[j]));
                ++found;
            }
            for (QQuickItem* img : images) {
                const QRectF b = visibleRect(img, img->boundingRect());
                if (b.isEmpty() || b.width() * b.height() > bigImage) continue;     // a background
                if (isUnder(texts[i], img) || isUnder(img, texts[i])) continue;
                const QRectF x = a.intersected(b);
                if (x.width() <= 2 || x.height() <= 2) continue;
                qInfo().noquote() << "[lint]" << name << "text over a picture:" << quoted(texts[i])
                                  << "x" << img->property("source").toString().section(QLatin1Char('/'), -1);
                ++found;
            }
        }
        // A text over a panel it does not belong to (the date over the «4K» profile card, 28/11/2026).
        // A text belongs to a panel when the item holding both is about the panel's size — the
        // background of a button and its word are siblings, not parent and child.
        for (int i = 0; i < texts.size(); ++i) {
            const QRectF a = tr[i];
            if (a.isEmpty()) continue;
            // A section title of Settings: its card's glass reaches up to take it in (SettingsCardGlass).
            if (texts[i]->objectName() == QLatin1String("sectionTitle")) continue;
            for (QQuickItem* p : panels) {
                const QRectF b = visibleRect(p, p->boundingRect());
                if (b.isEmpty() || b.width() * b.height() > 0.4 * win.width() * win.height()) continue;
                if (inOverlay(texts[i]) != inOverlay(p)) continue;
                const QRectF x = a.intersected(b);
                if (x.width() <= 2 || x.height() <= 2) continue;
                QQuickItem* lca = commonAncestor(texts[i], p);
                const QRectF l = lca ? lca->mapRectToScene(lca->boundingRect()) : win;
                const bool belongs = l.width() * l.height() <= 2.5 * b.width() * b.height();
                if (!belongs) {
                    qInfo().noquote() << "[lint]" << name << "text over another panel:" << quoted(texts[i]);
                    ++found;
                } else if (!b.adjusted(-2, -2, 2, 2).contains(a)) {
                    qInfo().noquote() << "[lint]" << name << "text spills out of its panel:" << quoted(texts[i]);
                    ++found;
                }
            }
        }
        qInfo().noquote() << "[lint]" << name << ":" << found << "finding(s)," << texts.size() << "texts," << images.size() << "pictures";
    }

    // The item that would have the focus if the window were active: down the focus scopes.
    QQuickItem* scopedFocus(QQuickItem* item)
    {
        QQuickItem* f = item;
        while (f && f->isFocusScope() && f->scopedFocusItem()) f = f->scopedFocusItem();
        return f;
    }

    /*
     * ⚠️ 28/11/2026: a key sent to a window that is not active reaches nothing — Marcello was using
     * the PC while a run went on, the window lost its activation, and every step after it was taken
     * on Home ("the focus is on nothing"). So the window is brought back first, and while it is not
     * active the key goes straight to the item that holds the focus inside the page.
     */
    void pressKey(QQuickWindow* w, const QKeySequence& seq)
    {
        if (!w->isActive()) {
            w->raise();
            w->requestActivate();
        }
        const QKeyCombination kc = seq[0];
        QKeyEvent press(QEvent::KeyPress, kc.key(), kc.keyboardModifiers());
        QKeyEvent release(QEvent::KeyRelease, kc.key(), kc.keyboardModifiers());
        QObject* target = w->activeFocusItem() ? static_cast<QObject*>(w) : static_cast<QObject*>(scopedFocus(w->contentItem()));
        if (!target) target = w;
        QCoreApplication::sendEvent(target, &press);
        QCoreApplication::sendEvent(target, &release);
    }

    QString focusName(QQuickWindow* w)
    {
        QQuickItem* f = w->activeFocusItem();
        return f ? QString::fromLatin1(f->metaObject()->className()) + QLatin1Char(' ') + f->objectName()
                 : QStringLiteral("nothing");
    }

    // The shell under the window's stack (main.qml pushes AppShell.qml first).
    QQuickItem* findShell(QQuickItem* item)
    {
        if (!item) return nullptr;
        if (QString::fromLatin1(item->metaObject()->className()).startsWith(QLatin1String("AppShell_QMLTYPE")))
            return item;
        for (QQuickItem* child : item->childItems()) {
            if (QQuickItem* found = findShell(child)) return found;
        }
        return nullptr;
    }

    // The first item whose QML type starts with `prefix` (HomeScreen, AppsScreen…).
    QQuickItem* findType(QQuickItem* item, const QString& prefix)
    {
        if (!item) return nullptr;
        if (QString::fromLatin1(item->metaObject()->className()).startsWith(prefix))
            return item;
        for (QQuickItem* child : item->childItems()) {
            if (QQuickItem* found = findType(child, prefix)) return found;
        }
        return nullptr;
    }

    struct Step
    {
        QString cmd;
        QString arg;
    };

    void runScript(QQuickWindow* window, const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            qWarning().noquote() << "[grab] cannot read the script" << path;
            return;
        }
        auto steps = QSharedPointer<QList<Step>>::create();
        QTextStream in(&file);
        while (!in.atEnd()) {
            const QString line = in.readLine().trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
            const int sp = line.indexOf(QLatin1Char(' '));
            steps->append({ (sp < 0 ? line : line.left(sp)).toLower(), sp < 0 ? QString() : line.mid(sp + 1).trimmed() });
        }
        const QString dir = QFileInfo(path).absolutePath();
        const int originalMode = Theme::get()->mode();
        QPointer<QQuickWindow> w(window);
        qInfo().noquote() << "[grab] script" << path << "with" << steps->size() << "steps";

        auto next = QSharedPointer<std::function<void(int)>>::create();
        *next = [w, steps, dir, originalMode, next](int i) {
            if (w.isNull()) return;
            auto later = [next, i, w](int ms) {
                QTimer::singleShot(ms, w.data(), [next, i]() { (*next)(i + 1); });
            };
            if (i >= steps->size() || steps->at(i).cmd == QLatin1String("quit")) {
                Theme::get()->setMode(originalMode);
                qInfo().noquote() << "[grab] script done, theme put back";
                QTimer::singleShot(300, qApp, []() { QCoreApplication::quit(); });
                return;
            }
            const Step& s = steps->at(i);
            if (s.cmd == QLatin1String("wait")) {
                later(qMax(0, s.arg.toInt()));
            }
            else if (s.cmd == QLatin1String("keys")) {
                const QStringList keys = s.arg.split(QLatin1Char(','), Qt::SkipEmptyParts);
                for (int k = 0; k < keys.size(); ++k) {
                    const QKeySequence seq(keys.at(k).trimmed());
                    if (seq.isEmpty()) continue;
                    QTimer::singleShot(k * 600, w.data(), [w, seq]() {
                        if (w.isNull()) return;
                        pressKey(w.data(), seq);
                    });
                }
                QTimer::singleShot(int(keys.size()) * 600 + 300, w.data(), [w, s]() {
                    if (!w.isNull())
                        qInfo().noquote() << "[grab] after" << s.arg << "the focus is on" << focusName(w.data());
                });
                later(int(keys.size()) * 600 + 600);
            }
            // type <text>: the characters as typed on a keyboard, with their text — `keys` sends key
            // codes only, which a TextField does not insert (03/12/2026, S15 Add a host).
            else if (s.cmd == QLatin1String("type")) {
                const QString text = s.arg;
                for (int k = 0; k < text.size(); ++k) {
                    const QChar ch = text.at(k);
                    QTimer::singleShot(k * 120, w.data(), [w, ch]() {
                        if (w.isNull()) return;
                        const int key = ch.isLetter() ? int(ch.toUpper().unicode()) : int(ch.unicode());
                        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, QString(ch));
                        QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, QString(ch));
                        QCoreApplication::sendEvent(w.data(), &press);
                        QCoreApplication::sendEvent(w.data(), &release);
                    });
                }
                later(int(text.size()) * 120 + 400);
            }
            else if (s.cmd == QLatin1String("shot")) {
                const QString file = QFileInfo(s.arg).isAbsolute() ? s.arg
                                                                    : QDir(dir).filePath(s.arg + QStringLiteral(".png"));
                const bool ok = w->grabWindow().save(file);
                qInfo().noquote() << QStringLiteral("[grab] %1: %2").arg(ok ? QStringLiteral("saved") : QStringLiteral("NOT saved"), file);
                later(200);
            }
            else if (s.cmd == QLatin1String("theme")) {
                const QString t = s.arg.toLower();
                Theme::get()->setMode(t == QLatin1String("light") ? Theme::ModeLight
                                      : t == QLatin1String("system") ? Theme::ModeSystem
                                      : t == QLatin1String("auto") ? Theme::ModeAuto
                                      : Theme::ModeDark);
                later(900);
            }
            // fullscreen (11/12/2026): the window full screen for this run only, as the README pictures
            // are (3840 x 2160, no caption buttons) — the GUI mode setting is not touched.
            else if (s.cmd == QLatin1String("fullscreen")) {
                w->showFullScreen();
                later(2000);
            }
            else if (s.cmd == QLatin1String("home")) {
                QQuickItem* shell = findShell(w->contentItem());
                if (shell) QMetaObject::invokeMethod(shell, "showHome");
                else qWarning() << "[grab] no AppShell to go home with";
                later(1200);
            }
            // call <Type>.<method> [arg]: a QML function of the first item of that type, with one
            // string argument — for the states a script cannot reach with keys (a wake with no
            // host asleep, 01/12/2026). Only functions written for this tool are called.
            else if (s.cmd == QLatin1String("call")) {
                const QString target = s.arg.section(QLatin1Char(' '), 0, 0);
                const QString arg = s.arg.section(QLatin1Char(' '), 1);
                QQuickItem* item = findType(w->contentItem(), target.section(QLatin1Char('.'), 0, 0));
                const QByteArray method = target.section(QLatin1Char('.'), 1).toLatin1();
                // No argument: the function is called with none (03/12/2026, openAddPc).
                const bool called = item && (arg.isEmpty()
                    ? QMetaObject::invokeMethod(item, method.constData())
                    : QMetaObject::invokeMethod(item, method.constData(), Q_ARG(QVariant, QVariant(arg))));
                if (!called)
                    qWarning().noquote() << "[grab] call failed:" << s.arg;
                later(1200);
            }
            else if (s.cmd == QLatin1String("lint")) {
                lint(w.data(), s.arg);
                later(100);
            }
            // expect <Type>: the focus must be inside an item whose QML type starts with <Type>
            // (ProfilesPage, ChoiceMenu, HomeScreen…), or the script STOPS — 28/11/2026: keys that
            // went on after a step that did not land reached Home, where X is Power and Return
            // confirms. Nothing more is pressed once the page is not the one the script believes.
            else if (s.cmd == QLatin1String("expect")) {
                QQuickItem* f = w->activeFocusItem() ? w->activeFocusItem() : scopedFocus(w->contentItem());
                bool ok = false;
                QString seen;
                for (QQuickItem* p = f; p && !ok; p = p->parentItem()) {
                    const QString cls = QString::fromLatin1(p->metaObject()->className());
                    if (seen.isEmpty()) seen = cls;
                    if (cls.startsWith(s.arg)) ok = true;
                }
                if (ok) {
                    later(0);
                } else {
                    qWarning().noquote() << "[grab] expected" << s.arg << "but the focus is on" << seen
                                         << "— script stopped, theme put back";
                    Theme::get()->setMode(originalMode);
                    QTimer::singleShot(300, qApp, []() { QCoreApplication::quit(); });
                }
            }
            else {
                qWarning().noquote() << "[grab] unknown step" << s.cmd;
                later(0);
            }
        };
        (*next)(0);
    }
}

void DevGrab::grabIfAsked(QQuickWindow* window)
{
    if (window == nullptr) {
        return;
    }
    const QString script = qEnvironmentVariable("STREAMLIGHT_GRAB_SCRIPT");
    if (!script.isEmpty()) {
        // Give Home (and the opening animation) time to settle before the first step.
        QPointer<QQuickWindow> w(window);
        QTimer::singleShot(6000, window, [w, script]() {
            if (!w.isNull()) runScript(w.data(), script);
        });
        return;
    }

    const QString spec = qEnvironmentVariable("STREAMLIGHT_GRAB");
    if (spec.isEmpty()) {
        return;
    }
    const QStringList parts = spec.split(QLatin1Char(';'));
    const QString file = parts.value(0);
    const int secs = parts.size() > 1 ? qBound(1, parts.value(1).toInt(), 120) : 8;
    QPointer<QQuickWindow> w(window);

    // A third field: keys pressed one second apart before the picture, to open what is to be
    // looked at ("P" = Power on Home; "S,Down" …). Keyboard names as QKeySequence reads them.
    const QStringList keys = parts.value(2).split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (int i = 0; i < keys.size(); i++) {
        const QKeySequence seq(keys.at(i).trimmed());
        if (seq.isEmpty()) {
            continue;
        }
        const int at = qMax(500, (secs - keys.size() - 1 + i) * 1000);
        QTimer::singleShot(at, window, [w, seq]() {
            if (w.isNull()) {
                return;
            }
            pressKey(w.data(), seq);
            // Where the next key will go — the first thing to know when one does nothing.
            QTimer::singleShot(300, w.data(), [w, seq]() {
                if (w.isNull()) return;
                qInfo().noquote() << QStringLiteral("[grab] after %1 the focus is on %2").arg(seq.toString(), focusName(w.data()));
            });
        });
    }
    QTimer::singleShot(secs * 1000, window, [w, file]() {
        if (w.isNull()) {
            return;
        }
        const bool ok = w->grabWindow().save(file);
        qInfo().noquote() << QStringLiteral("[grab] %1: %2").arg(ok ? QStringLiteral("saved") : QStringLiteral("NOT saved"), file);
    });
}
