#include "Glass.h"
#include "GlassWindows.h"

#include "Prefs.h"
#include "Tokens.h"

#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QMenu>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QImage>
#include <QImageReader>
#include <QScreen>
#include <QThread>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOperatingSystemVersion>
#include <QLinearGradient>
#include <QPainter>
#include <QPen>
#include <QLocalSocket>
#include <QScopeGuard>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

namespace Glass {

namespace {

bool g_photographing = false;
bool g_assumeDesktop = false;
bool g_painting = false;
/** The colours that can be behind the window; the worst case until the
 *  wallpaper has been measured. */
QList<QColor> g_backdrop = {QColor(255, 255, 255), QColor(0, 0, 0)};
quint64 g_backdropGeneration = 0;

/** How long one question to the desktop may take. Hyprland answers in well
 *  under a millisecond; a desktop that takes a second is not answering. */
constexpr int kAnswerMs = 1000;
/** How often, and how many times, to look for the window in the desktop's
 *  list after it is shown: a freshly mapped window can take a frame or two to
 *  be listed. Five seconds in all, then it is solid for good (until the next
 *  `check()`). */
constexpr int kLookupMs = 250;
constexpr int kLookups = 20;

QJsonObject object(const QByteArray &json)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &error);
    return error.error == QJsonParseError::NoError ? doc.object() : QJsonObject();
}

/** `{"no_blur": true}` → true in @a value; false when the key is missing or
 *  not a boolean, which is "no answer" rather than "no". */
bool boolean(const QByteArray &json, const QString &key, bool *value)
{
    const QJsonValue v = object(json).value(key);
    if (!v.isBool())
        return false;
    *value = v.toBool();
    return true;
}

} // namespace

bool wanted()
{
    const QByteArray forced = qgetenv("GRAPHICARTIST_GLASS").trimmed().toLower();
    if (forced == "1" || forced == "on" || forced == "true")
        return true;
    if (forced == "0" || forced == "off" || forced == "false")
        return false;
    return Prefs::current().glass;
}

void setPhotographing(bool photographing) { g_photographing = photographing; }
void assumeDesktopForTests(bool assume) { g_assumeDesktop = assume; }
bool photographing() { return g_photographing; }

QString whyNotSeeThrough()
{
    if (!wanted())
        return QStringLiteral("glass is off");
    return whyUnavailable();
}

QString whyUnavailable()
{
    if (g_photographing)
        return QStringLiteral("the window is being photographed");
    // A Wayland desktop (Hyprland answers whether it frosts) or a Windows one
    // (Windows answers, JAN-1136). Anything else has no desktop to ask.
    const QString platform = QGuiApplication::platformName();
    if (platform != QLatin1String("wayland") && platform != QLatin1String("windows")
        && !g_assumeDesktop)
        return QStringLiteral("the %1 platform has no desktop to frost the window").arg(platform);
    return {};
}

bool paints(const QWidget *widget)
{
    return g_painting && widget && widget->window()->testAttribute(Qt::WA_TranslucentBackground);
}

void setPainting(bool painting) { g_painting = painting; }

void paintSheet(QWidget *window)
{
    QPainter p(window);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(window->rect(), sheetColour());
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);

    const QColor edge = Tokens::glassColour(QStringLiteral("glass-edge"));
    if (!edge.isValid() || edge.alpha() == 0)
        return;
    QColor quarter = edge, bottom = edge;
    quarter.setAlphaF(edge.alphaF() * kRimFadeQuarter);
    bottom.setAlphaF(edge.alphaF() * kRimFadeBottom);
    QLinearGradient fade(0, 0, 0, window->height());
    fade.setColorAt(0.0, edge);
    fade.setColorAt(0.25, quarter);
    fade.setColorAt(1.0, bottom);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(QBrush(fade), kRimWidth));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(window->rect()).adjusted(1.0, 1.0, -1.0, -1.0), kRimRadius,
                      kRimRadius);
}

// ---------------------------------------------------------------- pop-ups

