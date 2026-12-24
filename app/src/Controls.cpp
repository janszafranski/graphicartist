#include "Controls.h"

#include "ColourWidgets.h"
#include "AnimWidgets.h"
#include "DocWidgets.h"
#include "IconLoader.h"
#include "Tokens.h"

#include <QAction>
#include <QButtonGroup>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QRegularExpression>
#include <QHash>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTextBrowser>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

// Read out of the JSON into a hash at load rather than queried as a
// QJsonObject. A QJsonObject keeps its keys sorted and looks them up by binary
// search, and one key here — "convert to bézier" — is not ASCII. That is
// enough to put the search and the stored order out of step: the neighbouring
// key "convert to curves" was present, listed by keys(), and *unreachable* by
// value(), so Convert to Curves drew as the letters "CT" in five context
// toolbars, one panel and one overlay. A QHash has no ordering to disagree
// with. The test asserts every row in the file resolves, which is the property
// that was quietly false.
QHash<QString, QString> g_byLabel;
QHash<QString, QStringList> g_radioRunsInOrder; // run -> one icon per member slot
QHash<QString, QHash<QString, QString>> g_radioRunsByMember; // run -> member -> icon
QStringList g_textAlign;
QSet<QString> g_unmapped;

// data/control-hints.json, read the same way and keyed the same way. The
// exempt set is deliberately separate from a missing row: "this control wants
// no sentence" and "nobody has written one yet" are two different states and
// only one of them is a gap.
QHash<QString, QString> g_hintByLabel;
QHash<QString, QString> g_hintExempt; // label key -> the reason given
QSet<QString> g_unhinted;
QSet<QString> g_tautological;

// Menu items are counted apart from controls, because "a control in the window
// has no hint" and "a menu item has no hint" are fixed in the same file but
// read by two different cases, and a failure that names the wrong surface
// sends the next person to the wrong place.
QSet<QString> g_unhintedMenuItems;

// Menu items keyed by their full path, consulted before the label.
//
// Most menu items can share the control's row — *Group* the toolbar button and
// *Arrange ▸ Group* are one command, and 46 of the 170 menu labels already had
// a sentence written for the control of the same name. But a label is not a
// unique key in a menu tree, and eight of them here name genuinely different
// commands: *Drawing* alone is File ▸ New ▸ Drawing, File ▸ Mode ▸ Drawing,
// View ▸ Workspace ▸ Drawing and View ▸ Toolbars ▸ Drawing — start a document,
// change this document's kind, rearrange the panels, and show a toolbar. No
// one sentence is true of those four, so the ones that clash are keyed by
// where they are instead.
QHash<QString, QString> g_hintByMenuPath;

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
}

// ------------------------------------------------------------- value cells ---

/** Strip the guide references the spec carries in prose cells. */
QString clean(const QString &s)
{
    static const QRegularExpression guide(QStringLiteral("\\(g\\.[^)]*\\)"));
    QString out = s;
    out.remove(guide);
    out.remove(QLatin1Char('`'));
    return out.trimmed();
}

/** §6.2 field widths, mirroring tools/build-context-toolbars.mjs. */
int fieldWidth(const QString &values, const QString &type)
{
    const QString v = values;
    if (v.contains(QLatin1Char('%')))
        return 56;
    if (v.contains(QStringLiteral("°")))
        return 62;
    if (v.contains(QRegularExpression(QStringLiteral("\\bpt\\b"))))
        return 66;
    if (v.contains(QRegularExpression(QStringLiteral("\\bms\\b"))))
        return 68;
    if (v.contains(QRegularExpression(QStringLiteral("\\bpx\\b"))))
        return 62;
    if (v.contains(QRegularExpression(QStringLiteral("\\blength\\b"))))
        return 76;
    if (v.contains(QRegularExpression(QStringLiteral("decimal|em\\b"))))
        return 56;
    return type == QLatin1String("slide") ? 62 : 52;
}

QString unitOf(const QString &values)
{
    if (values.contains(QLatin1Char('%')))
        return QStringLiteral("%");
    if (values.contains(QStringLiteral("°")))
        return QStringLiteral("°");
    if (values.contains(QRegularExpression(QStringLiteral("\\bpt\\b"))))
        return QStringLiteral("pt");
    if (values.contains(QRegularExpression(QStringLiteral("\\bms\\b"))))
        return QStringLiteral("ms");
    if (values.contains(QRegularExpression(QStringLiteral("\\bpx\\b"))))
        return QStringLiteral("px");
    if (values.contains(QRegularExpression(QStringLiteral("\\blength\\b"))))
        return QStringLiteral("mm");
    return {};
}

/** The numeric range behind a `spin`/`slide` Values cell, e.g. "0–200 pt". */
bool parseRange(const QString &values, int *lo, int *hi)
{
    static const QRegularExpression range(
        QStringLiteral("(-?\\d+(?:\\.\\d+)?)\\s*[–-]\\s*(-?\\d+(?:\\.\\d+)?)"));
    const QRegularExpressionMatch m = range.match(values);
    if (!m.hasMatch())
        return false;
    *lo = qRound(m.captured(1).toDouble());
    *hi = qRound(m.captured(2).toDouble());
    return *hi > *lo;
}

/** A short display-ready value for a field. */
QString sampleValue(const UiSpec::Control &c)
{
    const QString d = clean(c.defaultValue);
    if (c.type == QLatin1String("spin") || c.type == QLatin1String("slide")) {
        static const QRegularExpression num(QStringLiteral("-?\\d+(\\.\\d+)?"));
        const QRegularExpressionMatch m = num.match(d);
        return m.hasMatch() ? m.captured(0) : QStringLiteral("0");
    }
    if (!d.isEmpty()
        && !d.contains(QRegularExpression(QStringLiteral("^(current|none set|per |the )"),
                                          QRegularExpression::CaseInsensitiveOption)))
        return d;

    const QStringList parts = clean(c.values).split(QLatin1Char(','));
    const QString first = parts.value(0).trimmed();
    if (!first.isEmpty() && first.size() <= 16
        && !first.contains(QRegularExpression(QStringLiteral("^\\d+[–-]")))
        && !first.contains(QRegularExpression(QStringLiteral("^(length|colour|fill|profile)"),
                                              QRegularExpression::CaseInsensitiveOption)))
        return first;
    return QStringLiteral("—");
}

/** Fields get a text label unless the control is self-describing. */
bool needsLabel(const UiSpec::Control &c)
{
    static const QStringList selfDescribing = {QStringLiteral("Fill Type"),
                                               QStringLiteral("Transparency Type"),
                                               QStringLiteral("Mode"),
                                               QStringLiteral("Shape"),
                                               QStringLiteral("Sub-tool")};
    if (selfDescribing.contains(c.label))
        return false;
    return !c.label.contains(QRegularExpression(QStringLiteral("colour|fill$"),
                                                QRegularExpression::CaseInsensitiveOption));
}

