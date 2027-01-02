#include "overlaymanager.h"
#include "settings/streamingpreferences.h"
#include "settings/theme.h"

#include <QFont>
#include <QFontMetricsF>
#include <QImage>
#include <QMutexLocker>
#include <QPainter>
#include <QStringList>
#include <QSvgRenderer>
#include <QtMath>
#include <atomic>

using namespace Overlay;

/*
 * The overlays, as redesigned in 8.3.0 (issue #47, mockup in docs/mockups/overlay-redesign,
 * direction A for the card and the bar, B's row of tiles in A's surfaces for the panel).
 *
 * Painted with QPainter on a QImage and handed to the renderers as an ARGB8888 SDL_Surface,
 * as before — SDL_ttf drew the text until 8.2.0. QPainter gives the app's own fonts (DM Sans,
 * JetBrains Mono, registered by main.qml's FontLoaders), anti-aliased shapes and SVG glyphs
 * in one pass, on whichever thread builds the surface.
 *
 * ⚠️ Every measure is a fraction of the viewport's HEIGHT: 1 unit = 1 px at 1080p. Until 8.2.0
 * the sizes were pixels, so a 25 px line took a fortieth of a 1080p screen and an eightieth of
 * a 4K one — the "too small at 4K, even at the largest size" of the first 8.3.0 test.
 *
 * Colours are the theme's stage palette (theme.h, stage*): the dark values, always, because
 * the overlays sit on video in either theme. The accent is the user's, as it is in Dark.
 */

