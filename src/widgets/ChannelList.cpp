// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/ChannelList.hpp"

#include "Application.hpp"
#include "common/Common.hpp"
#include "controllers/accounts/AccountController.hpp"
#include "controllers/notifications/AlertCenter.hpp"
#include "providers/twitch/TwitchAccount.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "providers/youtube/YouTube.hpp"
#include "singletons/Settings.hpp"
#include "util/Clipboard.hpp"
#include "util/CustomPlayer.hpp"
#include "util/Helpers.hpp"
#include "util/IncognitoBrowser.hpp"
#include "util/StreamLink.hpp"
#include "widgets/helper/AvatarLoader.hpp"
#include "widgets/Notebook.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/splits/SplitContainer.hpp"
#include "widgets/StreamDropOverlay.hpp"
#include "widgets/StreamWindow.hpp"
#include "widgets/WatchView.hpp"
#include "widgets/Window.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDrag>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <vector>

namespace chatterino {

namespace watchlist {

QStringList get()
{
    return getSettings()->watchlist.getValue().split(',', Qt::SkipEmptyParts);
}

void add(const QString &login)
{
    auto logins = get();
    if (!logins.contains(login, Qt::CaseInsensitive))
    {
        logins.append(login.toLower());
        getSettings()->watchlist = logins.join(',');
    }
}

void remove(const QString &login)
{
    auto logins = get();
    if (logins.removeAll(login.toLower()) > 0)
    {
        getSettings()->watchlist = logins.join(',');
    }
}

}  // namespace watchlist

namespace {

constexpr auto CHANNEL_LOGIN_ROLE = Qt::UserRole;
constexpr auto SORT_ROLE = Qt::UserRole + 1;
constexpr auto LIVE_ROLE = Qt::UserRole + 2;
/// Text in the second line of an item
constexpr auto SECONDARY_ROLE = Qt::UserRole + 3;

// Opening the same stream again within this time is ignored
constexpr qint64 WATCH_DEBOUNCE_MS = 2000;

constexpr std::chrono::milliseconds SEARCH_DELAY{400};

constexpr int AVATAR_SIZE = 24;

// Limit by Twitch
constexpr qsizetype MAX_LOGINS_PER_REQUEST = 100;

constexpr size_t DISCOVER_CATEGORIES = 5;
constexpr int DISCOVER_STREAMS_PER_CATEGORY = 20;

enum class Column : std::uint8_t {
    Channel,
    Viewers,
    Uptime,
    Category,
    Title,
    Count,
};

constexpr std::array SEARCH_COLUMNS{int(Column::Channel), int(Column::Category),
                                    int(Column::Title)};

std::vector<HelixStream> allStreams(const std::map<QString, HelixStream> &map)
{
    std::vector<HelixStream> streams;
    streams.reserve(map.size());
    for (const auto &[login, stream] : map)
    {
        streams.push_back(stream);
    }
    return streams;
}

/// @param key Identifies the row in the list
HelixStream fromYouTube(const youtube::Video &video, const QString &key)
{
    HelixStream stream;
    stream.id = video.id;
    stream.userId = video.channelID;
    stream.userLogin = key;
    stream.userName = video.channelName;
    // There's no category, so show the title in the second line
    stream.gameName = video.title;
    stream.title = video.title;
    stream.viewerCount = video.viewers;
    stream.startedAt = video.startedAt;
    return stream;
}

const QString YOUTUBE_CHANNEL = QStringLiteral("youtube:channel/");

/// Short form for the narrow sidebar, e.g. "1.2K"
QString formatViewers(int viewers)
{
    if (viewers < 1000)
    {
        return QString::number(viewers);
    }
    // Whole numbers don't need a decimal place
    const int decimals = viewers < 100'000 && viewers % 1000 >= 50 ? 1 : 0;
    return QLocale().toString(viewers / 1000.0, 'f', decimals) + 'K';
}

}  // namespace

/// Draws items with two lines and an optional icon, e.g. the channel's avatar, its
/// name and below that its category
class ChannelDelegate final : public QStyledItemDelegate
{
public:
    explicit ChannelDelegate(QObject *parent)
        : QStyledItemDelegate(parent)
    {
    }

    /// Font for the second line
    void setSecondaryFont(const QFont &font)
    {
        this->secondaryFont = font;
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt(option);
        this->initStyleOption(&opt, index);

        // Let the style draw the background and the selection
        const auto name = opt.text;
        const auto avatar = opt.icon;
        opt.text.clear();
        opt.icon = {};
        const auto *style = opt.widget->style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

        painter->save();

        constexpr int margin = 4;
        auto rect = opt.rect.adjusted(margin, 0, -margin, 0);
        if (!avatar.isNull())
        {
            const QRect avatarRect(
                QPoint(rect.left(),
                       rect.center().y() - opt.decorationSize.height() / 2),
                opt.decorationSize);
            avatar.paint(painter, avatarRect);
            rect.setLeft(avatarRect.right() + 2 * margin);
        }

        const bool selected = opt.state.testFlag(QStyle::State_Selected);
        const auto color = opt.palette.color(
            selected ? QPalette::HighlightedText : QPalette::Text);

        const QFontMetrics nameMetrics(opt.font);
        const QFontMetrics secondaryMetrics(this->secondaryFont);
        const int height = nameMetrics.height() + secondaryMetrics.height();
        const int top = rect.center().y() - height / 2;

        painter->setPen(color);
        painter->setFont(opt.font);
        painter->drawText(
            QRect(rect.left(), top, rect.width(), nameMetrics.height()),
            Qt::AlignLeft | Qt::AlignVCenter,
            nameMetrics.elidedText(name, Qt::ElideRight, rect.width()));

        const auto secondary =
            secondaryMetrics.elidedText(index.data(SECONDARY_ROLE).toString(),
                                        Qt::ElideRight, rect.width());

        // Mix the color with the background instead of using a translucent one,
        // since translucent text isn't as sharp
        const auto background =
            opt.palette.color(selected ? QPalette::Highlight : QPalette::Base);
        const auto mix = [](int foreground, int background) {
            return (foreground * 3 + background) / 4;
        };
        painter->setPen(QColor(mix(color.red(), background.red()),
                               mix(color.green(), background.green()),
                               mix(color.blue(), background.blue())));
        painter->setFont(this->secondaryFont);
        painter->drawText(QRect(rect.left(), top + nameMetrics.height(),
                                rect.width(), secondaryMetrics.height()),
                          Qt::AlignLeft | Qt::AlignVCenter, secondary);

        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option,
                   const QModelIndex &index) const override
    {
        auto size = QStyledItemDelegate::sizeHint(option, index);
        const auto secondaryWidth =
            QFontMetrics(this->secondaryFont)
                .horizontalAdvance(index.data(SECONDARY_ROLE).toString());
        size.setWidth(std::max(size.width(), secondaryWidth + 12));
        return size;
    }

private:
    QFont secondaryFont;
};

class ChannelListFilterModel final : public QSortFilterProxyModel
{
public:
    explicit ChannelListFilterModel(QObject *parent)
        : QSortFilterProxyModel(parent)
    {
    }

