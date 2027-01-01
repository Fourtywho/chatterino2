// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/helper/StreamTitleLabel.hpp"

#include <QPainter>

namespace chatterino {

StreamTitleLabel::StreamTitleLabel(QWidget *parent)
    : QWidget(parent)
{
    this->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
}

void StreamTitleLabel::setStream(const QString &name, const QString &title,
                                 const QString &uptime)
{
    this->name_ = name;
    // Titles can contain line breaks
    this->title_ = title.simplified();
    this->uptime_ = uptime;
    this->setToolTip(title.toHtmlEscaped());
    this->update();
}

QSize StreamTitleLabel::sizeHint() const
{
    return {200, this->fontMetrics().height()};
}

QSize StreamTitleLabel::minimumSizeHint() const
{
    return {0, this->fontMetrics().height()};
}

void StreamTitleLabel::paintEvent(QPaintEvent * /*event*/)
{
    const auto metrics = this->fontMetrics();
    const QString separator = " - ";

    auto text = this->name_;
    const auto end =
        this->uptime_.isEmpty() ? QString{} : separator + this->uptime_;
    if (!this->title_.isEmpty())
    {
        const int available =
            this->width() - metrics.horizontalAdvance(text + separator + end);
        const auto title =
            metrics.elidedText(this->title_, Qt::ElideRight, available);
        if (!title.isEmpty())
        {
            text += separator + title;
        }
    }
    text += end;

    QPainter painter(this);
    painter.setPen(this->palette().color(QPalette::WindowText));
    painter.drawText(this->rect(), Qt::AlignLeft | Qt::AlignVCenter,
                     metrics.elidedText(text, Qt::ElideRight, this->width()));
}

}  // namespace chatterino