namespace {

// Before and after a glyph's path in a notice: never in a sentence.
const QChar kGlyphMark(0x01);

const QColor kText(0xf3, 0xf7, 0xf8);
const QColor kText2(0xa2, 0xb2, 0xba);
const QColor kText3(0x75, 0x87, 0x90);
const QColor kOnline(0x4a, 0xde, 0x80);
const QColor kWarning(0xf5, 0xa6, 0x23);
const QColor kDanger(0xf8, 0x71, 0x71);
const QColor kLine(0xff, 0xff, 0xff, 0x14);
// The box's edge: a light line that holds over a bright and a dark scene alike.
const QColor kFrame(0xff, 0xff, 0xff, 0x40);

std::atomic<int> s_ViewportWidth{0};
std::atomic<int> s_ViewportHeight{0};

double unitFor(double sizeFactor)
{
    const int h = s_ViewportHeight > 0 ? s_ViewportHeight.load() : 1080;
    return h / 1080.0 * sizeFactor;
}

int viewportWidth()
{
    return s_ViewportWidth > 0 ? s_ViewportWidth.load() : 1920;
}

/*
 * 9.0.0 (S52, the grammar's G5): the app's text sizes at 1080p — caption 13, small 16, body 20 —
 * and never under 12 px on the screen, whatever the size or the stream's height. The small
 * spaced capitals of 8.3.0 are gone: captions are plain words, set apart by colour and weight.
 */
QFont sansFont(double px, QFont::Weight weight = QFont::Normal)
{
    QFont f(QStringLiteral("DM Sans"));
    f.setPixelSize(qRound(qMax(12.0, px)));
    f.setWeight(weight);
    f.setStyleStrategy(QFont::PreferAntialias);
    return f;
}

QFont monoFont(double px, QFont::Weight weight = QFont::Medium)
{
    QFont f(QStringLiteral("JetBrains Mono"));
    f.setPixelSize(qRound(qMax(12.0, px)));
    f.setWeight(weight);
    f.setStyleStrategy(QFont::PreferAntialias);
    return f;
}

// A caption: section titles, the bar's labels, the tiles' names.
QFont captionFont(double u, QFont::Weight weight = QFont::Medium)
{
    return sansFont(13 * u, weight);
}

double textWidth(const QFont& f, const QString& s)
{
    return QFontMetricsF(f).horizontalAdvance(s);
}

QImage newCanvas(int w, int h)
{
    QImage img(qMax(1, w), qMax(1, h), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    return img;
}

// The renderers take straight (not premultiplied) ARGB8888, which is QImage's ARGB32 byte for
// byte on little-endian.
SDL_Surface* toSurface(const QImage& canvas)
{
    const QImage img = canvas.convertToFormat(QImage::Format_ARGB32);
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, img.width(), img.height(), 32, SDL_PIXELFORMAT_ARGB8888);
    if (s == nullptr) {
        return nullptr;
    }
    for (int row = 0; row < img.height(); row++) {
        memcpy((Uint8*)s->pixels + row * s->pitch, img.constScanLine(row), img.width() * 4);
    }
    return s;
}

void beginPaint(QImage& img, QPainter& p)
{
    p.begin(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
}

// The card every overlay sits on: the app's card colour, a light edge, round corners. 9.0.0: the
// corners rounder, like the app's panels; the edge of 8.3.0 is back since 26/11/2026, with the
// 8.8.4 hairline everywhere in the app (it had gone with the «no border» rule of 22/11, withdrawn).
void drawBox(QPainter& p, const QRectF& r, double radius, const QColor& fill, double u)
{
    const double pen = qMax(1.0, 1.25 * u);
    p.setPen(QPen(kFrame, pen));
    p.setBrush(fill);
    const double h = pen / 2;
    p.drawRoundedRect(r.adjusted(h, h, -h, -h), radius, radius);
}

void drawDot(QPainter& p, const QPointF& centre, double d, const QColor& c)
{
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawEllipse(centre, d / 2, d / 2);
}

// A padlock of height h, its body's bottom-left corner at the given point: a read-only tile of
// the Stream Settings panel (30/10/2026 — greying alone did not say the value cannot change).
void drawLock(QPainter& p, const QPointF& bottomLeft, double h, const QColor& c)
{
    const double bodyH = h * 0.58, bodyW = h * 0.78;
    const QRectF body(bottomLeft.x(), bottomLeft.y() - bodyH, bodyW, bodyH);
    const double stroke = qMax(1.0, h * 0.13);
    const double shackleW = bodyW * 0.62;
    const QRectF shackle(body.center().x() - shackleW / 2, bottomLeft.y() - h + stroke / 2,
                         shackleW, (h - bodyH) * 2);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(c, stroke, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(shackle, 0, 180 * 16);
    p.drawLine(QPointF(shackle.left(), shackle.center().y()), QPointF(shackle.left(), body.top()));
    p.drawLine(QPointF(shackle.right(), shackle.center().y()), QPointF(shackle.right(), body.top()));
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawRoundedRect(body, h * 0.1, h * 0.1);
}

// Text whose left edge is x and whose baseline is y.
void drawText(QPainter& p, const QFont& f, const QColor& c, double x, double baseline, const QString& s)
{
    p.setFont(f);
    p.setPen(c);
    p.drawText(QPointF(x, baseline), s);
}

// The baseline that centres a line of font f in a band from top to top + height.
double centredBaseline(const QFont& f, double top, double height)
{
    const QFontMetricsF fm(f);
    return top + (height + fm.ascent() - fm.descent()) / 2;
}

void drawSvg(QPainter& p, const QString& path, const QRectF& r)
{
    if (path.isEmpty()) {
        return;
    }
    QSvgRenderer renderer(path);
    if (renderer.isValid()) {
        renderer.render(&p, r);
    }
}

/*
 * A line of a notice, words and button glyphs together (9.3.0): OverlayManager::glyph() puts a
 * picture's path between two control characters. Returns the line's width; draws it when p is given.
 * The glyphs are the pills of Start and View, 36 x 24 like the app's own.
 */
double noticeLine(QPainter* p, const QFont& f, const QColor& c, double x, double top, double h, double u,
                  const QString& line)
{
    const double glyphH = 21 * u, glyphW = glyphH * 36 / 24;
    const double from = x;
    const QStringList parts = line.split(kGlyphMark);
    // Words, glyph, words, glyph, words: every second part is a path.
    for (int i = 0; i < parts.size(); i++) {
        if (i % 2 == 1) {
            if (p != nullptr) {
                drawSvg(*p, parts[i], QRectF(x, top + (h - glyphH) / 2, glyphW, glyphH));
            }
            x += glyphW;
        }
        else if (!parts[i].isEmpty()) {
            if (p != nullptr) {
                drawText(*p, f, c, x, centredBaseline(f, top, h), parts[i]);
            }
            x += textWidth(f, parts[i]);
        }
    }
    return x - from;
}

QColor fromSdl(const SDL_Color& c)
{
    return QColor(c.r, c.g, c.b, c.a);
}

// The card and bar box: the user's transparency (Settings > Overlay) on the app's card colour.
QColor statsFill()
{
    return StreamingPreferences::get()->overlayBoxColorValue();
}

double statsSizeFactor()
{
    return StreamingPreferences::get()->overlaySizeFactor();
}

} // namespace

OverlayManager::OverlayManager() :
    m_Renderer(nullptr)
{
    memset(m_Overlays, 0, sizeof(m_Overlays));

    // A new stream: its renderer will say how big it is.
    s_ViewportWidth = 0;
    s_ViewportHeight = 0;

    // The accent as the dark theme has it, read here because the Session — and so this — is
    // built on the thread the theme lives on; the surfaces are built on others.
    Theme* theme = Theme::get();
    m_Accent = theme != nullptr ? theme->darkAccent() : QColor(0x00, 0xd3, 0xf2);
}

OverlayManager::~OverlayManager()
{
    for (int i = 0; i < OverlayType::OverlayMax; i++) {
        if (m_Overlays[i].surface != nullptr) {
            SDL_FreeSurface(m_Overlays[i].surface);
        }
    }
}

bool OverlayManager::isOverlayEnabled(OverlayType type)
{
    QMutexLocker lock(&m_ContentLock);
    return m_Overlays[type].enabled;
}

QString OverlayManager::glyph(const QString& path)
{
    return kGlyphMark + path + kGlyphMark;
}

void OverlayManager::updateOverlayText(OverlayType type, const char* text)
{
    bool enabled = false;
    {
        QMutexLocker lock(&m_ContentLock);
        m_NoticeOpacity = 1.0;
        m_Overlays[type].kind = KindText;
        SDL_utf8strlcpy(m_Overlays[type].text, text != nullptr ? text : "", sizeof(m_Overlays[0].text));
        ++m_Generation[type];
        enabled = m_Overlays[type].enabled;
    }
    if (enabled) {
        notifyOverlayUpdated(type);
    }
}

void OverlayManager::setNoticeOpacity(double opacity)
{
    bool enabled = false;
    {
        QMutexLocker lock(&m_ContentLock);
        m_NoticeOpacity = opacity;
        ++m_Generation[OverlayStatusUpdate];
        enabled = m_Overlays[OverlayStatusUpdate].enabled;
    }
    if (enabled) {
        notifyOverlayUpdated(OverlayStatusUpdate);
    }
}

void OverlayManager::updateOverlayPanel(OverlayType type, const OverlayPanel& panel)
{
    bool enabled = false;
    {
        QMutexLocker lock(&m_ContentLock);
        m_Overlays[type].kind = KindPanel;
        m_Panels[type] = panel;
        ++m_Generation[type];
        enabled = m_Overlays[type].enabled;
    }
    if (enabled) {
        notifyOverlayUpdated(type);
    }
}

void OverlayManager::updateOverlayWheel(OverlayType type, const OverlayWheel& wheel)
{
    bool enabled = false;
    {
        QMutexLocker lock(&m_ContentLock);
        m_Overlays[type].kind = KindWheel;
        m_Wheels[type] = wheel;
        ++m_Generation[type];
        enabled = m_Overlays[type].enabled;
    }
    if (enabled) {
        notifyOverlayUpdated(type);
    }
}

void OverlayManager::updateOverlayBar(OverlayType type, const OverlayBar& bar)
{
    bool enabled = false;
    {
        QMutexLocker lock(&m_ContentLock);
        m_Bars[type] = bar;
        m_Overlays[type].kind = KindBar;
        ++m_Generation[type];
        enabled = m_Overlays[type].enabled;
    }
    if (enabled) {
        notifyOverlayUpdated(type);
    }
}

void OverlayManager::updateOverlayCard(OverlayType type, const OverlayCard& card)
{
    bool enabled = false;
    {
        QMutexLocker lock(&m_ContentLock);
        m_Cards[type] = card;
        m_Overlays[type].kind = KindCard;
        ++m_Generation[type];
        enabled = m_Overlays[type].enabled;
    }
    if (enabled) {
        notifyOverlayUpdated(type);
    }
}

void OverlayManager::setOverlayState(OverlayType type, bool enabled)
{
    {
        QMutexLocker lock(&m_ContentLock);
        if (m_Overlays[type].enabled == enabled) {
            return;
        }
        m_Overlays[type].enabled = enabled;
        ++m_Generation[type];
        if (!enabled) {
            // Empty the content on disable, so switching back on does not show a second-old
            // reading.
            m_Overlays[type].text[0] = 0;
            m_Bars[type] = OverlayBar();
            m_Cards[type] = OverlayCard();
        }
    }

    notifyOverlayUpdated(type);
}

SDL_Surface* OverlayManager::getUpdatedOverlaySurface(OverlayType type)
{
    // If a new surface is available, return it. If not, return nullptr.
    // Caller must free the surface on success.
    return (SDL_Surface*)SDL_AtomicSetPtr((void**)&m_Overlays[type].surface, nullptr);
}

void OverlayManager::setOverlayRenderer(IOverlayRenderer* renderer)
{
    QMutexLocker dispatchLock(&m_DispatchLock);
    m_Renderer = renderer;
}

SDL_Rect OverlayManager::overlayRect(OverlayType type, int viewportWidth, int viewportHeight,
                                     int surfaceWidth, int surfaceHeight)
{
    const int margin = qRound(24.0 * viewportHeight / 1080.0);
    SDL_Rect r = { 0, 0, surfaceWidth, surfaceHeight };

    switch (type) {
    case OverlayDebug:
        if (StreamingPreferences::get()->overlayLayout == StreamingPreferences::OVL_BAR) {
            r.x = (viewportWidth - surfaceWidth) / 2;
        }
        else {
            r.x = StreamingPreferences::get()->overlayPosition == StreamingPreferences::OVP_TOP_RIGHT
                    ? viewportWidth - surfaceWidth - margin : margin;
        }
        r.y = margin;
        break;
    case OverlayStreamSettings:
        r.x = (viewportWidth - surfaceWidth) / 2;
        r.y = viewportHeight - surfaceHeight - qRound(margin * 1.5);
        break;
    case OverlayQuickMenu:
        // Opposite the card's corner (§122.2): LB+RB and the D-pad towards it opens the card,
        // the other way this.
        r.x = StreamingPreferences::get()->overlayPosition == StreamingPreferences::OVP_TOP_RIGHT
                ? margin : viewportWidth - surfaceWidth - margin;
        r.y = (viewportHeight - surfaceHeight) / 2;
        break;
    case OverlayStatusUpdate:
    default:
        r.x = margin;
        r.y = viewportHeight - surfaceHeight - margin;
        break;
    }
    return r;
}

void OverlayManager::setViewportSize(int width, int height)
{
    s_ViewportWidth = width;
    s_ViewportHeight = height;
}

void OverlayManager::notifyOverlayUpdated(OverlayType type)
{
    {
        QMutexLocker dispatchLock(&m_DispatchLock);
        if (m_Renderer == nullptr) {
            return;
        }
    }

    // Snapshot state under m_ContentLock; build*Surface acquires m_ContentLock internally.
    bool enabled = false;
    int kind = KindText;
    quint64 gen = 0;
    {
        QMutexLocker lock(&m_ContentLock);
        enabled = m_Overlays[type].enabled;
        kind = m_Overlays[type].kind;
        gen = m_Generation[type];
    }

    // Build the new surface.
    SDL_Surface* newSurface = nullptr;
    if (enabled) {
        switch (kind) {
        case KindPanel: newSurface = buildPanelSurface(type); break;
        case KindBar:   newSurface = buildBarSurface(type);   break;
        case KindCard:  newSurface = buildCardSurface(type);  break;
        case KindWheel: newSurface = buildWheelSurface(type); break;
        default:        newSurface = buildTextSurface(type);  break;
        }
    }

    // Serialize renderer entry with m_DispatchLock -> m_ContentLock so two threads never
    // interleave notifyOverlayUpdated() calls on shared renderer staging textures.
    SDL_Surface* oldSurface = nullptr;
    {
        QMutexLocker dispatchLock(&m_DispatchLock);
        if (m_Renderer == nullptr) {
            dispatchLock.unlock();
            if (newSurface != nullptr) {
                SDL_FreeSurface(newSurface);
            }
            return;
        }
        {
            QMutexLocker lock(&m_ContentLock);
            const bool stale = enabled
                    ? (m_Generation[type] != gen || !m_Overlays[type].enabled)
                    : m_Overlays[type].enabled;
            if (stale) {
                lock.unlock();
                dispatchLock.unlock();
                if (newSurface != nullptr) {
                    SDL_FreeSurface(newSurface);
                }
                return;
            }
            oldSurface = (SDL_Surface*)SDL_AtomicSetPtr(
                (void**)&m_Overlays[type].surface,
                newSurface);
        }

        // Notify the renderer outside m_ContentLock so it may call isOverlayEnabled().
        m_Renderer->notifyOverlayUpdated(type);
    }

    // Free the old surface
    if (oldSurface != nullptr) {
        SDL_FreeSurface(oldSurface);
    }
}

// The in-stream notices (mouse control, a slow connection, the clipboard): bottom left — the
// bottom centre is the Stream Settings panel's, so they stay where they were (S52, an exception
// written in the grammar) — on the app's notice (AppShell's themeNotice): its padding and
// corners, the body size for what happened and the small one, greyer, for what to do.
SDL_Surface* OverlayManager::buildTextSurface(OverlayType type)
{
    QString rawText;
    double opacity = 1.0;
    {
        QMutexLocker lock(&m_ContentLock);
        rawText = QString::fromUtf8(m_Overlays[type].text);
        opacity = m_NoticeOpacity.load();
    }
    QStringList lines = rawText.split(QLatin1Char('\n'));
    while (!lines.isEmpty() && lines.last().isEmpty()) {
        lines.removeLast();
    }
    if (lines.isEmpty()) {
        return nullptr;
    }

    const double u = unitFor(1.0);
    const QFont first = sansFont(20 * u);
    const QFont rest = sansFont(16 * u);
    const double padX = 23 * u, padY = 13 * u, firstH = 28 * u;
    // A little more air between the lines when they hold buttons.
    const bool glyphs = lines.join(QString()).contains(kGlyphMark);
    const double restH = (glyphs ? 29 : 24) * u;

    double w = 0;
    for (int i = 0; i < lines.size(); i++) {
        w = qMax(w, noticeLine(nullptr, i == 0 ? first : rest, kText, 0, 0, 0, u, lines[i]));
    }

    QImage img = newCanvas(qCeil(w + padX * 2), qCeil(firstH + restH * (lines.size() - 1) + padY * 2));
    QPainter p;
    beginPaint(img, p);
    drawBox(p, QRectF(0, 0, img.width(), img.height()), 12 * u, QColor(0x0f, 0x15, 0x19, 0xE6), u);
    double top = padY;
    for (int i = 0; i < lines.size(); i++) {
        const QFont& f = i == 0 ? first : rest;
        const double h = i == 0 ? firstH : restH;
        noticeLine(&p, f, i == 0 ? kText : kText2, padX, top, h, u, lines[i]);
        top += h;
    }
    // The fade, over the finished picture: box, words and glyphs go as one.
    if (opacity < 1.0) {
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        p.fillRect(img.rect(), QColor::fromRgbF(0, 0, 0, float(opacity)));
    }
    p.end();
    return toSurface(img);
}

/*
 * The Quick menu (9.2.0, issue #58, §122.3; mockup C «Ruota» in docs/mockups/menu-rapido): eight
 * tiles on a ring, each the command's name over the keys it sends, the chosen one larger in the
 * hub with an accent arc on the hub's edge pointing at it. The surfaces of the Stream Settings
 * panel: its box (popup corners, 24), its tiles (12, the hairline on the faint wash), its cursor
 * (the focus line outside the tile), its prompts. Always Medium, like the panel: a control.
 */
SDL_Surface* OverlayManager::buildWheelSurface(OverlayType type)
{
    OverlayWheel wheel;
    {
        QMutexLocker lock(&m_ContentLock);
        wheel = m_Wheels[type];
    }
    const int n = wheel.items.size();
    if (n == 0) {
        return nullptr;
    }

    const double u = unitFor(1.0);
    const QFont title = sansFont(20 * u, QFont::DemiBold);
    const QFont chipFont = captionFont(u);
    const QFont name = sansFont(16 * u, QFont::Medium);
    const QFont nameSel = sansFont(16 * u, QFont::DemiBold);
    const QFont hubName = sansFont(20 * u, QFont::DemiBold);
    const QFont key = monoFont(12 * u);
    const QFont prompt = sansFont(16 * u, QFont::Medium);

    const double pad = 22 * u, headerH = 30 * u, vgap = 14 * u, footerH = 26 * u, glyph = 22 * u;
    const double panelR = 24 * u, tileR = 12 * u, ctrlR = 8 * u;
    const double focusW = 2 * u, focusGap = 3 * u;
    const double tileW = 152 * u, tileH = 62 * u, ringR = 228 * u, hubR = 88 * u;
    const double keyH = 20 * u, keyPad = 5 * u, keyGap = 4 * u;

    const double innerW = 2 * ringR + tileW + 16 * u;
    const double wheelH = 2 * ringR + tileH + 16 * u;
    const double w = innerW + pad * 2;
    const double h = pad + headerH + vgap + wheelH + vgap + qMax(1.0, u) + vgap + footerH + pad;

    QImage img = newCanvas(qCeil(w), qCeil(h));
    QPainter p;
    beginPaint(img, p);
    drawBox(p, QRectF(0, 0, img.width(), img.height()), panelR, QColor(0x0f, 0x15, 0x19, 0xF0), u);

    // Header: the title, and the host the keys go to in the chip, as on the card.
    double y = pad;
    drawText(p, title, kText, pad, centredBaseline(title, y, headerH), QStringLiteral("Quick menu"));
    if (!m_HostName.isEmpty()) {
        const double ch = 26 * u;
        const double cw = 9 * u + 7 * u + 6 * u + textWidth(chipFont, m_HostName) + 11 * u;
        const QRectF chip(pad + innerW - cw, y + (headerH - ch) / 2, cw, ch);
        p.setPen(QPen(QColor(0xf3, 0xf7, 0xf8, 0x42), qMax(1.0, u)));
        p.setBrush(QColor(0xf3, 0xf7, 0xf8, 0x12));
        p.drawRoundedRect(chip, ctrlR, ctrlR);
        drawDot(p, QPointF(chip.left() + 9 * u + 3.5 * u, chip.center().y()), 7 * u, kOnline);
        drawText(p, chipFont, kText, chip.left() + 9 * u + 7 * u + 6 * u, centredBaseline(chipFont, chip.top(), ch), m_HostName);
    }
    y += headerH + vgap;

    const QPointF c(pad + innerW / 2, y + wheelH / 2);

    // A row of key caps centred on cx, its top at top.
    auto drawKeys = [&](const QStringList& keys, double cx, double top) {
        double rowW = 0;
        for (int k = 0; k < keys.size(); k++) {
            rowW += (k > 0 ? keyGap : 0) + qMax(keyH, textWidth(key, keys[k]) + keyPad * 2);
        }
        double x = cx - rowW / 2;
        for (int k = 0; k < keys.size(); k++) {
            const double kw = qMax(keyH, textWidth(key, keys[k]) + keyPad * 2);
            const QRectF cap(x, top, kw, keyH);
            p.setPen(QPen(QColor(0xf3, 0xf7, 0xf8, 0x2E), qMax(1.0, u)));
            p.setBrush(QColor(0xf3, 0xf7, 0xf8, 0x12));
            p.drawRoundedRect(cap.adjusted(0.5, 0.5, -0.5, -0.5), 5 * u, 5 * u);
            drawText(p, key, kText, x + (kw - textWidth(key, keys[k])) / 2, centredBaseline(key, top, keyH), keys[k]);
            x += kw + keyGap;
        }
    };

    // The ring the tiles sit on.
    p.setPen(QPen(kLine, qMax(1.0, u)));
    p.setBrush(QColor(0xf3, 0xf7, 0xf8, 0x08));
    p.drawEllipse(c, ringR + 30 * u, ringR + 30 * u);

    // The hub, and the stick's direction on its edge.
    p.setPen(QPen(QColor(0xff, 0xff, 0xff, 0x30), qMax(1.0, u)));
    p.setBrush(QColor(0x0f, 0x15, 0x19, 0xF5));
    p.drawEllipse(c, hubR, hubR);
    {
        const double sweep = 360.0 / n;
        const double clockwise = wheel.selected * sweep;       // from the top
        const double arcR = hubR - 3 * u;
        p.setPen(QPen(m_Accent, 4 * u, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        // QPainter counts anticlockwise from three o'clock, in sixteenths of a degree.
        p.drawArc(QRectF(c.x() - arcR, c.y() - arcR, arcR * 2, arcR * 2),
                  qRound((90.0 - clockwise - 16.0) * 16), qRound(32.0 * 16));
    }

    // The tiles.
    for (int i = 0; i < n; i++) {
        const OverlayWheelItem& it = wheel.items[i];
        const bool sel = i == wheel.selected;
        const double a = qDegreesToRadians(i * 360.0 / n);
        const QPointF tc(c.x() + qSin(a) * ringR, c.y() - qCos(a) * ringR);
        const QRectF tile(tc.x() - tileW / 2, tc.y() - tileH / 2, tileW, tileH);

        const double edge = qMax(1.0, u);
        p.setPen(QPen(kLine, edge));
        p.setBrush(QColor(0x14, 0x1b, 0x20, 0xFA));
        p.drawRoundedRect(tile.adjusted(edge / 2, edge / 2, -edge / 2, -edge / 2), tileR, tileR);
        if (sel) {
            const double off = focusGap + focusW / 2;
            p.setPen(QPen(m_Accent, qMax(1.5, focusW)));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(tile.adjusted(-off, -off, off, off), tileR + off, tileR + off);
        }
        const QFont& nf = sel ? nameSel : name;
        drawText(p, nf, sel ? kText : kText2, tc.x() - textWidth(nf, it.label) / 2,
                 centredBaseline(nf, tile.top() + 7 * u, 22 * u), it.label);
        drawKeys(it.keys, tc.x(), tile.bottom() - 9 * u - keyH);
    }

    // The hub: the chosen command and its keys.
    if (wheel.selected >= 0 && wheel.selected < n) {
        const OverlayWheelItem& it = wheel.items[wheel.selected];
        const double top = c.y() - (26 * u + 10 * u + keyH) / 2;
        drawText(p, hubName, kText, c.x() - textWidth(hubName, it.label) / 2, centredBaseline(hubName, top, 26 * u), it.label);
        drawKeys(it.keys, c.x(), top + 26 * u + 10 * u);
    }
    y += wheelH + vgap;

    // Rule and prompts, as the panel's.
    p.setPen(QPen(kLine, qMax(1.0, u)));
    p.drawLine(QPointF(pad, y), QPointF(pad + innerW, y));
    y += qMax(1.0, u) + vgap;

    double promptsW = 0;
    for (int i = 0; i < wheel.footerBadges.size(); i++) {
        promptsW += (i > 0 ? 20 * u : 0) + glyph + 7 * u + textWidth(prompt, wheel.footerBadges[i].label);
    }
    double x = pad + innerW - promptsW;
    for (int i = 0; i < wheel.footerBadges.size(); i++) {
        const OverlayBadge& b = wheel.footerBadges[i];
        if (i > 0) {
            x += 20 * u;
        }
        drawSvg(p, b.iconPath, QRectF(x, y + (footerH - glyph) / 2, glyph, glyph));
        x += glyph + 7 * u;
        drawText(p, prompt, kText, x, centredBaseline(prompt, y, footerH), b.label);
        x += textWidth(prompt, b.label);
    }

    p.end();
    return toSurface(img);
}

/*
 * The card (8.3.0, direction A): the app's card, a header with the host's name beside the status
 * dot (green, red when any figure shown is past its threshold), then the sections — a rule, the
 * title as a caption, a row per figure with its label left and its value right in mono.
 * A value past its threshold is red, with a red mark at the row's left edge.
 */
SDL_Surface* OverlayManager::buildCardSurface(OverlayType type)
{
    QMutexLocker lock(&m_ContentLock);
    const OverlayCard& card = m_Cards[type];
    if (card.sections.isEmpty()) {
        return nullptr;
    }

    const double u = unitFor(statsSizeFactor());
    if (u != m_SlotUnit) {
        m_BarSlotWidths.clear();
        m_CardSlotWidths.clear();
        m_SlotUnit = u;
    }

    const QFont heading = captionFont(u, QFont::DemiBold);
    const QFont caption = captionFont(u);
    const QFont chipFont = captionFont(u);
    const QFont label = sansFont(16 * u);
    const QFont value = monoFont(16 * u);

    const double pad = 18 * u, headerH = 26 * u, rowH = 26 * u, titleH = 26 * u, gap = 10 * u;
    const double labelGap = 28 * u;

    // Width: the widest label + value, values in their grown slots; the header; a floor.
    bool alert = false;
    double contentW = 280 * u;
    double labelColW = 0, valueColW = 0;
    for (const OverlayCardSection& s : card.sections) {
        for (const OverlayCardRow& r : s.rows) {
            alert = alert || r.warn;
            const int vw = qCeil(textWidth(value, r.value));
            const int slot = qMax(vw, m_CardSlotWidths.value(r.label, 0));
            m_CardSlotWidths.insert(r.label, slot);
            labelColW = qMax(labelColW, textWidth(label, r.label));
            valueColW = qMax(valueColW, double(slot));
        }
    }
    const double chipW = textWidth(chipFont, m_HostName) + 7 * u + 6 * u + 18 * u;
    contentW = qMax(contentW, labelColW + labelGap + valueColW);
    contentW = qMax(contentW, textWidth(heading, QStringLiteral("Performance")) + 16 * u + chipW);

    double h = pad + headerH;
    for (const OverlayCardSection& s : card.sections) {
        h += gap + titleH + rowH * s.rows.size();
    }
    h += pad;

    QImage img = newCanvas(qCeil(contentW + pad * 2), qCeil(h));
    QPainter p;
    beginPaint(img, p);
    // A panel's corners (G8 D5: 16).
    drawBox(p, QRectF(0, 0, img.width(), img.height()), 16 * u, statsFill(), u);

    // Header: Performance, and the host's chip on the right.
    double y = pad;
    drawText(p, heading, kText2, pad, centredBaseline(heading, y, headerH), QStringLiteral("Performance"));
    {
        const double ch = 24 * u;
        const QRectF chip(pad + contentW - chipW, y + (headerH - ch) / 2, chipW, ch);
        p.setPen(QPen(QColor(0xff, 0xff, 0xff, 0x30), qMax(1.0, u)));
        p.setBrush(Qt::NoBrush);
        // A rounded rectangle, not a pill (26/11/2026), with a control's corners (G8 D5: 8).
        p.drawRoundedRect(chip, 8 * u, 8 * u);
        drawDot(p, QPointF(chip.left() + 9 * u + 3.5 * u, chip.center().y()), 7 * u, alert ? kDanger : kOnline);
        drawText(p, chipFont, kText, chip.left() + 9 * u + 7 * u + 6 * u, centredBaseline(chipFont, chip.top(), ch), m_HostName);
    }
    y += headerH;

    for (const OverlayCardSection& s : card.sections) {
        y += gap;
        p.setPen(QPen(kLine, qMax(1.0, u)));
        p.drawLine(QPointF(pad, y - gap / 2), QPointF(pad + contentW, y - gap / 2));
        drawText(p, caption, kText3, pad, centredBaseline(caption, y + 4 * u, titleH - 4 * u), s.title);
        y += titleH;
        for (const OverlayCardRow& r : s.rows) {
            if (r.warn) {
                p.setPen(Qt::NoPen);
                p.setBrush(kDanger);
                const double mh = rowH * 0.62;
                p.drawRoundedRect(QRectF(pad - 10 * u, y + (rowH - mh) / 2, 3 * u, mh), 1.5 * u, 1.5 * u);
            }
            drawText(p, label, kText2, pad, centredBaseline(label, y, rowH), r.label);
            const double vw = textWidth(value, r.value);
            drawText(p, value, r.warn ? kDanger : kText, pad + contentW - vw, centredBaseline(value, y, rowH), r.value);
            y += rowH;
        }
    }

    p.end();
    return toSurface(img);
}

/*
 * The bar (8.3.0, direction A): a pill at the top centre, the status dot first, then the entries
 * between thin dividers — each a label as a caption, the value in mono and its unit. Past
 * 85% of the viewport's width it wraps, between entries only, each line centred.
 *
 * ⚠️ The width is kept steady on purpose. The bar is centred, so a width that followed the
 * digits would move both of its edges every second; instead each value has a slot as wide as
 * the widest that figure has been this session, and is right-aligned in it.
 */
SDL_Surface* OverlayManager::buildBarSurface(OverlayType type)
{
    QMutexLocker lock(&m_ContentLock);
    const OverlayBar& bar = m_Bars[type];
    if (bar.entries.isEmpty()) {
        return nullptr;
    }

    const double u = unitFor(statsSizeFactor());
    if (u != m_SlotUnit) {
        m_BarSlotWidths.clear();
        m_CardSlotWidths.clear();
        m_SlotUnit = u;
    }

    const QFont caption = captionFont(u);
    const QFont value = monoFont(16 * u);
    const QFont unit = sansFont(13 * u);
    const double lineH = 44 * u, padX = 16 * u, dotD = 9 * u, space = 14 * u, inner = 7 * u;

    // Every entry's width, its values in their slots.
    struct PartLayout { double labelW; double slotW; double valueW; double unitW; };
    QVector<QVector<PartLayout>> layouts;
    QVector<double> entryW;
    bool alert = false;
    for (const OverlayBarEntry& e : bar.entries) {
        QVector<PartLayout> parts;
        double w = 0;
        for (int i = 0; i < e.parts.size(); i++) {
            const OverlayBarPart& part = e.parts[i];
            alert = alert || part.warn;
            PartLayout pl;
            pl.labelW = part.label.isEmpty() ? 0 : textWidth(caption, part.label);
            pl.valueW = textWidth(value, part.value);
            pl.slotW = qMax(pl.valueW, double(m_BarSlotWidths.value(part.key, 0)));
            m_BarSlotWidths.insert(part.key, qCeil(pl.slotW));
            pl.unitW = part.unit.isEmpty() ? 0 : textWidth(unit, part.unit);
            w += (i > 0 ? space : 0) + (pl.labelW > 0 ? pl.labelW + inner : 0) + pl.slotW + (pl.unitW > 0 ? inner * 0.7 + pl.unitW : 0);
            parts.append(pl);
        }
        layouts.append(parts);
        entryW.append(w);
    }

    // Whole entries per line; the first line also carries the dot.
    const double divider = space * 2 + qMax(1.0, u);
    const double maxLineW = viewportWidth() * 0.85 - padX * 2;
    QVector<QVector<int>> lines;
    QVector<double> lineW;
    {
        QVector<int> cur;
        double w = dotD + space;
        for (int e = 0; e < entryW.size(); e++) {
            const double add = cur.isEmpty() ? entryW[e] : divider + entryW[e];
            if (!cur.isEmpty() && w + add > maxLineW) {
                lines.append(cur);
                lineW.append(w);
                cur.clear();
                w = entryW[e];
            }
            else {
                w += add;
            }
            cur.append(e);
        }
        lines.append(cur);
        lineW.append(w);
    }
    double contentW = 0;
    for (double w : lineW) {
        contentW = qMax(contentW, w);
    }

    const double h = lineH * lines.size();
    QImage img = newCanvas(qCeil(contentW + padX * 2), qCeil(h));
    QPainter p;
    beginPaint(img, p);
    // A rounded rectangle, not a pill (26/11/2026), with a panel's corners (G8 D5: 16).
    drawBox(p, QRectF(0, 0, img.width(), img.height()), 16 * u, statsFill(), u);

    for (int l = 0; l < lines.size(); l++) {
        const double top = l * lineH;
        const double baseline = centredBaseline(value, top, lineH);
        double x = padX + (contentW - lineW[l]) / 2;
        if (l == 0) {
            drawDot(p, QPointF(x + dotD / 2, top + lineH / 2), dotD, alert ? kDanger : kOnline);
            x += dotD + space;
        }
        for (int n = 0; n < lines[l].size(); n++) {
            const int e = lines[l][n];
            if (n > 0) {
                x += space;
                p.setPen(QPen(QColor(0xff, 0xff, 0xff, 0x30), qMax(1.0, u)));
                p.drawLine(QPointF(x, top + lineH * 0.28), QPointF(x, top + lineH * 0.72));
                x += qMax(1.0, u) + space;
            }
            const OverlayBarEntry& entry = bar.entries[e];
            for (int i = 0; i < entry.parts.size(); i++) {
                const OverlayBarPart& part = entry.parts[i];
                const PartLayout& pl = layouts[e][i];
                if (i > 0) {
                    x += space;
                }
                if (pl.labelW > 0) {
                    drawText(p, caption, part.warn ? QColor(0xf8, 0x71, 0x71, 0xCC) : kText3, x, baseline, part.label);
                    x += pl.labelW + inner;
                }
                drawText(p, value, part.warn ? kDanger : kText, x + pl.slotW - pl.valueW, baseline, part.value);
                x += pl.slotW;
                if (pl.unitW > 0) {
                    x += inner * 0.7;
                    drawText(p, unit, kText2, x, baseline, part.unit);
                    x += pl.unitW;
                }
            }
        }
    }

    p.end();
    return toSurface(img);
}

/*
 * The Stream Settings panel (8.3.0: B's row of tiles in A's surfaces): a card at the bottom
 * centre — the title, what it applies to and the chip of where Save writes, then a tile per
 * setting. The tile with the cursor has the app's focus, a flat line of the accent standing a
 * little away from it (FocusGlow), and nothing else in the accent (9.0.0, S52, G4 D6: it was
 * washed, edged and its value on a filled accent pill — three marks for one state); a changed
 * value carries the amber dot; the bitrate sits on a gauge. Under them a rule, the status line
 * and the controller prompts, B last (G1 D8.1).
 *
 * ⚠️ Always Medium, whatever size the stats overlay has: this one is a control being operated,
 * and it has to stay legible whatever someone picked for a readout — as before 8.3.0.
 */
SDL_Surface* OverlayManager::buildPanelSurface(OverlayType type)
{
    OverlayPanel panel;
    {
        QMutexLocker lock(&m_ContentLock);
        panel = m_Panels[type];
    }
    if (panel.rows.isEmpty()) {
        return nullptr;
    }

    const double u = unitFor(1.0);
    const QFont title = sansFont(20 * u, QFont::DemiBold);
    const QFont subtitle = captionFont(u, QFont::Normal);
    const QFont chipFont = captionFont(u);
    const QFont caption = captionFont(u);
    const QFont value = monoFont(16 * u);
    const QFont hint = captionFont(u, QFont::Normal);
    const QFont status = captionFont(u, QFont::Normal);
    const QFont prompt = sansFont(16 * u, QFont::Medium);

    // tileGap 16 (was 10): room between two tiles for the focus line standing off them.
    const double pad = 22 * u, tileW = 176 * u, tileH = 112 * u, tileGap = 16 * u;
    const double headerH = 30 * u, vgap = 14 * u, footerH = 26 * u, glyph = 22 * u;
    // Radii of G8 D5: a popup's 24, a tile's 12, a control's 8.
    const double panelR = 24 * u, tileR = 12 * u, ctrlR = 8 * u;
    // The app's focus (FocusGlow): 2 thick, 3 away, at 1080p.
    const double focusW = 2 * u, focusGap = 3 * u;

    const int n = panel.rows.size();
    const double innerW = n * tileW + (n - 1) * tileGap;
    const double w = innerW + pad * 2;
    const double h = pad + headerH + vgap + tileH + vgap + qMax(1.0, u) + vgap + footerH + pad;

    QImage img = newCanvas(qCeil(w), qCeil(h));
    QPainter p;
    beginPaint(img, p);
    drawBox(p, QRectF(0, 0, img.width(), img.height()), panelR, QColor(0x0f, 0x15, 0x19, 0xF0), u);

    // Header.
    double y = pad;
    {
        const double bl = centredBaseline(title, y, headerH);
        drawText(p, title, kText, pad, bl, panel.title);
        if (!panel.subtitle.isEmpty()) {
            drawText(p, subtitle, kText2, pad + textWidth(title, panel.title) + 12 * u, bl, panel.subtitle);
        }
        // Where Save writes, in words only (S52): the dot by layer (amber, cyan, grey) is gone —
        // amber already meant "changed" on the tiles below.
        if (!panel.badgeText.isEmpty()) {
            const double ch = 26 * u;
            const double cw = textWidth(chipFont, panel.badgeText) + 22 * u;
            const QRectF chip(pad + innerW - cw, y + (headerH - ch) / 2, cw, ch);
            p.setPen(QPen(QColor(0xf3, 0xf7, 0xf8, 0x42), qMax(1.0, u)));
            p.setBrush(QColor(0xf3, 0xf7, 0xf8, 0x12));
            // A rounded rectangle, not a pill (26/11/2026), as the app's chips.
            p.drawRoundedRect(chip, ctrlR, ctrlR);
            drawText(p, chipFont, kText, chip.left() + 11 * u, centredBaseline(chipFont, chip.top(), ch), panel.badgeText);
        }
    }
    y += headerH + vgap;

    // The tiles.
    for (int i = 0; i < n; i++) {
        const OverlayRow& r = panel.rows[i];
        const QRectF tile(pad + i * (tileW + tileGap), y, tileW, tileH);
        const bool sel = r.selected && !r.dimmed;

        // Every tile alike, the hairline on the faint wash (8.8.4, back on 26/11/2026).
        const double edge = qMax(1.0, u);
        p.setPen(QPen(kLine, edge));
        p.setBrush(QColor(0xf3, 0xf7, 0xf8, 0x0A));
        p.drawRoundedRect(tile.adjusted(edge / 2, edge / 2, -edge / 2, -edge / 2), tileR, tileR);
        // The cursor: the focus line, outside the tile, its corner concentric with the tile's.
        if (sel) {
            const double off = focusGap + focusW / 2;
            p.setPen(QPen(m_Accent, qMax(1.5, focusW)));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(tile.adjusted(-off, -off, off, off), tileR + off, tileR + off);
        }

        // Label, with the amber dot when the value differs from what the stream runs with.
        const QString lbl = r.indent ? QStringLiteral("· ") + r.label : r.label;
        const double lblBase = centredBaseline(caption, tile.top() + 8 * u, 22 * u);
        drawText(p, caption, sel ? kText : kText3, tile.left() + 14 * u, lblBase, lbl);
        if (r.changed) {
            drawDot(p, QPointF(tile.left() + 14 * u + textWidth(caption, lbl) + 9 * u, tile.top() + 19 * u), 7 * u, kWarning);
        }
        // Read-only: a padlock in the corner, so it says why the tile is grey.
        if (r.dimmed) {
            drawLock(p, QPointF(tile.right() - 14 * u - 11 * u, tile.top() + 26 * u), 15 * u, kText3);
        }

        // The value in its pill, neutral.
        const double pillH = 34 * u;
        const double pillW = qMin(tileW - 24 * u, textWidth(value, r.value) + 22 * u);
        const QRectF pill(tile.left() + 12 * u, tile.top() + 38 * u, pillW, pillH);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xf3, 0xf7, 0xf8, r.dimmed ? 0x0A : 0x12));
        p.drawRoundedRect(pill, ctrlR, ctrlR);
        drawText(p, value, r.dimmed ? kText3 : kText,
                 pill.left() + (pill.width() - textWidth(value, r.value)) / 2, centredBaseline(value, pill.top(), pillH), r.value);

        // Under the value: what to press and the hint, and the gauge if the tile has one —
        // then thinner and at the very bottom, with the words just above it (30/10/2026: the
        // bitrate tile said nothing about ▲▼, its gauge sat where the others print it).
        QString under = r.hint;
        if (sel && r.showArrows) {
            under = QStringLiteral("▲▼  ") + (r.hint.isEmpty() ? QStringLiteral("Change") : r.hint);
        }
        if (r.gauge >= 0) {
            const QRectF track(tile.left() + 14 * u, tile.bottom() - 13 * u, tileW - 28 * u, 4 * u);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xf3, 0xf7, 0xf8, 0x1F));
            p.drawRoundedRect(track, 2 * u, 2 * u);
            p.setBrush(m_Accent);
            p.drawRoundedRect(QRectF(track.left(), track.top(), track.width() * qBound(0.0, r.gauge, 1.0), track.height()), 2 * u, 2 * u);
            if (!under.isEmpty()) {
                drawText(p, hint, kText3, tile.left() + 14 * u, centredBaseline(hint, tile.top() + 74 * u, 18 * u), under);
            }
        }
        else if (!under.isEmpty()) {
            drawText(p, hint, kText3, tile.left() + 14 * u, centredBaseline(hint, tile.bottom() - 30 * u, 20 * u), under);
        }
    }
    y += tileH + vgap;

    // Rule, status, prompts.
    p.setPen(QPen(kLine, qMax(1.0, u)));
    p.drawLine(QPointF(pad, y), QPointF(pad + innerW, y));
    y += qMax(1.0, u) + vgap;

    drawText(p, status, fromSdl(panel.statusColor), pad, centredBaseline(status, y, footerH), panel.statusLine);

    double promptsW = 0;
    for (int i = 0; i < panel.footerBadges.size(); i++) {
        promptsW += (i > 0 ? 20 * u : 0) + glyph + 7 * u + textWidth(prompt, panel.footerBadges[i].label);
    }
    double x = pad + innerW - promptsW;
    for (int i = 0; i < panel.footerBadges.size(); i++) {
        const OverlayBadge& b = panel.footerBadges[i];
        if (i > 0) {
            x += 20 * u;
        }
        drawSvg(p, b.iconPath, QRectF(x, y + (footerH - glyph) / 2, glyph, glyph));
        x += glyph + 7 * u;
        // Every verb alike: the main one is not set apart by colour (G4 D6).
        drawText(p, prompt, kText, x, centredBaseline(prompt, y, footerH), b.label);
        x += textWidth(prompt, b.label);
    }

    p.end();
    return toSurface(img);
}
