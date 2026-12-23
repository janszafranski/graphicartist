#include "IconLoader.h"

#include "Tokens.h"

#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QRegularExpression>
#include <QSet>
#include <QSvgRenderer>

#include <utility>

namespace {

/** The side of the grid every icon in the set is drawn on. */
constexpr int kIconGrid = 16;

QHash<QString, QPixmap> g_cache;
QSet<QString> g_missing;
/** Bumped whenever the cache is dropped, so an icon can tell its pixmaps are
 *  stale. */
quint64 g_generation = 0;

QString path(const QString &id)
{
    return QStringLiteral(":/assets/icons/%1.svg").arg(id);
}

struct ToneColours
{
    QColor base;
    QColor accent;
};

bool g_highContrast = false;

ToneColours tonesFor(Icons::Tone tone)
{
    switch (tone) {
    case Icons::Tone::Active:
        return {Tokens::colour(QStringLiteral("icon-base-active")),
                Tokens::colour(g_highContrast ? QStringLiteral("icon-base-active")
                                              : QStringLiteral("icon-accent-active"))};
    case Icons::Tone::Disabled: {
        const QColor off = Tokens::colour(QStringLiteral("icon-disabled"));
        return {off, off};
    }
    case Icons::Tone::Normal:
        break;
    }
    return {Tokens::colour(QStringLiteral("icon-base")),
            Tokens::colour(g_highContrast ? QStringLiteral("icon-base")
                                          : QStringLiteral("icon-accent"))};
}

/** Replace `var(--icon-base, #xxx)` and `var(--icon-accent, #xxx)` with literals. */
QByteArray resolveTones(QByteArray svg, Icons::Tone tone)
{
    static const QRegularExpression baseRef(QStringLiteral("var\\(\\s*--icon-base\\s*[^)]*\\)"));
    static const QRegularExpression accentRef(QStringLiteral("var\\(\\s*--icon-accent\\s*[^)]*\\)"));

    const ToneColours t = tonesFor(tone);
    QString text = QString::fromUtf8(svg);
    text.replace(accentRef, t.accent.name());
    text.replace(baseRef, t.base.name());
    return text.toUtf8();
}

qreal devicePixelRatioHint()
{
    const qreal dpr = qGuiApp ? qGuiApp->devicePixelRatio() : 1.0;
    return dpr > 0 ? dpr : 1.0;
}

} // namespace

namespace Icons {

bool exists(const QString &id)
{
    return !id.isEmpty() && QFile::exists(path(id));
}

QString firstExisting(const QStringList &candidates)
{
    for (const QString &id : candidates) {
        if (exists(id))
            return id;
    }
    return {};
}

QPixmap pixmap(const QString &id, int size, Tone tone)
{
    const qreal dpr = devicePixelRatioHint();
    const QString key = QStringLiteral("%1|%2|%3|%4|%5")
                            .arg(id)
                            .arg(size)
                            .arg(int(tone))
                            .arg(int(Tokens::theme()))
                            .arg(dpr);
    const auto cached = g_cache.constFind(key);
    if (cached != g_cache.cend())
        return *cached;

    QFile f(path(id));
    if (!f.open(QIODevice::ReadOnly)) {
        g_missing.insert(id);
        return {};
    }

    QSvgRenderer renderer(resolveTones(f.readAll(), tone));
    if (!renderer.isValid()) {
        g_missing.insert(id);
        return {};
    }

    // Render at device resolution so a 16px icon stays crisp at 150% and 200%.
    //
    // And draw the art at a whole multiple of its 16px grid, centred in the
    // box. Every stroke is 1 unit on a half-unit, which covers exactly one
    // device pixel at 16 and two at 32. `--icon` is 20, and at 20/16 = 1.25
    // each line landed across two pixel columns as a 1.25px grey smear — the
    // set read as bold, the tool column most of all (JAN-991). A box smaller
    // than one grid keeps the old scaling.
    const int device = qRound(size * dpr);
    const int art = device >= kIconGrid ? device / kIconGrid * kIconGrid : device;
    const int inset = (device - art) / 2;
    QImage img(device, device, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&p, QRectF(inset, inset, art, art));
    p.end();

    QPixmap pm = QPixmap::fromImage(img);
    pm.setDevicePixelRatio(dpr);
    g_cache.insert(key, pm);
    return pm;
}

namespace {

QIcon assemble(const QString &id)
{
    const int size = Tokens::px(QStringLiteral("icon"));
    QIcon out;
    const QPixmap normal = pixmap(id, size, Tone::Normal);
    if (normal.isNull())
        return out;

    out.addPixmap(normal, QIcon::Normal, QIcon::Off);
    out.addPixmap(pixmap(id, size, Tone::Active), QIcon::Normal, QIcon::On);
    out.addPixmap(pixmap(id, size, Tone::Active), QIcon::Active, QIcon::Off);
    out.addPixmap(pixmap(id, size, Tone::Active), QIcon::Selected, QIcon::Off);
    out.addPixmap(pixmap(id, size, Tone::Disabled), QIcon::Disabled, QIcon::Off);
    return out;
}

/** An icon that is the current theme's, however long ago it was handed out.
 *
 *  A plain QIcon is a set of rendered pixmaps with the tones already in them,
 *  so one already on a Studio tab, a panel header button or a menu item kept
 *  the old tones after View ▸ Appearance ▸ until something rebuilt it — Jan's
 *  "changes next style" (JAN-982, All-6). This keeps the id and re-assembles on
 *  the first paint after the cache is dropped; everything else is the assembled
 *  QIcon's own, so mode and state matching are exactly what they were. */
class ThemedEngine final : public QIconEngine
{
public:
    ThemedEngine(QString id, QIcon first)
        : m_id(std::move(id)), m_icon(std::move(first)), m_generation(g_generation)
    {
    }

    QIconEngine *clone() const override { return new ThemedEngine(*this); }
    QString key() const override { return QStringLiteral("graphicartist-themed"); }
    bool isNull() override { return current().isNull(); }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        current().paint(painter, rect, Qt::AlignCenter, mode, state);
    }
    QSize actualSize(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return current().actualSize(size, mode, state);
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return current().pixmap(size, mode, state);
    }
    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state,
                         qreal scale) override
    {
        return current().pixmap(size, scale, mode, state);
    }
    QList<QSize> availableSizes(QIcon::Mode mode, QIcon::State state) override
    {
        return current().availableSizes(mode, state);
    }

private:
    const QIcon &current()
    {
        if (m_generation != g_generation) {
            m_icon = assemble(m_id);
            m_generation = g_generation;
        }
        return m_icon;
    }

    QString m_id;
    QIcon m_icon;
    quint64 m_generation;
};

} // namespace

QIcon icon(const QString &id)
{
    QIcon first = assemble(id);
    if (first.isNull())
        return first;
    return QIcon(new ThemedEngine(id, std::move(first)));
}

void themeChanged()
{
    g_cache.clear();
    ++g_generation;
}

void setHighContrast(bool on)
{
    if (g_highContrast == on)
        return;
    g_highContrast = on;
    // The cache holds rendered pixmaps with the tones already substituted in,
    // so it has to go — the same reason a theme change clears it.
    g_cache.clear();
    ++g_generation;
}

bool highContrast()
{
    return g_highContrast;
}

QStringList missing()
{
    QStringList out(g_missing.cbegin(), g_missing.cend());
    out.sort();
    return out;
}

} // namespace Icons