namespace {

bool g_popupsPainting = false;
double g_popupFloor = 1;

/** Watches the application for glass pop-ups; see installPopupGlass(). */
class PopupGlass : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::Polish:
            if (auto *w = qobject_cast<QWidget *>(watched); w && isGlassPopup(w))
                seeThrough(w);
            break;
        case QEvent::ChildAdded: {
            // A combo box's list is a window of its own that the combo adopts
            // while it is still being built — before it is anything but a
            // QWidget, and before anything polishes it — and the combo creates
            // its window the moment it is first shown.
            auto *child = qobject_cast<QWidget *>(static_cast<QChildEvent *>(event)->child());
            if (child && child->windowType() == Qt::Popup && qobject_cast<QComboBox *>(watched))
                seeThrough(child);
            break;
        }
        case QEvent::Paint:
            if (g_popupsPainting) {
                auto *w = qobject_cast<QWidget *>(watched);
                if (w && w->testAttribute(Qt::WA_TranslucentBackground) && isGlassPopup(w)) {
                    QPainter p(w);
                    p.setCompositionMode(QPainter::CompositionMode_Source);
                    p.fillRect(w->rect(), popupSheetColour());
                }
            }
            break;
        default:
            break;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    static void seeThrough(QWidget *w)
    {
        if (!w->testAttribute(Qt::WA_WState_Created) && !w->testAttribute(Qt::WA_TranslucentBackground)
            && windowMaySeeThrough())
            w->setAttribute(Qt::WA_TranslucentBackground);
    }
};

} // namespace

bool isGlassPopup(const QWidget *widget)
{
    if (!widget || !widget->isWindow())
        return false;
    if (qobject_cast<const QMenu *>(widget))
        return true;
    // Qt's own classes, with no public type to test for.
    const char *name = widget->metaObject()->className();
    return qstrcmp(name, "QTipLabel") == 0 || qstrcmp(name, "QComboBoxPrivateContainer") == 0;
}

void installPopupGlass()
{
    static bool installed = false;
    if (installed || !qApp || hyprlandSocketDir().isEmpty())
        return;
    installed = true;
    qApp->installEventFilter(new PopupGlass(qApp));
}

void setPopupsPainting(bool painting) { g_popupsPainting = painting; }
bool popupsPainting() { return g_popupsPainting; }
void setPopupFloor(double solidity) { g_popupFloor = std::clamp(solidity, 0.0, 1.0); }

QColor popupSheetColour()
{
    QColor sheet = sheetColour();
    if (!sheet.isValid())
        return sheet;
    // A hundredth above the floor: the desktop discards a pixel *below* it, and
    // the alpha is stored in 255ths.
    sheet.setAlphaF(float(std::max(double(sheet.alphaF()), std::min(1.0, g_popupFloor + 0.01))));
    return sheet;
}

// ------------------------------------------------------------ readability

