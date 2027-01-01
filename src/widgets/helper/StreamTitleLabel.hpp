// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QString>
#include <QWidget>

namespace chatterino {

/// Shows "name - title - uptime" in one line. If there isn't enough space, the
/// title is shortened first.
class StreamTitleLabel : public QWidget
{
    Q_OBJECT

public:
    explicit StreamTitleLabel(QWidget *parent = nullptr);

    void setStream(const QString &name, const QString &title,
                   const QString &uptime);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString name_;
    QString title_;
    QString uptime_;
};

}  // namespace chatterino