/** The key a control label is looked up under in the icon map and the hint
 *  map, applied to both sides of each so the two can never disagree. The
 *  spec's convention is that a command
 *  opening a dialog ends in an ellipsis — "Create Contour…", "Layer
 *  Properties…", "Page Manager…". That is punctuation on the label, not a
 *  different command, so it is not a second row in the file. */
QString labelKey(const QString &label)
{
    QString key = label.toLower();
    while (!key.isEmpty()
           && (key.endsWith(QChar(0x2026)) || key.endsWith(QLatin1Char('.'))
               || key.endsWith(QLatin1Char(' '))))
        key.chop(1);
    return key;
}

/** Does @a hint do anything the label did not already do?
 *
 *  Two shapes count. The obvious one is a hint that *is* the label — "Fill
 *  Type" on *Fill Type*. The one that actually shipped is a hint that opens
 *  with the label and then only runs the value list on after it, "Fill Type —
 *  None, Solid, Linear…", which reads as informative and is not: the first
 *  thing a reader needs is what the setting is *for*.
 *
 *  So the test is the label followed by a *separator*, not the label followed
 *  by anything. Rejecting every hint that merely begins with the label's
 *  letters would throw out the good ones too — "Open a drawing already saved
 *  on this computer" opens with the word *Open* because that is the verb, and
 *  under a plain prefix rule the one-letter label *H* would condemn "How tall
 *  the selection is" on its first character. */
bool restatesLabel(const QString &label, const QString &hint)
{
    static const QRegularExpression space(QStringLiteral("\\s+"));
    const QString l = label.toLower().simplified();
    const QString h = hint.toLower().simplified();
    if (l.isEmpty() || h.isEmpty())
        return true;
    if (h == l)
        return true;
    if (!h.startsWith(l))
        return false;

    // What follows the label. Prose carries on in words; the auto-composed
    // string this replaced carried on with a dash or a middot.
    const QString rest = h.mid(l.size()).trimmed();
    if (rest.isEmpty())
        return true;
    static const QString separators = QStringLiteral("—–-:·,;|/");
    return separators.contains(rest.at(0));
}

/** The hover hint for one spec control: what it does, then what it takes.
 *
 *  The authored sentence comes first and the spec's own Values / default /
 *  Notes cells follow it, so "0–200 pt · default 1 pt" is still there for
 *  anyone who wants the range. With no authored row the control keeps the old
 *  label-first string — a half-useful hint beats a blank one — and the label is
 *  recorded, which is what makes a newly specified control fail the suite
 *  instead of shipping a hint that only repeats its own name. */
QString hintFor(const UiSpec::Control &c)
{
    const QString key = labelKey(c.label);
    const QString authored = g_hintByLabel.value(key);
    if (authored.isEmpty() && !g_hintExempt.contains(key) && !c.label.isEmpty())
        g_unhinted.insert(c.label);
    else if (!authored.isEmpty() && restatesLabel(c.label, authored))
        g_tautological.insert(QStringLiteral("%1 — \"%2\"").arg(c.label, authored));

    QStringList bits{authored.isEmpty() ? c.label : authored};
    if (!c.values.isEmpty())
        bits << QStringLiteral("— %1").arg(clean(c.values));
    if (!c.defaultValue.isEmpty())
        bits << QStringLiteral("· default %1").arg(clean(c.defaultValue));
    if (!c.notes.isEmpty())
        bits << QStringLiteral("· %1").arg(clean(c.notes));
    return bits.join(QLatin1Char(' '));
}

/** The hint for a control that is *not* generated from the spec — §12.5's
 *  status bar builds its own buttons, so there is no UiSpec::Control to read a
 *  Values cell off. Same map, same gap report; the label is the fallback, as
 *  it has always been. */
QString chromeHint(const QString &label)
{
    const QString key = labelKey(label);
    const QString authored = g_hintByLabel.value(key);
    if (authored.isEmpty()) {
        if (!g_hintExempt.contains(key) && !label.isEmpty())
            g_unhinted.insert(label);
        return label;
    }
    if (restatesLabel(label, authored))
        g_tautological.insert(QStringLiteral("%1 — \"%2\"").arg(label, authored));
    return authored;
}

QString initials(const QString &label)
{
    static const QRegularExpression junk(QStringLiteral("[^A-Za-z0-9 ]"));
    QString s = label;
    s.remove(junk);
    QString out;
    for (const QString &word : s.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        out += word.at(0).toUpper();
        if (out.size() == 2)
            break;
    }
    return out;
}

// ---------------------------------------------------------------- widgets ---

QLabel *fieldLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QStringLiteral("ctlLabel"));
    return l;
}

/** A square icon button; falls back to initials when the set has no icon.
 *  @a name is what the initials are taken from, which for a radio member is
 *  the member and not the run — seven buttons all reading "LS" because they
 *  share the label "Line Style" is not a fallback, it is noise.
 *
 *  @a side defaults to the `btn` token; 0 means that default. §12.5's status
 *  bar is the one caller that passes its own, because a 26px button does not
 *  fit a 24px region. */
QToolButton *glyphButton(const QString &label, const QString &iconId, bool checkable,
                         QWidget *parent, const QString &name = QString(), int side = 0)
{
    auto *b = new QToolButton(parent);
    if (side <= 0)
        side = tk("btn");
    b->setFixedSize(side, side);
    b->setCheckable(checkable);
    b->setToolTip(label);
    b->setFocusPolicy(Qt::TabFocus);

    if (!iconId.isEmpty() && Icons::exists(iconId)) {
        b->setIcon(Icons::icon(iconId));
        // The glyph is drawn at the icon token, or smaller when the button is
        // too short to seat it with any breathing room at all.
        const int glyph = qMin(tk("icon"), side - 4);
        b->setIconSize(QSize(glyph, glyph));
        // Kept on the button so the suite can ask which glyph a member got.
        // A QIcon has no id of its own and two QIcons built from the same file
        // do not compare equal, so "these five buttons are all the same glyph"
        // is not answerable from the icon itself.
        b->setProperty("iconId", iconId);
    } else {
        // Record *why* there is no glyph, not merely that there is none: a
        // label with no row in control-icons.json and a label whose row names
        // an icon that was never drawn are two different repairs.
        g_unmapped.insert(iconId.isEmpty()
                              ? QStringLiteral("%1 — no mapping").arg(label)
                              : QStringLiteral("%1 — %2 not drawn").arg(label, iconId));
        b->setText(initials(name.isEmpty() ? label : name));
        b->setProperty("initials", true);
    }
    return b;
}