namespace {

double linear(double encoded)
{
    const double c = encoded / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double luminance(double r, double g, double b)
{
    return 0.2126 * linear(r) + 0.7152 * linear(g) + 0.0722 * linear(b);
}

double luminance(const QColor &c) { return luminance(c.redF() * 255, c.greenF() * 255, c.blueF() * 255); }

/** Hyprland's `gain()` (blurprepare's contrast), on one 0–1 channel. */
double gain(double x, double k)
{
    x = std::clamp(x, 0.0, 1.0);
    const bool upper = x >= 0.5;
    const double y = upper ? 1.0 - x : x;
    const double a = 0.5 * std::pow(2.0 * y, k);
    return upper ? 1.0 - a : a;
}

QColor fromUnit(double r, double g, double b)
{
    return QColor::fromRgbF(float(std::clamp(r, 0.0, 1.0)), float(std::clamp(g, 0.0, 1.0)),
                            float(std::clamp(b, 0.0, 1.0)));
}

} // namespace

double contrastRatio(const QColor &a, const QColor &b)
{
    const double la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

QColor over(const QColor &top, const QColor &under)
{
    const double t = top.alphaF();
    return fromUnit(t * top.redF() + (1 - t) * under.redF(), t * top.greenF() + (1 - t) * under.greenF(),
                    t * top.blueF() + (1 - t) * under.blueF());
}

QList<QColor> wallpaperCells(const QImage &wallpaper, const QSize &screen)
{
    if (wallpaper.isNull() || screen.isEmpty())
        return {};
    // Cover the screen and crop the middle, as the shell's PreserveAspectCrop
    // does; then average down to cells. A smooth downscale in Qt is an area
    // average.
    const QSize cells(std::max(1, screen.width() / kCellPx), std::max(1, screen.height() / kCellPx));
    const QImage covered = wallpaper.scaled(cells, Qt::KeepAspectRatioByExpanding,
                                            Qt::SmoothTransformation);
    const QImage cropped = covered
                               .copy((covered.width() - cells.width()) / 2,
                                     (covered.height() - cells.height()) / 2, cells.width(),
                                     cells.height())
                               .convertToFormat(QImage::Format_RGB32);
    QList<QColor> out;
    out.reserve(cells.width() * cells.height());
    for (int y = 0; y < cropped.height(); ++y)
        for (int x = 0; x < cropped.width(); ++x)
            out.append(QColor(cropped.pixel(x, y)));
    return out;
}

QList<QColor> backdrop(const QList<QColor> &cells, const BlurFinish &finish)
{
    if (cells.isEmpty() || !finish.known)
        return {QColor(255, 255, 255), QColor(0, 0, 0)};

    // Only the extremes can be worst: the lightest cells (under light text),
    // the darkest (under dark text) and the most colourful (where luminance
    // and lightness part company). Picked before finishing — every step of
    // the finish keeps their order closely enough at this spread.
    constexpr int kEach = 12;
    QList<QColor> sorted = cells;
    QList<QColor> picked;
    std::sort(sorted.begin(), sorted.end(),
              [](const QColor &a, const QColor &b) { return luminance(a) < luminance(b); });
    for (int i = 0; i < std::min<qsizetype>(kEach, sorted.size()); ++i) {
        picked.append(sorted.at(i));
        picked.append(sorted.at(sorted.size() - 1 - i));
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const QColor &a, const QColor &b) { return a.hslSaturationF() > b.hslSaturationF(); });
    for (int i = 0; i < std::min<qsizetype>(kEach, sorted.size()); ++i)
        picked.append(sorted.at(i));

    // Hyprland's own order (src/render/shaders/glsl, v0.57): blurprepare's
    // contrast, then brightness above 1; blur1's saturation boost, at most
    // `vibrancy` in all; blurfinish's brightness below 1.
    QList<QColor> out;
    for (const QColor &cell : picked) {
        const double r = gain(cell.redF(), finish.contrast) * std::max(1.0, finish.brightness);
        const double g = gain(cell.greenF(), finish.contrast) * std::max(1.0, finish.brightness);
        const double b = gain(cell.blueF(), finish.contrast) * std::max(1.0, finish.brightness);
        const QColor prepared = fromUnit(r, g, b);
        float h, sat, l, a;
        prepared.getHslF(&h, &sat, &l, &a);
        for (const double boost : {0.0, 0.5, 1.0}) {
            const float boosted = float(std::min(1.0, sat + boost * std::max(0.0, finish.vibrancy)));
            const QColor vivid = QColor::fromHslF(h < 0 ? 0 : h, boosted, l);
            const double k = std::min(1.0, finish.brightness);
            out.append(fromUnit(vivid.redF() * k, vivid.greenF() * k, vivid.blueF() * k));
        }
    }
    return out;
}

QList<QList<QColor>> textLayers()
{
    const auto c = [](const char *name) { return Tokens::glassColour(QLatin1String(name)); };
    const QColor card = c("glass-panel");
    return {{},
            {card},
            {card, c("glass-tab")},
            {card, c("glass-tab-selected")},
            {card, c("glass-field")}};
}

double sheetFloor(const QColor &tint, double chosen, const QList<QList<QColor>> &layers,
                  const QList<QColor> &texts, const QList<QColor> &behind)
{
    const auto passes = [&](double solidity) {
        QColor sheet = tint;
        sheet.setAlphaF(float(solidity));
        for (const QColor &b : behind) {
            const QColor base = over(sheet, b);
            for (const QList<QColor> &stack : layers) {
                QColor under = base;
                for (const QColor &layer : stack)
                    under = over(layer, under);
                for (const QColor &text : texts)
                    if (contrastRatio(text, under) < kTextTarget)
                        return false;
            }
        }
        return true;
    };
    // In hundredths, so the answer is a number §3.11 could have written. A
    // colour's alpha is stored in 1/65535ths, so 0.25 comes back as 0.250004:
    // round that to its hundredth rather than up past it.
    for (int step = int(std::ceil(std::clamp(chosen, 0.0, 1.0) * 100 - 1e-3)); step < 100; ++step)
        if (passes(step / 100.0))
            return step / 100.0;
    return 1.0;
}

void setBackdrop(const QList<QColor> &behind)
{
    g_backdrop = behind;
    ++g_backdropGeneration;
}

QList<QColor> currentBackdrop() { return g_backdrop; }

QColor sheetColour()
{
    const QColor chosen = Tokens::glassColour(QStringLiteral("glass-sheet"));
    if (!chosen.isValid())
        return chosen;
    // Worked out again only when something it depends on changes: the
    // backdrop, the theme, or the colours of the tint, layers and text.
    const QList<QColor> texts = {Tokens::glassColour(QStringLiteral("glass-text")),
                                 Tokens::glassColour(QStringLiteral("glass-text-muted"))};
    const QList<QList<QColor>> layers = textLayers();
    struct Cache {
        quint64 generation = ~quint64(0);
        QRgb tint = 0;
        QList<QColor> texts;
        QList<QList<QColor>> layers;
        double solidity = 1;
    };
    static Cache cache;
    if (cache.generation != g_backdropGeneration || cache.tint != chosen.rgba()
        || cache.texts != texts || cache.layers != layers) {
        cache = {g_backdropGeneration, chosen.rgba(), texts, layers,
                 sheetFloor(chosen, chosen.alphaF(), layers, texts, g_backdrop)};
    }
    QColor out = chosen;
    out.setAlphaF(float(cache.solidity));
    return out;
}

QColor deskColour()
{
    QColor desk = Tokens::glassColour(QStringLiteral("glass-desk"));
    if (desk.isValid())
        desk.setAlphaF(std::max(desk.alphaF(), sheetColour().alphaF()));
    return desk;
}

QString wallpaperSettings(const QString &configHome)
{
    return configHome.isEmpty() ? QString()
                                : QDir(configHome).filePath(QStringLiteral("illogical-impulse/config.json"));
}

QString wallpaperPath(const QString &settingsFile)
{
    QFile f(settingsFile);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject background = object(f.readAll()).value(QStringLiteral("background")).toObject();
    const QString path = background.value(QStringLiteral("wallpaperPath")).toString();
    // A video wallpaper is shown by its thumbnail while it loads, and the
    // shell measures it by that too; it is the one still picture there is.
    static const QStringList videos = {QStringLiteral(".mp4"), QStringLiteral(".webm"),
                                       QStringLiteral(".mkv"), QStringLiteral(".avi"),
                                       QStringLiteral(".mov")};
    for (const QString &v : videos)
        if (path.endsWith(v, Qt::CaseInsensitive))
            return background.value(QStringLiteral("thumbnailPath")).toString();
    return path;
}

// ---------------------------------------------------------- BackdropWatch

BackdropWatch::BackdropWatch(QWidget *window, const QString &configHome)
    : QObject(window), m_window(window), m_settings(wallpaperSettings(configHome)),
      m_watcher(new QFileSystemWatcher(this)), m_debounce(new QTimer(this))
{
    // A shell writes its settings by replacing the file, which a watch on the
    // file alone loses; the folder sees that. Several writes in a row are one
    // change.
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(250);
    connect(m_debounce, &QTimer::timeout, this, &BackdropWatch::reload);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, m_debounce, qOverload<>(&QTimer::start));
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, m_debounce, qOverload<>(&QTimer::start));
    reload();
}

