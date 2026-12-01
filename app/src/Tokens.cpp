#include "Tokens.h"

#include <QFile>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>

namespace {

QJsonObject g_shared;
QJsonObject g_light;
QJsonObject g_dark;
Tokens::Theme g_theme = Tokens::Theme::Light;
qreal g_scale = 1.0;
QSet<QString> g_unknown;
QString g_qssTemplate;

const QJsonObject &themeObject()
{
    return g_theme == Tokens::Theme::Dark ? g_dark : g_light;
}

QJsonValue lookup(const QString &name)
{
    const QJsonObject &t = themeObject();
    if (t.contains(name))
        return t.value(name);
    if (g_shared.contains(name))
        return g_shared.value(name);
    g_unknown.insert(name);
    return {};
}

QString readAll(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error)
            *error = QStringLiteral("cannot open %1").arg(path);
        return {};
    }
    return QString::fromUtf8(f.readAll());
}

} // namespace

namespace Tokens {

bool load(QString *error)
{
    const QString text = readAll(QStringLiteral(":/spec/tokens.json"), error);
    if (text.isEmpty())
        return false;

    QJsonParseError parse{};
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8(), &parse);
    if (doc.isNull()) {
        if (error)
            *error = QStringLiteral("spec/tokens.json: %1").arg(parse.errorString());
        return false;
    }

    const QJsonObject root = doc.object();
    g_shared = root.value(QStringLiteral("shared")).toObject();
    const QJsonObject themes = root.value(QStringLiteral("themes")).toObject();
    g_light = themes.value(QStringLiteral("light")).toObject();
    g_dark = themes.value(QStringLiteral("dark")).toObject();

    if (g_shared.isEmpty() || g_light.isEmpty() || g_dark.isEmpty()) {
        if (error)
            *error = QStringLiteral("spec/tokens.json is missing shared/light/dark tokens");
        return false;
    }

    g_qssTemplate = readAll(QStringLiteral(":/app/app.qss"), error);
    return !g_qssTemplate.isEmpty();
}

Theme theme()
{
    return g_theme;
}

void setTheme(Theme t)
{
    g_theme = t;
}

void setScale(qreal factor)
{
    g_scale = qBound(qreal(0.75), factor, qreal(2.0));
}

qreal scale()
{
    return g_scale;
}

int px(const QString &name)
{
    const QJsonValue v = lookup(name);
    if (v.isDouble())
        return qRound(v.toDouble() * g_scale);
    // Tokens like "flex" or "220–480" are prose and have no single value.
    return 0;
}

QColor colour(const QString &name)
{
    const QColor c(lookup(name).toString());
    return c.isValid() ? c : QColor(Qt::magenta); // loud on purpose
}

QString value(const QString &name)
{
    const QJsonValue v = lookup(name);
    // Scaled, like px(): the stylesheet substitutes these straight into QSS
    // lengths, so a scale that stopped at the C++ metrics would grow the
    // regions and leave every padding and border inside them where it was.
    return v.isDouble() ? QString::number(qRound(v.toDouble() * g_scale)) : v.toString();
}

QFont uiFont(int pixelSize)
{
    // --font-ui is a CSS stack: "Inter", "Segoe UI", … Hand the whole stack to
    // Qt and let it pick; QFont::setFamilies does the same job as CSS fallback.
    static const QStringList stack = [] {
        QStringList out;
        const QString raw = value(QStringLiteral("font-ui"));
        for (const QString &part : raw.split(QLatin1Char(','))) {
            QString name = part.trimmed();
            name.remove(QLatin1Char('"'));
            if (!name.isEmpty() && !name.startsWith(QLatin1Char('-')))
                out << name;
        }
        return out;
    }();

    QFont f;
    f.setFamilies(stack);
    f.setPixelSize(pixelSize > 0 ? pixelSize : px(QStringLiteral("type-body-size")));
    return f;
}

QString styleSheet()
{
    static const QRegularExpression ref(QStringLiteral("%\\{([\\w-]+)\\}"));
    QString out;
    out.reserve(g_qssTemplate.size());

    qsizetype at = 0;
    QRegularExpressionMatchIterator it = ref.globalMatch(g_qssTemplate);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += g_qssTemplate.mid(at, m.capturedStart() - at);
        out += value(m.captured(1));
        at = m.capturedEnd();
    }
    out += g_qssTemplate.mid(at);
    return out;
}

QStringList unknownTokens()
{
    QStringList out(g_unknown.cbegin(), g_unknown.cend());
    out.sort();
    return out;
}

} // namespace Tokens
