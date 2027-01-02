// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/StreamPane.hpp"

#include "Application.hpp"
#include "common/QLogging.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "providers/twitch/api/Helix.hpp"
#include "providers/twitch/eventsub/RaidNotifier.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "providers/youtube/YouTube.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "util/Helpers.hpp"
#include "util/StreamLink.hpp"
#include "widgets/helper/HoverLabel.hpp"
#include "widgets/helper/StreamTitleLabel.hpp"

#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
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
#include <QStringBuilder>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <chrono>
#include <vector>

namespace {

using namespace chatterino;

constexpr qsizetype MAX_LOG_LENGTH = 2000;

/// Time until a raid is followed
constexpr std::chrono::milliseconds RAID_DELAY = std::chrono::seconds(10);
/// How long to wait for a raid after the stream ended
constexpr std::chrono::milliseconds RAID_EXPIRY = std::chrono::minutes(10);

const QString DEFAULT_QUALITY = QStringLiteral("Best");

const QString WHEEL_MESSAGE = QStringLiteral("chatterino-wheel");

/// Volume change in percent for one step of the mouse wheel
constexpr int WHEEL_VOLUME_STEP = 5;

/// Indices of STATS
enum class Stat : std::uint8_t {
    Width,
    Height,
    Fps,
    Codec,
    HardwareDecoder,
    VideoBitrate,
    AudioBitrate,
    Buffer,
    TimePos,
    DroppedOutput,
    DroppedDecoder,
    DownloadSpeed,
    Count,
};

/// Properties of mpv
constexpr std::array<const char *, size_t(Stat::Count)> STATS{
    "width",
    "height",
    "estimated-vf-fps",
    "video-format",
    "hwdec-current",
    "video-bitrate",
    "audio-bitrate",
    "demuxer-cache-duration",
    "time-pos",
    "frame-drop-count",
    "decoder-frame-drop-count",
    "cache-speed",
};

/// Requests for stats use their index after this ID
constexpr int STATS_REQUEST = 100;
constexpr int CACHE_TIME_REQUEST = 50;
constexpr int PAUSED_REQUEST = 51;
constexpr int BUFFER_REQUEST = 52;
constexpr int STATS_OVERLAY = 7;

constexpr std::chrono::milliseconds BUFFER_CHECK_INTERVAL =
    std::chrono::seconds(3);
/// Only act if the buffer stays too large for this many checks
constexpr int MAX_LARGE_BUFFER_CHECKS = 3;
/// Seconds that stay buffered after skipping ahead
constexpr int CATCH_UP_BUFFER = 8;
/// Reload if skipping ahead didn't help for this long
constexpr std::chrono::milliseconds CATCH_UP_GRACE = std::chrono::minutes(1);
/// Don't reload more often than this
constexpr std::chrono::milliseconds RELOAD_COOLDOWN = std::chrono::minutes(5);

constexpr size_t MAX_BROADCAST_OFFSETS = 5;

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

/// Panes of all windows
std::vector<StreamPane *> &allPanes()
{
    static std::vector<StreamPane *> panes;
    return panes;
}

}  // namespace

