// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/StreamDropOverlay.hpp"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QPainter>

#include <utility>

namespace chatterino {

const QString StreamDropOverlay::MIME_TYPE =
    QStringLiteral("application/x-chatterino-stream");

StreamDropOverlay::StreamDropOverlay(QWidget *covered, std::vector<Zone> zones)
    : QWidget(covered, Qt::Tool | Qt::FramelessWindowHint |
                           Qt::WindowDoesNotAcceptFocus |
                           Qt::NoDropShadowWindowHint)
    , zones_(std::move(zones))
{
    this->setAttribute(Qt::WA_TranslucentBackground);
    this->setAttribute(Qt::WA_ShowWithoutActivating);
    this->setAcceptDrops(true);
    this->setGeometry(
        QRect(covered->mapToGlobal(QPoint(0, 0)), covered->size()));
}

void StreamDropOverlay::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    // Windows ignores the mouse above fully transparent parts
    painter.fillRect(this->rect(), QColor(0, 0, 0, 110));

    auto font = painter.font();
    font.setPixelSize(20);
    font.setBold(true);
    painter.setFont(font);

    for (size_t i = 0; i < this->zones_.size(); ++i)
    {
        const bool hovered = int(i) == this->hovered_;
        const auto rect = this->zones_[i].rect.adjusted(8, 8, -8, -8);
        painter.setPen(QPen(hovered ? QColor("#a970ff") : QColor("#9a9a9a"),
                            hovered ? 4 : 2, Qt::DashLine));
        painter.setBrush(hovered ? QColor(100, 65, 165, 190)
                                 : QColor(20, 20, 20, 170));
        painter.drawRoundedRect(rect, 10, 10);
        painter.setPen(Qt::white);
        painter.drawText(rect.adjusted(12, 12, -12, -12),
                         Qt::AlignCenter | Qt::TextWordWrap,
                         this->zones_[i].text);
    }
}

void StreamDropOverlay::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasFormat(MIME_TYPE))
    {
        event->acceptProposedAction();
        this->setHovered(this->zoneAt(event->position().toPoint()));
    }
}

void StreamDropOverlay::dragMoveEvent(QDragMoveEvent *event)
{
    const int zone = this->zoneAt(event->position().toPoint());
    this->setHovered(zone);
    if (zone >= 0)
    {
        event->acceptProposedAction();
    }
    else
    {
        event->ignore();
    }
}

void StreamDropOverlay::dragLeaveEvent(QDragLeaveEvent * /*event*/)
{
    this->setHovered(-1);
}

void StreamDropOverlay::dropEvent(QDropEvent *event)
{
    const int zone = this->zoneAt(event->position().toPoint());
    const auto channel = QString::fromUtf8(event->mimeData()->data(MIME_TYPE));
    if (zone < 0 || channel.isEmpty())
    {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    this->zones_[size_t(zone)].onDrop(channel);
}

int StreamDropOverlay::zoneAt(QPoint position) const
{
    for (size_t i = 0; i < this->zones_.size(); ++i)
    {
        if (this->zones_[i].rect.contains(position))
        {
            return int(i);
        }
    }
    return -1;
}

void StreamDropOverlay::setHovered(int index)
{
    if (this->hovered_ != index)
    {
        this->hovered_ = index;
        this->update();
    }
}

}  // namespace chatterino
