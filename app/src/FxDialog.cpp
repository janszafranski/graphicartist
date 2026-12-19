#include "FxDialog.h"

#include "Controls.h"
#include "IconLoader.h"
#include "Tokens.h"
#include "render/Scene.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Doc;

namespace {

/** A parameter's slider position. Sliders are integers, so a length keeps one
 *  decimal by working in tenths — a 0.5px feather is a thing you want. */
constexpr int kTenths = 10;

int toSlider(const Fx::Param &p, qreal v)
{
    return int(std::lround(v * (p.isLength ? kTenths : 1)));
}
qreal fromSlider(const Fx::Param &p, int v)
{
    return p.isLength ? qreal(v) / kTenths : qreal(v);
}

/** The five bevel profiles, for the one parameter that is a choice rather than
 *  a quantity. Named here because `profile` is a number in the schema — a
 *  slider over five unlabelled positions would be unusable. */
QStringList profileNames()
{
    return {QStringLiteral("Round"), QStringLiteral("Linear"), QStringLiteral("Concave"),
            QStringLiteral("Two Step"), QStringLiteral("Ridge")};
}

QStringList outlinePositions()
{
    return {QStringLiteral("Outside"), QStringLiteral("Centre"), QStringLiteral("Inside")};
}

/** The named choices for @a key, or empty when it is a plain quantity. */
QStringList choicesFor(Fx::Kind k, const QString &key)
{
    if (key == QStringLiteral("profile"))
        return profileNames();
    if (k == Fx::Kind::Outline && key == QStringLiteral("position"))
        return outlinePositions();
    return {};
}

} // namespace

// ---------------------------------------------------------------- preview ---

/** The object with the stack applied, fitted into the box.
 *
 *  Deliberately the real renderer rather than a drawing of one: the preview
 *  goes through `Scene::paintNode`, so what it shows is what the canvas will
 *  do. A preview with its own painting code is a second implementation to keep
 *  in step, and it is always the one that is wrong. */
class FxDialog::Preview : public QWidget
{
public:
    explicit Preview(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setMinimumSize(260, 200);
    }

    void show(const Node &n, const Document *doc)
    {
        m_node = n;
        m_doc = doc;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), Tokens::colour(QStringLiteral("page")));
        p.setPen(Tokens::colour(QStringLiteral("border")));
        p.drawRect(rect().adjusted(0, 0, -1, -1));

        const QRectF bounds = m_node.localBounds();
        if (bounds.isEmpty())
            return;
        // 60% of the box, so a shadow or a glow has somewhere to land. An
        // effect preview that fits the object edge to edge shows none of the
        // effects that paint outside it.
        const QRectF box = QRectF(rect()).adjusted(8, 8, -8, -8);
        const qreal s = qMin(box.width() * 0.6 / bounds.width(),
                             box.height() * 0.6 / bounds.height());
        const QTransform fit =
                Geom::mul(Geom::translate(box.center().x() - bounds.center().x() * s,
                                          box.center().y() - bounds.center().y() * s),
                          Geom::scale(s, s));
        p.setClipRect(rect());
        Scene::paintNode(&p, m_node, fit, m_doc);
    }

private:
    Node m_node;
    const Document *m_doc = nullptr;
};

// ----------------------------------------------------------------- dialog ---