namespace chatterino {

StreamPane::StreamPane(QWidget *parent)
    : BaseWidget(parent)
    , ipc_(new QLocalSocket(this))
    , ipcTimer_(new QTimer(this))
    , infoTimer_(new QTimer(this))
    , raidTimer_(new QTimer(this))
    , raidExpiryTimer_(new QTimer(this))
    , statsTimer_(new QTimer(this))
    , segmentTimer_(new QTimer(this))
    , bufferTimer_(new QTimer(this))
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
    this->ui_.openBrowser =
        makeButton("Open in browser", "Open this channel's website");
    this->ui_.openBrowser->hide();
    QObject::connect(
        this->ui_.openBrowser, &QToolButton::clicked, this, [this] {
            QDesktopServices::openUrl(
                QUrl(youtube::isYouTube(this->channel_)
                         ? youtube::url(this->channel_)
                         : "https://www.twitch.tv/" + this->channel_));
        });
    this->ui_.list = makeButton("List", "Show or hide the channel list");
    this->ui_.tabs = makeButton("Tabs", "Show or hide your regular chat tabs");
    this->ui_.newWindow =
        makeButton("New window", "Open another window to watch streams");
    this->ui_.chat = makeButton("Chat", "Show or hide this stream's chat");
    this->ui_.pop = makeButton({}, {});
    this->ui_.onTop = makeButton("On top", "Keep this window above others");
    this->ui_.onTop->setCheckable(true);
    // The pressed state is hard to see with some styles
    const auto updateOnTop = [button = this->ui_.onTop](bool onTop) {
        button->setText(onTop ? "On top: yes" : "On top: no");
    };
    QObject::connect(this->ui_.onTop, &QToolButton::toggled, this, updateOnTop);
    this->ui_.onTop->setChecked(getSettings()->streamPopoutOnTop);
    updateOnTop(this->ui_.onTop->isChecked());
    this->ui_.stay = makeButton("Stay", {});
    this->ui_.stay->hide();
    QObject::connect(this->ui_.stay, &QToolButton::clicked, this, [this] {
        this->cancelRaid();
        this->sendCommand({"show-text", "Staying on this channel", 2000});
    });
    this->ui_.stats =
        makeButton("Stats", "Show or hide buffer, delay and quality");
    this->ui_.stats->setCheckable(true);
    this->ui_.stats->setChecked(getSettings()->streamStats);
    QObject::connect(this->ui_.stats, &QToolButton::clicked, this,
                     [this](bool checked) {
                         getSettings()->streamStats = checked;
                         this->setStatsVisible(checked);
                     });
    this->segmentTimer_->setSingleShot(true);
    this->segmentTimer_->setInterval(400);
    QObject::connect(this->segmentTimer_, &QTimer::timeout, this, [this] {
        this->sendCommand({"get_property", "demuxer-cache-time"},
                          CACHE_TIME_REQUEST);
    });
    this->bufferTimer_->setInterval(BUFFER_CHECK_INTERVAL);
    QObject::connect(this->bufferTimer_, &QTimer::timeout, this, [this] {
        this->sendCommand({"get_property", "pause"}, PAUSED_REQUEST);
        this->sendCommand({"get_property", "demuxer-cache-duration"},
                          BUFFER_REQUEST);
    });
    this->statsTimer_->setInterval(1000);
    QObject::connect(this->statsTimer_, &QTimer::timeout, this,
                     &StreamPane::requestStats);
    this->ui_.reload = makeButton({}, "Reload stream");
    this->ui_.stop = makeButton({}, "Stop stream");
    this->ui_.close = makeButton("Close", "Close this stream");
    this->ui_.mute = makeButton({}, {});
    this->ui_.reload->setEnabled(false);
    this->ui_.stop->setEnabled(false);

    this->ui_.title = new StreamTitleLabel;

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
    this->ui_.volume->setToolTip("Volume");

    auto *controls = new QHBoxLayout;
    controls->setContentsMargins(4, 4, 4, 4);
    controls->setSpacing(4);
    controls->addWidget(this->ui_.list);
    controls->addWidget(this->ui_.title, 1);
    controls->addWidget(this->ui_.stay);
    controls->addWidget(this->ui_.quality);
    controls->addWidget(this->ui_.stats);
    controls->addWidget(this->ui_.reload);
    controls->addWidget(this->ui_.stop);
    controls->addWidget(this->ui_.mute);
    controls->addWidget(this->ui_.volume);
    controls->addWidget(this->ui_.chat);
    controls->addWidget(this->ui_.onTop);
    controls->addWidget(this->ui_.pop);
    controls->addWidget(this->ui_.tabs);
    controls->addWidget(this->ui_.newWindow);
    controls->addWidget(this->ui_.close);

    this->ui_.stack = new QStackedLayout;
    this->ui_.messagePage = new QWidget;
    auto *messageLayout = new QVBoxLayout(this->ui_.messagePage);
    messageLayout->addStretch(1);
    messageLayout->addWidget(this->ui_.message);
    messageLayout->addWidget(this->ui_.openBrowser, 0, Qt::AlignHCenter);
    messageLayout->addStretch(1);
    this->ui_.stack->addWidget(this->ui_.messagePage);
    this->ui_.stack->addWidget(this->ui_.video);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(this->ui_.stack, 1);
    layout->addLayout(controls);
    this->setMinimumWidth(660);
    this->setMinimumHeight(160);

