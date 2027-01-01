// SPDX-FileCopyrightText: 2025 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QFont>
#include <QListWidget>
#include <QString>
#include <QWidget>

namespace chatterino {

/// FontWeightWidget shows a list of available font weights for a given font family.
class FontWeightWidget : public QWidget
{
    Q_OBJECT

public:
    FontWeightWidget(const QFont &startFont, QWidget *parent = nullptr);

    /// Update the font family, selecting the font weight that's closest to the
    /// one selected by the user.
    void setFamily(const QString &family);

    /// Gets the currently selected font weight.
    int getSelected() const;

Q_SIGNALS:
    void selectedChanged();

private:
    QListWidget *list;
    int selectedWeight = QFont::Normal;
};

}  // namespace chatterino