/** Name a widget after the spec control it came from, so the window can find
 *  it again and give it behaviour. A control the spec declares but nothing
 *  wires is still built — it just does nothing, which is honest. */
template <typename T>
T *tag(T *w, const QString &label, const QString &member = QString())
{
    w->setProperty("specLabel", label);
    if (!member.isEmpty())
        w->setProperty("specMember", member);
    return w;
}

/** A row container with the context toolbar's own gap and no margins. */
QWidget *row(QWidget *parent, int spacing)
{
    auto *w = new QWidget(parent);
    w->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(spacing);
    return w;
}

/** `slide`: a numeric field with an 11px arrow revealing a slider popup. */
QWidget *makeSlide(const UiSpec::Control &c, QWidget *parent, bool withLabel)
{
    auto *w = tag(row(parent, 0), c.label);
    auto *l = qobject_cast<QHBoxLayout *>(w->layout());
    // `slide` ×N is N fields, exactly as `spin` ×2 and `drop` ×2 are. This
    // honoured its count in neither direction until §7.31 asked for three.
    const int n = qMax(1, c.count);
    const QStringList members = n > 1 ? Controls::memberNames(c) : QStringList();

    if (withLabel && needsLabel(c))
        l->addWidget(fieldLabel(c.label, w));

    const QString unit = unitOf(c.values);
    int specLo = 0;
    int specHi = 100;
    parseRange(c.values, &specLo, &specHi);

    for (int i = 0; i < n; ++i) {
        auto *edit = tag(new QLineEdit(sampleValue(c), w), c.label, members.value(i));
        edit->setFixedSize(fieldWidth(c.values, c.type), tk("ctl-h"));
        edit->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        edit->setObjectName(QStringLiteral("field"));
        // The popup slider reads its range from the field rather than from a
        // captured constant, so a row whose range depends on the selection —
        // §7.31's parameters, which are whatever the chosen effect declares —
        // can retarget it without rebuilding the control.
        edit->setProperty("slideMin", specLo);
        edit->setProperty("slideMax", specHi);
        // Set for every slide, not only for a run of them. makeContext()
        // *returns* makeSlide()'s widget rather than reaching into it, so the
        // tooltip it composed never arrived here and a single `slide` — which
        // is most of them, Opacity in ten context toolbars among them — showed
        // nothing at all on the one part of the control a person points at.
        edit->setToolTip(n > 1 ? QStringLiteral("%1 — %2").arg(members.value(i), hintFor(c))
                               : hintFor(c));

        if (!unit.isEmpty()) {
            auto *u = new QLabel(unit, edit);
            u->setObjectName(QStringLiteral("unit"));
            auto *el = new QHBoxLayout(edit);
            el->setContentsMargins(0, 0, 4, 0);
            el->addStretch();
            el->addWidget(u);
            edit->setTextMargins(0, 0, u->sizeHint().width() + 2, 0);
        }

        auto *arrow = new QToolButton(w);
        arrow->setObjectName(QStringLiteral("slideArrow"));
        arrow->setFixedSize(tk("btn-split"), tk("ctl-h"));
        arrow->setArrowType(Qt::DownArrow);
        arrow->setToolTip(hintFor(c));

        QObject::connect(arrow, &QToolButton::clicked, arrow, [arrow, edit] {
            const int lo = edit->property("slideMin").toInt();
            const int hi = qMax(lo + 1, edit->property("slideMax").toInt());
            auto *popup = new QFrame(arrow, Qt::Popup);
            popup->setObjectName(QStringLiteral("slidePopup"));
            popup->setFrameShape(QFrame::StyledPanel);
            popup->setAttribute(Qt::WA_DeleteOnClose);
            auto *pl = new QHBoxLayout(popup);
            pl->setContentsMargins(8, 6, 8, 6);
            auto *slider = new QSlider(Qt::Horizontal, popup);
            slider->setRange(lo, hi);
            slider->setValue(qBound(lo, qRound(edit->text().toDouble()), hi));
            slider->setFixedWidth(140);
            pl->addWidget(slider);
            QObject::connect(slider, &QSlider::valueChanged, edit, [edit](int v) {
                edit->setText(QString::number(v));
            });
            popup->move(arrow->mapToGlobal(QPoint(0, arrow->height())));
            popup->show();
        });

        l->addWidget(edit);
        l->addWidget(arrow);
    }
    return w;
}

/** Swatches that report a colour rather than choose one, so they must not open
 *  a colour dialog: "Picked Colour" shows what the picker tool sampled, and
 *  "Current brush" shows the brush in use and opens the Brushes panel. */
bool swatchIsReadOnly(const QString &label)
{
    static const QStringList readOnly = {QStringLiteral("Picked Colour"),
                                         QStringLiteral("Current brush")};
    return readOnly.contains(label, Qt::CaseInsensitive);
}

/** `swatch`: a colour button that opens the colour dialog. */
QToolButton *makeSwatch(const QString &tip, const QColor &initial, QWidget *parent)
{
    auto *b = new QToolButton(parent);
    const int side = tk("swatch");
    b->setFixedSize(side, side);
    b->setObjectName(QStringLiteral("swatch"));
    b->setToolTip(tip);
    b->setProperty("colour", initial);

    const auto paint = [b] {
        const QColor c = b->property("colour").value<QColor>();
        QPixmap pm(b->size());
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.fillRect(pm.rect().adjusted(1, 1, -1, -1), c);
        p.setPen(Tokens::colour(QStringLiteral("border-strong")));
        p.drawRect(pm.rect().adjusted(0, 0, -1, -1));
        p.end();
        b->setIcon(pm);
        b->setIconSize(pm.size());
    };
    paint();

    QObject::connect(b, &QToolButton::clicked, b, [b, paint] {
        const QColor picked = QColorDialog::getColor(b->property("colour").value<QColor>(), b,
                                                     QStringLiteral("Colour"));
        if (picked.isValid()) {
            b->setProperty("colour", picked);
            paint();
        }
    });
    return b;
}

} // namespace

namespace Controls {

bool loadIconMap(QString *error)
{
    QFile f(QStringLiteral(":/data/control-icons.json"));
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("data/control-icons.json is not embedded in this binary");
        return false;
    }
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    // Walked with the iterator rather than keys() + value(): value() is the
    // broken half, so reading the file *through* it would copy the hole into
    // the hash. The iterator hands back the pair it is standing on.
    const QJsonObject byLabel = root.value(QStringLiteral("byLabel")).toObject();
    for (auto it = byLabel.constBegin(); it != byLabel.constEnd(); ++it) {
        if (it.key().startsWith(QLatin1Char('$')))
            continue;
        g_byLabel.insert(labelKey(it.key()), it.value().toString());
    }