    QObject::connect(this->ui_.list, &QToolButton::clicked, this,
                     &StreamPane::toggleSidebarRequested);
    QObject::connect(this->ui_.tabs, &QToolButton::clicked, this,
                     &StreamPane::toggleTabsRequested);
    QObject::connect(this->ui_.chat, &QToolButton::clicked, this,
                     &StreamPane::toggleChatRequested);
    // The button might be moved to another window while handling this
    QObject::connect(this->ui_.pop, &QToolButton::clicked, this,
                     &StreamPane::popRequested, Qt::QueuedConnection);
    QObject::connect(this->ui_.onTop, &QToolButton::toggled, this,
                     &StreamPane::onTopToggled);
    QObject::connect(this->ui_.newWindow, &QToolButton::clicked, this,
                     &StreamPane::newWindowRequested);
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
    this->ui_.mute->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(this->ui_.mute, &QWidget::customContextMenuRequested, this,
                     &StreamPane::listenOnly);
    QObject::connect(this->ui_.mute, &QToolButton::clicked, this, [this] {
        this->setMuted(!this->muted_);
    });
    QObject::connect(this->ui_.volume, &QSlider::valueChanged, this,
                     [this](int volume) {
                         getSettings()->streamPaneVolume = volume;
                         this->sendCommand({"set_property", "volume", volume});
                         if (this->muted_ && !this->scrollingVolume_)
                         {
                             this->setMuted(false);
                         }
                     });

    this->raidTimer_->setSingleShot(true);
    this->raidTimer_->setInterval(RAID_DELAY);
    QObject::connect(this->raidTimer_, &QTimer::timeout, this,
                     &StreamPane::followRaid);
    this->raidExpiryTimer_->setSingleShot(true);
    this->raidExpiryTimer_->setInterval(RAID_EXPIRY);
    QObject::connect(this->raidExpiryTimer_, &QTimer::timeout, this, [this] {
        this->raidSubscription_.reset();
    });
    QObject::connect(&eventsub::RaidNotifier::instance(),
                     &eventsub::RaidNotifier::raided, this,
                     &StreamPane::onRaid);

    this->infoTimer_->setInterval(std::chrono::minutes(1));
    QObject::connect(this->infoTimer_, &QTimer::timeout, this, [this] {
        this->updateTitle();
        this->loadStreamInfo();
    });

    this->ipcTimer_->setInterval(250);
    QObject::connect(this->ipcTimer_, &QTimer::timeout, this,
                     &StreamPane::connectToPlayer);
    QObject::connect(this->ipc_, &QLocalSocket::connected, this, [this] {
        this->ipcTimer_->stop();
        // Depending on the platform, either mpv or we get wheel events above
        // the video. Let mpv forward them.
        this->sendCommand({"keybind", "WHEEL_UP",
                           "script-message " + WHEEL_MESSAGE + " 120"});
        this->sendCommand({"keybind", "WHEEL_DOWN",
                           "script-message " + WHEEL_MESSAGE + " -120"});
        // These might have been changed while mpv was starting
        this->sendCommand(
            {"set_property", "volume", this->ui_.volume->value()});
        this->sendCommand({"set_property", "mute", this->muted_});
        this->setStatsVisible(this->ui_.stats->isChecked());
        this->bufferTimer_->start();
    });
    QObject::connect(this->ipc_, &QLocalSocket::readyRead, this,
                     &StreamPane::readPlayerMessages);
    // These would change their own value instead. Changing the quality by
    // accident would restart the stream.
    this->ui_.quality->installEventFilter(this);
    this->ui_.volume->installEventFilter(this);

    auto *hoverLabel = new HoverLabel(this);
    for (auto *button : this->findChildren<QToolButton *>())
    {
        hoverLabel->install(button);
    }
    hoverLabel->install(this->ui_.quality);
    hoverLabel->install(this->ui_.volume);

    this->setButtons(
        {.window = true, .tabs = false, .close = false, .popped = false});
    this->updateIcons();
    allPanes().push_back(this);
}

