#include "StartScreen.h"

#include "Tokens.h"
#include "Version.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

/** Air between the welcome surface and the edge of the window it sits in, so
 *  that on a window barely big enough for it the surface is still read as
 *  something *on* the window rather than as the window's new contents. */
constexpr int kPlaceMargin = 16;

/** The banner, scaled to the dialog's width. The artwork is 1200 × 320, which
 *  is wider than any sensible dialog, so it is scaled rather than shown at
 *  size — and its height follows from its own aspect ratio rather than from a
 *  token, so re-cropping the PNG cannot leave a letterboxed or clipped header
 *  behind. The height it came out as is returned in @a tall, because the
 *  dialog's own height is the banner plus the body.
 *
 *  A build with no brand resource gets a hidden label and a zero height: the
 *  Assistant is still the Assistant, it just has no picture at the top. */
QLabel *banner(int width, int *tall, QWidget *parent)
{
    const QPixmap art(QStringLiteral(":/assets/brand/banner.png"));
    auto *label = new QLabel(parent);
    label->setObjectName(QStringLiteral("start-banner"));
    if (art.isNull()) {
        *tall = 0;
        label->hide();
        return label;
    }
    *tall = int(qreal(art.height()) * width / art.width());
    label->setPixmap(art.scaledToWidth(width, Qt::SmoothTransformation));
    label->setFixedHeight(*tall);
    return label;
}

QLabel *heading(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    l->setObjectName(QStringLiteral("start-heading"));
    return l;
}

} // namespace

const QVector<StartScreen::Preset> &StartScreen::presets()
{
    // Named in the unit the page is actually specified in. A4 is 210 × 297
    // millimetres — not 793.7 × 1122.5 of anything — and 1920 × 1080 is
    // pixels, so neither is converted for display and the list reads the way
    // the sizes are spoken.
    static const QVector<Preset> kPresets = {
        {QT_TRANSLATE_NOOP("StartScreen", "A6 portrait"), 105, 148, Geom::Unit::Mm},
        {QT_TRANSLATE_NOOP("StartScreen", "A6 landscape"), 148, 105, Geom::Unit::Mm},
        {QT_TRANSLATE_NOOP("StartScreen", "A5 portrait"), 148, 210, Geom::Unit::Mm},
        {QT_TRANSLATE_NOOP("StartScreen", "A5 landscape"), 210, 148, Geom::Unit::Mm},
        {QT_TRANSLATE_NOOP("StartScreen", "A4 portrait"), 210, 297, Geom::Unit::Mm},
        {QT_TRANSLATE_NOOP("StartScreen", "A4 landscape"), 297, 210, Geom::Unit::Mm},
        {QT_TRANSLATE_NOOP("StartScreen", "A3 portrait"), 297, 420, Geom::Unit::Mm},
        {QT_TRANSLATE_NOOP("StartScreen", "US Letter"), 8.5, 11, Geom::Unit::In},
        {QT_TRANSLATE_NOOP("StartScreen", "Square"), 800, 800, Geom::Unit::Px},
        {QT_TRANSLATE_NOOP("StartScreen", "Web banner"), 1000, 700, Geom::Unit::Px},
        {QT_TRANSLATE_NOOP("StartScreen", "HD 1080p"), 1920, 1080, Geom::Unit::Px},
    };
    return kPresets;
}

