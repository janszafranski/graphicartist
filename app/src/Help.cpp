#include "Help.h"

#include "Tokens.h"
#include "Version.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QFile>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QPointer>
#include <QPrintDialog>
#include <QPrinter>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QShortcut>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

#include <array>
#include <functional>
#include <memory>

namespace Help {
namespace {

/** What the zoom keys walk through — the same eight steps as the Python
 *  suite's guide window (JAN-740), so the guide gets bigger by the same amount
 *  in every app in the collection. Coarse on purpose: this is a page being
 *  read, not a drawing being measured. */
constexpr std::array<double, 8> kZooms{0.5, 0.67, 0.8, 1.0, 1.25, 1.5, 2.0, 3.0};
constexpr int kActualSize = 3;

/** The guide's view, zoomable.
 *
 *  QTextBrowser's own zoomIn() changes the widget's base font, and the guides
 *  set every size in points in their own style sheet (tools/build-guide.mjs),
 *  so it would change nothing. The sizes are scaled where they are read
 *  instead: the page comes back through loadResource() with the point sizes
 *  in its <style> block multiplied. Only the style block — a guide that says
 *  "12pt" in its prose means twelve points. */
class GuideView : public QTextBrowser
{
public:
    using QTextBrowser::QTextBrowser;

    double zoom = 1.0;

    QVariant loadResource(int type, const QUrl &name) override
    {
        QVariant data = QTextBrowser::loadResource(type, name);
        if (type != QTextDocument::HtmlResource || qFuzzyCompare(zoom, 1.0))
            return data;
        QString html = data.userType() == QMetaType::QByteArray
                ? QString::fromUtf8(data.toByteArray())
                : data.toString();
        const qsizetype open = html.indexOf(QLatin1String("<style"));
        const qsizetype close = html.indexOf(QLatin1String("</style>"), open);
        if (open < 0 || close < 0)
            return html;
        static const QRegularExpression pt(QStringLiteral("(\\d+(?:\\.\\d+)?)pt\\b"));
        QString style = html.mid(open, close - open);
        QString scaled;
        qsizetype from = 0;
        for (auto it = pt.globalMatch(style); it.hasNext();) {
            const QRegularExpressionMatch m = it.next();
            scaled += style.mid(from, m.capturedStart() - from);
            scaled += QString::number(m.captured(1).toDouble() * zoom, 'g', 4)
                    + QLatin1String("pt");
            from = m.capturedEnd();
        }
        scaled += style.mid(from);
        return html.replace(open, close - open, scaled);
    }
};

/** The window around it: Back, Contents and the zoom on the left, Print…,
 *  Full Screen and Close on the right, and a key for every one of them.
 *
 *  Jan's report of the Python suite's guide window (JAN-740) was that it could
 *  not be closed, printed or enlarged; this window could be closed but not the
 *  other two (JAN-976, GRAPHIC-1). The keys are the Python window's: Esc or
 *  Ctrl+W closes, Ctrl+P prints, F11 fills the screen, Ctrl+- and Ctrl++ zoom
 *  and Ctrl+0 goes back to 100%. They are this window's own shortcuts, so they
 *  do not reach the drawing behind it — Ctrl+W here closes the guide, not the
 *  document. */
class GuideWindow : public QDialog
{
public:
    GuideWindow(Guide guide, QWidget *parent) : QDialog(parent)
    {
        // Parented so it is destroyed with the window, but flagged as a Window
        // so the desktop treats it as one: a help window that cannot be moved
        // behind the drawing it is explaining is in the way. The size grip and
        // the maximise button are the other half of "enlarged".
        setWindowFlag(Qt::Window, true);
        setWindowFlag(Qt::WindowMaximizeButtonHint, true);
        setSizeGripEnabled(true);
        setWindowTitle(title(guide));
        setObjectName(QStringLiteral("help-window"));
        resize(Tokens::px(QStringLiteral("help-w")), Tokens::px(QStringLiteral("help-h")));

        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setSpacing(0);

        m_view = new GuideView(this);
        m_view->setObjectName(QStringLiteral("help"));
        m_view->setFrameShape(QFrame::NoFrame);
        // setSource() rather than setHtml(): the guides link to their own
        // headings from a contents line, and an anchor can only be resolved
        // relative to a document that knows where it came from. It is also
        // what lets the zoom reload the page.
        m_view->setSource(QUrl(QStringLiteral("qrc") + resourcePath(guide)));
        // A link out to the web is the desktop's business, not ours — and not
        // QDesktopServices', which is the call that opens nothing on Jan's
        // desktop. There are none in the guides today; this is here so that
        // adding one does not quietly load a web page into a widget that
        // cannot render it.
        m_view->setOpenLinks(false);
        QObject::connect(m_view, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
            if (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https"))
                openExternal(url.toString());
            else
                m_view->setSource(url);
        });
        outer->addWidget(m_view, 1);

        auto *footer = new QHBoxLayout;
        footer->setContentsMargins(Tokens::px(QStringLiteral("sp-3")),
                                   Tokens::px(QStringLiteral("sp-2")),
                                   Tokens::px(QStringLiteral("sp-3")),
                                   Tokens::px(QStringLiteral("sp-2")));

        auto *back = button(QStringLiteral("help-back"), tr("Back"), {});
        back->setEnabled(false);
        QObject::connect(back, &QPushButton::clicked, m_view, &QTextBrowser::backward);
        QObject::connect(m_view, &QTextBrowser::backwardAvailable, back, &QPushButton::setEnabled);
        footer->addWidget(back);

        auto *top = button(QStringLiteral("help-contents"), tr("Contents"), {});
        QObject::connect(top, &QPushButton::clicked, m_view, &QTextBrowser::home);
        footer->addWidget(top);

        footer->addSpacing(Tokens::px(QStringLiteral("sp-3")));
        auto *smaller = button(QStringLiteral("help-zoom-out"), QStringLiteral("−"),
                               tr("Smaller (Ctrl+-)"));
        QObject::connect(smaller, &QPushButton::clicked, this, [this] { stepZoom(-1); });
        footer->addWidget(smaller);
        m_readout = new QLabel(this);
        m_readout->setObjectName(QStringLiteral("help-zoom"));
        m_readout->setAlignment(Qt::AlignCenter);
        m_readout->setMinimumWidth(m_readout->fontMetrics().horizontalAdvance(
                QStringLiteral("000%")) + Tokens::px(QStringLiteral("sp-2")));
        footer->addWidget(m_readout);
        auto *bigger = button(QStringLiteral("help-zoom-in"), QStringLiteral("+"),
                              tr("Bigger (Ctrl++)"));
        QObject::connect(bigger, &QPushButton::clicked, this, [this] { stepZoom(1); });
        footer->addWidget(bigger);

        footer->addStretch(1);

        auto *print = button(QStringLiteral("help-print"), tr("Print…"),
                             tr("Print this guide (Ctrl+P)"));
        QObject::connect(print, &QPushButton::clicked, this, [this] { this->print(); });
        footer->addWidget(print);

        m_full = button(QStringLiteral("help-full-screen"), tr("Full Screen"),
                        tr("Fill the screen with this guide (F11)"));
        m_full->setCheckable(true);
        QObject::connect(m_full, &QPushButton::clicked, this, [this] { toggleFullScreen(); });
        footer->addWidget(m_full);

        auto *closeButton = button(QStringLiteral("help-close"), tr("Close"),
                             tr("Close this guide (Esc)"));
        closeButton->setDefault(true);
        QObject::connect(closeButton, &QPushButton::clicked, this, &QDialog::close);
        footer->addWidget(closeButton);

        outer->addLayout(footer);

        // Esc is QDialog's own, through reject() below.
        // Spelt out rather than QKeySequence::Close and ::Print: the standard
        // keys differ by platform, and two shortcuts on one sequence is Qt's
        // ambiguous shortcut, where neither fires.
        key(QKeySequence(Qt::CTRL | Qt::Key_W), [this] { close(); });
        key(QKeySequence(Qt::CTRL | Qt::Key_P), [this] { this->print(); });
        key(QKeySequence(Qt::Key_F11), [this] { toggleFullScreen(); });
        key(QKeySequence(Qt::CTRL | Qt::Key_Minus), [this] { stepZoom(-1); });
        key(QKeySequence(Qt::CTRL | Qt::Key_Plus), [this] { stepZoom(1); });
        key(QKeySequence(Qt::CTRL | Qt::Key_Equal), [this] { stepZoom(1); });
        key(QKeySequence(Qt::CTRL | Qt::Key_0), [this] { setZoom(kActualSize); });

        setZoom(kActualSize);
    }