FxDialog::FxDialog(const Node &node, const Document *doc, QWidget *parent)
    : QDialog(parent)
    , m_node(node)
    , m_doc(doc)
    , m_stack(node.effects)
{
    setWindowTitle(tr("Filter Effects"));
    setModal(true);
    setMinimumSize(720, 460);

    auto *outer = new QVBoxLayout(this);
    auto *body = new QHBoxLayout;
    outer->addLayout(body, 1);

    // --- the stack, left ---
    auto *left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Effects — applied top to bottom"), this));
    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("fxStack"));
    m_list->setMinimumWidth(200);
    left->addWidget(m_list, 1);

    auto *row = new QHBoxLayout;
    const auto toolButton = [this, row](const QString &iconId, const QString &text) {
        auto *b = new QToolButton(this);
        b->setText(text);
        b->setToolTip(text);
        b->setProperty("specLabel", text);
        if (Icons::exists(iconId))
            b->setIcon(Icons::icon(iconId));
        b->setToolButtonStyle(Qt::ToolButtonTextOnly);
        row->addWidget(b);
        return b;
    };

    auto *add = toolButton(QStringLiteral("panel-action-add"), tr("Add"));
    add->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(add);
    Controls::showHintsOnHover(menu);
    for (Fx::Kind k : Fx::allKinds()) {
        QAction *a = Icons::exists(Fx::kindIcon(k))
                ? menu->addAction(Icons::icon(Fx::kindIcon(k)), Fx::kindLabel(k))
                : menu->addAction(Fx::kindLabel(k));
        // Keyed by path and not by label, deliberately: the kind labels are a
        // closed table in Effects.cpp, so authored rows are right here — but
        // two of them collide with controls that are not these effects.
        // *Blur* already means the shadow's softness in the Drop Shadow row
        // and *Feather* the crop's, and inheriting either would describe the
        // wrong thing, which is the fault JAN-728 found in five rows.
        Controls::hintMenuAction(
                a, QStringLiteral("Filter Effects ▸ Add ▸ %1").arg(Fx::kindLabel(k)));
        connect(a, &QAction::triggered, this, [this, k] { addEffect(k); });
    }
    add->setMenu(menu);

    m_remove = toolButton(QStringLiteral("panel-action-delete"), tr("Remove"));
    m_up = toolButton(QStringLiteral("panel-action-up"), tr("Move Up"));
    m_down = toolButton(QStringLiteral("panel-action-down"), tr("Move Down"));
    m_reset = toolButton(QStringLiteral("panel-action-reset"), tr("Reset"));
    auto *clear = toolButton(QStringLiteral("panel-action-clear"), tr("Clear All"));
    row->addStretch(1);
    left->addLayout(row);
    body->addLayout(left);

    connect(m_remove, &QToolButton::clicked, this, [this] { removeCurrent(); });
    connect(m_up, &QToolButton::clicked, this, [this] { moveCurrent(-1); });
    connect(m_down, &QToolButton::clicked, this, [this] { moveCurrent(1); });
    connect(clear, &QToolButton::clicked, this, [this] { clearAll(); });
    connect(m_reset, &QToolButton::clicked, this, [this] {
        if (m_current < 0 || m_current >= m_stack.size())
            return;
        m_stack[m_current].reset();
        refreshList();
        refreshParams();
        refreshPreview();
    });

    // --- parameters, centre ---
    auto *group = new QGroupBox(tr("Parameters"), this);
    group->setMinimumWidth(240);
    m_params = new QVBoxLayout(group);
    m_params->setSpacing(4);
    body->addWidget(group);

    // --- preview, right ---
    m_preview = new Preview(this);
    body->addWidget(m_preview, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);

    connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
        if (m_syncing)
            return;
        m_current = row;
        refreshParams();
    });
    connect(m_list, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (m_syncing || !item)
            return;
        const int i = m_list->row(item);
        const bool on = item->checkState() == Qt::Checked;
        // Queued, for the reason LayerTree spells out: acting on itemChanged
        // synchronously would rebuild the list from inside the row's own
        // setData() and free the item that is still notifying us.
        QMetaObject::invokeMethod(this, [this, i, on] { setEnabledAt(i, on); },
                                  Qt::QueuedConnection);
    });

    if (!m_stack.isEmpty())
        m_current = 0;
    refreshList();
    refreshParams();
    refreshPreview();
}

