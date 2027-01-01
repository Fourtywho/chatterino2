// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWindow.hpp"

namespace chatterino {

class Window;

/// An additional window to watch streams in. It has its own channel list and
/// closes together with the main window.
class StreamWindow : public BaseWindow
{
    Q_OBJECT

public:
    /// @param channelLogin Watch this channel. If it's empty, the channel list
    ///                     is shown instead.
    static void open(Window *mainWindow, const QString &channelLogin);

private:
    explicit StreamWindow(Window *mainWindow, const QString &channelLogin);
};

}  // namespace chatterino
