// SPDX-FileCopyrightText: 2025 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "common/ChatterinoSetting.hpp"

#include <pajlada/signals/signalholder.hpp>
#include <QCheckBox>
#include <QLabel>
#include <QWidget>

namespace chatterino {

class FontSettingDialog;

/// FontSettingWidget includes a label showing the current font and its size, with a button
/// that opens a FontSettingDialog and a checkbox to make the font bold
class FontSettingWidget : public QWidget
{
public:
    FontSettingWidget(const QString &label, QStringSetting &family,
                      IntSetting &size, IntSetting &weight,
                      QWidget *parent = nullptr);

private:
    void updateCurrentLabel();
    void showDialog();

    FontSettingDialog *dialog = nullptr;

    QStringSetting &familySetting;
    IntSetting &sizeSetting;
    IntSetting &weightSetting;

    QLabel *currentLabel;
    QCheckBox *bold;
    pajlada::Signals::SignalHolder signalHolder;
};

}  // namespace chatterino