void BackdropWatch::setFinish(const BlurFinish &finish)
{
    const bool same = finish.known == m_finish.known && finish.contrast == m_finish.contrast
                      && finish.brightness == m_finish.brightness
                      && finish.vibrancy == m_finish.vibrancy;
    m_finish = finish;
    if (!same)
        apply(m_generation, m_cells, m_from);
}

void BackdropWatch::reload()
{
    const quint64 generation = ++m_generation;
    const QString path = m_settings.isEmpty() ? QString() : wallpaperPath(m_settings);

    // Watch whatever exists of the settings and the picture, every time: the
    // wallpaper can change to another file.
    if (!m_watcher->files().isEmpty())
        m_watcher->removePaths(m_watcher->files());
    if (!m_watcher->directories().isEmpty())
        m_watcher->removePaths(m_watcher->directories());
    for (const QString &p : {m_settings, QFileInfo(m_settings).absolutePath(), path})
        if (!p.isEmpty() && QFileInfo::exists(p))
            m_watcher->addPath(p);

    if (path.isEmpty()) {
        apply(generation, {},
              m_settings.isEmpty() ? QStringLiteral("no desktop settings to read the wallpaper from")
                                   : QStringLiteral("the desktop does not say which wallpaper it shows"));
        return;
    }
    QSize screen(1920, 1080);
    if (m_window && m_window->screen())
        screen = m_window->screen()->size();
    // Off the main thread: a 4K picture takes a noticeable part of a second to
    // decode. Until it is in, the backdrop stays what it was.
    QPointer<BackdropWatch> self(this);
    QThread *worker = QThread::create([self, generation, path, screen] {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QImage image = reader.read();
        const QList<QColor> cells = wallpaperCells(image, screen);
        const QString source = cells.isEmpty()
                                   ? QStringLiteral("the wallpaper %1 could not be read").arg(path)
                                   : path;
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, generation, cells, source] {
                if (self)
                    self->apply(generation, cells, source);
            },
            Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start(QThread::LowPriority);
}

void BackdropWatch::apply(quint64 generation, const QList<QColor> &cells, const QString &source)
{
    if (generation != m_generation)
        return; // a newer wallpaper is on its way
    m_cells = cells;
    m_from = source;
    m_source = cells.isEmpty() || m_finish.known
                   ? source
                   : source + QStringLiteral(" (the desktop did not say how it finishes its frost)");
    setBackdrop(backdrop(m_cells, m_finish));
    if (qEnvironmentVariableIsSet("GRAPHICARTIST_GLASS"))
        fprintf(stderr, "glass: backdrop — %s%s; the sheet is %d%% solid\n", qPrintable(m_source),
                m_cells.isEmpty() || !m_finish.known ? ", so the worst case: white and black" : "",
                qRound(sheetColour().alphaF() * 100));
    Q_EMIT changed();
}

QString hyprlandSocketDir()
{
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const QString signature = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    if (runtime.isEmpty() || signature.isEmpty() || signature.contains(QLatin1Char('/')))
        return {};
    return QDir(runtime).filePath(QStringLiteral("hypr/") + signature);
}

QString findWindow(const QByteArray &clientsJson, qint64 pid, const QString &title)
{
    const QJsonDocument doc = QJsonDocument::fromJson(clientsJson);
    QString largest;
    qint64 largestArea = -1;
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject c = v.toObject();
        if (c.value(QStringLiteral("pid")).toInteger(-1) != pid)
            continue;
        const QString address = c.value(QStringLiteral("address")).toString();
        if (address.isEmpty())
            continue;
        if (!title.isEmpty() && c.value(QStringLiteral("title")).toString() == title)
            return address;
        const QJsonArray size = c.value(QStringLiteral("size")).toArray();
        const qint64 area = qint64(size.at(0).toInt()) * size.at(1).toInt();
        if (area > largestArea) {
            largestArea = area;
            largest = address;
        }
    }
    return largest;
}

