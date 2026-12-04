#ifndef PARAMETERWHEELFILTER_H
#define PARAMETERWHEELFILTER_H

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QWheelEvent>

class ParameterWheelFilter final : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *target, QEvent *event) override
    {
        if (event->type() != QEvent::Wheel) return false;

        for (auto *widget = qobject_cast<QWidget *>(target); widget; widget = widget->parentWidget()) {
            if (auto *combo = qobject_cast<QComboBox *>(widget)) {
                auto *popup = combo->view();
                if (popup && popup->isVisible()) {
                    forwardWheel(popup->viewport(), *static_cast<QWheelEvent *>(event));
                    event->accept();
                    return true;
                }
            } else if (!qobject_cast<QAbstractSpinBox *>(widget)) {
                if (widget->isWindow() || qobject_cast<QAbstractScrollArea *>(widget)) break;
                continue;
            }

            for (auto *parent = widget; !parent->isWindow();) {
                parent = parent->parentWidget();
                if (!parent) break;
                auto *area = qobject_cast<QAbstractScrollArea *>(parent);
                if (area && forwardWheel(area->viewport(), *static_cast<QWheelEvent *>(event)))
                    break;
            }
            event->accept();
            return true;
        }
        return false;
    }

private:
    static bool forwardWheel(QWidget *viewport, const QWheelEvent &original)
    {
        QWheelEvent forwarded(viewport->mapFromGlobal(original.globalPosition()), original.globalPosition(),
                              original.pixelDelta(), original.angleDelta(), original.buttons(),
                              original.modifiers(), original.phase(), original.inverted(), original.source(),
                              original.pointingDevice());
        forwarded.ignore();
        QApplication::sendEvent(viewport, &forwarded);
        return forwarded.isAccepted();
    }
};

#endif