StartScreen::StartScreen(const QStringList &recent, const QVector<Templates::Entry> &templates,
                         std::function<QString()> chooser, bool showAtStartup, QWidget *parent)
    : QDialog(parent)
    , m_chooser(std::move(chooser))
    , m_entries(templates)
{
    setWindowTitle(tr("%1 — Startup Assistant").arg(QString::fromUtf8(App::kName)));
    setObjectName(QStringLiteral("start-screen"));

    const int width = Tokens::px(QStringLiteral("start-w"));
    const int pad = Tokens::px(QStringLiteral("dialog-pad"));
    const int gap = Tokens::px(QStringLiteral("dialog-gap"));

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    int bannerHeight = 0;
    outer->addWidget(banner(width, &bannerHeight, this));

    auto *body = new QHBoxLayout;
    body->setContentsMargins(pad, pad, pad, pad);
    body->setSpacing(pad);
    outer->addLayout(body, 1);

    // --------------------------------------------------------- new drawing ---
    {
        auto *column = new QVBoxLayout;
        column->setSpacing(gap);
        body->addLayout(column, 1);
        column->addWidget(heading(tr("Create a new drawing"), this));

        m_pages = new QListWidget(this);
        m_pages->setObjectName(QStringLiteral("start-pages"));
        for (const Preset &p : presets()) {
            const QString size = p.unit == Geom::Unit::Px
                    ? tr("%1 × %2 px").arg(p.width).arg(p.height)
                    : tr("%1 × %2 %3")
                              .arg(p.width)
                              .arg(p.height)
                              .arg(Geom::unitSuffix(p.unit));
            m_pages->addItem(
                    tr("%1 — %2")
                            .arg(QCoreApplication::translate("StartScreen", p.name), size));
        }
        m_pages->setCurrentRow(4); // A4 portrait
        connect(m_pages, &QListWidget::itemDoubleClicked, this, [this] { chooseNew(); });
        column->addWidget(m_pages, 1);

        auto *create = new QPushButton(tr("New Drawing"), this);
        create->setDefault(true);
        connect(create, &QPushButton::clicked, this, &StartScreen::chooseNew);
        column->addWidget(create);
    }

    // ----------------------------------------------------------- templates ---
    // g. 12's "instant drawing from a pre-designed sample". The column carries
    // no page-size list of its own: a template *is* a page size, among other
    // things, and offering to resize one here would be offering to undo the
    // thing that was chosen.
    {
        auto *column = new QVBoxLayout;
        column->setSpacing(gap);
        body->addLayout(column, 1);
        column->addWidget(heading(tr("Start from a template"), this));

        m_templates = new QListWidget(this);
        m_templates->setObjectName(QStringLiteral("start-templates"));
        m_templates->setTextElideMode(Qt::ElideRight);
        // g. 169's sub-categories. One list with headings rather than a second
        // list beside it: the presentation layouts are templates like any
        // other, and the heading is where they stop being ungrouped samples.
        // The row a template sits on therefore is **not** its index in
        // m_entries any more, so the index travels on the item.
        QString group;
        for (int i = 0; i < m_entries.size(); ++i) {
            const Templates::Entry &e = m_entries.at(i);
            if (e.category != group) {
                group = e.category;
                if (!group.isEmpty()) {
                    auto *head = new QListWidgetItem(group, m_templates);
                    head->setFlags(Qt::NoItemFlags);
                    QFont bold = head->font();
                    bold.setBold(true);
                    head->setFont(bold);
                }
            }
            auto *item = new QListWidgetItem(tr("%1 — %2").arg(e.name, e.note), m_templates);
            item->setToolTip(e.file.isEmpty() ? e.note : e.file);
            item->setData(Qt::UserRole, i);
        }
        if (m_templates->count() > 0)
            m_templates->setCurrentRow(0);
        connect(m_templates, &QListWidget::itemDoubleClicked, this,
                [this] { chooseTemplate(); });
        column->addWidget(m_templates, 1);

        auto *use = new QPushButton(tr("Use Template"), this);
        use->setEnabled(m_templates->count() > 0);
        connect(use, &QPushButton::clicked, this, &StartScreen::chooseTemplate);
        column->addWidget(use);
    }

    // ------------------------------------------------- open, recent, learn ---
    {
        auto *column = new QVBoxLayout;
        column->setSpacing(gap);
        body->addLayout(column, 1);
        column->addWidget(heading(tr("Open an existing drawing"), this));

        auto *open = new QPushButton(tr("Open…"), this);
        connect(open, &QPushButton::clicked, this, [this] {
            const QString path = m_chooser ? m_chooser() : QString();
            if (path.isEmpty())
                return; // cancelled: the Assistant stays up
            m_choice = Choice();
            m_choice.what = Choice::What::OpenFile;
            m_choice.path = path;
            accept();
        });
        column->addWidget(open);

        column->addWidget(new QLabel(tr("Recent drawings"), this));
        m_recent = new QListWidget(this);
        m_recent->setObjectName(QStringLiteral("start-recent"));
        m_recent->setTextElideMode(Qt::ElideMiddle);
        for (const QString &path : recent) {
            auto *item = new QListWidgetItem(QFileInfo(path).fileName(), m_recent);
            item->setData(Qt::UserRole, path);
            item->setToolTip(path);
        }
        if (m_recent->count() == 0) {
            // Disabled rather than absent: an empty box with a line in it says
            // "there is a recent list and it is empty", where no box at all
            // reads as a layout that went wrong.
            m_recent->addItem(tr("(no recent drawings)"));
            m_recent->setEnabled(false);
        }
        connect(m_recent, &QListWidget::itemDoubleClicked, this, &StartScreen::openRecent);
        column->addWidget(m_recent, 1);

        auto *openRecentButton = new QPushButton(tr("Open Selected"), this);
        openRecentButton->setEnabled(m_recent->isEnabled());
        connect(openRecentButton, &QPushButton::clicked, this, &StartScreen::openRecent);
        column->addWidget(openRecentButton);

        column->addWidget(heading(tr("Learn"), this));
        auto *learn = new QHBoxLayout;
        learn->setSpacing(gap);
        // Each of these closes the Assistant and leaves the guide open behind
        // it. Not for tidiness: this dialog is modal, and a help window opened
        // from under an application-modal dialog cannot be scrolled or closed
        // until the dialog it came from is gone.
        const auto guideButton = [this, learn](const QString &label, Help::Guide guide) {
            auto *b = new QPushButton(label, this);
            connect(b, &QPushButton::clicked, this, [this, guide] {
                m_choice = Choice();
                m_choice.what = Choice::What::ReadGuide;
                m_choice.guide = guide;
                accept();
            });
            learn->addWidget(b);
        };
        guideButton(tr("User Guide"), Help::Guide::UserGuide);
        guideButton(tr("Quick Start"), Help::Guide::QuickStart);
        column->addLayout(learn);
    }

    // -------------------------------------------------------------- footer ---
    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(pad, 0, pad, pad);
    outer->addLayout(footer);

    m_dontShow = new QCheckBox(tr("Don't show this at startup"), this);
    m_dontShow->setObjectName(QStringLiteral("start-dont-show"));
    m_dontShow->setChecked(!showAtStartup);
    footer->addWidget(m_dontShow);
    footer->addStretch(1);

    auto *blank = new QPushButton(tr("Start with a blank page"), this);
    connect(blank, &QPushButton::clicked, this, &QDialog::reject);
    footer->addWidget(blank);

    // Fixed width, because the banner is scaled to it: a header that letterboxes
    // or crops as the dialog is dragged wider is worse than one that cannot be.
    // The height is the banner plus the body, and stays resizable.
    setFixedWidth(width);
    resize(width, bannerHeight + Tokens::px(QStringLiteral("start-h")));
}