StreamPane::~StreamPane()
{
    std::erase(allPanes(), this);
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

QString StreamPane::displayName() const
{
    if (!youtube::isYouTube(this->channel_))
    {
        return this->channel_;
    }
    return this->channelName_.isEmpty() ? youtube::fallbackName(this->channel_)
                                        : this->channelName_;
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

void StreamPane::listenOnly()
{
    for (auto *pane : allPanes())
    {
        pane->setMuted(pane != this);
    }
}

void StreamPane::windowChanged()
{
    // mpv can't be moved to a different window while it's running
    if (this->isPlaying() && this->ui_.video->winId() != this->playerWindow_)
    {
        this->play(this->channel_);
    }
}

void StreamPane::setButtons(Buttons buttons)
{
    this->ui_.chat->setVisible(!buttons.popped);
    this->ui_.onTop->setVisible(buttons.popped);
    this->ui_.pop->setText(buttons.popped ? "Pop in" : "Pop out");
    this->ui_.pop->setToolTip(buttons.popped
                                  ? "Move the video back to its chat"
                                  : "Move the video to its own window");
    this->ui_.list->setVisible(buttons.window);
    this->ui_.newWindow->setVisible(buttons.window);
    this->ui_.tabs->setVisible(buttons.tabs);
    this->ui_.close->setVisible(buttons.close);
}

void StreamPane::wheelEvent(QWheelEvent *event)
{
    this->scrollVolume(event->angleDelta().y());
    event->accept();
}

bool StreamPane::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::Wheel)
    {
        this->wheelEvent(static_cast<QWheelEvent *>(event));
        return true;
    }
    return BaseWidget::eventFilter(object, event);
}

void StreamPane::scrollVolume(int angleDelta)
{
    this->wheelDelta_ += angleDelta;
    const int steps = this->wheelDelta_ / QWheelEvent::DefaultDeltasPerStep;
    if (steps == 0)
    {
        return;
    }
    this->wheelDelta_ -= steps * QWheelEvent::DefaultDeltasPerStep;

    // Don't unmute the stream, because that would mute the one the user is
    // listening to
    this->scrollingVolume_ = true;
    this->ui_.volume->setValue(this->ui_.volume->value() +
                               steps * WHEEL_VOLUME_STEP);
    this->scrollingVolume_ = false;
    this->sendCommand({"show-text",
                       QStringLiteral("Volume: %1%%2")
                           .arg(this->ui_.volume->value())
                           .arg(this->muted_ ? " (muted)" : ""),
                       1000});
}

void StreamPane::readPlayerMessages()
{
    while (this->ipc_->canReadLine())
    {
        const auto message =
            QJsonDocument::fromJson(this->ipc_->readLine()).object();
        const auto requestID = message["request_id"].toInt();
        if (requestID == CACHE_TIME_REQUEST && message["data"].isDouble())
        {
            this->broadcastOffsets_.push_back(this->segmentEnd_ -
                                              message["data"].toDouble());
            if (this->broadcastOffsets_.size() > MAX_BROADCAST_OFFSETS)
            {
                this->broadcastOffsets_.pop_front();
            }
            continue;
        }
        if (requestID == PAUSED_REQUEST)
        {
            const bool paused = message["data"].toBool();
            if (this->paused_ && !paused)
            {
                // The buffer is large because of the pause
                this->skippedAhead_ = false;
            }
            this->paused_ = paused;
            continue;
        }
        if (requestID == BUFFER_REQUEST)
        {
            this->checkBuffer(message["data"].toDouble());
            continue;
        }
        if (requestID >= STATS_REQUEST)
        {
            this->stats_.append(message["data"]);
            if (this->stats_.size() == qsizetype(STATS.size()))
            {
                this->showStats();
            }
            continue;
        }
        if (message["event"].toString() != "client-message")
        {
            continue;
        }
        const auto args = message["args"].toArray();
        if (args.at(0).toString() == WHEEL_MESSAGE)
        {
            this->scrollVolume(args.at(1).toString().toInt());
        }
    }
}