    void setQuery(const QString &query)
    {
        const auto trimmed = query.trimmed();
        if (this->query == trimmed)
        {
            return;
        }

        this->query = trimmed;
        this->invalidateFilter();
    }

    void setShowOffline(bool showOffline)
    {
        if (this->showOffline == showOffline)
        {
            return;
        }

        this->showOffline = showOffline;
        this->invalidateFilter();
    }

protected:
    bool filterAcceptsRow(int sourceRow,
                          const QModelIndex &sourceParent) const override
    {
        const auto first = this->sourceModel()->index(
            sourceRow, int(Column::Channel), sourceParent);
        if (!this->showOffline && !first.data(LIVE_ROLE).toBool())
        {
            return false;
        }

        if (this->query.isEmpty())
        {
            return true;
        }

        if (first.data(CHANNEL_LOGIN_ROLE)
                .toString()
                .contains(this->query, Qt::CaseInsensitive))
        {
            return true;
        }

        return std::ranges::any_of(SEARCH_COLUMNS, [&](int column) {
            return this->sourceModel()
                ->index(sourceRow, column, sourceParent)
                .data(Qt::DisplayRole)
                .toString()
                .contains(this->query, Qt::CaseInsensitive);
        });
    }

    bool lessThan(const QModelIndex &left,
                  const QModelIndex &right) const override
    {
        if (left.data(this->sortRole()) != right.data(this->sortRole()))
        {
            return QSortFilterProxyModel::lessThan(left, right);
        }

        const auto leftName =
            left.sibling(left.row(), int(Column::Channel)).data().toString();
        const auto rightName =
            right.sibling(right.row(), int(Column::Channel)).data().toString();
        const auto comparison =
            leftName.compare(rightName, Qt::CaseInsensitive);
        return this->sortOrder() == Qt::AscendingOrder ? comparison < 0
                                                       : comparison > 0;
    }

private:
    QString query;
    bool showOffline{true};
};

/// Allows dragging live channels to a stream
class ChannelTableView final : public QTableView
{
public:
    ChannelTableView(std::function<QString(const QString &)> watchTarget,
                     QWidget *parent)
        : QTableView(parent)
        , watchTarget(std::move(watchTarget))
    {
        this->setDragEnabled(true);
        this->setDragDropMode(QAbstractItemView::DragOnly);
    }

protected:
    void startDrag(Qt::DropActions /*supportedActions*/) override
    {
        const auto channel =
            this->currentIndex().siblingAtColumn(int(Column::Channel));
        if (!channel.data(LIVE_ROLE).toBool())
        {
            return;
        }

        auto *data = new QMimeData;
        data->setData(
            StreamDropOverlay::MIME_TYPE,
            this->watchTarget(channel.data(CHANNEL_LOGIN_ROLE).toString())
                .toUtf8());
        auto *drag = new QDrag(this);
        drag->setMimeData(data);
        // The row as it's shown in the list
        const auto rect =
            this->visualRect(channel).intersected(this->viewport()->rect());
        if (!rect.isEmpty())
        {
            drag->setPixmap(this->viewport()->grab(rect));
            drag->setHotSpot({rect.height(), rect.height() / 2});
        }

        WatchView::setDropZonesVisible(true);
        // This blocks until the user is done
        drag->exec(Qt::CopyAction);
        WatchView::setDropZonesVisible(false);
    }

private:
    std::function<QString(const QString &)> watchTarget;
};

ChannelList::ChannelList(Source source, Window *window, WatchView *watchView, QWidget *parent, bool compact)
    : BaseWidget(parent)
    , ui{
          .search = new QLineEdit(this),
          .showOffline = new QCheckBox("Show offline channels", this),
          .clickToWatch = new QCheckBox("Click opens chat + stream", this),
          .openOnStartup = new QCheckBox("Open on startup", this),
          .status = new QLabel(this),
          .model = new QStandardItemModel(this),
          .proxyModel = new ChannelListFilterModel(this),
          .list = new ChannelTableView(
              [this](const QString &channelLogin) {
                  return this->watchTarget(channelLogin);
              },
              this),
      }
    , source(source)
    , compact(compact)
    , refreshTimer(new QTimer(this))
    , channelsRefreshTimer(new QTimer(this))
    , searchTimer(new QTimer(this))
    , window(window)
    , watchView(watchView)
{
    this->ui.search->setPlaceholderText("Search channels");
    this->ui.showOffline->setChecked(
        getSettings()->followedChannelsShowOffline);
    this->ui.proxyModel->setShowOffline(this->showsOffline());
    this->ui.clickToWatch->setChecked(
        getSettings()->followedChannelsClickToWatch);
    this->ui.clickToWatch->setToolTip(
        "Click a live channel to show its chat and open the stream using "
        "Streamlink");
    this->ui.openOnStartup->setChecked(
        getSettings()->followedChannelsOpenOnStartup);

    this->ui.model->setColumnCount(int(Column::Count));
    this->ui.model->setHorizontalHeaderLabels(
        {"Channel", "Viewers", "Uptime", "Category", "Title"});

    this->ui.proxyModel->setSourceModel(this->ui.model);
    this->ui.proxyModel->setSortRole(SORT_ROLE);
    this->ui.proxyModel->setSortCaseSensitivity(Qt::CaseInsensitive);

    this->ui.list->setModel(this->ui.proxyModel);
    this->ui.list->setAlternatingRowColors(true);
    this->ui.list->setSelectionBehavior(QAbstractItemView::SelectRows);
    this->ui.list->setSelectionMode(QAbstractItemView::SingleSelection);
    this->ui.list->setShowGrid(false);
    this->ui.list->setIconSize({AVATAR_SIZE, AVATAR_SIZE});
    QObject::connect(&AvatarLoader::instance(), &AvatarLoader::loaded, this,
                     &ChannelList::updateAvatar);
    this->ui.list->setSortingEnabled(true);
    this->ui.list->sortByColumn(int(Column::Viewers), Qt::DescendingOrder);
    this->ui.list->setContextMenuPolicy(Qt::CustomContextMenu);
    this->ui.list->verticalHeader()->hide();
    this->ui.list->horizontalHeader()->setSectionResizeMode(
        QHeaderView::ResizeToContents);
    this->ui.list->horizontalHeader()->setSectionResizeMode(
        int(compact ? Column::Channel : Column::Title), QHeaderView::Stretch);
    if (compact)
    {
        this->ui.list->hideColumn(int(Column::Uptime));
        this->ui.list->hideColumn(int(Column::Category));
        this->ui.list->hideColumn(int(Column::Title));
        this->delegate = new ChannelDelegate(this);
        this->ui.list->setItemDelegateForColumn(int(Column::Channel),
                                                this->delegate);
        this->ui.list->setItemDelegateForColumn(int(Column::Viewers),
                                                this->delegate);
        for (auto *setting : {&getSettings()->listNameFontFamily,
                              &getSettings()->listDetailFontFamily})
        {
            setting->connect(
                [this] {
                    this->updateFonts();
                },
                this->signalHolder_, false);
        }
        for (auto *setting : {&getSettings()->listNameFontSize,
                              &getSettings()->listNameFontWeight,
                              &getSettings()->listDetailFontSize,
                              &getSettings()->listDetailFontWeight,
                              &getSettings()->listTextRendering})
        {
            setting->connect(
                [this] {
                    this->updateFonts();
                },
                this->signalHolder_, false);
        }
        this->updateFonts();

        // These are provided by the sidebar or don't make sense there
        this->ui.search->hide();
        this->ui.clickToWatch->hide();
        this->ui.openOnStartup->hide();
    }

    if (source != Source::Following)
    {
        this->ui.showOffline->hide();
    }
    this->ui.status->setWordWrap(true);

    auto *layout = new QVBoxLayout(this);
    if (compact)
    {
        layout->setContentsMargins(0, 4, 0, 0);
    }
    layout->addWidget(this->ui.search);
    auto *options = new QBoxLayout(compact ? QBoxLayout::TopToBottom
                                           : QBoxLayout::LeftToRight);
    options->addWidget(this->ui.clickToWatch);
    options->addWidget(this->ui.showOffline);
    options->addWidget(this->ui.openOnStartup);
    if (!compact)
    {
        options->addStretch(1);
    }
    layout->addLayout(options);
    layout->addWidget(this->ui.status);
    layout->addWidget(this->ui.list, 1);

    QObject::connect(this->ui.search, &QLineEdit::textChanged, this,
                     &ChannelList::setQuery);
    QObject::connect(this->ui.showOffline, &QCheckBox::toggled, this,
                     [this](bool showOffline) {
                         getSettings()->followedChannelsShowOffline =
                             showOffline;
                         this->ui.proxyModel->setShowOffline(showOffline);
                         // Offline channels might not have an avatar yet
                         this->updateList();
                     });
    QObject::connect(this->ui.clickToWatch, &QCheckBox::toggled, this,
                     [](bool checked) {
                         getSettings()->followedChannelsClickToWatch = checked;
                     });
    QObject::connect(this->ui.openOnStartup, &QCheckBox::toggled, this,
                     [](bool checked) {
                         getSettings()->followedChannelsOpenOnStartup = checked;
                     });
    QObject::connect(
        this->ui.list, &QAbstractItemView::clicked, this,
        [this](const QModelIndex &index) {
            const auto channel = index.siblingAtColumn(int(Column::Channel));
            if (this->clickToWatch() && channel.data(LIVE_ROLE).toBool())
            {
                this->watchChannel(channel.data(CHANNEL_LOGIN_ROLE).toString());
            }
        });
    QObject::connect(
        this->ui.list, &QAbstractItemView::activated, this,
        [this](const QModelIndex &index) {
            const auto channel = index.siblingAtColumn(int(Column::Channel));
            const auto login = channel.data(CHANNEL_LOGIN_ROLE).toString();
            if (!this->clickToWatch())
            {
                this->openChannelInNewTab(login);
            }
            else if (channel.data(LIVE_ROLE).toBool() ||
                     youtube::isYouTube(login))
            {
                this->watchChannel(login);
            }
            else
            {
                this->showChat(login);
            }
        });
    QObject::connect(this->ui.list, &QTableView::customContextMenuRequested,
                     this, &ChannelList::showContextMenu);

    QObject::connect(this->refreshTimer, &QTimer::timeout, this, [this] {
        // The number of requests to YouTube is limited
        if (this->source != Source::YouTube ||
            (this->isVisible() && !this->isSearchingYouTube()))
        {
            this->refreshStreams();
        }
    });
    QObject::connect(this->channelsRefreshTimer, &QTimer::timeout, this,
                     &ChannelList::refreshChannels);
    this->searchTimer->setSingleShot(true);
    this->searchTimer->setInterval(SEARCH_DELAY);
    QObject::connect(this->searchTimer, &QTimer::timeout, this,
                     &ChannelList::refreshStreams);

    this->signalHolder_.managedConnect(
        getApp()->getAccounts()->twitch.currentUserChanged, [this] {
            if (this->source != Source::YouTube)
            {
                this->load();
            }
        });
    if (source == Source::YouTube)
    {
        // Wait until the key was entered completely
        this->searchTimer->setInterval(std::chrono::seconds(1));
        getSettings()->youtubeApiKey.connect(
            [this] {
                this->searchTimer->start();
                this->updateList();
            },
            this->signalHolder_, false);
        getSettings()->youtubeChannels.connect(
            [this] {
                if (!this->isSearchingYouTube())
                {
                    this->refreshChannels();
                    this->searchTimer->start();
                }
            },
            this->signalHolder_, false);
    }
    if (source == Source::Watchlist)
    {
        getSettings()->watchlist.connect(
            [this] {
                this->refreshChannels();
                this->refreshStreams();
            },
            this->signalHolder_, false);
    }

    switch (source)
    {
        case Source::Following:
        case Source::Watchlist:
            this->refreshTimer->start(std::chrono::minutes(1));
            break;
        case Source::Discover:
        case Source::YouTube:
            this->refreshTimer->start(std::chrono::minutes(5));
            break;
        case Source::Search:
            break;
    }
    if (source == Source::Following || source == Source::Discover)
    {
        this->channelsRefreshTimer->start(std::chrono::minutes(5));
    }

    this->load();
}

void ChannelList::scaleChangedEvent(float scale)
{
    BaseWidget::scaleChangedEvent(scale);
    this->updateFonts();
}

void ChannelList::updateFonts()
{
    if (this->delegate == nullptr)
    {
        return;
    }

    const auto makeFont = [this](const auto &family, int size, int weight) {
        QFont result(family.getValue(), -1, weight);
        // Text is blurry if its size isn't a whole number of pixels
        result.setPixelSize(std::max(
            qRound(size * double(this->scale()) * this->logicalDpiY() / 72.0),
            1));
        switch (getSettings()->listTextRendering)
        {
            case 1:
                result.setHintingPreference(QFont::PreferFullHinting);
                break;
            case 2:
                result.setHintingPreference(QFont::PreferNoHinting);
                break;
            case 3:
                // Colored edges look wrong if the monitor's subpixels are
                // arranged differently
                result.setStyleStrategy(QFont::NoSubpixelAntialias);
                break;
            default:
                break;
        }
        return result;
    };
    auto *settings = getSettings();
    const auto font =
        makeFont(settings->listNameFontFamily, settings->listNameFontSize,
                 settings->listNameFontWeight);
    const auto secondaryFont =
        makeFont(settings->listDetailFontFamily, settings->listDetailFontSize,
                 settings->listDetailFontWeight);

    this->ui.list->setFont(font);
    // Setting the attributes explicitly prevents inheriting them from the list
    auto headerFont = QApplication::font();
    headerFont.setFamily(headerFont.family());
    headerFont.setPointSizeF(headerFont.pointSizeF());
    this->ui.list->horizontalHeader()->setFont(headerFont);
    this->delegate->setSecondaryFont(secondaryFont);

    // The avatar is as tall as both lines
    const int textHeight =
        QFontMetrics(font).height() + QFontMetrics(secondaryFont).height();
    this->ui.list->setIconSize({textHeight, textHeight});
    this->ui.list->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    this->ui.list->verticalHeader()->setMinimumSectionSize(1);
    this->ui.list->verticalHeader()->setDefaultSectionSize(
        textHeight + int(8 * this->scale()));
    // The header doesn't notice that the delegate's size hint changed. Setting
    // the mode again recalculates the sizes of all columns.
    this->ui.list->horizontalHeader()->setSectionResizeMode(
        int(Column::Viewers), QHeaderView::ResizeToContents);
    this->ui.list->viewport()->update();
}

void ChannelList::focusSearch()
{
    this->ui.search->setFocus();
    this->ui.search->selectAll();
}

void ChannelList::setQuery(const QString &query)
{
    this->query = query.trimmed();
    if (this->source == Source::Search)
    {
        // Results for the previous query are outdated
        ++this->requestID;
        this->channels.clear();
        this->streams.clear();
        this->streamsError.clear();
        this->loadingStreams = !this->query.isEmpty();
        this->updateList();
        if (this->query.isEmpty())
        {
            this->searchTimer->stop();
        }
        else
        {
            this->searchTimer->start();
        }
        return;
    }

    if (this->isSearchingYouTube())
    {
        // Keep the results until a new search is started
        if (this->query.isEmpty())
        {
            this->youtubeSearch.clear();
            this->load();
        }
        return;
    }

    this->ui.proxyModel->setQuery(this->query);
    this->updateStatus();
}

bool ChannelList::showsOffline() const
{
    switch (this->source)
    {
        case Source::Following:
            return this->ui.showOffline->isChecked();
        case Source::Watchlist:
        case Source::Search:
        case Source::YouTube:
            return true;
        case Source::Discover:
            return false;
    }
    return false;
}

bool ChannelList::clickToWatch() const
{
    return this->compact || getSettings()->followedChannelsClickToWatch;
}

void ChannelList::themeChangedEvent()
{
    BaseWidget::themeChangedEvent();
    this->updateList();
}

void ChannelList::load()
{
    // Cancel pending requests
    this->channelsToken = CancellationToken{};
    this->streamsToken = CancellationToken{};
    ++this->requestID;

    this->channels.clear();
    this->streams.clear();
    this->channelsError.clear();
    this->streamsError.clear();
    this->loadingChannels = false;
    this->loadingStreams = false;

    this->refreshChannels();
    this->refreshStreams();
    this->updateList();
}

void ChannelList::refreshChannels()
{
    if (this->source == Source::YouTube)
    {
        this->channels.clear();
        if (!this->isSearchingYouTube())
        {
            for (const auto &entry : youtube::saved())
            {
                this->channels.emplace(entry.id,
                                       entry.name.isEmpty()
                                           ? youtube::fallbackName(entry.id)
                                           : entry.name);
            }
            // Removed channels
            std::erase_if(this->streams, [this](const auto &entry) {
                return !this->channels.contains(entry.first);
            });
        }
        this->updateList();
        return;
    }

    const auto account = getApp()->getAccounts()->twitch.getCurrent();
    if (account->isAnon())
    {
        return;
    }

    switch (this->source)
    {
        case Source::Following:
        case Source::Discover:
            this->loadFollowedChannels(account->getUserId());
            break;
        case Source::Watchlist:
            this->channels.clear();
            for (const auto &login : watchlist::get())
            {
                this->channels.emplace(login, login);
            }
            this->updateList();
            break;
        case Source::Search:
        case Source::YouTube:
            break;
    }
}

void ChannelList::refreshStreams()
{
    if (this->source == Source::YouTube)
    {
        this->loadYouTube();
        return;
    }

    const auto account = getApp()->getAccounts()->twitch.getCurrent();
    if (account->isAnon())
    {
        return;
    }

    switch (this->source)
    {
        case Source::Following:
        case Source::Discover:
            this->loadFollowedStreams(account->getUserId());
            break;
        case Source::Watchlist:
            this->loadWatchlist();
            break;
        case Source::Search:
            this->loadSearch();
            break;
        case Source::YouTube:
            break;
    }
}

void ChannelList::loadFollowedChannels(const QString &userID)
{
    this->loadingChannels = true;
    this->channelsError.clear();
    this->pendingChannels.clear();

    CancellationToken token(false);
    this->channelsToken = token;
    const auto requestToken = token;
    QPointer self(this);

    getHelix()->getFollowedChannels(
        userID,
        [this](const auto &channels, const auto &state) {
            for (const auto &channel : channels)
            {
                this->pendingChannels.insert_or_assign(channel.broadcasterLogin,
                                                       channel.broadcasterName);
            }

            if (state.done)
            {
                this->loadingChannels = false;
                this->channels.swap(this->pendingChannels);
                this->updateList();
            }
        },
        [self, requestToken](const QString &error) {
            if (self == nullptr || requestToken.isCancelled())
            {
                return;
            }

            self->loadingChannels = false;
            self->channelsError = error;
            self->updateList();
        },
        std::move(token));
}

void ChannelList::loadFollowedStreams(const QString &userID)
{
    this->loadingStreams = true;
    this->streamsError.clear();
    this->pendingStreams.clear();

    CancellationToken token(false);
    this->streamsToken = token;
    const auto requestToken = token;
    QPointer self(this);

    getHelix()->getFollowedStreams(
        userID,
        [this](const auto &streams, const auto &state) {
            for (const auto &stream : streams)
            {
                this->pendingStreams.insert_or_assign(stream.userLogin, stream);
            }

            if (!state.done)
            {
                return;
            }
            if (this->source == Source::Discover)
            {
                this->loadDiscover();
                return;
            }
            AlertCenter::instance().updateLive(
                allStreams(this->pendingStreams));
            this->loadingStreams = false;
            this->streams.swap(this->pendingStreams);
            this->updateList();
        },
        [self, requestToken](const QString &error) {
            if (self == nullptr || requestToken.isCancelled())
            {
                return;
            }

            self->loadingStreams = false;
            self->streamsError = error;
            self->updateList();
        },
        std::move(token));
}

void ChannelList::loadWatchlist()
{
    const auto id = ++this->requestID;
    const auto logins = watchlist::get();

    this->streamsError.clear();
    this->pendingStreams.clear();
    this->pendingRequests = 0;
    this->loadingStreams = !logins.isEmpty();
    if (logins.isEmpty())
    {
        this->streams.clear();
        this->updateList();
        return;
    }

    QPointer self(this);
    this->pendingRequests = int((logins.size() + MAX_LOGINS_PER_REQUEST - 1) /
                                MAX_LOGINS_PER_REQUEST);
    for (qsizetype i = 0; i < logins.size(); i += MAX_LOGINS_PER_REQUEST)
    {
        getHelix()->fetchStreams(
            {}, logins.mid(i, MAX_LOGINS_PER_REQUEST),
            [self, id](const auto &streams) {
                if (self != nullptr && self->requestID == id)
                {
                    self->finishRequest(streams, {});
                }
            },
            [self, id] {
                if (self != nullptr && self->requestID == id)
                {
                    self->finishRequest({}, "Twitch didn't respond");
                }
            },
            [] {});
    }
}

void ChannelList::loadSearch()
{
    if (this->query.isEmpty())
    {
        return;
    }

    const auto id = ++this->requestID;
    this->loadingStreams = true;
    this->streamsError.clear();
    this->pendingStreams.clear();
    this->pendingRequests = 1;

    getHelix()->searchChannels(
        this->query, this,
        [this, id](const auto &results) {
            if (this->requestID != id)
            {
                return;
            }

            this->channels.clear();
            QStringList live;
            for (const auto &result : results)
            {
                this->channels.emplace(result.login, result.displayName);
                if (result.isLive)
                {
                    live.append(result.login);
                }
            }
            if (live.isEmpty())
            {
                this->finishRequest({}, {});
                return;
            }

            // The search doesn't return the number of viewers
            QPointer self(this);
            getHelix()->fetchStreams(
                {}, live,
                [self, id](const auto &streams) {
                    if (self != nullptr && self->requestID == id)
                    {
                        self->finishRequest(streams, {});
                    }
                },
                [self, id] {
                    if (self != nullptr && self->requestID == id)
                    {
                        self->finishRequest({}, "Twitch didn't respond");
                    }
                },
                [] {});
        },
        [this, id](const QString &error) {
            if (this->requestID == id)
            {
                this->finishRequest({}, error);
            }
        });
}

void ChannelList::loadDiscover()
{
    const auto id = ++this->requestID;

    // Find the categories most followed channels are streaming in
    std::map<QString, int> counts;
    for (const auto &[login, stream] : this->pendingStreams)
    {
        // Make sure new follows are excluded from the results
        this->channels.emplace(login, stream.userName);
        if (!stream.gameId.isEmpty())
        {
            ++counts[stream.gameId];
        }
    }
    this->pendingStreams.clear();

    std::vector<std::pair<QString, int>> categories(counts.begin(),
                                                    counts.end());
    std::ranges::stable_sort(categories, [](const auto &a, const auto &b) {
        return a.second > b.second;
    });
    if (categories.size() > DISCOVER_CATEGORIES)
    {
        categories.resize(DISCOVER_CATEGORIES);
    }
    if (categories.empty())
    {
        // No followed channel is live. Show the top streams of all categories.
        categories.emplace_back(QString{}, 0);
    }

    const auto language = QLocale::system().name().section('_', 0, 0);
    this->pendingRequests = int(categories.size());
    for (const auto &[gameID, _] : categories)
    {
        getHelix()->getTopStreams(
            gameID, language.size() == 2 ? language : QString{},
            DISCOVER_STREAMS_PER_CATEGORY, this,
            [this, id](const auto &streams) {
                if (this->requestID == id)
                {
                    this->finishRequest(streams, {});
                }
            },
            [this, id](const QString &error) {
                if (this->requestID == id)
                {
                    this->finishRequest({}, error);
                }
            });
    }
}

void ChannelList::finishRequest(const std::vector<HelixStream> &streams,
                                const QString &error)
{
    for (const auto &stream : streams)
    {
        this->pendingStreams.insert_or_assign(stream.userLogin, stream);
    }
    if (!error.isEmpty())
    {
        this->streamsError = error;
    }

    --this->pendingRequests;
    if (this->pendingRequests > 0)
    {
        return;
    }

    if (this->source == Source::Watchlist)
    {
        AlertCenter::instance().updateLive(allStreams(this->pendingStreams));
    }

    this->loadingStreams = false;
    // Keep showing the previous streams if everything failed
    if (this->streamsError.isEmpty() || !this->pendingStreams.empty())
    {
        this->streams.swap(this->pendingStreams);
    }
    this->updateList();
    this->loadYouTubeAvatars();
}

bool ChannelList::isSearchingYouTube() const
{
    return !this->youtubeSearch.isEmpty();
}

bool ChannelList::mayBeLive() const
{
    return this->source == Source::YouTube && !youtube::hasApiKey();
}

QString ChannelList::watchTarget(const QString &channelLogin) const
{
    const auto it = this->streams.find(channelLogin);
    if (this->source == Source::YouTube && it != this->streams.end())
    {
        return youtube::fromVideoID(it->second.id);
    }
    return channelLogin;
}

void ChannelList::searchYouTube()
{
    if (this->query.isEmpty() || !youtube::hasApiKey() ||
        this->query == this->youtubeSearch)
    {
        return;
    }
    this->youtubeSearch = this->query;
    this->ui.proxyModel->setQuery({});
    this->load();
}

void ChannelList::openYouTube(const QString &id)
{
    const auto entries = youtube::saved();
    if (!std::ranges::contains(entries, id, &youtube::Saved::id))
    {
        youtube::save(id, {});
        youtube::fetchTitle(
            id, this, [id](const QString &title, const QString &channelName) {
                youtube::save(id, channelName + " - " + title);
            });
    }

    if (!youtube::videoID(id).isEmpty() || !youtube::hasApiKey())
    {
        this->watchChannel(id);
        return;
    }

    // Opening the video instead of the channel allows showing its chat
    youtube::fetchLiveOfChannel(
        id, this,
        [this, id](const auto &videos) {
            this->watchChannel(
                videos.empty() ? id : youtube::fromVideoID(videos.front().id));
        },
        [this, id](const QString & /*error*/) {
            this->watchChannel(id);
        });
}

void ChannelList::loadYouTube()
{
    const auto id = ++this->requestID;
    this->streamsError.clear();
    this->pendingStreams.clear();
    this->loadingStreams = false;
    if (!youtube::hasApiKey())
    {
        this->streams.clear();
        this->updateList();
        return;
    }

    const auto onError = [this, id](const QString &error) {
        if (this->requestID == id)
        {
            this->finishRequest({}, error);
        }
    };

    if (this->isSearchingYouTube())
    {
        this->loadingStreams = true;
        this->pendingRequests = 1;
        this->updateStatus();
        youtube::searchLive(
            this->youtubeSearch, this,
            [this, id](const auto &videos) {
                if (this->requestID != id)
                {
                    return;
                }
                std::vector<HelixStream> streams;
                for (const auto &video : videos)
                {
                    streams.push_back(
                        fromYouTube(video, youtube::fromVideoID(video.id)));
                }
                this->finishRequest(streams, {});
            },
            onError);
        return;
    }

    QStringList videoIDs;
    QStringList channelIDs;
    for (const auto &entry : youtube::saved())
    {
        const auto video = youtube::videoID(entry.id);
        if (video.isEmpty())
        {
            channelIDs.append(entry.id);
        }
        else
        {
            videoIDs.append(video);
        }
    }
    this->pendingRequests =
        int(channelIDs.size()) + (videoIDs.isEmpty() ? 0 : 1);
    if (this->pendingRequests == 0)
    {
        this->streams.clear();
        this->updateList();
        return;
    }

    this->loadingStreams = true;
    if (!videoIDs.isEmpty())
    {
        youtube::fetchVideos(
            videoIDs, this,
            [this, id](const auto &videos) {
                if (this->requestID != id)
                {
                    return;
                }
                std::vector<HelixStream> streams;
                for (const auto &video : videos)
                {
                    if (video.isLive)
                    {
                        streams.push_back(
                            fromYouTube(video, youtube::fromVideoID(video.id)));
                    }
                }
                this->finishRequest(streams, {});
            },
            onError);
    }
    for (const auto &channel : channelIDs)
    {
        youtube::fetchLiveOfChannel(
            channel, this,
            [this, id, channel](const auto &videos) {
                if (this->requestID != id)
                {
                    return;
                }
                std::vector<HelixStream> streams;
                if (!videos.empty())
                {
                    streams.push_back(fromYouTube(videos.front(), channel));
                }
                this->finishRequest(streams, {});
            },
            onError);
    }
}

void ChannelList::loadYouTubeAvatars()
{
    if (this->source != Source::YouTube)
    {
        return;
    }

    QStringList missing;
    for (const auto &[login, stream] : this->streams)
    {
        if (!missing.contains(stream.userId) &&
            AvatarLoader::instance()
                .get(YOUTUBE_CHANNEL + stream.userId)
                .isNull())
        {
            missing.append(stream.userId);
        }
    }
    youtube::fetchAvatars(
        missing, this, [](const QString &channelID, const QString &url) {
            AvatarLoader::instance().load(YOUTUBE_CHANNEL + channelID, url);
        });
}

void ChannelList::updateList()
{
    struct Entry {
        // The login is used to identify channels
        QString id;
        QString name;
        const HelixStream *stream{};
    };

    std::vector<Entry> entries;
    entries.reserve(this->streams.size() + this->channels.size());
    for (const auto &[login, stream] : this->streams)
    {
        // Followed channels have their own list
        if (this->source != Source::Discover || !this->channels.contains(login))
        {
            entries.push_back({login, stream.userName, &stream});
        }
    }

    if (this->source != Source::Discover)
    {
        for (const auto &[login, name] : this->channels)
        {
            if (!this->streams.contains(login))
            {
                entries.push_back({login, name, nullptr});
            }
        }
    }

    QHash<QString, QStandardItem *> existingRows;
    for (int row = 0; row < this->ui.model->rowCount(); ++row)
    {
        auto *item = this->ui.model->item(row, int(Column::Channel));
        existingRows.insert(item->data(CHANNEL_LOGIN_ROLE).toString(), item);
    }

    QSet<QString> currentIDs;
    QList<QStandardItem *> items;
    items.reserve(this->ui.model->columnCount());

    for (const auto &entry : entries)
    {
        currentIDs.insert(entry.id);
        const auto *stream = entry.stream;

        QStringList columns{entry.name, {}, {}, {}, {}};
        QList<QVariant> sortValues{entry.name.toCaseFolded(), -1, -1, {}, {}};
        if (stream != nullptr)
        {
            columns[int(Column::Viewers)] =
                this->compact ? formatViewers(stream->viewerCount)
                              : localizeNumbers(stream->viewerCount);
            columns[int(Column::Uptime)] =
                formatStreamUptime(stream->startedAt);
            columns[int(Column::Category)] = stream->gameName;
            columns[int(Column::Title)] = stream->title;

            sortValues[int(Column::Viewers)] = stream->viewerCount;
            sortValues[int(Column::Uptime)] =
                streamUptimeSeconds(stream->startedAt);
            sortValues[int(Column::Category)] = stream->gameName.toCaseFolded();
            sortValues[int(Column::Title)] = stream->title.toCaseFolded();
        }

        QString tooltip;
        if (stream != nullptr)
        {
            tooltip = this->source == Source::YouTube
                          ? QStringLiteral("%1<br>Live for %2")
                                .arg(stream->title.toHtmlEscaped(),
                                     columns[int(Column::Uptime)])
                          : QStringLiteral("%1<br>%2, live for %3")
                                .arg(stream->title.toHtmlEscaped(),
                                     stream->gameName.toHtmlEscaped(),
                                     columns[int(Column::Uptime)]);
        }

        const auto existing = existingRows.find(entry.id);
        if (existing == existingRows.end())
        {
            items.clear();
            for (int column = 0; column < columns.size(); ++column)
            {
                auto *item = new QStandardItem;
                item->setEditable(false);
                items.append(item);
            }

            this->ui.model->appendRow(items);
        }

        const auto row = existing == existingRows.end()
                             ? this->ui.model->rowCount() - 1
                             : existing.value()->row();
        for (int column = 0; column < columns.size(); ++column)
        {
            auto *item = this->ui.model->item(row, column);
            item->setText(columns[column]);
            item->setData(sortValues[column], SORT_ROLE);
            item->setToolTip(tooltip);
            if (stream == nullptr && !this->mayBeLive())
            {
                item->setForeground(
                    this->palette().color(QPalette::Disabled, QPalette::Text));
            }
            else
            {
                item->setData(QVariant{}, Qt::ForegroundRole);
            }
        }

        auto *first = this->ui.model->item(row, int(Column::Channel));
        first->setData(entry.id, CHANNEL_LOGIN_ROLE);
        // Don't load hundreds of avatars that aren't shown
        if (stream != nullptr || this->showsOffline())
        {
            auto avatar = AvatarLoader::instance().get(
                this->source == Source::YouTube && stream != nullptr
                    ? YOUTUBE_CHANNEL + stream->userId
                    : entry.id);
            if (avatar.isNull())
            {
                // Align the name with other channels
                avatar = QPixmap(AVATAR_SIZE, AVATAR_SIZE);
                avatar.fill(Qt::transparent);
            }
            first->setIcon(avatar);
        }
        first->setData(stream != nullptr || this->mayBeLive(), LIVE_ROLE);
        QString secondary;
        if (stream != nullptr)
        {
            secondary = stream->gameName;
        }
        else
        {
            secondary = this->mayBeLive() ? "Click to watch" : "Offline";
        }
        first->setData(secondary, SECONDARY_ROLE);
        this->ui.model->item(row, int(Column::Viewers))
            ->setData(columns[int(Column::Uptime)], SECONDARY_ROLE);
    }

    for (int row = this->ui.model->rowCount() - 1; row >= 0; --row)
    {
        if (!currentIDs.contains(this->ui.model->item(row, int(Column::Channel))
                                     ->data(CHANNEL_LOGIN_ROLE)
                                     .toString()))
        {
            this->ui.model->removeRow(row);
        }
    }

    this->updateStatus();
}

void ChannelList::updateAvatar(const QString &login, const QPixmap &avatar)
{
    if (this->source == Source::YouTube)
    {
        if (youtube::isYouTube(login))
        {
            this->updateList();
        }
        return;
    }

    for (int row = 0; row < this->ui.model->rowCount(); ++row)
    {
        auto *item = this->ui.model->item(row, int(Column::Channel));
        if (item->data(CHANNEL_LOGIN_ROLE).toString() == login)
        {
            item->setIcon(avatar);
            return;
        }
    }
}

void ChannelList::updateStatus()
{
    const auto account = getApp()->getAccounts()->twitch.getCurrent();
    QString status;

    if (this->source != Source::YouTube && account->isAnon())
    {
        status = "Log in to Twitch to see channels.";
    }
    else if (!this->streamsError.isEmpty())
    {
        status = "Failed to load streams: " + this->streamsError;
    }
    else if (this->showsOffline() && !this->channelsError.isEmpty())
    {
        status = "Failed to load channels: " + this->channelsError;
    }
    else if (this->ui.proxyModel->rowCount() == 0)
    {
        if (this->loadingStreams ||
            (this->showsOffline() && this->loadingChannels))
        {
            status =
                this->source == Source::Search || this->isSearchingYouTube()
                    ? "Searching..."
                    : "Loading channels...";
        }
        else if (this->isSearchingYouTube())
        {
            status = "No live streams found.";
        }
        else if (this->source == Source::YouTube && !this->query.isEmpty())
        {
            if (!youtube::parse(this->query).isEmpty())
            {
                status = "Press Enter to open this link.";
            }
            else if (youtube::hasApiKey())
            {
                status = "Press Enter to search live streams on YouTube.";
            }
            else
            {
                status =
                    "Searching YouTube needs a free API key. Add it in "
                    "Settings > External tools > YouTube. Links work without "
                    "one.";
            }
        }
        else if (!this->query.isEmpty())
        {
            status = "No matching channels.";
        }
        else
        {
            switch (this->source)
            {
                case Source::Following:
                    status = this->showsOffline()
                                 ? "No followed channels found."
                                 : "No followed channels are live.";
                    break;
                case Source::Watchlist:
                    status =
                        "Search for a channel, then right-click it and choose "
                        "\"Add to watchlist\". You don't need to follow it.";
                    break;
                case Source::Discover:
                    status = "Nothing found.";
                    break;
                case Source::YouTube:
                    status =
                        "Paste a link to a live stream or channel in the box "
                        "above and press Enter.";
                    break;
                case Source::Search:
                    break;
            }
        }
    }

    this->ui.status->setText(status);
    this->ui.status->setVisible(!status.isEmpty());
}

void ChannelList::openChannelInNewTab(const QString &channelLogin)
{
    if (channelLogin.isEmpty())
    {
        return;
    }

    this->window->showTabs();
    auto *tab = this->window->getNotebook().addPage(true);
    tab->appendNewSplit(false)->setChannel(
        getApp()->getTwitch()->getOrAddChannel(channelLogin));
}

void ChannelList::openChannelInNewSplit(const QString &channelLogin)
{
    if (channelLogin.isEmpty())
    {
        return;
    }

    this->window->showTabs();
    this->window->getNotebook()
        .getOrAddSelectedPage()
        ->appendNewSplit(false)
        ->setChannel(getApp()->getTwitch()->getOrAddChannel(channelLogin));
}

void ChannelList::showChat(const QString &channelLogin)
{
    if (channelLogin.isEmpty())
    {
        return;
    }

    auto &notebook = this->window->getNotebook();
    for (int i = 0; i < notebook.getPageCount(); ++i)
    {
        auto *page = dynamic_cast<SplitContainer *>(notebook.getPageAt(i));
        if (page == nullptr)
        {
            continue;
        }

        for (auto *split : page->getSplits())
        {
            const auto channel = split->getChannel();
            if (channel->getType() == Channel::Type::Twitch &&
                channel->getName().compare(channelLogin, Qt::CaseInsensitive) ==
                    0)
            {
                this->window->showTabs();
                notebook.select(page);
                page->setSelected(split);
                return;
            }
        }
    }

    this->openChannelInNewTab(channelLogin);
}

void ChannelList::watchChannel(const QString &channelLogin)
{
    if (channelLogin.isEmpty())
    {
        return;
    }

    if (this->watchView != nullptr)
    {
        this->watchView->watch(this->watchTarget(channelLogin));
        return;
    }

    this->showChat(channelLogin);

    if (this->lastWatchedChannel == channelLogin &&
        this->lastWatchedTimer.isValid() &&
        !this->lastWatchedTimer.hasExpired(WATCH_DEBOUNCE_MS))
    {
        return;
    }
    this->lastWatchedChannel = channelLogin;
    this->lastWatchedTimer.start();

    openStreamlinkForChannelOrUrl(channelLogin);
}

QString ChannelList::selectedChannel() const
{
    const auto index = this->ui.list->currentIndex();
    if (!index.isValid())
    {
        return {};
    }
    return index.sibling(index.row(), int(Column::Channel))
        .data(CHANNEL_LOGIN_ROLE)
        .toString();
}

void ChannelList::showYouTubeMenu(QPoint position, const QString &id)
{
    const auto target = this->watchTarget(id);
    const auto url = youtube::url(target);
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);

