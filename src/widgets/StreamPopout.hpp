// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWindow.hpp"

namespace chatterino {

class StreamPane;

/// A window that only contains the video of a stream
class StreamPopout : public BaseWindow
{
    Q_OBJECT

public:
    explicit StreamPopout(StreamPane *player);

    Q_SIGNAL void closed();

protected:
    void closeEvent(QCloseEvent *event) override;
};

}  // namespace chatterino
