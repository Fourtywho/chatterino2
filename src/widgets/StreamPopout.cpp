// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/StreamPopout.hpp"

#include "singletons/Settings.hpp"
#include "widgets/StreamPane.hpp"

#include <QVBoxLayout>

namespace chatterino {

StreamPopout::StreamPopout(StreamPane *player)
    : BaseWindow({BaseWindow::EnableCustomFrame, BaseWindow::DisableLayoutSave,
                  BaseWindow::ClearBuffersOnDpiChange})
{
    this->setWindowTitle(player->displayName());
    this->resize(int(800 * this->scale()), int(490 * this->scale()));
    this->setTopMost(getSettings()->streamPopoutOnTop);

    auto *layout = new QVBoxLayout(this->getLayoutContainer());
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(player);

    QObject::connect(player, &StreamPane::onTopToggled, this,
                     [this](bool onTop) {
                         getSettings()->streamPopoutOnTop = onTop;
                         this->setTopMost(onTop);
                     });
    QObject::connect(player, &StreamPane::channelChanged, this,
                     &QWidget::setWindowTitle);
}

void StreamPopout::closeEvent(QCloseEvent *event)
{
    this->closed();
    BaseWindow::closeEvent(event);
}

}  // namespace chatterino