QRect StartScreen::placeCentred(const QSize &host, const QSize &want, const QSize &least)
{
    const QRect inside(kPlaceMargin, kPlaceMargin, qMax(0, host.width() - 2 * kPlaceMargin),
                       qMax(0, host.height() - 2 * kPlaceMargin));
    // What it will actually be, which is not always what it asked for: the
    // banner fixes the width and the body has a minimum of its own, so a
    // `want` under `least` in either direction is arithmetic about a size that
    // can never exist — and a rectangle centred on a height it will not have is
    // a rectangle centred on nothing.
    const QSize asked = want.expandedTo(least);
    const QSize fits(qMin(asked.width(), inside.width()), qMin(asked.height(), inside.height()));

    const int x = qMax(inside.left(), inside.left() + (inside.width() - fits.width()) / 2);
    const int y = qMax(inside.top(), inside.top() + (inside.height() - fits.height()) / 2);
    return QRect(QPoint(x, y), fits);
}

bool StartScreen::showAtStartup() const
{
    return !m_dontShow->isChecked();
}

void StartScreen::chooseNew()
{
    const int row = m_pages->currentRow();
    if (row < 0 || row >= presets().size())
        return;
    m_choice = Choice();
    m_choice.what = Choice::What::NewPage;
    m_choice.page = presets().at(row).pixels();
    accept();
}

void StartScreen::chooseTemplate()
{
    // The entry's own index, off the item — a sub-category heading sits on a
    // row of its own, so the row is no longer the index (g. 169).
    const QListWidgetItem *item = m_templates->currentItem();
    if (!item)
        return;
    const int row = item->data(Qt::UserRole).toInt();
    if (row < 0 || row >= m_entries.size())
        return;
    // The entry travels, not the document: reading a template file is the
    // caller's job, because the error it can fail with has to be reported by
    // the window and not by a dialog that is already closing.
    m_choice = Choice();
    m_choice.what = Choice::What::NewTemplate;
    m_choice.templ = m_entries.at(row);
    accept();
}

void StartScreen::openRecent()
{
    const QListWidgetItem *item = m_recent->currentItem();
    if (!item)
        return;
    const QString path = item->data(Qt::UserRole).toString();
    if (path.isEmpty())
        return;
    m_choice = Choice();
    m_choice.what = Choice::What::OpenFile;
    m_choice.path = path;
    accept();
}
