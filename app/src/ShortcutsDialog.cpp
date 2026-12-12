#include "ShortcutsDialog.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

/** The group a command sits under. The menu's own name for the menu commands,
 *  so the dialog is arranged the way the menu bar is; the toolbar and the
 *  window keys get a group each. */
QString groupOf(const QString &command, Shortcuts::Kind kind)
{
    switch (kind) {
    case Shortcuts::Kind::Tool:
        return QObject::tr("Drawing toolbar");
    case Shortcuts::Kind::Window:
        return QObject::tr("Window");
    case Shortcuts::Kind::Menu:
        break;
    }
    return command.section(QStringLiteral(" ▸ "), 0, 0);
}

/** What the row says it is, which is the command without the group it is
 *  already filed under. */
QString leafOf(const QString &command, Shortcuts::Kind kind)
{
    switch (kind) {
    case Shortcuts::Kind::Tool:
        return command.mid(QStringLiteral("Tool: ").size());
    case Shortcuts::Kind::Window:
        return command.mid(QStringLiteral("Window: ").size());
    case Shortcuts::Kind::Menu:
        break;
    }
    return command.section(QStringLiteral(" ▸ "), 1);
}

QString asText(const QKeySequence &key)
{
    return key.toString(QKeySequence::NativeText);
}

} // namespace

ShortcutsDialog::ShortcutsDialog(const Shortcuts::Map &map, QWidget *parent)
    : QDialog(parent)
    , m_map(map)
{
    setWindowTitle(tr("Keyboard Shortcuts"));

    auto *outer = new QVBoxLayout(this);

    m_tree = new QTreeWidget(this);
    m_tree->setColumnCount(3);
    m_tree->setHeaderLabels({tr("Command"), tr("Shortcut"), tr("Default")});
    m_tree->setRootIsDecorated(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    outer->addWidget(m_tree, 1);

    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Press the keys:"), this));
    m_edit = new QKeySequenceEdit(this);
    // One sequence per command (§38.6), so the field takes one and stops. A
    // field that kept collecting would offer a two-chord shortcut the map has
    // no row for.
    m_edit->setMaximumSequenceLength(1);
    row->addWidget(m_edit, 1);
    m_assign = new QPushButton(tr("Assign"), this);
    m_clear = new QPushButton(tr("Clear"), this);
    m_resetOne = new QPushButton(tr("Reset"), this);
    m_resetAll = new QPushButton(tr("Reset All"), this);
    for (QPushButton *b : {m_assign, m_clear, m_resetOne, m_resetAll})
        row->addWidget(b);
    outer->addLayout(row);

    m_message = new QLabel(this);
    m_message->setWordWrap(true);
    outer->addWidget(m_message);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);

    connect(m_assign, &QPushButton::clicked, this, &ShortcutsDialog::assign);
    connect(m_clear, &QPushButton::clicked, this, &ShortcutsDialog::clearKey);
    connect(m_resetOne, &QPushButton::clicked, this, &ShortcutsDialog::resetOne);
    connect(m_resetAll, &QPushButton::clicked, this, &ShortcutsDialog::resetAll);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this] {
        // The field follows the row, so Assign on a row you have only looked
        // at is a no-op and not a silent rebind to whatever was typed last.
        m_edit->setKeySequence(m_map.sequence(selectedCommand()));
        m_message->clear();
        syncButtons();
    });

    rebuild();
}

void ShortcutsDialog::rebuild()
{
    m_tree->clear();
    m_rows.clear();
    QHash<QString, QTreeWidgetItem *> groups;
    for (const QString &command : m_map.commands()) {
        const Shortcuts::Kind kind = m_map.kind(command);
        const QString group = groupOf(command, kind);
        QTreeWidgetItem *parent = groups.value(group);
        if (!parent) {
            parent = new QTreeWidgetItem(m_tree, {group});
            parent->setFlags(Qt::ItemIsEnabled); // a heading, not a selectable row
            parent->setExpanded(true);
            groups.insert(group, parent);
        }
        auto *item = new QTreeWidgetItem(parent, {leafOf(command, kind)});
        item->setData(0, Qt::UserRole, command);
        m_rows.insert(command, item);
        syncRow(command);
    }
    for (int c = 1; c < 3; ++c)
        m_tree->resizeColumnToContents(c);
    syncButtons();
}

