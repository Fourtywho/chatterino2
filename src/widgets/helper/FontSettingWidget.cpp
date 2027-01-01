// SPDX-FileCopyrightText: 2025 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/helper/FontSettingWidget.hpp"

#include "widgets/dialogs/font/FontSettingDialog.hpp"

#include <QFont>
#include <QHBoxLayout>
#include <QString>
#include <QToolButton>

namespace chatterino {

FontSettingWidget::FontSettingWidget(const QString &label,
                                     QStringSetting &family, IntSetting &size,
                                     IntSetting &weight, QWidget *parent)
    : QWidget(parent)
    , familySetting(family)
    , sizeSetting(size)
    , weightSetting(weight)
    , currentLabel(new QLabel)
{
    auto *layout = new QHBoxLayout;
    auto *button = new QToolButton;

    this->setLayout(layout);
    this->updateCurrentLabel();

    const auto update = [this] {
        this->updateCurrentLabel();
    };
    family.connect(update, this->signalHolder, false);
    size.connect(update, this->signalHolder, false);
    weight.connect(update, this->signalHolder, false);

    layout->addWidget(new QLabel(label + ":"));
    layout->addStretch(1);
    layout->addWidget(this->currentLabel);
    layout->addWidget(button);
    layout->setContentsMargins(0, 0, 0, 0);

    button->setIcon(QIcon(":/buttons/edit.svg"));

    QObject::connect(button, &QToolButton::clicked, this,
                     &FontSettingWidget::showDialog);
}

void FontSettingWidget::updateCurrentLabel()
{
    auto text = QStringLiteral("%1, %2pt")
                    .arg(this->familySetting.getValue())
                    .arg(this->sizeSetting.getValue());
    if (this->weightSetting >= QFont::DemiBold)
    {
        text += ", bold";
    }
    this->currentLabel->setText(text);
}

void FontSettingWidget::showDialog()
{
    if (!this->dialog)
    {
        this->dialog = new FontSettingDialog(
            this->familySetting, this->sizeSetting, this->weightSetting, this);

        QObject::connect(this->dialog, &QObject::destroyed, [this] {
            this->dialog = nullptr;
        });
    }

    this->dialog->show();
}

}  // namespace chatterino