    const QJsonObject runs = root.value(QStringLiteral("radioRuns")).toObject();
    for (auto it = runs.constBegin(); it != runs.constEnd(); ++it) {
        if (it.value().isArray()) {
            QStringList icons;
            for (const QJsonValue &v : it.value().toArray())
                icons << v.toString();
            g_radioRunsInOrder.insert(labelKey(it.key()), icons);
        } else if (it.value().isObject()) {
            QHash<QString, QString> members;
            const QJsonObject o = it.value().toObject();
            for (auto m = o.constBegin(); m != o.constEnd(); ++m)
                members.insert(labelKey(m.key()), m.value().toString());
            g_radioRunsByMember.insert(labelKey(it.key()), members);
        }
    }

    for (const QJsonValue &v : root.value(QStringLiteral("textAlign")).toArray())
        g_textAlign << v.toString();

    if (g_byLabel.isEmpty()) {
        if (error)
            *error = QStringLiteral("data/control-icons.json has no byLabel map");
        return false;
    }
    return true;
}

QString iconForLabel(const QString &label)
{
    return g_byLabel.value(labelKey(label));
}

bool loadHintMap(QString *error)
{
    QFile f(QStringLiteral(":/data/control-hints.json"));
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("data/control-hints.json is not embedded in this binary");
        return false;
    }
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    // Walked with the iterator, for the same reason loadIconMap is: the keys
    // here are control labels too, and "convert to bézier" is one of them.
    const QJsonObject byLabel = root.value(QStringLiteral("byLabel")).toObject();
    for (auto it = byLabel.constBegin(); it != byLabel.constEnd(); ++it) {
        if (it.key().startsWith(QLatin1Char('$')))
            continue;
        g_hintByLabel.insert(labelKey(it.key()), it.value().toString());
    }

    const QJsonObject byMenuPath = root.value(QStringLiteral("byMenuPath")).toObject();
    for (auto it = byMenuPath.constBegin(); it != byMenuPath.constEnd(); ++it) {
        if (it.key().startsWith(QLatin1Char('$')))
            continue;
        g_hintByMenuPath.insert(labelKey(it.key()), it.value().toString());
    }

    const QJsonObject exempt = root.value(QStringLiteral("noHint")).toObject();
    for (auto it = exempt.constBegin(); it != exempt.constEnd(); ++it) {
        if (it.key().startsWith(QLatin1Char('$')))
            continue;
        g_hintExempt.insert(labelKey(it.key()), it.value().toString());
    }

    if (g_hintByLabel.isEmpty()) {
        if (error)
            *error = QStringLiteral("data/control-hints.json has no byLabel map");
        return false;
    }
    return true;
}

QString hintForLabel(const QString &label)
{
    return g_hintByLabel.value(labelKey(label));
}

QString menuHint(const QString &path, const QString &label)
{
    const QString key = labelKey(label);
    QString authored = g_hintByMenuPath.value(labelKey(path));
    if (authored.isEmpty())
        authored = g_hintByLabel.value(key);
    if (authored.isEmpty()) {
        if (!g_hintExempt.contains(key) && !label.isEmpty())
            g_unhintedMenuItems.insert(path);
        return QString();
    }
    if (restatesLabel(label, authored))
        g_tautological.insert(QStringLiteral("%1 — \"%2\"").arg(path, authored));
    return authored;
}

void showHintsOnHover(QMenu *menu)
{
    menu->setToolTipsVisible(true);
}

bool hintMenuAction(QAction *a, const QString &path)
{
    // The accelerator ampersand is not part of the label a hint is keyed by,
    // and the menu bar's own titles carry one.
    const QString label = QString(a->text()).remove(QLatin1Char('&'));
    const QString tip = menuHint(path, label);
    if (tip.isEmpty())
        return false;
    a->setToolTip(tip);
    return true;
}

QStringList unhintedMenuItems()
{
    QStringList out(g_unhintedMenuItems.cbegin(), g_unhintedMenuItems.cend());
    out.sort();
    return out;
}

QStringList exemptHintLabels()
{
    QStringList out;
    for (auto it = g_hintExempt.constBegin(); it != g_hintExempt.constEnd(); ++it)
        out << QStringLiteral("%1 — %2").arg(it.key(), it.value());
    out.sort();
    return out;
}

QStringList mappedIconIds()
{
    QStringList out = g_byLabel.values();
    for (auto it = g_radioRunsInOrder.constBegin(); it != g_radioRunsInOrder.constEnd(); ++it)
        out << it.value();
    for (auto it = g_radioRunsByMember.constBegin(); it != g_radioRunsByMember.constEnd(); ++it)
        out << it.value().values();
    out << g_textAlign;
    return out;
}

QStringList radioIcons(const QString &label, const QStringList &members)
{
    const QString run = labelKey(label);
    QStringList out;

    if (g_radioRunsInOrder.contains(run)) {
        const QStringList a = g_radioRunsInOrder.value(run);
        for (int i = 0; i < members.size(); ++i)
            out << a.value(i);
        return out;
    }
    if (label.compare(QStringLiteral("Align"), Qt::CaseInsensitive) == 0
        && !g_radioRunsByMember.contains(run))
        return g_textAlign;

    // A by-member run *refines* the label map rather than replacing it, which
    // is what lets one label carry two different controls: "Join" is the Line
    // panel's three corner treatments and the Arrange panel's five booleans.
    // The run names the three; the other five fall through to their own rows.
    const QHash<QString, QString> byMember = g_radioRunsByMember.value(run);
    for (const QString &m : members) {
        const QString fromRun = byMember.value(labelKey(m));
        out << (fromRun.isEmpty() ? iconForLabel(m) : fromRun);
    }
    return out;
}

QStringList valueItems(const UiSpec::Control &c)
{
    QStringList out;
    for (const QString &part : clean(c.values).split(QLatin1Char(','))) {
        const QString item = part.trimmed();
        if (!item.isEmpty())
            out << item;
    }
    if (out.size() == 1 && out.first().contains(QRegularExpression(QStringLiteral("\\d[–-]\\d"))))
        out.clear(); // a range, not a list
    return out;
}

