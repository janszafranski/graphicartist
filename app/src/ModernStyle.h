#pragma once

#include <QProxyStyle>

// The application's widget style.
//
// The stylesheet (app/resources/app.qss) owns every surface, border, radius
// and colour. It cannot own the *glyphs*: a tick, a radio dot, a chevron and a
// tree branch marker are drawn by the style, and a stylesheet can only replace
// them with a bitmap. Left to the platform style those glyphs are the one part
// of the window that still looks like 2009 — a 3D-bevelled tick box next to a
// flat rounded field.
//
// So this draws them, from the same tokens the stylesheet is substituted from,
// with antialiasing and at whatever the interface scale is. It also gives a
// dialog the room a dialog needs — see polish().
//
// What it deliberately does *not* do is override style hints. Etched disabled
// text, the pressed-label shift, the default-button halo, a combo box that
// opens as a menu: Qt 6.12's Fusion already answers all of them the modern
// way, and each override was measured against it and then deleted.
//
// Install it instead of QApplication::setStyle: install() also sets the font
// and the stylesheet, so the application and the GUI suite cannot end up
// looking at two different windows.
class ModernStyle : public QProxyStyle
{
    Q_OBJECT

public:
    ModernStyle();

    /** Style, font and stylesheet onto the running QApplication. */
    static void install();

    /** The instance install() handed to QApplication, which owns it. Null
     *  before install(). The GUI suite asks so it can check what the window
     *  is really being painted by: QApplication::style() answers with the
     *  stylesheet's own style once a stylesheet is set, and that is not a
     *  QProxyStyle, so there is no public way back down to this one. */
    static const ModernStyle *installed();

    void drawPrimitive(PrimitiveElement element, const QStyleOption *opt, QPainter *p,
                       const QWidget *w) const override;
    int pixelMetric(PixelMetric metric, const QStyleOption *opt,
                    const QWidget *w) const override;
    void polish(QWidget *w) override;
};
