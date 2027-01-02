// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QRect>
#include <QString>
#include <QWidget>

#include <functional>
#include <vector>

namespace chatterino {

/// Shows where a dragged stream can be dropped.
///
/// This is its own window above the streams, because mpv's window covers ours
/// and would get the drops instead.
class StreamDropOverlay : public QWidget
{
public:
    struct Zone {
        /// Relative to the covered widget
        QRect rect;
        QString text;
        std::function<void(const QString &channel)> onDrop;
    };

    StreamDropOverlay(QWidget *covered, std::vector<Zone> zones);

    /// Type of the dragged data, which is the UTF-8 encoded channel
    static const QString MIME_TYPE;

protected:
    void paintEvent(QPaintEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    /// Index of the zone at this position or -1
    int zoneAt(QPoint position) const;
    void setHovered(int index);

    std::vector<Zone> zones_;
    int hovered_ = -1;
};

}  // namespace chatterino