QStringList memberNames(const UiSpec::Control &c)
{
    const int n = qMax(1, c.count);
    if (n > 1) {
        // A label like "Start cap / End cap" or "Add / Delete / Rename" names
        // its own members, and names them better than the Values cell — which
        // for both of those is prose. Only used when the counts agree, so a
        // label that merely happens to contain a slash cannot invent members.
        // " / " first, then ", " — "X, Y" and "Shear X, Shear Y" name their two
        // fields the same way "Start cap / End cap" names its two drop-downs.
        for (const QString &sep : {QStringLiteral(" / "), QStringLiteral(", ")}) {
            const QStringList parts = c.label.split(sep, Qt::SkipEmptyParts);
            if (parts.size() != n)
                continue;
            QStringList out;
            for (const QString &p : parts)
                out << p.trimmed();
            return out;
        }
        // "Parameter 1–3" names its three members as a range rather than as a
        // list, which is how a table says it when the members are numbered.
        // Only when the range's length is the count, so "Line Style 1–2" with
        // a count of 5 cannot invent members.
        static const QRegularExpression numbered(
                QStringLiteral("^(.*?)\\s*(\\d+)\\s*[–-]\\s*(\\d+)$"));
        const QRegularExpressionMatch m = numbered.match(c.label);
        if (m.hasMatch()) {
            const int from = m.captured(2).toInt();
            const int to = m.captured(3).toInt();
            if (to >= from && to - from + 1 == n) {
                QStringList out;
                for (int i = from; i <= to; ++i)
                    out << QStringLiteral("%1 %2").arg(m.captured(1).trimmed()).arg(i);
                return out;
            }
        }
    }
    return valueItems(c);
}

QToolButton *glyph(const QString &label, const QString &iconId, bool checkable, int side,
                   QWidget *parent)
{
    auto *b = tag(glyphButton(label, iconId.isEmpty() ? iconForLabel(label) : iconId, checkable,
                              parent, QString(), side),
                  label);
    // glyphButton() seats the label as a placeholder for the generated
    // controls, whose caller overwrites it with the spec-composed string. The
    // status bar has no such caller, so it kept the placeholder: eleven
    // buttons on the strip a person uses most — the page arrows, Zoom In,
    // Grid, Snap — said nothing but their own name.
    b->setToolTip(chromeHint(label));
    return b;
}

QIcon withFlyoutMarker(const QIcon &base, int size)
{
    QPixmap pm = base.pixmap(QSize(size, size));
    if (pm.isNull())
        return base;

    const qreal dpr = pm.devicePixelRatio();
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(Tokens::colour(QStringLiteral("icon-base")));
    const qreal w = pm.width() / dpr;
    const qreal h = pm.height() / dpr;
    QPolygonF wedge;
    wedge << QPointF(w, h) << QPointF(w - 4.5, h) << QPointF(w, h - 4.5);
    p.drawPolygon(wedge);
    p.end();
    return QIcon(pm);
}

namespace {

// Held on the face as properties rather than found by object name, so a menu
// that came from elsewhere (the Overlays menu is MainWindow's) can be the
// items without being renamed or re-parented.
const char *const kSplitEntry = "splitFaceEntry";
const char *const kSplitItems = "splitItems";
const char *const kSplitFace = "splitFaceItems";

QMenu *splitPart(QToolButton *face, const char *key)
{
    return qobject_cast<QMenu *>(face->property(key).value<QObject *>());
}

/** Give @a face the one menu a click opens. Idempotent: the first part that
 *  needs a menu installs it, and later parts are picked up when it opens. */
void openOnOneClick(QToolButton *face)
{
    if (face->menu())
        return;
    auto *shown = new QMenu(face);
    shown->setObjectName(QStringLiteral("splitMenu"));
    showHintsOnHover(shown);
    QObject::connect(shown, &QMenu::aboutToShow, face, [face, shown] {
        shown->clear();
        if (QMenu *own = splitPart(face, kSplitFace)) {
            emit own->aboutToShow();
            shown->addActions(own->actions());
        } else if (QAction *entry = splitFaceEntry(face)) {
            // Re-read every time: a face is made checkable by whoever wires
            // it (Underline, Onion Skinning), long after it was built.
            const QSignalBlocker quiet(entry);
            entry->setCheckable(face->isCheckable());
            entry->setChecked(face->isChecked());
            shown->addAction(entry);
        }
        if (QMenu *items = splitPart(face, kSplitItems)) {
            // What refills its items as it opens (OpenType features) does so
            // here, because the items menu itself is never the one shown.
            emit items->aboutToShow();
            const bool faceShown = std::any_of(shown->actions().cbegin(), shown->actions().cend(),
                                               [](QAction *a) { return a->isVisible(); });
            if (faceShown && !items->actions().isEmpty())
                shown->addSeparator();
            shown->addActions(items->actions());
        }
    });
    face->setMenu(shown);
    face->setPopupMode(QToolButton::InstantPopup);
    face->setIcon(withFlyoutMarker(face->icon(), face->iconSize().width()));
}

} // namespace

QAction *splitFaceEntry(QToolButton *face)
{
    return qobject_cast<QAction *>(face->property(kSplitEntry).value<QObject *>());
}

QMenu *splitMenu(QToolButton *face)
{
    return splitPart(face, kSplitItems);
}

void setSplitMenu(QToolButton *face, QMenu *items)
{
    QMenu *was = splitPart(face, kSplitItems);
    if (was == items)
        return;
    if (was && was->parent() == face)
        was->deleteLater();
    face->setProperty(kSplitItems, QVariant::fromValue<QObject *>(items));
    openOnOneClick(face);
}

void setSplitFaceMenu(QToolButton *face, QMenu *items)
{
    face->setProperty(kSplitFace, QVariant::fromValue<QObject *>(items));
    openOnOneClick(face);
}

QFrame *separator(Qt::Orientation o, QWidget *parent)
{
    auto *f = new QFrame(parent);
    f->setObjectName(QStringLiteral("sep"));
    f->setFrameShape(o == Qt::Vertical ? QFrame::VLine : QFrame::HLine);
    if (o == Qt::Vertical)
        f->setFixedWidth(tk("hairline"));
    else
        f->setFixedHeight(tk("hairline"));
    return f;
}

QWidget *contextSeparator(QWidget *parent)
{
    auto *w = new QWidget(parent);
    w->setFixedWidth(7);
    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(3, 4, 3, 4);
    l->addWidget(separator(Qt::Vertical, w));
    return w;
}