bool judge(const QByteArray &blurEnabled, const QByteArray &noBlur, const QByteArray &opaque,
           QString *why)
{
    const auto say = [why](const QString &text) {
        if (why)
            *why = text;
    };
    // `getoption` answers a bool option as {"option": …, "bool": true}; older
    // releases gave {"int": 1}. Either is a clear answer.
    const QJsonObject option = object(blurEnabled);
    bool blur = false;
    if (option.value(QStringLiteral("bool")).isBool())
        blur = option.value(QStringLiteral("bool")).toBool();
    else if (option.value(QStringLiteral("int")).isDouble())
        blur = option.value(QStringLiteral("int")).toInt() != 0;
    else {
        say(QStringLiteral("the desktop did not say whether frost is on"));
        return false;
    }
    if (!blur) {
        say(QStringLiteral("the desktop has frost switched off"));
        return false;
    }
    bool off = true;
    if (!boolean(noBlur, QStringLiteral("no_blur"), &off)) {
        say(QStringLiteral("the desktop did not say whether it frosts this window"));
        return false;
    }
    if (off) {
        say(QStringLiteral("the desktop does not frost this window"));
        return false;
    }
    bool forcedOpaque = true;
    if (!boolean(opaque, QStringLiteral("opaque"), &forcedOpaque)) {
        say(QStringLiteral("the desktop did not say whether this window is forced opaque"));
        return false;
    }
    if (forcedOpaque) {
        say(QStringLiteral("the desktop forces this window opaque"));
        return false;
    }
    say(QStringLiteral("the desktop frosts this window"));
    return true;
}

