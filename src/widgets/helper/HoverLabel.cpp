// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/helper/HoverLabel.hpp"

#include <QEvent>
#include <QScreen>

#include <algorithm>

namespace chatterino {

HoverLabel::HoverLabel(QWidget *parent)
    : QLabel(parent, Qt::ToolTip | Qt::WindowTransparentForInput)
{
    this->setAttribute(Qt::WA_ShowWithoutActivating);
    this->setTextFormat(Qt::PlainText);
    this->setAlignment(Qt::AlignCenter);
    this->setMargin(4);
    this->setFrameStyle(QFrame::Box | QFrame::Plain);
}

void HoverLabel::install(QWidget *widget)
{
    widget->installEventFilter(this);
}

bool HoverLabel::eventFilter(QObject *object, QEvent *event)
{
    switch (event->type())
    {
        case QEvent::ToolTip:
            this->showFor(static_cast<QWidget *>(object));
            return true;
        case QEvent::Leave:
        case QEvent::Hide:
        case QEvent::MouseButtonPress:
        case QEvent::Wheel:
            this->hide();
            break;
        default:
            break;
    }
    return QLabel::eventFilter(object, event);
}

void HoverLabel::showFor(const QWidget *widget)
{
    const auto text = widget->toolTip();
    if (text.isEmpty())
    {
        return;
    }

    // Use the colors of the app's theme instead of the system's tooltip colors
    this->setPalette(widget->palette());
    this->setBackgroundRole(QPalette::Button);
    this->setForegroundRole(QPalette::ButtonText);
    this->setAutoFillBackground(true);
    this->setText(text);
    this->adjustSize();

    constexpr int distance = 4;
    const QRect target(widget->mapToGlobal(QPoint(0, 0)), widget->size());
    const auto screen = widget->screen()->availableGeometry();
    const int maxX = std::max(screen.left(), screen.right() - this->width());
    const int x = std::clamp(target.center().x() - this->width() / 2,
                             screen.left(), maxX);
    int y = target.top() - this->height() - distance;
    if (y < screen.top())
    {
        y = target.bottom() + distance;
    }
    this->move(x, y);
    this->show();
    this->raise();
}

}  // namespace chatterino
