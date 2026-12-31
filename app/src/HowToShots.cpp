// How-To's pictures, taken from the real window (JAN-1005, PAGEdesigner's
// JAN-998). Each HowTo::Shot names a target; this stages it in a live window
// and cuts the part a person following the step would be looking at out of
// it, with the thing to click ringed in the theme's accent. Nothing here is
// drawn to look like the window — a renamed item or a tool gone from the
// column is a shot that fails, which is the guard against a stale picture.

#include "MainWindow.h"

#include "StudioDock.h"
#include "ToolFlyout.h"
#include "Tokens.h"
#include "UiSpec.h"

#include <QApplication>
#include <QScopeGuard>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QTabBar>
#include <QToolButton>

namespace {

constexpr int kRing = 2;

int tk(const char *name)
{
    return Tokens::px(QLatin1String(name));
}

void settle()
{
    for (int i = 0; i < 4; ++i)
        QApplication::processEvents();
}

/** A widget as it is on screen, at one device pixel per logical one, so the
 *  pictures are the same bytes on every machine that runs the script. */
QImage shoot(QWidget *w, const QRect &r = QRect())
{
    QImage img = w->grab(r.isNull() ? w->rect() : r).toImage();
    img.setDevicePixelRatio(1.0);
    return img.convertToFormat(QImage::Format_ARGB32);
}

void ring(QPainter &p, const QRect &r)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(Tokens::colour(QStringLiteral("accent")), kRing));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(r).adjusted(1, 1, -1, -1), 4, 4);
    p.restore();
}

QString plain(QString text)
{
    return text.remove(QLatin1Char('&'));
}

} // namespace

