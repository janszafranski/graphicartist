#include "ContextBar.h"

#include "Controls.h"
#include "Tokens.h"

#include <iterator>

#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QResizeEvent>
#include <QToolButton>

namespace {

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
}

/** Collapse order, §6.2: D goes first, then C, then B2. */
const char *const kCollapseOrder[] = {"D", "C", "B2"};

QString zoneHeading(const QString &zone)
{
    if (zone == QLatin1String("D"))
        return QStringLiteral("Actions");
    if (zone == QLatin1String("C"))
        return QStringLiteral("Appearance");
    if (zone == QLatin1String("B2"))
        return QStringLiteral("Secondary");
    return zone;
}

} // namespace

ContextBar::ContextBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("contextToolbar"));
    setFixedHeight(tk("region-context"));

    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(tk("sp-3"), 0, tk("sp-3"), 0);
    m_layout->setSpacing(tk("sp-2"));

    m_chevron = new QToolButton(this);
    m_chevron->setObjectName(QStringLiteral("contextOverflow"));
    m_chevron->setText(QStringLiteral("»"));
    m_chevron->setToolTip(QStringLiteral("More controls"));
    m_chevron->setFixedSize(tk("btn"), tk("btn"));
    m_chevron->hide();
    connect(m_chevron, &QToolButton::clicked, this, &ContextBar::openOverflow);
}

void ContextBar::clear()
{
    if (m_popup) {
        m_popup->removeEventFilter(this);
        m_popup->deleteLater();
        m_popup = nullptr;
    }
    // The old controls are handed to a hidden, parentless scrap widget and
    // deleted with it on the next turn of the event loop.
    //
    // Not deleted outright: a row is rebuilt from Editor::selectionChanged, so
    // a button whose own handler changes the selection — Group, Link Frames,
    // every boolean — would be destroyed inside its own clicked() emission and
    // leave QAbstractButton finishing the click on freed memory.
    //
    // Not merely deleteLater()d either, which is the mistake §F had to undo:
    // widgets still parented here went on painting underneath the new row,
    // unlaid-out, and still answered findChildren(). Re-parenting solves both —
    // they are invisible immediately because the scrap is never shown, and they
    // are no longer our children.
    QWidget *scrap = nullptr;
    while (QLayoutItem *item = m_layout->takeAt(0)) {
        if (QWidget *w = item->widget(); w && w != m_chevron) {
            if (!scrap) {
                scrap = new QWidget;
                scrap->hide();
            }
            w->setParent(scrap);
        }
        delete item;
    }
    if (scrap)
        scrap->deleteLater();
    m_items.clear();
    m_collapsed.clear();
    m_claimed.clear();
}

void ContextBar::setControls(const QVector<UiSpec::Control> &controls)
{
    clear();

    // A separator belongs to whatever follows it, so collapsing a zone takes
    // its leading rule with it rather than leaving a stray line behind.
    QVector<Item> items;
    for (const UiSpec::Control &c : controls) {
        Item it;
        it.separator = c.isSeparator;
        it.zone = c.zone;
        it.w = c.isSeparator ? Controls::contextSeparator(this) : Controls::makeContext(c, this);
        // Unpolished, a styled widget reports a smaller size hint than it will
        // take once the stylesheet is applied, and the collapse decision would
        // be made against the wrong numbers.
        it.w->ensurePolished();
        items.push_back(it);
    }
    for (int i = items.size() - 2; i >= 0; --i) {
        if (items[i].separator)
            items[i].zone = items[i + 1].zone;
    }
    m_items = items;

    rebuildLayout();
    relayout();
}

void ContextBar::setMessage(const QString &text)
{
    clear();
    Item it;
    it.w = new QLabel(text, this);
    m_items.push_back(it);
    rebuildLayout();
    relayout();
}

void ContextBar::rebuildLayout()
{
    while (QLayoutItem *item = m_layout->takeAt(0))
        delete item; // takeAt does not reparent, so the widgets survive

    bool spacerPlaced = false;
    for (const Item &it : m_items) {
        // §6.2: zone D is right-aligned.
        if (!spacerPlaced && it.zone == QLatin1String("D")) {
            m_layout->addStretch();
            spacerPlaced = true;
        }
        it.w->setParent(this);
        m_layout->addWidget(it.w);
    }
    if (!spacerPlaced)
        m_layout->addStretch();
    m_layout->addWidget(m_chevron);
}

QWidget *ContextBar::control(const QString &label, const QString &member) const
{
    // Stops at the first match rather than going through allControls(): this is
    // the lookup the whole wiring pass is written in, and it runs tens of times
    // per row rebuild, which happens on every selection change.
    return match(label, member, true).value(0);
}

QVector<QWidget *> ContextBar::allControls(const QString &label, const QString &member) const
{
    return match(label, member, false);
}

