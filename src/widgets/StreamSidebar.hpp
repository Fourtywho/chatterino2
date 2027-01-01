// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWidget.hpp"

#include <vector>

class QLineEdit;

namespace chatterino {

class ChannelList;
class WatchView;
class Window;

/// Tabs with followed channels, the watchlist and suggestions as well as a
/// search for all of Twitch
class StreamSidebar : public BaseWidget
{
    Q_OBJECT

public:
    StreamSidebar(Window *window, WatchView *watchView, QWidget *parent);

    void focusSearch();

private:
    QLineEdit *search;
    std::vector<ChannelList *> lists;
};

}  // namespace chatterino
