#include "Help.h"

#include "Tokens.h"
#include "Version.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QFile>
#include <QHBoxLayout>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

namespace Help {
namespace {

/** The window per guide, built once and kept.
 *
 *  Closing it hides it rather than destroying it, so reopening the guide comes
 *  back to the page that was being read. It is parented on the window that
 *  asked for it, so it goes when that does — a QPointer rather than a raw one
 *  for exactly that: the parent outlives nothing here, but it does take its
 *  children with it. */
QPointer<QDialog> g_open[2];

QPointer<QDialog> &slot(Guide g)
{
    return g_open[g == Guide::UserGuide ? 0 : 1];
}

} // namespace

QString resourcePath(Guide guide)
{
    return guide == Guide::UserGuide ? QStringLiteral(":/assets/help/user-guide.html")
                                     : QStringLiteral(":/assets/help/quick-start.html");
}

QString title(Guide guide)
{
    const QString what = guide == Guide::UserGuide
            ? QCoreApplication::translate("Help", "User Guide")
            : QCoreApplication::translate("Help", "Quick Start Guide");
    return QStringLiteral("%1 — %2").arg(QString::fromUtf8(App::kName), what);
}

bool open(Guide guide, QWidget *parent)
{
    if (!QFile::exists(resourcePath(guide)))
        return false;

    if (QDialog *already = slot(guide)) {
        already->show();
        already->raise();
        already->activateWindow();
        return true;
    }

    // Parented so it is destroyed with the window, but flagged as a Window so
    // the desktop treats it as one: a help window that cannot be moved behind
    // the drawing it is explaining is in the way.
    auto *win = new QDialog(parent);
    win->setWindowFlag(Qt::Window, true);
    win->setWindowTitle(title(guide));
    win->setObjectName(QStringLiteral("help-window"));
    win->resize(Tokens::px(QStringLiteral("help-w")), Tokens::px(QStringLiteral("help-h")));

    auto *outer = new QVBoxLayout(win);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto *view = new QTextBrowser(win);
    view->setObjectName(QStringLiteral("help"));
    view->setFrameShape(QFrame::NoFrame);
    // setSource() rather than setHtml(): the guides link to their own headings
    // from a contents line, and an anchor can only be resolved relative to a
    // document that knows where it came from.
    view->setSource(QUrl(QStringLiteral("qrc") + resourcePath(guide)));
    // A link out to the web is the desktop's business, not ours. There are
    // none in the guides today, and this is here so that adding one does not
    // quietly load a web page into a widget that cannot render it.
    view->setOpenExternalLinks(true);
    outer->addWidget(view, 1);

    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(Tokens::px(QStringLiteral("sp-3")),
                               Tokens::px(QStringLiteral("sp-2")),
                               Tokens::px(QStringLiteral("sp-3")),
                               Tokens::px(QStringLiteral("sp-2")));

    auto *back = new QPushButton(QCoreApplication::translate("Help", "Back"), win);
    back->setEnabled(false);
    QObject::connect(back, &QPushButton::clicked, view, &QTextBrowser::backward);
    QObject::connect(view, &QTextBrowser::backwardAvailable, back, &QPushButton::setEnabled);
    footer->addWidget(back);

    auto *top = new QPushButton(QCoreApplication::translate("Help", "Contents"), win);
    QObject::connect(top, &QPushButton::clicked, view, &QTextBrowser::home);
    footer->addWidget(top);

    footer->addStretch(1);

    auto *close = new QPushButton(QCoreApplication::translate("Help", "Close"), win);
    close->setDefault(true);
    QObject::connect(close, &QPushButton::clicked, win, &QDialog::close);
    footer->addWidget(close);

    outer->addLayout(footer);

    slot(guide) = win;
    win->show();
    return true;
}

bool openExternal(const QString &url)
{
    // Detached, and with no handle kept: the browser outlives us if the user
    // quits with the page still open, and waiting on it would freeze the
    // window behind a process we do not own.
    const QString opener = QStandardPaths::findExecutable(QStringLiteral("xdg-open"));
    if (!opener.isEmpty() && QProcess::startDetached(opener, {url}))
        return true;
    return QDesktopServices::openUrl(QUrl(url));
}

} // namespace Help