QVector<QWidget *> ContextBar::match(const QString &label, const QString &member,
                                     bool firstOnly) const
{
    const auto matches = [&](const QWidget *w) {
        if (w->property("specLabel").toString().compare(label, Qt::CaseInsensitive) != 0)
            return false;
        const QString m = w->property("specMember").toString();
        if (member.isEmpty())
            return m.isEmpty();
        return m.startsWith(member, Qt::CaseInsensitive);
    };

    QVector<QWidget *> out;
    for (const Item &it : m_items) {
        if (!it.w)
            continue;
        // Children first: the container carries the same label, and the caller
        // wants the thing that can be clicked. One per item, because within a
        // single control the innermost match is *the* widget — the duplication
        // this answers is between items.
        QWidget *found = nullptr;
        for (QWidget *kid : it.w->findChildren<QWidget *>()) {
            if (matches(kid)) {
                found = kid;
                break;
            }
        }
        if (!found && member.isEmpty() && matches(it.w))
            found = it.w;
        if (!found)
            continue;
        m_claimed.insert(found->property("specLabel").toString());
        out.push_back(found);
        if (firstOnly)
            return out;
    }
    return out;
}

QAction *ContextBar::action(const QString &label, const QString &member) const
{
    for (const Item &it : m_items) {
        if (!it.w)
            continue;
        for (QAction *a : it.w->findChildren<QAction *>()) {
            if (a->property("specLabel").toString().compare(label, Qt::CaseInsensitive) != 0)
                continue;
            if (a->property("specMember").toString().startsWith(member, Qt::CaseInsensitive)) {
                m_claimed.insert(a->property("specLabel").toString());
                return a;
            }
        }
    }
    return nullptr;
}

QStringList ContextBar::controlLabels() const
{
    QStringList out;
    for (const Item &it : m_items) {
        const QString label = it.w ? it.w->property("specLabel").toString() : QString();
        if (!label.isEmpty() && !out.contains(label))
            out << label;
    }
    return out;
}

QStringList ContextBar::claimedLabels() const
{
    QStringList out(m_claimed.cbegin(), m_claimed.cend());
    out.sort();
    return out;
}

int ContextBar::naturalWidth() const
{
    int sum = 0;
    int n = 0;
    for (const Item &it : m_items) {
        sum += it.w->sizeHint().width();
        ++n;
    }
    const QMargins m = m_layout->contentsMargins();
    return sum + m_layout->spacing() * qMax(0, n - 1) + m.left() + m.right();
}

void ContextBar::relayout()
{
    if (m_laying || m_items.isEmpty())
        return;

    const QMargins m = m_layout->contentsMargins();
    const int spacing = m_layout->spacing();
    const int avail = width() - m.left() - m.right();

    const auto required = [&](const QStringList &collapsed) {
        int sum = 0;
        int n = 0;
        for (const Item &it : m_items) {
            if (collapsed.contains(it.zone))
                continue;
            sum += it.w->sizeHint().width();
            ++n;
        }
        int total = sum + spacing * qMax(0, n - 1);
        if (!collapsed.isEmpty())
            total += spacing + m_chevron->width();
        return total;
    };

    QStringList collapsed;
    int step = 0;
    while (required(collapsed) > avail && step < int(std::size(kCollapseOrder))) {
        collapsed << QLatin1String(kCollapseOrder[step]);
        ++step;
    }
    // A + B must fit by construction (§6.2); if they do not, the row still
    // shows them rather than silently hiding a primary control.

    if (collapsed == m_collapsed && !m_collapsed.isEmpty() == m_chevron->isVisible())
        return;

    m_laying = true;
    m_collapsed = collapsed;
    for (const Item &it : m_items)
        it.w->setVisible(!collapsed.contains(it.zone));
    m_chevron->setVisible(!collapsed.isEmpty());
    m_laying = false;
}

void ContextBar::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    relayout();
}

void ContextBar::openOverflow()
{
    if (m_popup || m_collapsed.isEmpty())
        return;

    // §6.2: a two-column grid under a heading per zone, not a vertical menu.
    m_popup = new QWidget(this, Qt::Popup);
    m_popup->setObjectName(QStringLiteral("contextOverflowPopup"));
    auto *grid = new QGridLayout(m_popup);
    grid->setContentsMargins(tk("sp-3"), tk("sp-3"), tk("sp-3"), tk("sp-3"));
    grid->setSpacing(tk("sp-2"));

    int row = 0;
    for (const char *zone : kCollapseOrder) {
        const QString z = QLatin1String(zone);
        if (!m_collapsed.contains(z))
            continue;
        auto *heading = new QLabel(zoneHeading(z), m_popup);
        heading->setObjectName(QStringLiteral("overflowHeading"));
        grid->addWidget(heading, row++, 0, 1, 2);
        int col = 0;
        for (const Item &it : m_items) {
            if (it.zone != z || it.separator)
                continue;
            it.w->setParent(m_popup);
            it.w->show();
            grid->addWidget(it.w, row, col);
            if (++col == 2) {
                col = 0;
                ++row;
            }
        }
        if (col != 0)
            ++row;
    }

    m_popup->installEventFilter(this);
    m_popup->adjustSize();
    m_popup->move(mapToGlobal(QPoint(width() - m_popup->width() - tk("sp-3"), height())));
    m_popup->show();
}

bool ContextBar::eventFilter(QObject *o, QEvent *e)
{
    if (o == m_popup && e->type() == QEvent::Hide) {
        // Take the borrowed widgets back before the popup is destroyed with
        // them still parented to it.
        QWidget *pop = m_popup;
        m_popup = nullptr;
        pop->removeEventFilter(this);
        rebuildLayout();
        for (const Item &it : m_items)
            it.w->setVisible(!m_collapsed.contains(it.zone));
        pop->deleteLater();
    }
    return QWidget::eventFilter(o, e);
}
