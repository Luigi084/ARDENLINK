// ARDENLINK - Luigi Laplace - GPLv3
#include "Theme.h"

#include <QApplication>
#include <QFont>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QStyleFactory>
#include <algorithm>

namespace ardenlink::theme {

void apply(QApplication &app)
{
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QPalette p;
    p.setColor(QPalette::Window, kBg);
    p.setColor(QPalette::WindowText, kText);
    p.setColor(QPalette::Base, kCard);
    p.setColor(QPalette::AlternateBase, kBg);
    p.setColor(QPalette::Text, kText);
    p.setColor(QPalette::Button, kCard);
    p.setColor(QPalette::ButtonText, kText);
    p.setColor(QPalette::Highlight, kLink);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::ToolTipBase, kCard);
    p.setColor(QPalette::ToolTipText, kText);
    p.setColor(QPalette::PlaceholderText, kMuted);
    p.setColor(QPalette::Disabled, QPalette::Text, kMuted);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, kMuted);
    app.setPalette(p);

    app.setStyleSheet(QStringLiteral(R"(
        QWidget { font-size: 10.5pt; }
        QPushButton { background: #2f3138; border: 1px solid #3a3d46; border-radius: 6px; padding: 7px 16px; }
        QPushButton:hover { background: #383b44; }
        QPushButton:disabled { color: #6b7080; }
        QPushButton#primary { background: #6366F1; border: none; color: white; font-weight: 600; }
        QPushButton#primary:hover { background: #7376f5; }
        QPushButton#primary:disabled { background: #3d3f6e; color: #a0a2c8; }
        QLineEdit, QComboBox, QSpinBox { background: #26282e; border: 1px solid #3a3d46; border-radius: 6px; padding: 6px 8px; }
        QLineEdit:focus { border-color: #6366F1; }
        QFrame#card { background: #26282e; border: 1px solid #30333b; border-radius: 10px; }
        QFrame#card:hover { border-color: #4a4e6e; }
        QLabel#muted { color: #8B90A0; }
        QLabel#title { font-size: 15pt; font-weight: 600; }
        QLabel#error { color: #f87171; }
        QTabWidget::pane { border: none; }
        QTabBar::tab { background: transparent; color: #8B90A0; padding: 8px 14px; }
        QTabBar::tab:selected { color: #3FC8E8; border-bottom: 2px solid #3FC8E8; }
        QScrollArea { border: none; background: transparent; }
        QToolButton::menu-indicator { image: none; width: 0px; }
        QCheckBox { spacing: 10px; }
        QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid #5a5e6e; border-radius: 4px; background: #26282e; }
        QCheckBox::indicator:checked { background: #6366F1; border-color: #6366F1; }
    )"));
}

static void paintDiamond(QPainter &p, const QRectF &r)
{
    // losange plein en degrade, dans un contour losange (comme le logo)
    const QPointF c = r.center();
    const qreal h = r.width() / 2.0;
    QPainterPath outer;
    outer.moveTo(c.x(), c.y() - h);
    outer.lineTo(c.x() + h, c.y());
    outer.lineTo(c.x(), c.y() + h);
    outer.lineTo(c.x() - h, c.y());
    outer.closeSubpath();
    QPen pen(kBlue, std::max<qreal>(1.0, r.width() * 0.06));
    pen.setJoinStyle(Qt::MiterJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawPath(outer);

    const qreal k = h * 0.62;
    QPainterPath inner;
    inner.moveTo(c.x(), c.y() - k);
    inner.lineTo(c.x() + k, c.y());
    inner.lineTo(c.x(), c.y() + k);
    inner.lineTo(c.x() - k, c.y());
    inner.closeSubpath();
    QLinearGradient g(c.x() - k, c.y() - k, c.x() + k, c.y() + k);
    g.setColorAt(0, QColor(0x4F, 0x8D, 0xF8));
    g.setColorAt(1, QColor(0x1E, 0x5F, 0xD8));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawPath(inner);
}

QIcon appIcon()
{
    QIcon icon;
    for (int s : {16, 24, 32, 48, 64, 128, 256}) {
        QPixmap pm(s, s);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        const qreal m = s * 0.06;
        paintDiamond(p, QRectF(m, m, s - 2 * m, s - 2 * m));
        icon.addPixmap(pm);
    }
    return icon;
}

QPixmap logo(int height)
{
    QFont f;
    f.setPixelSize(int(height * 0.62));
    f.setWeight(QFont::Black);
    f.setLetterSpacing(QFont::PercentageSpacing, 108);
    const QFontMetrics fm(f);
    const QString arden = QStringLiteral("ARDEN"), link = QStringLiteral("LINK");
    const int textW = fm.horizontalAdvance(arden) + fm.horizontalAdvance(link);
    const int w = int(height * 1.45) + textW + 4;

    QPixmap pm(w, height);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    paintDiamond(p, QRectF(height * 0.04, height * 0.04, height * 0.92, height * 0.92));

    // trois points cyan
    p.setPen(Qt::NoPen);
    p.setBrush(kCyan);
    const qreal dx = height * 1.12, r = height * 0.045;
    for (int i = 0; i < 3; ++i)
        p.drawEllipse(QPointF(dx, height * (0.32 + 0.18 * i)), r, r);

    p.setFont(f);
    const int x0 = int(height * 1.32);
    const int base = (height + fm.ascent() - fm.descent()) / 2;
    p.setPen(kText);                      // version fond sombre : ARDEN en clair
    p.drawText(x0, base, arden);
    p.setPen(kLink);
    p.drawText(x0 + fm.horizontalAdvance(arden), base, link);
    return pm;
}

} // namespace ardenlink::theme