bool judgeWindows(const WindowsAnswer &a, QString *why)
{
    const auto say = [why](const QString &text) {
        if (why)
            *why = text;
    };
    const auto hex = [](long hr) {
        return QStringLiteral("0x%1").arg(quint32(hr), 8, 16, QLatin1Char('0'));
    };
    if (a.build == 0) {
        say(QStringLiteral("Windows did not say which version it is"));
        return false;
    }
    if (a.build < kMicaBuild) {
        say(QStringLiteral("this Windows (build %1) cannot frost a window; that needs Windows 11 "
                           "22H2, build %2, or later")
                .arg(a.build)
                .arg(kMicaBuild));
        return false;
    }
    if (!a.effectsKnown) {
        say(QStringLiteral("Windows did not say whether transparency effects are on"));
        return false;
    }
    if (!a.effects) {
        say(QStringLiteral("transparency effects are off in Windows Settings"));
        return false;
    }
    if (!a.asked) {
        say(QStringLiteral("Windows can frost this window"));
        return true;
    }
    if (a.extend != 0) {
        say(QStringLiteral("Windows would not take the window's frame over its whole area (%1)")
                .arg(hex(a.extend)));
        return false;
    }
    if (a.backdrop != 0) {
        say(QStringLiteral("Windows would not put Mica behind this window (%1)").arg(hex(a.backdrop)));
        return false;
    }
    say(QStringLiteral("Windows frosts this window"));
    return true;
}

bool optionBool(const QByteArray &json, bool *value)
{
    const QJsonObject o = object(json);
    if (o.value(QStringLiteral("bool")).isBool()) {
        *value = o.value(QStringLiteral("bool")).toBool();
        return true;
    }
    if (o.value(QStringLiteral("int")).isDouble()) {
        *value = o.value(QStringLiteral("int")).toInt() != 0;
        return true;
    }
    return false;
}

bool optionNumber(const QByteArray &json, double *value)
{
    const QJsonObject o = object(json);
    for (const char *key : {"float", "int"}) {
        if (o.value(QLatin1StringView(key)).isDouble()) {
            *value = o.value(QLatin1StringView(key)).toDouble();
            return true;
        }
    }
    return false;
}

// ------------------------------------------------------------- FrostWatch

FrostWatch::FrostWatch(QWidget *window)
    : QObject(window), m_window(window), m_dir(hyprlandSocketDir()), m_coalesce(new QTimer(this))
{
    m_why = m_dir.isEmpty() && !Win::available() ? QStringLiteral("the desktop is not Hyprland")
                                                 : QStringLiteral("not asked yet");
    m_coalesce->setSingleShot(true);
    m_coalesce->setInterval(0);
    connect(m_coalesce, &QTimer::timeout, this, [this] {
        m_lookups = 0;
        begin();
    });
    if (window)
        window->installEventFilter(this);
    listen();
}

void FrostWatch::check() { m_coalesce->start(); }

bool FrostWatch::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_window
        && (event->type() == QEvent::Show || event->type() == QEvent::WindowActivate))
        check();
    // On Windows the frame's light or dark tint follows the app's theme, and is
    // set again when the theme changes (askWindows).
    else if (watched == m_window && m_dir.isEmpty() && Win::available()
             && (event->type() == QEvent::PaletteChange
                 || event->type() == QEvent::ApplicationPaletteChange))
        check();
    return QObject::eventFilter(watched, event);
}

void FrostWatch::presume(bool frosted, bool popups, double popupFloor)
{
    m_frosted = frosted;
    m_popups = frosted && popups;
    m_popupFloor = popupFloor;
    m_why = QStringLiteral("the desktop has not said yet whether it frosts this window");
    if (qEnvironmentVariableIsSet("GRAPHICARTIST_GLASS"))
        fprintf(stderr, "glass: starting %s, as the desktop last said; pop-ups %s\n",
                m_frosted ? "frosted" : "solid", m_popups ? "frosted" : "solid");
}

void FrostWatch::settle(bool frosted, const QString &why, bool popups, double popupFloor)
{
    m_why = why;
    const bool first = !m_answered;
    m_answered = true;
    const auto said = qScopeGuard([this] { Q_EMIT settled(); });
    popups = frosted && popups;
    if (frosted == m_frosted && popups == m_popups && !first)
        return;
    if (qEnvironmentVariableIsSet("GRAPHICARTIST_GLASS"))
        fprintf(stderr, "glass: %s — %s; pop-ups %s\n", frosted ? "frosted" : "solid",
                qPrintable(why), popups ? "frosted" : "solid");
    m_popupFloor = popupFloor;
    if (frosted != m_frosted || popups != m_popups) {
        m_frosted = frosted;
        m_popups = popups;
        Q_EMIT frostedChanged(frosted);
    }
}

