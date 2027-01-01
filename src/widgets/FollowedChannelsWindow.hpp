// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BasePopup.hpp"

namespace chatterino {

class FollowedChannelsList;
class Window;

class FollowedChannelsWindow : public BasePopup
{
    Q_OBJECT

public:
    explicit FollowedChannelsWindow(Window *parent);

private:
    void addShortcuts() override;

    FollowedChannelsList *list;
};

}  // namespace chatterino
