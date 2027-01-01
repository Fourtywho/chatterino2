// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/BaseWidget.hpp"

#include <QPointer>

class QJsonArray;
class QLabel;
class QLocalSocket;
class QProcess;
class QPushButton;
class QSlider;
class QStackedLayout;
class QTimer;

namespace chatterino {

/// Plays a Twitch stream inside of this widget.
///
/// Streamlink downloads the stream and pipes it to mpv, which renders into a
/// native child window.
class StreamPane : public BaseWidget
{
    Q_OBJECT

public:
    explicit StreamPane(QWidget *parent);
    ~StreamPane() override;
    StreamPane(const StreamPane &) = delete;
    StreamPane(StreamPane &&) = delete;
    StreamPane &operator=(const StreamPane &) = delete;
    StreamPane &operator=(StreamPane &&) = delete;

    void play(const QString &channelLogin);
    void stop();

    Q_SIGNAL void toggleListRequested();
    Q_SIGNAL void toggleChatRequested();

private:
    /// Ends both processes without showing a message
    void stopProcesses();
    void showMessage(const QString &message);
    void sendCommand(const QJsonArray &command);
    void connectToPlayer();

    QString channel_;
    QString ipcName_;
    /// End of Streamlink's log for the current stream
    QString log_;

    QPointer<QProcess> streamlink_;
    QPointer<QProcess> mpv_;
    QLocalSocket *ipc_;
    QTimer *ipcTimer_;

    struct {
        QStackedLayout *stack;
        QWidget *video;
        QLabel *message;
        QLabel *title;
        QPushButton *reload;
        QPushButton *stop;
        QPushButton *mute;
        QSlider *volume;
    } ui_{};
};

}  // namespace chatterino