    menu->addAction("&Watch", this, [this, id] {
        this->watchChannel(id);
    });
    if (this->watchView != nullptr)
    {
        menu->addAction("Add as s&econd stream", this, [this, target] {
            this->watchView->watchSecond(target);
        });
        menu->addAction("Watch in new w&indow", this, [this, target] {
            StreamWindow::open(this->window, target);
        });
    }
    menu->addSeparator();

    const auto entries = youtube::saved();
    const auto isSaved = [&](const QString &key) {
        return std::ranges::contains(entries, key, &youtube::Saved::id);
    };
    const auto stream = this->streams.find(id);
    if (stream != this->streams.end() &&
        youtube::videoID(id) == stream->second.id)
    {
        // Videos are only useful until they end
        const auto channel = YOUTUBE_CHANNEL + stream->second.userId;
        if (!isSaved(channel))
        {
            menu->addAction("&Save channel to this list", this,
                            [channel, name = stream->second.userName] {
                                youtube::save(channel, name);
                            });
        }
    }
    if (isSaved(id))
    {
        menu->addAction("&Remove from this list", this, [id] {
            youtube::remove(id);
        });
    }
    menu->addSeparator();

    menu->addAction("&Open in browser", this, [url] {
        QDesktopServices::openUrl(QUrl(url));
    });
    menu->addAction("&Copy link", this, [url] {
        crossPlatformCopy(url);
    });

