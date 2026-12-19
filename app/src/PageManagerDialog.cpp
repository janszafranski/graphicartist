#include "PageManagerDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWidget>

namespace {

/** The page pickers' entries: "1. Cover", "2. Page 2", … Numbered, because the
 *  thing a person is choosing is a *position* in the drawing and two pages are
 *  allowed to have the same name. */
QStringList numbered(const QStringList &names)
{
    QStringList out;
    for (int i = 0; i < names.size(); ++i)
        out << QStringLiteral("%1. %2").arg(i + 1).arg(names.at(i));
    return out;
}

/** A page count's upper bound. A hundred at a time is well past any real use of
 *  this dialog and keeps a mistyped number from building a thousand-page
 *  document that then has to be undone. */
constexpr int kMaxAtOnce = 100;

} // namespace

PageManagerDialog::PageManagerDialog(const QStringList &pageNames, int activeIndex,
                                     QWidget *parent)
    : QDialog(parent)
    , m_names(pageNames)
{
    setWindowTitle(tr("Page Manager"));
    const int active = qBound(0, activeIndex, qMax(0, pageNames.size() - 1));

    auto *outer = new QVBoxLayout(this);
    m_tabs = new QTabWidget(this);
    outer->addWidget(m_tabs);

    // --- Insert Page ---------------------------------------------------
    auto *insert = new QWidget(m_tabs);
    auto *insertForm = new QFormLayout(insert);
    m_insertCount = new QSpinBox(insert);
    m_insertCount->setRange(1, kMaxAtOnce);
    m_insertCount->setValue(1);
    insertForm->addRow(tr("Number of pages"), m_insertCount);

    m_insertWhere = new QComboBox(insert);
    // "one or more pages before or after a currently selected page" — the
    // guide's own two words, in its own order.
    m_insertWhere->addItems({tr("Before"), tr("After")});
    m_insertWhere->setCurrentIndex(1);
    insertForm->addRow(tr("Position"), m_insertWhere);

    m_insertPage = new QComboBox(insert);
    m_insertPage->addItems(numbered(pageNames));
    m_insertPage->setCurrentIndex(active);
    insertForm->addRow(tr("Page"), m_insertPage);

    m_copyFrom = new QComboBox(insert);
    // "you can also copy objects from a chosen page". None first and chosen by
    // default: an empty page is what Insert ▸ Page means everywhere else in the
    // application, and this dialog must not quietly mean something else.
    m_copyFrom->addItem(tr("None — empty pages"));
    m_copyFrom->addItems(numbered(pageNames));
    insertForm->addRow(tr("Copy objects from"), m_copyFrom);
    m_tabs->addTab(insert, tr("Insert Page"));

    // --- Delete Page ---------------------------------------------------
    auto *remove = new QWidget(m_tabs);
    auto *removeForm = new QFormLayout(remove);
    m_deleteCount = new QSpinBox(remove);
    m_deleteCount->setRange(1, kMaxAtOnce);
    m_deleteCount->setValue(1);
    removeForm->addRow(tr("Number of pages"), m_deleteCount);

    m_deleteAfter = new QComboBox(remove);
    // "the page after which pages should be deleted" is the guide's control,
    // and taken literally it cannot reach page 1 — the only page in the drawing
    // that has nothing before it. So the list begins with the start of the
    // document, which is the same sentence with an empty left-hand side and is
    // the difference between this tab being able to delete the first three
    // pages and not.
    m_deleteAfter->addItem(tr("The start of the drawing"));
    m_deleteAfter->addItems(numbered(pageNames));
    m_deleteAfter->setCurrentIndex(active + 1);
    removeForm->addRow(tr("Delete after"), m_deleteAfter);
    m_tabs->addTab(remove, tr("Delete Page"));

    m_readout = new QLabel(this);
    m_readout->setEnabled(false);
    m_readout->setWordWrap(true);
    outer->addWidget(m_readout);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);

    const auto sync = [this] { syncReadout(); };
    connect(m_tabs, &QTabWidget::currentChanged, this, sync);
    connect(m_insertCount, &QSpinBox::valueChanged, this, sync);
    connect(m_deleteCount, &QSpinBox::valueChanged, this, sync);
    for (QComboBox *box : {m_insertWhere, m_insertPage, m_copyFrom, m_deleteAfter})
        connect(box, &QComboBox::currentIndexChanged, this, sync);
    syncReadout();
}