void ShortcutsDialog::syncRow(const QString &command)
{
    QTreeWidgetItem *item = m_rows.value(command);
    if (!item)
        return;
    const QKeySequence key = m_map.sequence(command);
    // An unbound row says so in words. An empty cell reads as "I have not
    // looked yet", and taking a key away is a thing somebody chose.
    item->setText(1, key.isEmpty() ? tr("— none —") : asText(key));
    // The Default column is filled only when the row has moved, so what is
    // scanning this list for is where the keyboard is not stock.
    item->setText(2, m_map.isDefault(command) ? QString()
                                              : asText(m_map.defaultSequence(command)));
}

void ShortcutsDialog::syncButtons()
{
    const QString command = selectedCommand();
    const bool onRow = !command.isEmpty();
    m_assign->setEnabled(onRow);
    m_clear->setEnabled(onRow && !m_map.sequence(command).isEmpty());
    m_resetOne->setEnabled(onRow && !m_map.isDefault(command));
    m_edit->setEnabled(onRow);
}

QString ShortcutsDialog::selectedCommand() const
{
    QTreeWidgetItem *item = m_tree->currentItem();
    return item ? item->data(0, Qt::UserRole).toString() : QString();
}

bool ShortcutsDialog::selectCommand(const QString &command)
{
    QTreeWidgetItem *item = m_rows.value(command);
    if (!item)
        return false;
    m_tree->setCurrentItem(item);
    return true;
}

void ShortcutsDialog::setTypedKey(const QKeySequence &key)
{
    m_edit->setKeySequence(key);
}

void ShortcutsDialog::assign()
{
    const QString command = selectedCommand();
    if (command.isEmpty())
        return;
    const QKeySequence key = m_edit->keySequence();
    if (key.isEmpty()) {
        // Assign with nothing in the field is not Clear. Clear is a button, so
        // an empty field cannot take a key away by accident.
        m_message->setText(tr("Press a key combination first, or use Clear to take the "
                              "shortcut away."));
        return;
    }
    QString holder;
    switch (m_map.bind(command, key, &holder)) {
    case Shortcuts::Refusal::Taken:
        // The holder by name. "That key is taken" without saying by what
        // leaves somebody to find it by pressing things.
        m_message->setText(tr("%1 is already %2 — nothing was changed.")
                                   .arg(asText(key), holder));
        m_edit->setKeySequence(m_map.sequence(command));
        return;
    case Shortcuts::Refusal::NoSuchCommand:
        m_message->setText(tr("%1 is no longer a command in this build.").arg(command));
        return;
    case Shortcuts::Refusal::None:
        break;
    }
    syncRow(command);
    syncButtons();
    m_message->setText(tr("%1 is now %2.").arg(leafOf(command, m_map.kind(command)), asText(key)));
}

void ShortcutsDialog::clearKey()
{
    const QString command = selectedCommand();
    if (command.isEmpty())
        return;
    m_map.bind(command, QKeySequence());
    m_edit->clear();
    syncRow(command);
    syncButtons();
    m_message->setText(tr("%1 has no shortcut. Reset puts its default back.")
                               .arg(leafOf(command, m_map.kind(command))));
}

void ShortcutsDialog::resetOne()
{
    const QString command = selectedCommand();
    if (command.isEmpty())
        return;
    // Resetting can take a key off whoever had taken it, which is the same
    // refusal from the other end — so every row is re-read, not just this one.
    m_map.reset(command);
    for (const QString &c : m_map.commands())
        syncRow(c);
    m_edit->setKeySequence(m_map.sequence(command));
    syncButtons();
    m_message->setText(tr("%1 is back to %2.")
                               .arg(leafOf(command, m_map.kind(command)),
                                    asText(m_map.sequence(command))));
}

void ShortcutsDialog::resetAll()
{
    m_map.resetAll();
    for (const QString &c : m_map.commands())
        syncRow(c);
    m_edit->setKeySequence(m_map.sequence(selectedCommand()));
    syncButtons();
    m_message->setText(tr("Every shortcut is back to its default."));
}

QString ShortcutsDialog::message() const
{
    return m_message->text();
}