QImage MainWindow::howToShot(const QString &target, QString *why)
{
    // A photograph has no desktop behind it: always solid (JAN-1137). Guide,
    // book and How-To pictures are of the solid look.
    holdSolid(true);
    const auto solidUntilDone = qScopeGuard([this] { holdSolid(false); });
    const auto fail = [why](const QString &reason) {
        if (why)
            *why = reason;
        return QImage();
    };
    const QString kind = target.section(QLatin1Char(':'), 0, 0);
    const QString what = target.section(QLatin1Char(':'), 1);
    const QColor chrome = Tokens::colour(QStringLiteral("surface-chrome"));

    // ------------------------------------------------------------ menu ---
    if (kind == QLatin1String("menu")) {
        const QStringList parts = what.split(QStringLiteral(" ▸ "));
        QAction *title = nullptr;
        for (QAction *a : menuBar()->actions()) {
            if (a->menu() && plain(a->text()) == parts.first())
                title = a;
        }
        if (!title || parts.size() < 2)
            return fail(QStringLiteral("no menu \"%1\" on the bar").arg(parts.first()));

        struct Level
        {
            QMenu *menu;
            QAction *hit;
        };
        QList<Level> levels;
        QMenu *menu = title->menu();
        const QRect titleRect = menuBar()->actionGeometry(title);
        QPoint at = menuBar()->mapToGlobal(titleRect.bottomLeft());
        for (int i = 1; i < parts.size(); ++i) {
            menu->popup(at);
            settle();
            QAction *hit = nullptr;
            for (QAction *a : menu->actions()) {
                if (!a->isSeparator() && plain(a->text()) == parts.at(i))
                    hit = a;
            }
            if (!hit) {
                for (const Level &l : levels)
                    l.menu->hide();
                menu->hide();
                return fail(QStringLiteral("no \"%1\" in %2")
                                    .arg(parts.at(i), parts.mid(0, i).join(QStringLiteral(" ▸ "))));
            }
            menu->setActiveAction(hit);
            settle();
            levels.append({menu, hit});
            if (i + 1 < parts.size()) {
                if (!hit->menu()) {
                    for (const Level &l : levels)
                        l.menu->hide();
                    return fail(QStringLiteral("\"%1\" is not a submenu").arg(parts.at(i)));
                }
                at = menu->mapToGlobal(menu->actionGeometry(hit).topRight());
                menu = hit->menu();
            }
        }

        // Each menu cut to the rows round its item, cascaded the way they open.
        const int around = 3 * menuBar()->height();
        struct Cut
        {
            QImage img;
            QRect hit;
            int y = 0;
        };
        QList<Cut> cuts;
        int y = menuBar()->height();
        int width = 0;
        for (const Level &l : levels) {
            const QRect row = l.menu->actionGeometry(l.hit);
            const int top = qMax(0, row.top() - around);
            const int bottom = qMin(l.menu->height(), row.bottom() + around);
            Cut c;
            c.img = shoot(l.menu, QRect(0, top, l.menu->width(), bottom - top));
            c.hit = row.translated(0, -top);
            c.y = y;
            y = c.y + c.hit.top();
            width += c.img.width();
            cuts.append(c);
        }
        int height = 0;
        for (const Cut &c : cuts)
            height = qMax(height, c.y + c.img.height());
        const QImage bar = shoot(menuBar(), QRect(titleRect.left(), 0,
                                                  qMax(titleRect.width(), levels.first().menu->width()),
                                                  menuBar()->height()));
        QImage out(width, height, QImage::Format_ARGB32);
        out.fill(chrome);
        QPainter p(&out);
        p.drawImage(0, 0, bar);
        ring(p, QRect(0, 0, titleRect.width(), menuBar()->height()));
        int x = 0;
        for (const Cut &c : cuts) {
            p.drawImage(x, c.y, c.img);
            x += c.img.width();
        }
        ring(p, cuts.last().hit.translated(width - cuts.last().img.width(), cuts.last().y));
        p.end();
        for (int i = levels.size() - 1; i >= 0; --i)
            levels.at(i).menu->hide();
        settle();
        return out;
    }

    // ------------------------------------------------------------ tool ---
    if (kind == QLatin1String("tool")) {
        const QString slot = what.section(QLatin1Char('/'), 0, 0);
        const QString member = what.section(QLatin1Char('/'), 1);
        QToolButton *button = m_toolButtons.value(slot);
        if (!button || !button->isVisible())
            return fail(QStringLiteral("no tool \"%1\" in the column").arg(slot));
        QString label;
        for (const UiSpec::ToolSlot &s : UiSpec::drawingToolbar()) {
            if (s.id != slot)
                continue;
            label = s.label;
            for (const UiSpec::ToolMember &m : s.members) {
                if (m.id == member)
                    label = m.label;
            }
            if (!s.key.isEmpty())
                label += QStringLiteral("  (%1)").arg(s.key);
        }

        ToolFlyout *flyout = nullptr;
        QToolButton *item = nullptr;
        if (!member.isEmpty()) {
            for (ToolFlyout *f : m_toolFlyouts) {
                if (f->slotButton() == button)
                    flyout = f;
            }
            if (!flyout)
                return fail(QStringLiteral("\"%1\" has no flyout").arg(slot));
            flyout->setCurrent(member);
            flyout->open(false);
            settle();
            item = flyout->itemButton(member);
            if (!item) {
                flyout->dismiss();
                return fail(QStringLiteral("no \"%1\" on %2's flyout").arg(member, slot));
            }
        }

        const QRect b(button->mapTo(this, QPoint()), button->size());
        const QRect col(m_toolColumn->mapTo(this, QPoint()), m_toolColumn->size());
        QRect cut(col.left(), b.top() - 2 * b.height(), col.width() + 180, 5 * b.height());
        if (flyout)
            cut = cut.united(QRect(flyout->mapTo(this, QPoint()), flyout->size()).adjusted(0, 0, 8, 0));
        cut = cut.intersected(QRect(col.left(), col.top(), width() - col.left(), col.height()));
        QImage out = shoot(this, cut);
        QPainter p(&out);
        ring(p, b.translated(-cut.topLeft()));
        if (item)
            ring(p, QRect(item->mapTo(this, QPoint()), item->size()).translated(-cut.topLeft()));
        if (!flyout) {
            // The tool's name, where its tip would be, on the chrome.
            QFont f = font();
            p.setFont(f);
            const QFontMetrics fm(f);
            const QRect box(col.width() + 6, b.top() - cut.top() + (b.height() - fm.height()) / 2 - 3,
                            fm.horizontalAdvance(label) + 12, fm.height() + 6);
            p.fillRect(box, chrome);
            p.setPen(Tokens::colour(QStringLiteral("border-strong")));
            p.drawRect(box.adjusted(0, 0, -1, -1));
            p.setPen(Tokens::colour(QStringLiteral("text")));
            p.drawText(box, Qt::AlignCenter, label);
            // The cut ends after the name.
            p.end();
            out = out.copy(0, 0, qMin(out.width(), box.right() + 8), out.height());
        } else {
            p.end();
            flyout->dismiss();
            settle();
        }
        return out;
    }

    // ----------------------------------------------------------- panel ---
    if (kind == QLatin1String("panel")) {
        const int group = m_studio->groupOf(what);
        if (group < 0 || !m_studio->showPanel(what))
            return fail(QStringLiteral("no Studio panel \"%1\"").arg(what));
        settle();
        QWidget *g = m_studio->groupWidget(group);
        QTabBar *tabs = m_studio->groupTabBar(group);
        int tab = -1;
        for (int i = 0; i < tabs->count(); ++i) {
            if (tabs->tabText(i) == what)
                tab = i;
        }
        if (tab < 0 || m_studio->currentPanel(group) != what)
            return fail(QStringLiteral("\"%1\" did not come to the front").arg(what));
        const int tall = qMin(g->height(), tk("region-tabstrip") + tk("region-panelhdr") + 240);
        QImage out = shoot(g, QRect(0, 0, g->width(), tall));
        QPainter p(&out);
        ring(p, QRect(tabs->mapTo(g, tabs->tabRect(tab).topLeft()), tabs->tabRect(tab).size()));
        return out;
    }

    return fail(QStringLiteral("\"%1\" is not a menu:, tool: or panel: target").arg(target));
}