void FxDialog::refreshList()
{
    m_syncing = true;
    m_list->clear();
    for (const Fx::Effect &e : m_stack) {
        auto *item = new QListWidgetItem(Fx::describe(e), m_list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(e.enabled ? Qt::Checked : Qt::Unchecked);
        if (Icons::exists(Fx::kindIcon(e.kind)))
            item->setIcon(Icons::icon(Fx::kindIcon(e.kind)));
    }
    if (m_current >= m_stack.size())
        m_current = m_stack.size() - 1;
    if (m_current >= 0)
        m_list->setCurrentRow(m_current);
    m_syncing = false;

    const bool has = m_current >= 0 && m_current < m_stack.size();
    m_remove->setEnabled(has);
    m_reset->setEnabled(has);
    m_up->setEnabled(has && m_current > 0);
    m_down->setEnabled(has && m_current < m_stack.size() - 1);
}

void FxDialog::refreshParams()
{
    m_paramKeys.clear();
    while (QLayoutItem *item = m_params->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    if (m_current < 0 || m_current >= m_stack.size()) {
        m_params->addWidget(new QLabel(tr("No effect selected."), m_params->parentWidget()));
        return;
    }

    const Fx::Effect &effect = m_stack.at(m_current);
    const int index = m_current;
    QWidget *host = m_params->parentWidget();

    auto *title = new QLabel(QStringLiteral("<b>%1</b>").arg(Fx::kindLabel(effect.kind)), host);
    m_params->addWidget(title);

    for (const Fx::Param &p : Fx::schema(effect.kind)) {
        m_paramKeys << p.key;
        auto *rowHost = new QWidget(host);
        auto *row = new QHBoxLayout(rowHost);
        row->setContentsMargins(0, 0, 0, 0);
        auto *name = new QLabel(p.label, rowHost);
        name->setMinimumWidth(104);
        row->addWidget(name);

        const QStringList choices = choicesFor(effect.kind, p.key);
        if (!choices.isEmpty()) {
            // A choice is a choice. Drawing it as a slider would be honest
            // about the storage and useless to a person.
            auto *drop = new QComboBox(rowHost);
            drop->addItems(choices);
            drop->setCurrentIndex(qBound(0, int(std::lround(effect.value(p.key))),
                                         choices.size() - 1));
            drop->setProperty("specLabel", p.label);
            row->addWidget(drop, 1);
            connect(drop, &QComboBox::currentIndexChanged, this, [this, index, p](int v) {
                if (m_syncing || index >= m_stack.size())
                    return;
                m_stack[index].set(p.key, v);
                refreshPreview();
                refreshList();
            });
        } else {
            auto *slider = new QSlider(Qt::Horizontal, rowHost);
            slider->setRange(toSlider(p, p.min), toSlider(p, p.max));
            slider->setValue(toSlider(p, effect.value(p.key)));
            slider->setProperty("specLabel", p.label);
            auto *readout = new QLabel(rowHost);
            readout->setMinimumWidth(52);
            readout->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            const auto show = [readout, p](qreal v) {
                readout->setText(QString::number(v, 'f', p.isLength ? 1 : 0) + p.suffix);
            };
            show(effect.value(p.key));
            row->addWidget(slider, 1);
            row->addWidget(readout);
            connect(slider, &QSlider::valueChanged, this, [this, index, p, show](int v) {
                if (m_syncing || index >= m_stack.size())
                    return;
                const qreal value = fromSlider(p, v);
                show(value);
                m_stack[index].set(p.key, value);
                refreshPreview();
            });
        }
        m_params->addWidget(rowHost);
    }

    if (Fx::hasColour(effect.kind)) {
        auto *rowHost = new QWidget(host);
        auto *row = new QHBoxLayout(rowHost);
        row->setContentsMargins(0, 0, 0, 0);
        auto *name = new QLabel(tr("Colour"), rowHost);
        name->setMinimumWidth(104);
        auto *swatch = new QToolButton(rowHost);
        swatch->setProperty("specLabel", QStringLiteral("Colour"));
        swatch->setMinimumWidth(60);
        const auto paint = [swatch](const QColor &c) {
            QPixmap pm(40, 16);
            pm.fill(c);
            swatch->setIcon(QIcon(pm));
            swatch->setText(c.name(QColor::HexArgb));
        };
        paint(effect.colour);
        row->addWidget(name);
        row->addWidget(swatch);
        row->addStretch(1);
        connect(swatch, &QToolButton::clicked, this, [this, index, paint] {
            if (index >= m_stack.size())
                return;
            const QColor c = QColorDialog::getColor(m_stack.at(index).colour, this, tr("Colour"),
                                                    QColorDialog::ShowAlphaChannel);
            if (!c.isValid())
                return;
            m_stack[index].colour = c;
            paint(c);
            refreshPreview();
        });
        m_params->addWidget(rowHost);
    }

    m_params->addStretch(1);
}

void FxDialog::refreshPreview()
{
    Node shown = m_node;
    shown.effects = m_stack;
    m_preview->show(shown, m_doc);
}

void FxDialog::addEffect(Fx::Kind k)
{
    for (int i = 0; i < m_stack.size(); ++i) {
        if (m_stack.at(i).kind == k) {
            // Already there: select it rather than adding a second. Two drop
            // shadows is the most likely thing to add by accident and the
            // stack list cannot tell them apart.
            setCurrentIndex(i);
            return;
        }
    }
    m_stack.push_back(Fx::Effect::make(k));
    m_current = m_stack.size() - 1;
    refreshList();
    refreshParams();
    refreshPreview();
}

void FxDialog::removeCurrent()
{
    if (m_current < 0 || m_current >= m_stack.size())
        return;
    m_stack.remove(m_current);
    if (m_current >= m_stack.size())
        m_current = m_stack.size() - 1;
    refreshList();
    refreshParams();
    refreshPreview();
}

void FxDialog::clearAll()
{
    m_stack.clear();
    m_current = -1;
    refreshList();
    refreshParams();
    refreshPreview();
}

void FxDialog::moveCurrent(int delta)
{
    const int to = m_current + delta;
    if (m_current < 0 || m_current >= m_stack.size() || to < 0 || to >= m_stack.size())
        return;
    m_stack.move(m_current, to);
    m_current = to;
    refreshList();
    refreshParams();
    refreshPreview();
}

void FxDialog::setCurrentIndex(int i)
{
    if (i < -1 || i >= m_stack.size())
        return;
    m_current = i;
    refreshList();
    refreshParams();
}

int FxDialog::currentIndex() const
{
    return m_current;
}

void FxDialog::setEnabledAt(int i, bool on)
{
    if (i < 0 || i >= m_stack.size() || m_stack.at(i).enabled == on)
        return;
    m_stack[i].enabled = on;
    refreshList();
    refreshPreview();
}

void FxDialog::setParam(const QString &key, qreal value)
{
    if (m_current < 0 || m_current >= m_stack.size())
        return;
    m_stack[m_current].set(key, value);
    refreshList();
    refreshParams();
    refreshPreview();
}

QStringList FxDialog::parameterKeys() const
{
    return m_paramKeys;
}