    menu->popup(this->ui.list->viewport()->mapToGlobal(position));
}

void ChannelList::showContextMenu(QPoint position)
{
    this->ui.list->setCurrentIndex(this->ui.list->indexAt(position));
    const auto channel = this->selectedChannel();
    if (channel.isEmpty())
    {
        return;
    }

    if (youtube::isYouTube(channel))
    {
        this->showYouTubeMenu(position, channel);
        return;
    }

    const auto url = "https://twitch.tv/" + channel;
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);

    menu->addAction("&Watch", this, [this, channel] {
        this->watchChannel(channel);
    });
    if (this->watchView != nullptr)
    {
        menu->addAction("Add as s&econd stream", this, [this, channel] {
            this->watchView->watchSecond(channel);
        });
        menu->addAction("Watch in new w&indow", this, [this, channel] {
            StreamWindow::open(this->window, channel);
        });
    }
    if (watchlist::get().contains(channel, Qt::CaseInsensitive))
    {
        menu->addAction("&Remove from watchlist", this, [channel] {
            watchlist::remove(channel);
        });
    }
    else
    {
        menu->addAction("Add to w&atchlist", this, [channel] {
            watchlist::add(channel);
        });
    }
    menu->addSeparator();

    menu->addAction("Open chat in &new split", this, [this, channel] {
        this->openChannelInNewSplit(channel);
    });
    menu->addAction("Open chat in new &tab", this, [this, channel] {
        this->openChannelInNewTab(channel);
    });
    menu->addSeparator();

    menu->addAction("&Open link", this, [url] {
        QDesktopServices::openUrl(QUrl(url));
    });
    if (supportsIncognitoLinks())
    {
        menu->addAction("Open link &incognito", this, [url] {
            openLinkIncognito(url);
        });
    }
    menu->addAction("&Copy link", this, [url] {
        crossPlatformCopy(url);
    });
    menu->addSeparator();

    menu->addAction("Open player in &browser", this, [channel] {
        const auto playerUrl = TWITCH_PLAYER_URL.arg(channel);
        if (getSettings()->openLinksIncognito &&
            getSettings()->openStreamsIncognito && supportsIncognitoLinks())
        {
            openLinkIncognito(playerUrl);
        }
        else
        {
            QDesktopServices::openUrl(QUrl(playerUrl));
        }
    });
    menu->addAction("Open in &streamlink", this, [channel] {
        openStreamlinkForChannelOrUrl(channel);
    });
    if (!getSettings()->customURIScheme.getValue().isEmpty())
    {
        menu->addAction("Open in custom &player", this, [channel] {
            openInCustomPlayer(channel);
        });
    }

    menu->popup(this->ui.list->viewport()->mapToGlobal(position));
}

}  // namespace chatterino