    /** Esc: out of full screen first, out of the window second — a guide you
     *  cannot get out of is the defect this window exists to fix. */
    void reject() override
    {
        if (isFullScreen()) {
            toggleFullScreen();
            return;
        }
        QDialog::reject();
    }

private:
    QPushButton *button(const QString &name, const QString &text, const QString &tip)
    {
        auto *b = new QPushButton(text, this);
        b->setObjectName(name);
        b->setToolTip(tip);
        b->setAutoDefault(false);
        return b;
    }

    void key(const QKeySequence &seq, const std::function<void()> &run)
    {
        auto *s = new QShortcut(seq, this);
        QObject::connect(s, &QShortcut::activated, this, run);
    }

    void toggleFullScreen()
    {
        if (isFullScreen())
            showNormal();
        else
            showFullScreen();
        m_full->setChecked(isFullScreen());
    }

    void stepZoom(int by)
    {
        setZoom(qBound(0, m_zoom + by, int(kZooms.size()) - 1));
    }

    void setZoom(int step)
    {
        const bool changed = step != m_zoom;
        m_zoom = step;
        m_readout->setText(QStringLiteral("%1%").arg(qRound(kZooms[step] * 100)));
        if (!changed)
            return;
        // Reloaded rather than restyled (see GuideView), which puts the view
        // back at the top of the page; it is put back where the reader was.
        QScrollBar *bar = m_view->verticalScrollBar();
        const double at = bar->maximum() > 0 ? double(bar->value()) / bar->maximum() : 0.0;
        m_view->zoom = kZooms[step];
        m_view->reload();
        bar->setValue(qRound(at * bar->maximum()));
    }

    /** Ctrl+P. The dialog is opened, not run: nothing waits on it, so the
     *  drawing behind is not frozen while somebody picks a printer, and a test
     *  under the offscreen platform cannot wedge on it. */
    void print()
    {
        auto printer = std::make_shared<QPrinter>(QPrinter::HighResolution);
        printer->setDocName(windowTitle());
        auto *dialog = new QPrintDialog(printer.get(), this);
        dialog->setObjectName(QStringLiteral("help-print-dialog"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        QObject::connect(dialog, &QDialog::accepted, this,
                         [this, printer] { m_view->document()->print(printer.get()); });
        dialog->open();
    }

    static QString tr(const char *text) { return QCoreApplication::translate("Help", text); }

    GuideView *m_view = nullptr;
    QLabel *m_readout = nullptr;
    QPushButton *m_full = nullptr;
    int m_zoom = -1;
};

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

    auto *win = new GuideWindow(guide, parent);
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
