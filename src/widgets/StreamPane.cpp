// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/StreamPane.hpp"

#include "common/QLogging.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "util/StreamLink.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLocalSocket>
#include <QProcess>
#include <QRegularExpression>
#include <QSlider>
#include <QStackedLayout>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>

namespace {

using namespace chatterino;

constexpr qsizetype MAX_LOG_LENGTH = 2000;

const QString DEFAULT_QUALITY = QStringLiteral("Auto");

const QString MUTED_SLIDER_STYLE = QStringLiteral(R"(
QSlider::groove:horizontal {
    height: 4px;
    border-radius: 2px;
    background: #e04040;
}
QSlider::handle:horizontal {
    width: 10px;
    margin: -4px 0;
    border-radius: 5px;
    background: #e04040;
}
)");

QString findMpv()
{
    const auto custom = getSettings()->mpvPath.getValue().trimmed();
    if (!custom.isEmpty())
    {
        return QStandardPaths::findExecutable(custom);
    }
    return QStandardPaths::findExecutable("mpv");
}

QString makeIpcName()
{
    const auto id = QUuid::createUuid().toString(QUuid::Id128);
#ifdef Q_OS_WIN
    return R"(\\.\pipe\chatterino-mpv-)" + id;
#else
    return QStandardPaths::writableLocation(QStandardPaths::TempLocation) +
           "/chatterino-mpv-" + id;
#endif
}

/// Kill and delete a process without running any of its handlers
void dispose(QPointer<QProcess> &process)
{
    if (process.isNull())
    {
        return;
    }
    auto *p = process.data();
    process = nullptr;
    p->disconnect();
    if (p->state() == QProcess::NotRunning)
    {
        p->deleteLater();
        return;
    }
    QObject::connect(p, &QProcess::finished, p, &QObject::deleteLater);
    p->kill();
}

}  // namespace