QWidget *makeContext(const UiSpec::Control &c, QWidget *parent, bool withLabel)
{
    const QString t = c.type;
    const int n = qMax(1, c.count);
    const QString tip = hintFor(c);

    if (t == QLatin1String("label")) {
        // Tagged like every other control: a `label` is read-only, not
        // write-only — §10.3's Total duration is a label whose whole job is to
        // be set from the document. Untagged, it was unreachable by spec label
        // and invisible to the coverage test, exactly as `gallery` was (§G).
        auto *l = tag(fieldLabel(c.label, parent), c.label);
        // A label's text arrives from the document long after the panel was
        // built, so the column it sits in was sized when it was still empty.
        // The bottom dock turns its horizontal scrollbar off, so an unwrapped
        // summary is not merely narrow — it is cut off with no way to reach the
        // rest of it. Wrapping is what a read-only line of prose wants anyway.
        l->setWordWrap(true);
        l->setToolTip(tip);
        return l;
    }

    if (t == QLatin1String("btn") || t == QLatin1String("tgl")) {
        auto *w = tag(row(parent, 0), c.label);
        const QString iconId = c.icon.isEmpty() ? iconForLabel(c.label) : c.icon;
        const QStringList members = memberNames(c);
        // A run of buttons takes one icon per member, exactly as a `radio` run
        // does: "Insert / Clone / Delete" is three different operations, and
        // showing the same glyph three times says the opposite. Falls back to
        // the whole control's icon, then to initials.
        const QStringList memberIcons = n > 1 ? radioIcons(c.label, members) : QStringList();
        for (int i = 0; i < n; ++i) {
            const QString glyph = memberIcons.value(i).isEmpty() ? iconId : memberIcons.at(i);
            auto *b = glyphButton(c.label, glyph, t == QLatin1String("tgl"), w,
                                  n > 1 ? members.value(i) : QString());
            tag(b, c.label, n > 1 ? members.value(i) : QString());
            b->setToolTip(tip);
            if (t == QLatin1String("tgl")
                && clean(c.defaultValue).compare(QStringLiteral("on"), Qt::CaseInsensitive) == 0)
                b->setChecked(true);
            w->layout()->addWidget(b);
        }
        return w;
    }

    if (t == QLatin1String("radio")) {
        auto *w = tag(row(parent, 0), c.label);
        QStringList members = valueItems(c);
        while (members.size() < n)
            members << QStringLiteral("%1 %2").arg(c.label).arg(members.size() + 1);
        members = members.mid(0, n);

        const QStringList icons = radioIcons(c.label, members);
        auto *grp = new QButtonGroup(w);
        grp->setExclusive(true);
        const QString def = clean(c.defaultValue);
        for (int i = 0; i < n; ++i) {
            auto *b = glyphButton(QStringLiteral("%1 — %2").arg(c.label, members.at(i)),
                                  icons.value(i), true, w, members.at(i));
            tag(b, c.label, members.at(i));
            b->setToolTip(tip);
            if (!def.isEmpty() && def.startsWith(members.at(i), Qt::CaseInsensitive))
                b->setChecked(true);
            grp->addButton(b, i);
            w->layout()->addWidget(b);
        }
        if (!grp->checkedButton() && !grp->buttons().isEmpty())
            grp->buttons().first()->setChecked(true);
        return w;
    }

    if (t == QLatin1String("split")) {
        // Tagged like every other container: an untagged one drops the control
        // out of ContextBar::controlLabels(), which is what the coverage test
        // counts — so a split nobody wired would not show up as missing.
        auto *w = tag(row(parent, 0), c.label);
        for (int i = 0; i < n; ++i) {
            auto *b = glyphButton(c.label, c.icon.isEmpty() ? iconForLabel(c.label) : c.icon,
                                  false, w);
            tag(b, c.label);
            b->setToolTip(tip);
            // One button, not a face and an 11px arrow (JAN-979): see
            // Controls::splitMenu(). The name is what app.qss keeps Qt's own
            // drop-down arrow off by.
            b->setObjectName(QStringLiteral("splitButton"));
            // Untagged, so ContextBar::action() — which answers with the first
            // action carrying the label — still finds the items, not this.
            auto *entry = new QAction(c.label, b);
            entry->setToolTip(tip);
            QObject::connect(entry, &QAction::triggered, b, [b] {
                if (b->isCheckable())
                    b->toggle();
                emit b->clicked(b->isChecked());
            });
            b->setProperty(kSplitEntry, QVariant::fromValue<QObject *>(entry));
            const QStringList items = valueItems(c);
            if (!items.isEmpty()) {
                auto *menu = new QMenu(b);
                menu->setObjectName(QStringLiteral("splitItems"));
                showHintsOnHover(menu);
                for (const QString &item : items) {
                    QAction *a = tag(menu->addAction(item), c.label, item);
                    // The items here are the control's *values*, not commands,
                    // so the hint is composed the way the two-member `drop`
                    // above composes its own: the value, then what the control
                    // does with it. An authored row per value would be a second
                    // copy of the spec's Values cell.
                    a->setToolTip(QStringLiteral("%1 — %2").arg(item, tip));
                }
                setSplitMenu(b, menu);
            }
            w->layout()->addWidget(b);
        }
        return w;
    }

    if (t == QLatin1String("drop") || t == QLatin1String("combo")) {
        auto *w = tag(row(parent, tk("sp-2")), c.label);
        if (withLabel && needsLabel(c))
            w->layout()->addWidget(fieldLabel(c.label, w));
        // `drop` ×2 is two drop-downs — "Start cap / End cap" is one control in
        // the table and two controls on screen.
        const QStringList members = n > 1 ? memberNames(c) : QStringList();
        for (int i = 0; i < n; ++i) {
            auto *box = tag(new QComboBox(w), c.label, members.value(i));
            box->setEditable(t == QLatin1String("combo"));
            box->setFixedHeight(tk("ctl-h"));
            box->setToolTip(n > 1 ? QStringLiteral("%1 — %2").arg(members.value(i), tip) : tip);
            const QStringList items = valueItems(c);
            box->addItems(items.isEmpty() ? QStringList{sampleValue(c)} : items);
            // The Values cell is sometimes prose ("profiles from the Pressure
            // panel") rather than a list; show the default instead of the prose.
            const QString sample = sampleValue(c);
            if (box->findText(sample) < 0)
                box->insertItem(0, sample);
            box->setCurrentIndex(box->findText(sample));
            const int textWidth = box->fontMetrics().horizontalAdvance(box->currentText());
            box->setFixedWidth(qBound(64, textWidth + 34, 160));
            w->layout()->addWidget(box);
        }
        return w;
    }

    if (t == QLatin1String("spin")) {
        auto *w = tag(row(parent, tk("sp-2")), c.label);
        if (withLabel && needsLabel(c))
            w->layout()->addWidget(fieldLabel(c.label, w));
        // `spin` ×2 is two fields: "X, Y" is one row of the table and two boxes
        // on screen, exactly as `drop` ×2 is two drop-downs.
        const QStringList members = n > 1 ? memberNames(c) : QStringList();
        // A cell that states decimals or a length needs them: 1 document pixel
        // is 1/96 inch, so an integer-only X field cannot express 0.5 mm.
        const bool decimals = c.values.contains(QRegularExpression(QStringLiteral(
                                      "\\d\\.\\d|\\blength\\b|\\bdecimal")))
                || c.defaultValue.contains(QLatin1Char('.'));
        // A "length" cell has no fixed unit — the document decides, and the
        // panel sets the suffix from it. Anything else states its own.
        const QString unit = c.values.contains(QStringLiteral("length")) ? QString()
                                                                        : unitOf(c.values);
        const QString suffix = unit.isEmpty() ? QString() : QStringLiteral(" %1").arg(unit);
        for (int i = 0; i < n; ++i) {
            int lo = 0;
            int hi = 100;
            const bool ranged = parseRange(c.values, &lo, &hi);
            QAbstractSpinBox *box = nullptr;
            if (decimals) {
                auto *d = tag(new QDoubleSpinBox(w), c.label, members.value(i));
                d->setDecimals(2);
                d->setRange(ranged ? lo : -1e6, ranged ? hi : 1e6);
                d->setValue(qBound(d->minimum(), sampleValue(c).toDouble(), d->maximum()));
                d->setKeyboardTracking(false); // one edit, not one per keystroke
                d->setSuffix(suffix);
                box = d;
            } else {
                auto *s = tag(new QSpinBox(w), c.label, members.value(i));
                s->setRange(ranged ? lo : -9999, ranged ? hi : 9999);
                s->setValue(qBound(s->minimum(), sampleValue(c).toInt(), s->maximum()));
                s->setSuffix(suffix);
                box = s;
            }
            box->setFixedSize(fieldWidth(c.values, c.type) + 8, tk("ctl-h"));
            box->setToolTip(n > 1 ? QStringLiteral("%1 — %2").arg(members.value(i), tip) : tip);
            box->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            w->layout()->addWidget(box);
        }
        return w;
    }

    if (t == QLatin1String("slide"))
        return makeSlide(c, parent, withLabel);

    if (t == QLatin1String("swatch")) {
        static const QColor palette[4] = {QColor(QStringLiteral("#2f4858")),
                                          QColor(QStringLiteral("#d8453c")),
                                          QColor(QStringLiteral("#2f7d4f")),
                                          QColor(QStringLiteral("#e8c33a"))};
        auto *w = tag(row(parent, 2), c.label);
        for (int i = 0; i < n; ++i) {
            if (swatchIsReadOnly(c.label)) {
                // A reporting swatch, not a chooser: a PaintSwatch, so the
                // window can set what it shows and it repaints itself.
                auto *s = new PaintSwatch(tk("swatch"), w);
                s->setToolTip(tip);
                s->setPaint(Doc::Paint::solid(palette[i % 4]));
                w->layout()->addWidget(tag(s, c.label));
            } else {
                w->layout()->addWidget(tag(makeSwatch(tip, palette[i % 4], w), c.label));
            }
        }
        return w;
    }

    if (t == QLatin1String("text")) {
        auto *w = tag(row(parent, tk("sp-2")), c.label);
        if (withLabel)
            w->layout()->addWidget(fieldLabel(c.label, w));
        auto *edit = tag(new QLineEdit(w), c.label);
        edit->setObjectName(QStringLiteral("field"));
        edit->setFixedSize(84, tk("ctl-h"));
        edit->setPlaceholderText(QStringLiteral("text"));
        edit->setToolTip(tip);
        w->layout()->addWidget(edit);
        return w;
    }

    if (t == QLatin1String("gallery")) {
        auto *b = tag(new QToolButton(parent), c.label);
        b->setObjectName(QStringLiteral("gallery"));
        b->setFixedSize(74, tk("ctl-h"));
        b->setToolTip(tip);
        b->setText(sampleValue(c));
        b->setPopupMode(QToolButton::InstantPopup);
        auto *menu = new QMenu(b);
        // The flag goes on even though the only item here is the disabled
        // placeholder: the window replaces that item with real content for the
        // galleries it fills (the brush list, the picture queue), and a menu
        // that was built without the flag would not show those hints either.
        showHintsOnHover(menu);
        menu->addAction(QStringLiteral("%1 gallery").arg(c.label))->setEnabled(false);
        b->setMenu(menu);
        return b;
    }

    // Unknown type: show it rather than silently dropping a control.
    auto *l = fieldLabel(QStringLiteral("%1 [%2?]").arg(c.label, t), parent);
    l->setToolTip(tip);
    return l;
}

