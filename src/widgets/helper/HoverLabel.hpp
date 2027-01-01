// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QLabel>

namespace chatterino {

/// Shows the tooltip of widgets directly above them.
///
/// Regular tooltips are placed below the cursor, which can be far away from
/// small buttons at the bottom of a window.
class HoverLabel : public QLabel
{
    Q_OBJECT

public:
    explicit HoverLabel(QWidget *parent);

    /// Use this label for the tooltip of @a widget
    void install(QWidget *widget);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void showFor(const QWidget *widget);
};

}  // namespace chatterino