void StreamPane::readStreamlinkLog(bool finished)
{
    static const QByteArray segmentPrefix = "[chatterino][info] segment-end ";

    if (!this->streamlink_.isNull())
    {
        this->logLine_ += this->streamlink_->readAllStandardError();
    }
    if (finished && !this->logLine_.isEmpty())
    {
        this->logLine_ += '\n';
    }

    bool changed = false;
    qsizetype end = -1;
    while ((end = this->logLine_.indexOf('\n')) >= 0)
    {
        const auto line = this->logLine_.left(end + 1);
        this->logLine_.remove(0, end + 1);
        if (line.startsWith(segmentPrefix))
        {
            this->segmentEnd_ =
                line.mid(segmentPrefix.size()).trimmed().toDouble();
            // If there are multiple segments, only the last one is measured
            this->segmentTimer_->start();
        }
        else if (!line.contains("StreamlinkPlugins"))
        {
            // Streamlink warns that our plugin doesn't add any websites
            this->log_ += QString::fromUtf8(line);
            changed = true;
        }
    }
    if (changed)
    {
        this->updateQualities();
        this->log_ = this->log_.right(MAX_LOG_LENGTH);
    }
}

void StreamPane::checkBuffer(double seconds)
{
    const int limit = getSettings()->maxStreamBuffer;
    // The buffer is supposed to grow while the user paused the stream
    if (limit <= 0 || this->paused_ ||
        seconds < std::max(limit, CATCH_UP_BUFFER + 2))
    {
        this->largeBufferChecks_ = 0;
        return;
    }
    ++this->largeBufferChecks_;
    if (this->largeBufferChecks_ < MAX_LARGE_BUFFER_CHECKS)
    {
        return;
    }
    this->largeBufferChecks_ = 0;

    const bool justCaughtUp =
        this->lastCatchUp_.isValid() &&
        !this->lastCatchUp_.hasExpired(CATCH_UP_GRACE.count());
    if (!this->skippedAhead_ || !justCaughtUp)
    {
        // Everything is downloaded already, so this is instant and doesn't
        // cause new ads unlike reloading
        this->skippedAhead_ = true;
        this->lastCatchUp_.start();
        this->sendCommand({"seek", seconds - CATCH_UP_BUFFER, "relative"});
        this->sendCommand({"show-text", "Skipped ahead to live", 3000});
        return;
    }

    if (this->lastReload_.isValid() &&
        !this->lastReload_.hasExpired(RELOAD_COOLDOWN.count()))
    {
        return;
    }
    this->lastReload_.start();
    qCDebug(chatterinoStreamlink)
        << "Reloading" << this->channel_ << "because of its buffer" << seconds;
    // This is called while reading from the socket that's closed by this
    QTimer::singleShot(0, this, [this, channel = this->channel_] {
        if (this->isPlaying() && this->channel_ == channel)
        {
            this->play(channel);
        }
    });
}

QString StreamPane::raidStatus() const
{
    if (!getSettings()->followRaids)
    {
        return "off";
    }
    if (this->raidSubscription_ == nullptr)
    {
        return getApp()->getAccounts()->twitch.getCurrent()->isAnon()
                   ? "log in to Twitch to get them"
                   : "connecting";
    }
    return eventsub::RaidNotifier::instance().status(this->raidSourceID_);
}

void StreamPane::setStatsVisible(bool visible)
{
    if (visible)
    {
        this->statsTimer_->start();
        this->requestStats();
        return;
    }
    this->statsTimer_->stop();
    this->sendMessage({{"command", QJsonObject{
                                       {"name", "osd-overlay"},
                                       {"id", STATS_OVERLAY},
                                       {"format", "none"},
                                       {"data", ""},
                                   }}});
}

void StreamPane::requestStats()
{
    // Responses have the same order
    this->stats_ = {};
    for (size_t i = 0; i < STATS.size(); ++i)
    {
        this->sendCommand({"get_property", STATS.at(i)},
                          STATS_REQUEST + int(i));
    }
}

