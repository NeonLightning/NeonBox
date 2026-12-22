#include <QPainter>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QStyleOption>
#include <QStylePlugin>

namespace {
class ConsoleStyle final : public QProxyStyle {
    const bool wire;

    void panel(QPainter *p, const QStyleOption *o, QRect r, QColor fill, bool active = false) const {
        const auto &pal = o->palette;
        const bool hot = (o->state & State_Enabled) && (o->state & (State_MouseOver | State_HasFocus));
        auto ink = pal.highlight().color();
        p->save();
        p->setRenderHint(QPainter::Antialiasing, false);
        p->fillRect(r, fill);
        if (wire || hot || active) {
            p->setPen(hot || active ? ink : pal.mid().color());
            p->drawRect(r.adjusted(0, 0, -1, -1));
        } else {
            p->fillRect(r.left(), r.bottom(), r.width(), 1, pal.mid().color());
        }
        if (active)
            p->fillRect(r.left(), r.top(), 3, r.height(), ink);
        p->restore();
    }

  public:
    explicit ConsoleStyle(bool outline) : QProxyStyle(QStyleFactory::create("Fusion")), wire(outline) {}

    void drawPrimitive(PrimitiveElement e, const QStyleOption *o, QPainter *p,
                       const QWidget *w = nullptr) const override {
        const auto &pal = o->palette;
        switch (e) {
        case PE_PanelButtonCommand:
        case PE_PanelButtonTool:
            if ((o->state & State_AutoRaise) && !(o->state & (State_MouseOver | State_On | State_Sunken)))
                return;
            panel(p, o, o->rect, pal.button().color(), o->state & (State_On | State_Sunken));
            return;
        case PE_PanelLineEdit:
            if (const auto *frame = qstyleoption_cast<const QStyleOptionFrame *>(o); frame && frame->lineWidth) {
                panel(p, o, o->rect, pal.base().color());
                return;
            }
            break;
        case PE_IndicatorCheckBox: {
            auto r = o->rect;
            p->fillRect(r, o->state & State_MouseOver ? pal.highlight() : pal.text());
            p->fillRect(r.adjusted(1, 1, -1, -1), pal.base());
            if (o->state & State_On)
                p->fillRect(r.adjusted(3, 3, -3, -3), pal.highlight());
            else if (o->state & State_NoChange)
                p->fillRect(r.x()+3, r.center().y(), r.width()-6, 2, pal.text());
            return;
        }
        case PE_FrameFocusRect:
            p->save();
            p->setPen(QPen(pal.windowText().color(), 1, Qt::DotLine));
            p->drawRect(o->rect.adjusted(0, 0, -1, -1));
            p->restore();
            return;
        default: break;
        }
        QProxyStyle::drawPrimitive(e, o, p, w);
    }

    void drawControl(ControlElement e, const QStyleOption *o, QPainter *p,
                     const QWidget *w = nullptr) const override {
        if (e == CE_TabBarTabShape || e == CE_HeaderSection) {
            panel(p, o, o->rect, o->palette.button().color(), o->state & (State_Selected | State_Sunken));
            return;
        }
        if (e == CE_ProgressBarGroove || e == CE_ProgressBarContents) {
            if (const auto *bar = qstyleoption_cast<const QStyleOptionProgressBar *>(o);
                bar && bar->maximum > bar->minimum) {
                if (e == CE_ProgressBarGroove) {
                    p->fillRect(o->rect, o->palette.base());
                    return;
                }
                const double value = qBound(0., (double(bar->progress) - bar->minimum) /
                                               (double(bar->maximum) - bar->minimum), 1.);
                auto r = o->rect;
                if (bar->state & State_Horizontal) {
                    r.setWidth(qRound(value * r.width()));
                    if (bar->invertedAppearance != (bar->direction == Qt::RightToLeft))
                        r.moveRight(o->rect.right());
                } else {
                    r.setHeight(qRound(value * r.height()));
                    if (!bar->invertedAppearance)
                        r.moveBottom(o->rect.bottom());
                }
                p->fillRect(r, o->palette.highlight());
                return;
            }
        }
        QProxyStyle::drawControl(e, o, p, w);
    }

    void drawComplexControl(ComplexControl c, const QStyleOptionComplex *o, QPainter *p,
                            const QWidget *w = nullptr) const override {
        if (c == CC_ComboBox) {
            if (auto box = qstyleoption_cast<const QStyleOptionComboBox *>(o); box && !box->editable && box->frame) {
                panel(p, o, o->rect, o->palette.button().color(), o->state & State_Sunken);
                if (o->subControls & SC_ComboBoxArrow) {
                    QStyleOption arrow = *o;
                    arrow.rect = subControlRect(c, o, SC_ComboBoxArrow, w);
                    drawPrimitive(PE_IndicatorArrowDown, &arrow, p, w);
                }
                return;
            }
        }
        QProxyStyle::drawComplexControl(c, o, p, w);
    }
};
}

class NeonStyles final : public QStylePlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.qt-project.Qt.QStyleFactoryInterface" FILE "styles.json")
  public:
    QStyle *create(const QString &key) override {
        if (!key.compare("Neon Console", Qt::CaseInsensitive)) return new ConsoleStyle(false);
        if (!key.compare("Neon Wire", Qt::CaseInsensitive)) return new ConsoleStyle(true);
        return nullptr;
    }
};
#include "styles.moc"
