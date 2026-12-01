#include "IconLoader.h"

#include "Tokens.h"

#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QRegularExpression>
#include <QSet>
#include <QSvgRenderer>

namespace {

QHash<QString, QPixmap> g_cache;
QSet<QString> g_missing;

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
    QImage img(QSize(size, size) * dpr, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&p, QRectF(0, 0, size * dpr, size * dpr));
    p.end();

    QPixmap pm = QPixmap::fromImage(img);
    pm.setDevicePixelRatio(dpr);
    g_cache.insert(key, pm);
    return pm;
}

QIcon icon(const QString &id)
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

void themeChanged()
{
    g_cache.clear();
}

void setHighContrast(bool on)
{
    if (g_highContrast == on)
        return;
    g_highContrast = on;
    // The cache holds rendered pixmaps with the tones already substituted in,
    // so it has to go — the same reason a theme change clears it.
    g_cache.clear();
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