void StreamPane::showStats()
{
    if (!this->statsTimer_->isActive())
    {
        return;
    }

    const auto get = [this](Stat stat) {
        return this->stats_.at(qsizetype(stat));
    };
    const auto number = [&](Stat stat, double factor, int decimals,
                            const QString &unit) {
        const auto value = get(stat);
        return value.isDouble()
                   ? QString::number(value.toDouble() * factor, 'f', decimals) %
                         unit
                   : QString("-");
    };

    QString delay = "-";
    if (!this->broadcastOffsets_.empty() && get(Stat::TimePos).isDouble())
    {
        // Use the median, since single measurements might be off
        auto offsets = this->broadcastOffsets_;
        std::ranges::sort(offsets);
        const auto position =
            offsets[offsets.size() / 2] + get(Stat::TimePos).toDouble();
        const auto now = double(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
        delay = QString::number(std::max(now - position, 0.0), 'f', 1) % u" s";
    }

    const auto decoder = get(Stat::HardwareDecoder).toString();
    const int dropped =
        get(Stat::DroppedOutput).toInt() + get(Stat::DroppedDecoder).toInt();
    QStringList lines{
        u"Delay to live: " % delay,
        u"Buffer: " % number(Stat::Buffer, 1, 1, " s"),
        u"Video: " % QString::number(get(Stat::Width).toInt()) % u'x' %
            QString::number(get(Stat::Height).toInt()) % u", " %
            number(Stat::Fps, 1, 0, " fps") % u", " %
            get(Stat::Codec).toString(),
        u"Bitrate: " % number(Stat::VideoBitrate, 1e-6, 1, " Mbps") %
            u" video, " % number(Stat::AudioBitrate, 1e-3, 0, " kbps") %
            u" audio",
        u"Download: " % number(Stat::DownloadSpeed, 8e-6, 1, " Mbps"),
        u"Dropped frames: " % QString::number(dropped),
        u"Decoder: " % (decoder.isEmpty() || decoder == "no"
                            ? QString("CPU")
                            : u"GPU (" % decoder % u')'),
    };
    if (!youtube::isYouTube(this->channel_))
    {
        // Might contain an error by Twitch. Braces are used for formatting.
        lines.append(u"Raid alerts: " %
                     this->raidStatus().remove('{').remove('}').remove('\\'));
    }
    // Top left with an outline
    const QString data = R"({\an7\pos(14,12)\fs22\bord2\shad0\3c&H000000&})" %
                         lines.join(R"(\N)");
    this->sendMessage({{"command", QJsonObject{
                                       {"name", "osd-overlay"},
                                       {"id", STATS_OVERLAY},
                                       {"format", "ass-events"},
                                       {"data", data},
                                       {"res_x", 0},
                                       {"res_y", 720},
                                   }}});
}

void StreamPane::themeChangedEvent()
{
    BaseWidget::themeChangedEvent();
    this->updateIcons();
}

void StreamPane::updateTitle()
{
    this->ui_.title->setStream(this->displayName(), this->streamTitle_,
                               formatStreamUptime(this->streamStartedAt_));
}

void StreamPane::loadStreamInfo()
{
    if (youtube::isYouTube(this->channel_))
    {
        const auto update = [this, channel = this->channel_](
                                const QString &title,
                                const QString &channelName,
                                const QString &startedAt) {
            if (this->channel_ != channel)
            {
                return;
            }
            const bool isNewName = this->channelName_ != channelName;
            this->streamTitle_ = title;
            this->channelName_ = channelName;
            this->streamStartedAt_ = startedAt;
            this->updateTitle();
            if (isNewName)
            {
                this->channelChanged(this->displayName());
            }
        };
        const auto video = youtube::videoID(this->channel_);
        // These rarely change, so don't request them every minute
        if (video.isEmpty() || !this->streamTitle_.isEmpty())
        {
            return;
        }
        if (youtube::hasApiKey())
        {
            youtube::fetchVideos(
                {video}, this,
                [update](const auto &videos) {
                    if (!videos.empty())
                    {
                        update(videos.front().title, videos.front().channelName,
                               videos.front().startedAt);
                    }
                },
                [](const QString & /*error*/) {});
        }
        else
        {
            youtube::fetchTitle(
                this->channel_, this,
                [update](const QString &title, const QString &channelName) {
                    update(title, channelName, {});
                });
        }
        return;
    }

    QPointer self(this);
    getHelix()->fetchStreams(
        {}, {this->channel_},
        [self, channel = this->channel_](const auto &streams) {
            if (self == nullptr || self->channel_ != channel || streams.empty())
            {
                return;
            }
            self->streamTitle_ = streams.front().title;
            self->streamStartedAt_ = streams.front().startedAt;
            self->updateTitle();

            const auto userID = streams.front().userId;
            if (self->raidSubscription_ == nullptr ||
                self->raidSourceID_ != userID)
            {
                self->raidSourceID_ = userID;
                self->raidSubscription_ = eventsub::subscribeToRaids(userID);
            }
        },
        [] {
            // Keep the previous title. We'll try again in a minute.
        },
        [] {});
}

void StreamPane::onRaid(const QString &fromUserID, const QString &toLogin,
                        const QString &toName)
{
    if (this->raidSubscription_ == nullptr ||
        fromUserID != this->raidSourceID_ || toLogin == this->raidTarget_ ||
        !getSettings()->followRaids)
    {
        return;
    }

    this->raidTarget_ = toLogin;
    if (!this->isPlaying())
    {
        this->followRaid();
        return;
    }

    // The video is behind the live broadcast, so let the user see the end
    const auto seconds =
        std::chrono::duration_cast<std::chrono::seconds>(RAID_DELAY).count();
    this->sendCommand({"show-text",
                       QStringLiteral("Raiding %1 in %2 seconds")
                           .arg(toName.isEmpty() ? toLogin : toName)
                           .arg(seconds),
                       int(RAID_DELAY.count())});
    this->ui_.stay->setToolTip("Don't follow the raid to " + toLogin);
    this->ui_.stay->show();
    this->raidTimer_->start();
}

void StreamPane::followRaid()
{
    const auto target = this->raidTarget_;
    this->cancelRaid();
    if (!target.isEmpty())
    {
        this->raidFollowed(target);
    }
}

void StreamPane::cancelRaid()
{
    this->raidTimer_->stop();
    this->raidTarget_.clear();
    this->ui_.stay->hide();
}

void StreamPane::updateIcons()
{
    const QString suffix =
        this->theme->isLightTheme() ? "-lightMode.svg" : "-darkMode.svg";
    this->ui_.reload->setIcon(QIcon(":/buttons/stream-reload" + suffix));
    this->ui_.stop->setIcon(QIcon(":/buttons/stream-stop" + suffix));
    this->updateMuted();
}

void StreamPane::updateMuted()
{
    if (this->muted_)
    {
        this->ui_.mute->setIcon(QIcon(":/buttons/volume-muted.svg"));
        this->ui_.mute->setToolTip(
            "Unmute stream\nRight-click: only hear this stream");
        this->ui_.volume->setStyleSheet(MUTED_SLIDER_STYLE);
    }
    else
    {
        this->ui_.mute->setIcon(QIcon(this->theme->isLightTheme()
                                          ? ":/buttons/volume-lightMode.svg"
                                          : ":/buttons/volume-darkMode.svg"));
        this->ui_.mute->setToolTip(
            "Mute stream\nRight-click: only hear this stream");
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

    const auto opening = openingRegex.match(this->log_);
    if (this->quality_.isEmpty())
    {
        if (opening.hasMatch())
        {
            this->ui_.quality->setItemText(
                0, DEFAULT_QUALITY % u" (" % opening.captured(1) % u')');
        }
    }
    else
    {
        // This might be a lower one if the selected one isn't available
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
    this->cancelRaid();
    this->raidExpiryTimer_->stop();
    const bool isFirst = this->channel_.isEmpty();
    const bool isOtherChannel = this->channel_ != channelLogin;
    this->channel_ = channelLogin;
    this->log_.clear();
    this->logLine_.clear();
    this->broadcastOffsets_.clear();
    this->paused_ = false;
    this->largeBufferChecks_ = 0;
    this->skippedAhead_ = false;
    if (isOtherChannel)
    {
        this->channelName_.clear();
        this->streamTitle_.clear();
        this->streamStartedAt_.clear();
        this->raidSubscription_.reset();
        this->raidSourceID_.clear();
        this->lastReload_.invalidate();
    }
    this->channelChanged(this->displayName());
    this->updateTitle();
    this->loadStreamInfo();
    this->infoTimer_->start();
    this->ui_.reload->setEnabled(true);

    // Start muted if the user is already listening to something else
    const bool otherHasAudio =
        isFirst && std::ranges::any_of(allPanes(), [this](const auto *pane) {
            return pane != this && pane->isPlaying() && !pane->isMuted();
        });
    if (otherHasAudio)
    {
        this->setMuted(true);
    }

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
    this->playerWindow_ = this->ui_.video->winId();

    this->streamlink_ = new QProcess(this);
    this->mpv_ = new QProcess(this);
    this->streamlink_->setStandardOutputProcess(this->mpv_);

    this->streamlink_->setProgram(getStreamlinkPath());
    auto arguments = getStreamlinkArguments(channelLogin, this->quality_)
                     << "--stdout" << "--loglevel" << "info";
    const auto plugins = getStreamlinkPluginDirectory();
    if (!plugins.isEmpty())
    {
        arguments << "--plugin-dir" << plugins;
    }
    this->streamlink_->setArguments(arguments);
    this->mpv_->setProgram(mpvPath);
    this->mpv_->setArguments({
        "--wid=" + QString::number(this->playerWindow_),
        "--input-ipc-server=" + this->ipcName_,
        "--volume=" + QString::number(this->ui_.volume->value()),
        "--mute=" + QString(this->muted_ ? "yes" : "no"),
        "--no-terminal",
        "--idle=no",
        "--keep-open=no",
        "--cache=yes",
        "--hwdec=auto-safe",
        "-",
    });
    // Nobody reads mpv's output
    this->mpv_->setStandardOutputFile(QProcess::nullDevice());
    this->mpv_->setStandardErrorFile(QProcess::nullDevice());

    QObject::connect(this->streamlink_, &QProcess::readyReadStandardError, this,
                     [this] {
                         this->readStreamlinkLog(false);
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
        this->readStreamlinkLog(true);
        const auto log = this->log_.trimmed();
        this->stopProcesses();
        if (!this->raidTarget_.isEmpty())
        {
            // No need to wait for the rest of the countdown
            this->followRaid();
            return;
        }
        if (log.contains("no_cdm_specified") ||
            log.contains("DRM", Qt::CaseInsensitive))
        {
            this->showMessage(
                "This stream is copy-protected (DRM), so it only plays in a "
                "browser.",
                true);
            return;
        }
        if (youtube::isYouTube(this->channel_) && log.contains("VOD"))
        {
            this->showMessage(
                "This isn't live right now. Only live videos can be played "
                "here.",
                true);
            return;
        }
        if (getSettings()->followRaids && this->raidSubscription_ != nullptr &&
            !log.contains("error:"))
        {
            // Sometimes, the stream ends before the raid
            this->raidExpiryTimer_->start();
            const auto status = this->raidStatus();
            this->showMessage(
                status == eventsub::RaidNotifier::STATUS_ON
                    ? "The stream ended.\n\nIf " + this->channel_ +
                          " raids someone, this will follow the raid."
                    : "The stream ended.\n\nRaids can't be followed right "
                      "now. Raid alerts: " +
                          status,
                true);
            return;
        }
        this->showMessage("The stream ended or couldn't be played." +
                              (log.isEmpty() ? QString{} : "\n\n" + log),
                          true);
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
    this->cancelRaid();
    this->raidExpiryTimer_->stop();
    this->raidSubscription_.reset();
    this->showMessage("Stopped");
}

void StreamPane::stopProcesses()
{
    this->ipcTimer_->stop();
    this->infoTimer_->stop();
    this->statsTimer_->stop();
    this->segmentTimer_->stop();
    this->bufferTimer_->stop();
    this->ipc_->abort();
    // mpv first, so that it doesn't play the rest of its buffer
    dispose(this->mpv_);
    dispose(this->streamlink_);
    this->ui_.stop->setEnabled(false);
}

void StreamPane::showMessage(const QString &message, bool showBrowserButton)
{
    this->ui_.openBrowser->setVisible(showBrowserButton);
    this->ui_.message->setText(message);
    this->ui_.stack->setCurrentWidget(this->ui_.messagePage);
}

void StreamPane::connectToPlayer()
{
    if (this->ipc_->state() == QLocalSocket::UnconnectedState)
    {
        this->ipc_->connectToServer(this->ipcName_);
    }
}

void StreamPane::sendCommand(const QJsonArray &command, int requestID)
{
    this->sendMessage({{"command", command}, {"request_id", requestID}});
}

void StreamPane::sendMessage(const QJsonObject &message)
{
    if (this->ipc_->state() != QLocalSocket::ConnectedState)
    {
        return;
    }
    this->ipc_->write(QJsonDocument(message).toJson(QJsonDocument::Compact) +
                      '\n');
}

}  // namespace chatterino
