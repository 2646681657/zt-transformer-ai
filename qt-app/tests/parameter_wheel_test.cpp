#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <cstdio>
#include "gui/ParameterWheelFilter.h"

static void wheelDown(QWidget *widget)
{
    const auto point = widget->rect().center();
    QWheelEvent event(point, widget->mapToGlobal(point), {}, QPoint(0, -120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(widget, &event);
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    ParameterWheelFilter wheelFilter;
    app.installEventFilter(&wheelFilter);
    app.setStyle(QStringLiteral("Fusion"));
    auto *contents = new QWidget;
    auto *layout = new QVBoxLayout(contents);
    auto *combo = new QComboBox(contents);
    combo->setMaxVisibleItems(5);
    QFont popupFont = combo->font();
    popupFont.setPixelSize(24);
    combo->setFont(popupFont);
    for (int option = 0; option < 70; ++option)
        combo->addItem(QString::number(option));
    auto *integer = new QSpinBox(contents);
    integer->setValue(40);
    auto *decimal = new QDoubleSpinBox(contents);
    decimal->setValue(1.03);
    decimal->setSingleStep(0.01);
    for (auto *widget : {static_cast<QWidget *>(combo), static_cast<QWidget *>(integer),
                         static_cast<QWidget *>(decimal)})
        layout->addWidget(widget);
    layout->addSpacing(700);
    layout->addStretch();

    QScrollArea page;
    page.setWidget(contents);
    page.setWidgetResizable(true);
    page.resize(350, 230);
    page.show();
    app.processEvents();
    auto *pageScroll = page.verticalScrollBar();
    int failures = 0;
    const auto check = [&failures](bool passed, const char *message) {
        if (!passed) { std::fprintf(stderr, "%s\n", message); ++failures; }
    };
    const auto scrollOver = [&](QWidget *widget, QWidget *receiver) {
        pageScroll->setValue(0);
        widget->setFocus();
        wheelDown(receiver);
        check(pageScroll->value() > 0, "Wheel over the field must scroll the containing page.");
    };
    scrollOver(combo, combo);
    check(combo->currentIndex() == 0, "Wheel over a closed dropdown must not select another item.");
    scrollOver(integer, integer);
    check(integer->value() == 40, "Wheel over an integer field must not change its value.");
    scrollOver(decimal, decimal->findChild<QLineEdit *>());
    check(decimal->value() == 1.03, "Wheel over the decimal field's text editor must not change its value.");
    QKeyEvent up(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
    QApplication::sendEvent(decimal, &up);
    check(decimal->value() == 1.04, "Keyboard increments must still work.");

    pageScroll->setValue(0);
    combo->setCurrentIndex(0);
    combo->showPopup();
    app.processEvents();
    auto *list = combo->view();
    list->verticalScrollBar()->setValue(0);
    wheelDown(list->viewport());
    check(list->verticalScrollBar()->value() > 0 && pageScroll->value() == 0,
          "Wheel over an open dropdown must scroll the popup list only.");
    check(combo->currentIndex() == 0, "Browsing the popup must not change the selected item.");
    combo->hidePopup();
    return failures ? 1 : 0;
}