void FrostWatch::begin()
{
    // Hyprland when its socket is there; otherwise, on Windows, Windows.
    if (m_dir.isEmpty() && Win::available() && m_window) {
        askWindows();
        return;
    }
    if (m_dir.isEmpty() || !m_window) {
        settle(false, m_why);
        return;
    }
    const int round = ++m_round;
    ask("j/clients", [this, round](bool ok, const QByteArray &clients) {
        if (round != m_round)
            return;
        const QString address =
            ok ? findWindow(clients, QCoreApplication::applicationPid(),
                            m_window ? m_window->windowTitle() : QString())
               : QString();
        if (address.isEmpty()) {
            if (ok && ++m_lookups < kLookups) {
                QTimer::singleShot(kLookupMs, this, [this, round] {
                    if (round == m_round)
                        begin();
                });
                return;
            }
            settle(false, ok ? QStringLiteral("the desktop does not list this window")
                             : QStringLiteral("the desktop did not answer"));
            return;
        }
        ask("j/getoption decoration:blur:enabled", [this, round, address](bool ok,
                                                                          const QByteArray &blur) {
            if (round != m_round)
                return;
            if (!ok) {
                settle(false, QStringLiteral("the desktop did not answer"));
                return;
            }
            const QByteArray at = "j/getprop address:" + address.toLatin1();
            ask(at + " no_blur", [this, round, at, blur](bool ok, const QByteArray &noBlur) {
                if (round != m_round)
                    return;
                if (!ok) {
                    settle(false, QStringLiteral("the desktop did not answer"));
                    return;
                }
                ask(at + " opaque", [this, round, blur, noBlur](bool ok, const QByteArray &opaque) {
                    if (round != m_round)
                        return;
                    QString why;
                    const bool frosted = ok && judge(blur, noBlur, opaque, &why);
                    if (frosted)
                        readFinish(round, why, BlurFinish(), 0);
                    else
                        settle(false, ok ? why : QStringLiteral("the desktop did not answer"));
                });
            });
        });
    });
}

void FrostWatch::readFinish(int round, const QString &why, BlurFinish finish, int i)
{
    // Asked one after another, like the rest of the round. A finishing value
    // that does not come back leaves finish() not known — the backdrop is then
    // the worst case — but the window is frosted either way.
    static const char *const names[] = {"contrast", "brightness", "vibrancy"};
    if (i == 3) {
        finish.known = true;
        m_finish = finish;
        readPopups(round, why);
        return;
    }
    ask(QByteArray("j/getoption decoration:blur:") + names[i],
        [this, round, why, finish, i](bool ok, const QByteArray &json) mutable {
            if (round != m_round)
                return;
            double *into[] = {&finish.contrast, &finish.brightness, &finish.vibrancy};
            if (!ok || !optionNumber(json, into[i])) {
                m_finish = BlurFinish();
                readPopups(round, why);
                return;
            }
            readFinish(round, why, finish, i + 1);
        });
}

void FrostWatch::readPopups(int round, const QString &why)
{
    // Whether the pop-ups are frosted too (JAN-1156, PAGEdesigner's JAN-1152).
    // Anything short of a clear yes and a floor is solid pop-ups; the window is
    // frosted either way.
    const auto done = [this, why](bool popups, double floor) {
        settle(true, why, popups, floor);
        Q_EMIT finishRead();
    };
    ask("j/getoption decoration:blur:popups", [this, round, done](bool ok, const QByteArray &json) {
        if (round != m_round)
            return;
        bool popups = false;
        if (!ok || !optionBool(json, &popups) || !popups) {
            done(false, 1);
            return;
        }
        ask("j/getoption decoration:blur:popups_ignorealpha",
            [this, round, done](bool ok, const QByteArray &json) {
                if (round != m_round)
                    return;
                double floor = 1;
                const bool known = ok && optionNumber(json, &floor);
                done(known, known ? floor : 1);
            });
    });
}

