// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/FollowedChannelsWindow.hpp"

#include "Application.hpp"
#include "controllers/hotkeys/HotkeyController.hpp"
#include "widgets/ChannelList.hpp"
#include "widgets/Window.hpp"

#include <QVBoxLayout>

namespace chatterino {

FollowedChannelsWindow::FollowedChannelsWindow(Window *parent)
    : BasePopup(
          {BaseWindow::EnableCustomFrame, BaseWindow::DisableLayoutSave,
           BaseWindow::ClearBuffersOnDpiChange, BaseWindow::BoundsCheckOnShow},
          parent)
    , list(new ChannelList(ChannelList::Source::Following, parent, nullptr,
                           this, false))
{
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowTitle("Followed Channels");
    this->resize(int(750 * this->scale()), int(450 * this->scale()));

    auto *layout = new QVBoxLayout(this->getLayoutContainer());
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(this->list);

    this->signalHolder_.managedConnect(getApp()->getHotkeys()->onItemsUpdated,
                                       [this] {
                                           this->clearShortcuts();
                                           this->addShortcuts();
                                       });
    this->addShortcuts();
}

void FollowedChannelsWindow::addShortcuts()
{
    HotkeyController::HotkeyMap actions{
        {"delete",
         [this](const std::vector<QString> &) -> QString {
             this->close();
             return {};
         }},
        {"reject", nullptr},
        {"accept", nullptr},
        {"scrollPage", nullptr},
        {"openTab", nullptr},
        {"search",
         [this](const std::vector<QString> &) -> QString {
             this->list->focusSearch();
             return {};
         }},
    };
    this->shortcuts_ = getApp()->getHotkeys()->shortcutsForCategory(
        HotkeyCategory::PopupWindow, actions, this);
}

}  // namespace chatterino