int PageManagerDialog::deletableCount() const
{
    const int from = m_deleteAfter->currentIndex(); // index 0 is "the start"
    const int available = m_names.size() - from;
    // A document keeps at least one page — the same rule Editor::deletePage
    // holds and the Pages panel's own Delete reports. Trimmed rather than
    // refused, so asking for ten out of four takes three and says so.
    return qBound(0, qMin(m_deleteCount->value(), available), qMax(0, m_names.size() - 1));
}

void PageManagerDialog::syncReadout()
{
    if (m_tabs->currentIndex() == 0) {
        const int count = m_insertCount->value();
        const bool before = m_insertWhere->currentIndex() == 0;
        const QString page = m_insertPage->currentText();
        const int copyFrom = m_copyFrom->currentIndex() - 1;
        const QString what = copyFrom < 0
                ? tr("empty")
                : tr("carrying the objects of %1").arg(m_copyFrom->currentText());
        m_readout->setText(tr("%n page(s), %1, %2 \"%3\" — the drawing goes from %4 pages "
                              "to %5.",
                              nullptr, count)
                                   .arg(what, before ? tr("before") : tr("after"), page)
                                   .arg(m_names.size())
                                   .arg(m_names.size() + count));
        return;
    }
    const int going = deletableCount();
    if (going == 0) {
        m_readout->setText(tr("Nothing to delete — a drawing keeps at least one page, and "
                              "there is none after this one."));
        return;
    }
    const int first = m_deleteAfter->currentIndex(); // 0-based index of the first to go
    m_readout->setText(tr("%n page(s) go, starting with page %1 — the drawing goes from %2 "
                          "pages to %3.",
                          nullptr, going)
                               .arg(first + 1)
                               .arg(m_names.size())
                               .arg(m_names.size() - going));
}

PageManagerDialog::Plan PageManagerDialog::plan() const
{
    Plan p;
    if (m_tabs->currentIndex() == 0) {
        p.kind = Plan::Insert;
        p.count = m_insertCount->value();
        // Before page N lands at N's own index; after it lands one past.
        p.at = m_insertPage->currentIndex() + (m_insertWhere->currentIndex() == 0 ? 0 : 1);
        p.copyFrom = m_copyFrom->currentIndex() - 1;
        return p;
    }
    p.kind = Plan::Delete;
    p.count = deletableCount();
    p.at = m_deleteAfter->currentIndex();
    return p;
}

QString PageManagerDialog::readout() const
{
    return m_readout->text();
}

void PageManagerDialog::showInsertTab()
{
    m_tabs->setCurrentIndex(0);
}
void PageManagerDialog::showDeleteTab()
{
    m_tabs->setCurrentIndex(1);
}
void PageManagerDialog::setCount(int n)
{
    (m_tabs->currentIndex() == 0 ? m_insertCount : m_deleteCount)->setValue(n);
}
void PageManagerDialog::setRelativeTo(int index)
{
    if (m_tabs->currentIndex() == 0)
        m_insertPage->setCurrentIndex(index);
    else
        m_deleteAfter->setCurrentIndex(index + 1); // past "the start of the drawing"
}
void PageManagerDialog::setInsertBefore(bool before)
{
    m_insertWhere->setCurrentIndex(before ? 0 : 1);
}
void PageManagerDialog::setCopyFrom(int index)
{
    m_copyFrom->setCurrentIndex(index + 1); // past "None"
}