void FrostWatch::ask(const QByteArray &request,
                     std::function<void(bool ok, const QByteArray &)> answer)
{
    // One connection per question: that is Hyprland's request socket — it
    // answers and hangs up.
    auto *socket = new QLocalSocket(this);
    auto *deadline = new QTimer(socket);
    auto buffer = std::make_shared<QByteArray>();
    auto done = std::make_shared<bool>(false);
    const auto finish = [socket, answer, buffer, done](bool ok) {
        if (*done)
            return;
        *done = true;
        socket->deleteLater();
        answer(ok, *buffer);
    };
    deadline->setSingleShot(true);
    connect(deadline, &QTimer::timeout, socket, [finish, socket] {
        socket->abort();
        finish(false);
    });
    connect(socket, &QLocalSocket::connected, socket, [socket, request] { socket->write(request); });
    connect(socket, &QLocalSocket::readyRead, socket,
            [socket, buffer] { buffer->append(socket->readAll()); });
    connect(socket, &QLocalSocket::disconnected, socket, [socket, buffer, finish] {
        buffer->append(socket->readAll());
        finish(!buffer->isEmpty());
    });
    // Hyprland hangs up once it has answered, which Qt also reports as
    // PeerClosedError; `disconnected` above is what reads that answer.
    connect(socket, &QLocalSocket::errorOccurred, socket,
            [finish](QLocalSocket::LocalSocketError error) {
                if (error != QLocalSocket::PeerClosedError)
                    finish(false);
            });
    deadline->start(kAnswerMs);
    socket->connectToServer(QDir(m_dir).filePath(QStringLiteral(".socket.sock")));
}

void FrostWatch::askWindows()
{
    // Not a question that can be put to an offscreen window, which has no
    // Windows window behind it: the tests' platform, and --screenshot's.
    const QString platform = QGuiApplication::platformName();
    if (platform != QLatin1String("windows")) {
        settle(false, QStringLiteral("the %1 platform has no Windows desktop to frost the window")
                          .arg(platform));
        return;
    }
    WindowsAnswer a;
    const QOperatingSystemVersion os = QOperatingSystemVersion::current();
    if (os.type() == QOperatingSystemVersion::Windows && os.microVersion() > 0)
        a.build = unsigned(os.microVersion());
    a.effects = Win::transparencyEffects(&a.effectsKnown);
    // Only a see-through window asks for Mica. A solid one would show it in
    // its title bar and nowhere else, and only needs to know that it could.
    if (m_window->testAttribute(Qt::WA_TranslucentBackground) && a.build >= kMicaBuild && a.effectsKnown
        && a.effects) {
        const quintptr hwnd = quintptr(m_window->winId());
        a.asked = true;
        Win::setDarkFrame(hwnd, Tokens::theme() == Tokens::Theme::Dark);
        a.extend = Win::extendFrame(hwnd, true);
        a.backdrop = a.extend == 0 ? Win::setMica(hwnd) : -1;
        // Half done is undone: without Mica behind it, a frame over the whole
        // window would show whatever DWM paints there through the glass.
        if (a.extend == 0 && a.backdrop != 0)
            Win::extendFrame(hwnd, false);
    }
    QString why;
    const bool frosted = judgeWindows(a, &why);
    if (qEnvironmentVariableIsSet("GRAPHICARTIST_GLASS"))
        fprintf(stderr, "glass: Windows build %u, transparency effects %s, asked %s, extend 0x%08x, "
                        "backdrop 0x%08x\n",
                a.build, a.effectsKnown ? (a.effects ? "on" : "off") : "unknown", a.asked ? "yes" : "no",
                unsigned(a.extend), unsigned(a.backdrop));
    settle(frosted, why);
}

void FrostWatch::listen()
{
    // Hyprland's event socket: one line per event, `name>>data`. A settings
    // re-read is the one that can take the window's frost exception away (or
    // give it back) while the window is open.
    if (m_dir.isEmpty())
        return;
    m_events = new QLocalSocket(this);
    connect(m_events, &QLocalSocket::readyRead, this, [this] {
        m_eventBuffer.append(m_events->readAll());
        int nl;
        bool reload = false;
        while ((nl = m_eventBuffer.indexOf('\n')) >= 0) {
            if (m_eventBuffer.startsWith("configreloaded>>"))
                reload = true;
            m_eventBuffer.remove(0, nl + 1);
        }
        if (reload)
            check();
    });
    m_events->connectToServer(QDir(m_dir).filePath(QStringLiteral(".socket2.sock")));
}

} // namespace Glass