int panelCellSize(const UiSpec::Control &c)
{
    // The spec states its own cell size — "18px cells", "44px thumbnails" — so
    // the grid is sized from the table rather than from a second list here.
    static const QRegularExpression px(QStringLiteral("(\\d+)\\s*px"));
    const QRegularExpressionMatch m = px.match(c.values);
    if (!m.hasMatch())
        return 24;
    return qBound(14, m.captured(1).toInt(), 96);
}

QWidget *makePanel(const UiSpec::Control &c, QWidget *parent, const QString &panel)
{
    const QString t = c.type;

    // The four composites that have real behaviour behind them. Everything else
    // still draws as its shape, so a specified-but-inert control stays visible
    // rather than silently missing.
    if (t == QLatin1String("compound")
        && c.label.compare(QStringLiteral("Line / Fill swatch pair"), Qt::CaseInsensitive) == 0) {
        return tag(new SwatchPair(parent), c.label);
    }
    if (t == QLatin1String("compound")
        && c.label.compare(QStringLiteral("Model body"), Qt::CaseInsensitive) == 0) {
        auto *body = new ColourBody(parent);
        body->setMinimumHeight(104);
        return tag(body, c.label);
    }
    // The Layers, Pages and Transform composites. Matched by label rather than
    // by type, because "Thumbnail list" and "Swatch grid" are both `grid` and
    // are not remotely the same control.
    if (c.label.compare(QStringLiteral("Layer list"), Qt::CaseInsensitive) == 0)
        return tag(new LayerTree(parent), c.label);
    if (c.label.compare(QStringLiteral("Object tree"), Qt::CaseInsensitive) == 0)
        return tag(new ObjectTree(parent), c.label);
    if (c.label.compare(QStringLiteral("Thumbnail list"), Qt::CaseInsensitive) == 0)
        return tag(new PageList(panelCellSize(c), parent), c.label);
    if (t == QLatin1String("anchor"))
        return tag(new AnchorPad(parent), c.label);

    // §I's three strips are one widget over different things, so they are
    // matched on the label the spec gives each (FORMATS §21.1).
    if (t == QLatin1String("strip")) {
        const struct
        {
            const char *label;
            FrameStrip::Kind kind;
        } strips[] = {{"Frame strip", FrameStrip::Kind::Frames},
                      {"Keyframe strip", FrameStrip::Kind::Keyframes},
                      {"Slide strip", FrameStrip::Kind::Slides}};
        for (const auto &s : strips) {
            if (c.label.compare(QLatin1String(s.label), Qt::CaseInsensitive) == 0)
                return tag(new FrameStrip(s.kind, panelCellSize(c), parent), c.label);
        }
    }
    // §10.3's How-To panel. Its two composites need no widget class of their
    // own: a plain QTreeWidget carrying each recipe's id in the row, and a
    // wrapped QLabel for the steps. Everything either of them knows is in
    // HowTo.cpp and is filled in by Panels::wire, so there is no document to
    // read and nothing to keep in step — which is the whole difference from
    // the Layers tree next door.
    if (t == QLatin1String("tree") && panel == QStringLiteral("How-To")) {
        auto *tree = new QTreeWidget(parent);
        tree->setHeaderHidden(true);
        tree->setToolTip(hintFor(c));
        tree->setMinimumHeight(132);
        return tag(tree, c.label);
    }
    // Not the generic `label` row below, which puts the spec label beside the
    // widget: these are five sentences and want the panel's whole width, not
    // the half of it left over after a 72px caption.
    //
    // A browser rather than a label since JAN-1005: each step has a picture
    // of the window under it, a click on one enlarges it, and How-To turning
    // to follow a click lands on the step — which a label cannot scroll to.
    if (t == QLatin1String("label") && panel == QStringLiteral("How-To")) {
        auto *steps = new QTextBrowser(parent);
        steps->setOpenLinks(false);
        steps->setFrameShape(QFrame::NoFrame);
        // The panel's own background: the pictures are cut from the window
        // on its chrome colour, and on a browser's base colour each would sit
        // in a box of the wrong grey.
        steps->setStyleSheet(QStringLiteral("QTextBrowser { background: transparent; }"));
        steps->viewport()->setAutoFillBackground(false);
        // A picture is never wider than the panel, so there is nothing to
        // scroll sideways to.
        steps->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        steps->setContextMenuPolicy(Qt::NoContextMenu);
        steps->setFocusPolicy(Qt::NoFocus);
        steps->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
        steps->setToolTip(hintFor(c));
        steps->setMinimumHeight(132);
        return tag(steps, c.label);
    }

    // Two panels declare a `curve`, and they are not the same control: §I's
    // Easing envelope is a cubic with two handles off the curve, and §G's
    // Pressure chart is a list of samples with every one of them on it. Matched
    // on the panel for the same reason the three galleries are.
    if (t == QLatin1String("curve") && panel == QStringLiteral("Pressure"))
        return tag(new PressureCurve(parent), c.label);
    if (t == QLatin1String("curve"))
        return tag(new EasingCurve(parent), c.label);

    // The Styles gallery renders whole objects, not paints, so it is its own
    // widget — matched on the panel as well as the label, because Brushes and
    // Gallery also declare a grid called "Gallery".
    // The Stencils gallery renders cards with holes in them, which no paint
    // swatch can show — matched on the panel for the same reason the Styles
    // one is.
    if (t == QLatin1String("grid") && panel == QStringLiteral("Stencils")) {
        auto *grid = new StencilGrid(panelCellSize(c), parent);
        grid->setToolTip(hintFor(c));
        return tag(grid, c.label);
    }

    // The Brushes gallery renders a stroke of each brush, which no paint
    // swatch and no whole-object preview can show — matched on the panel for
    // the same reason the Styles and Stencils ones are.
    if (t == QLatin1String("grid") && panel == QStringLiteral("Brushes")) {
        auto *grid = new BrushGrid(panelCellSize(c), parent);
        grid->setToolTip(hintFor(c));
        return tag(grid, c.label);
    }

    // The Gallery's grid renders whole designs **and labels them**, and it is
    // the only one in the window you can drag out of and drop onto (g. 52–53).
    if (t == QLatin1String("grid") && panel == QStringLiteral("Gallery")) {
        auto *grid = new DesignGrid(panelCellSize(c), parent);
        grid->setToolTip(hintFor(c));
        return tag(grid, c.label);
    }

    if (t == QLatin1String("grid") && panel == QStringLiteral("Styles")) {
        auto *grid = new StyleGrid(panelCellSize(c), parent);
        grid->setToolTip(hintFor(c));
        return tag(grid, c.label);
    }

    if (t == QLatin1String("grid")) {
        auto *grid = new PaintGrid(panelCellSize(c), parent);
        grid->setToolTip(hintFor(c));
        grid->setMinimumHeight(panelCellSize(c) + 2);
        return tag(grid, c.label);
    }

    // The composite panel types from §1.1; drawn as their real shape, with no
    // content behind them yet.
    if (t == QLatin1String("strip") || t == QLatin1String("curve")
        || t == QLatin1String("tree") || t == QLatin1String("anchor")
        || t == QLatin1String("compound")) {
        auto *w = new QLabel(QStringLiteral("%1 · %2").arg(c.label, t), parent);
        w->setObjectName(QStringLiteral("placeholder"));
        w->setToolTip(hintFor(c));
        w->setAlignment(Qt::AlignCenter);
        const int h = t == QLatin1String("curve")      ? 96
                      : t == QLatin1String("strip")    ? 64
                      : t == QLatin1String("tree")     ? 80
                      : t == QLatin1String("anchor")   ? 48
                                                       : 56;
        w->setMinimumHeight(h);
        return w;
    }

    auto *w = new QWidget(parent);
    auto *label = fieldLabel(c.label, w);
    QWidget *body = makeContext(c, w, false);

    // A control that will not fit beside its label in a 272px dock gets the
    // label above it instead. Squeezing is not an option: that is the overlap
    // bug the context toolbar already had.
    body->ensurePolished();
    const bool twoDrops = qMax(1, c.count) > 1
            && (t == QLatin1String("drop") || t == QLatin1String("combo"));
    const bool stacked = qMax(1, c.count) > 4 || twoDrops || body->sizeHint().width() > 170;
    if (stacked) {
        auto *l = new QVBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(tk("sp-1"));
        l->addWidget(label);
        auto *rowBox = new QHBoxLayout;
        rowBox->setContentsMargins(0, 0, 0, 0);
        rowBox->setSpacing(0);
        rowBox->addWidget(body);
        rowBox->addStretch();
        l->addLayout(rowBox);
        return w;
    }

    auto *l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(tk("sp-2"));
    label->setMinimumWidth(72);
    l->addWidget(label);
    l->addWidget(body);
    l->addStretch();
    return w;
}

QStringList unmappedLabels()
{
    QStringList out(g_unmapped.cbegin(), g_unmapped.cend());
    out.sort();
    return out;
}

QStringList unhintedLabels()
{
    QStringList out(g_unhinted.cbegin(), g_unhinted.cend());
    out.sort();
    return out;
}

QStringList tautologicalHints()
{
    QStringList out(g_tautological.cbegin(), g_tautological.cend());
    out.sort();
    return out;
}

} // namespace Controls