namespace chatterino {

StreamPane::StreamPane(QWidget *parent)
    : BaseWidget(parent)
    , ipc_(new QLocalSocket(this))
    , ipcTimer_(new QTimer(this))
{
    this->ui_.video = new QWidget;
    // mpv needs a real window to render into. Don't turn the rest of Chatterino
    // into native windows, though.
    this->ui_.video->setAttribute(Qt::WA_DontCreateNativeAncestors);
    this->ui_.video->setAttribute(Qt::WA_NativeWindow);
    this->ui_.video->setAutoFillBackground(true);
    this->ui_.video->setPalette(QPalette(Qt::black));

    this->ui_.message = new QLabel("Click a live channel to start watching");
    this->ui_.message->setAlignment(Qt::AlignCenter);
    this->ui_.message->setWordWrap(true);
    this->ui_.message->setTextFormat(Qt::PlainText);
    this->ui_.message->setTextInteractionFlags(Qt::TextSelectableByMouse);

    const auto makeButton = [](const QString &text, const QString &tooltip) {
        auto *button = new QToolButton;
        button->setText(text);
        button->setToolTip(tooltip);
        // Keep typing in chat after clicking a button
        button->setFocusPolicy(Qt::NoFocus);
        return button;
    };
    this->ui_.list = makeButton("List", "Show or hide the channel list");
    this->ui_.tabs = makeButton("Tabs", "Show or hide your regular chat tabs");
    auto *chat = makeButton("Chat", "Show or hide this stream's chat");
    this->ui_.reload = makeButton("Reload", "Restart this stream");
    this->ui_.stop = makeButton("Stop", "Stop this stream");
    this->ui_.close = makeButton("Close", "Remove this stream");
    this->ui_.mute = makeButton({}, {});
    this->ui_.reload->setEnabled(false);
    this->ui_.stop->setEnabled(false);

    this->ui_.title = new QLabel;
    this->ui_.title->setTextFormat(Qt::PlainText);
    // Long names must not push the buttons out of the pane
    this->ui_.title->setSizePolicy(QSizePolicy::Ignored,
                                   QSizePolicy::Preferred);

    this->ui_.quality = new QComboBox;
    this->ui_.quality->setToolTip("Stream quality");
    this->ui_.quality->setFocusPolicy(Qt::NoFocus);
    this->ui_.quality->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    this->ui_.quality->addItem(DEFAULT_QUALITY, QString{});
    this->ui_.quality->setEnabled(false);

    this->ui_.volume = new QSlider(Qt::Horizontal);
    this->ui_.volume->setRange(0, 100);
    this->ui_.volume->setValue(getSettings()->streamPaneVolume);
    this->ui_.volume->setFixedWidth(80);
    this->ui_.volume->setFocusPolicy(Qt::NoFocus);

    auto *controls = new QHBoxLayout;
    controls->setContentsMargins(4, 4, 4, 4);
    controls->setSpacing(4);
    controls->addWidget(this->ui_.list);
    controls->addWidget(this->ui_.title, 1);
    controls->addWidget(this->ui_.quality);
    controls->addWidget(this->ui_.reload);
    controls->addWidget(this->ui_.stop);
    controls->addWidget(this->ui_.mute);
    controls->addWidget(this->ui_.volume);
    controls->addWidget(chat);
    controls->addWidget(this->ui_.tabs);
    controls->addWidget(this->ui_.close);

    this->ui_.stack = new QStackedLayout;
    this->ui_.stack->addWidget(this->ui_.message);
    this->ui_.stack->addWidget(this->ui_.video);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(this->ui_.stack, 1);
    layout->addLayout(controls);
    this->setMinimumWidth(480);
    this->setMinimumHeight(160);

    QObject::connect(this->ui_.list, &QToolButton::clicked, this,
                     &StreamPane::toggleSidebarRequested);
    QObject::connect(this->ui_.tabs, &QToolButton::clicked, this,
                     &StreamPane::toggleTabsRequested);
    QObject::connect(chat, &QToolButton::clicked, this,
                     &StreamPane::toggleChatRequested);
    QObject::connect(this->ui_.close, &QToolButton::clicked, this,
                     &StreamPane::closeRequested);
    // Only emitted if the user selects an item
    QObject::connect(this->ui_.quality, &QComboBox::activated, this, [this] {
        const auto quality = this->ui_.quality->currentData().toString();
        if (quality != this->quality_)
        {
            this->quality_ = quality;
            this->play(this->channel_);
        }
    });
    QObject::connect(this->ui_.reload, &QToolButton::clicked, this, [this] {
        this->play(this->channel_);
    });
    QObject::connect(this->ui_.stop, &QToolButton::clicked, this,
                     &StreamPane::stop);
    QObject::connect(this->ui_.mute, &QToolButton::clicked, this, [this] {
        this->setMuted(!this->muted_);
        if (!this->muted_)
        {
            this->unmuted();
        }
    });
    QObject::connect(this->ui_.volume, &QSlider::valueChanged, this,
                     [this](int volume) {
                         getSettings()->streamPaneVolume = volume;
                         this->sendCommand({"set_property", "volume", volume});
                         if (this->muted_)
                         {
                             this->setMuted(false);
                             this->unmuted();
                         }
                     });

    this->ipcTimer_->setInterval(250);
    QObject::connect(this->ipcTimer_, &QTimer::timeout, this,
                     &StreamPane::connectToPlayer);
    QObject::connect(this->ipc_, &QLocalSocket::connected, this, [this] {
        this->ipcTimer_->stop();
        // These might have been changed while mpv was starting
        this->sendCommand(
            {"set_property", "volume", this->ui_.volume->value()});
        this->sendCommand({"set_property", "mute", this->muted_});
    });
    QObject::connect(this->ipc_, &QLocalSocket::readyRead, this, [this] {
        // We don't need the replies, but they have to be consumed
        this->ipc_->readAll();
    });

    this->setButtons({.window = true, .close = false});
    this->updateMuted();
}

StreamPane::~StreamPane()
{
    this->ipc_->disconnect(this);
    // The event loop might not run again, so wait for the processes here
    for (auto *process : {this->mpv_.data(), this->streamlink_.data()})
    {
        if (process != nullptr)
        {
            process->disconnect();
            process->kill();
            process->waitForFinished(1000);
        }
    }
}

QString StreamPane::channel() const
{
    return this->channel_;
}

bool StreamPane::isPlaying() const
{
    return !this->mpv_.isNull();
}

bool StreamPane::isMuted() const
{
    return this->muted_;
}

void StreamPane::setMuted(bool muted)
{
    this->muted_ = muted;
    this->sendCommand({"set_property", "mute", muted});
    this->updateMuted();
}

void StreamPane::setButtons(Buttons buttons)
{
    this->ui_.list->setVisible(buttons.window);
    this->ui_.tabs->setVisible(buttons.window);
    this->ui_.close->setVisible(buttons.close);
}

void StreamPane::themeChangedEvent()
{
    BaseWidget::themeChangedEvent();
    this->updateMuted();
}

void StreamPane::updateMuted()
{
    if (this->muted_)
    {
        this->ui_.mute->setIcon(QIcon(":/buttons/volume-muted.svg"));
        this->ui_.mute->setToolTip("Muted. Click to unmute");
        this->ui_.volume->setStyleSheet(MUTED_SLIDER_STYLE);
    }
    else
    {
        this->ui_.mute->setIcon(QIcon(this->theme->isLightTheme()
                                          ? ":/buttons/volume-lightMode.svg"
                                          : ":/buttons/volume-darkMode.svg"));
        this->ui_.mute->setToolTip("Mute");
        this->ui_.volume->setStyleSheet({});
    }
}

void StreamPane::updateQualities()
{
    // [cli][info] Available streams: audio_only, 160p30 (worst), 1080p60 (best)
    static const QRegularExpression availableRegex(
        "Available streams: ([^\\r\\n]+)[\\r\\n]");
    // [cli][info] Opening stream: 1080p60 (hls)
    static const QRegularExpression openingRegex("Opening stream: (\\S+) ");

    const auto available = availableRegex.match(this->log_);
    if (!available.hasMatch())
    {
        return;
    }

    this->ui_.quality->clear();
    this->ui_.quality->addItem(DEFAULT_QUALITY, QString{});
    const auto qualities = available.captured(1).split(", ");
    for (auto it = qualities.rbegin(); it != qualities.rend(); ++it)
    {
        const auto quality = it->section(' ', 0, 0);
        this->ui_.quality->addItem(quality, quality);
    }
    this->ui_.quality->setEnabled(true);

    if (!this->quality_.isEmpty())
    {
        // This might be a lower one if the selected one isn't available
        const auto opening = openingRegex.match(this->log_);
        const auto index = this->ui_.quality->findData(
            opening.hasMatch() ? opening.captured(1) : this->quality_);
        this->ui_.quality->setCurrentIndex(std::max(index, 0));
    }
}

void StreamPane::play(const QString &channelLogin)
{
    if (channelLogin.isEmpty())
    {
        return;
    }

    this->stopProcesses();
    this->channel_ = channelLogin;
    this->log_.clear();
    this->ui_.title->setText(channelLogin);
    this->ui_.reload->setEnabled(true);

    const auto mpvPath = findMpv();
    if (mpvPath.isEmpty())
    {
        this->showMessage(
            "mpv wasn't found.\n\nInstall mpv, then set its full path in "
            "Settings > External tools > Watch layout.");
        return;
    }

    this->ui_.stop->setEnabled(true);
    this->ui_.stack->setCurrentWidget(this->ui_.video);
    this->ipcName_ = makeIpcName();

    this->streamlink_ = new QProcess(this);
    this->mpv_ = new QProcess(this);
    this->streamlink_->setStandardOutputProcess(this->mpv_);

    this->streamlink_->setProgram(getStreamlinkPath());
    this->streamlink_->setArguments(
        getStreamlinkArguments(channelLogin, this->quality_)
        << "--stdout" << "--loglevel" << "info");
    this->mpv_->setProgram(mpvPath);
    this->mpv_->setArguments({
        "--wid=" + QString::number(this->ui_.video->winId()),
        "--input-ipc-server=" + this->ipcName_,
        "--volume=" + QString::number(this->ui_.volume->value()),
        "--mute=" + QString(this->muted_ ? "yes" : "no"),
        "--no-terminal",
        "--idle=no",
        "--keep-open=no",
        "--cache=yes",
        "-",
    });
    // Nobody reads mpv's output
    this->mpv_->setStandardOutputFile(QProcess::nullDevice());
    this->mpv_->setStandardErrorFile(QProcess::nullDevice());

    QObject::connect(
        this->streamlink_, &QProcess::readyReadStandardError, this, [this] {
            this->log_ +=
                QString::fromUtf8(this->streamlink_->readAllStandardError());
            this->updateQualities();
            this->log_ = this->log_.right(MAX_LOG_LENGTH);
        });
    QObject::connect(
        this->streamlink_, &QProcess::errorOccurred, this,
        [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
            {
                this->stopProcesses();
                this->showMessage(
                    "Streamlink couldn't be started.\n\nCheck the path in "
                    "Settings > External tools > Streamlink.");
            }
        });
    QObject::connect(this->mpv_, &QProcess::errorOccurred, this,
                     [this](QProcess::ProcessError error) {
                         if (error == QProcess::FailedToStart)
                         {
                             this->stopProcesses();
                             this->showMessage("mpv couldn't be started.");
                         }
                     });
    // mpv keeps playing what it buffered after Streamlink exits, so the stream
    // has only ended once mpv is done.
    QObject::connect(this->mpv_, &QProcess::finished, this, [this] {
        const auto log = this->log_.trimmed();
        this->stopProcesses();
        this->showMessage("The stream ended or couldn't be played." +
                          (log.isEmpty() ? QString{} : "\n\n" + log));
    });

    qCDebug(chatterinoStreamlink)
        << "Playing" << channelLogin << "in the stream pane";
    this->streamlink_->start();
    this->mpv_->start();
    this->ipcTimer_->start();
}

void StreamPane::stop()
{
    this->stopProcesses();
    this->showMessage("Stopped");
}

void StreamPane::stopProcesses()
{
    this->ipcTimer_->stop();
    this->ipc_->abort();
    // mpv first, so that it doesn't play the rest of its buffer
    dispose(this->mpv_);
    dispose(this->streamlink_);
    this->ui_.stop->setEnabled(false);
}

void StreamPane::showMessage(const QString &message)
{
    this->ui_.message->setText(message);
    this->ui_.stack->setCurrentWidget(this->ui_.message);
}

void StreamPane::connectToPlayer()
{
    if (this->ipc_->state() == QLocalSocket::UnconnectedState)
    {
        this->ipc_->connectToServer(this->ipcName_);
    }
}

void StreamPane::sendCommand(const QJsonArray &command)
{
    if (this->ipc_->state() != QLocalSocket::ConnectedState)
    {
        return;
    }
    this->ipc_->write(QJsonDocument(QJsonObject{{"command", command}})
                          .toJson(QJsonDocument::Compact) +
                      '\n');
}

}  // namespace chatterino
