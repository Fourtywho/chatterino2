// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/StreamSidebar.hpp"

#include "Application.hpp"
#include "providers/twitch/TwitchIrcServer.hpp"
#include "providers/youtube/YouTube.hpp"
#include "singletons/Settings.hpp"
#include "singletons/Theme.hpp"
#include "widgets/ChannelList.hpp"
#include "widgets/helper/HoverLabel.hpp"
#include "widgets/Notebook.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/splits/SplitContainer.hpp"
#include "widgets/WatchView.hpp"
#include "widgets/Window.hpp"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QSplitter>
#include <QTabWidget>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <ranges>

namespace chatterino {

StreamSidebar::StreamSidebar(Window *window, WatchView *watchView,
                             QWidget *parent)
    : BaseWidget(parent)
    , mainWindow(window)
    , watchView(watchView)
    , search(new QLineEdit)
    , alerts(new QToolButton)
    , tabs(new QTabWidget)
    , results(new QWidget)
{
    using Source = ChannelList::Source;

    this->search->setClearButtonEnabled(true);

    this->alerts->setFocusPolicy(Qt::NoFocus);
    this->alerts->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    this->alerts->setToolTip("Alerts, whispers and drops");

    auto *splitter = new QSplitter(Qt::Vertical);
    splitter->setChildrenCollapsible(false);

    this->tabs->setDocumentMode(true);
    this->tabs->setUsesScrollButtons(false);
    for (const auto &[source, name] :
         {std::pair{Source::Following, "Following"},
          std::pair{Source::Watchlist, "Watchlist"},
          std::pair{Source::Discover, "Discover"}})
    {
        auto *list =
            new ChannelList(source, window, watchView, this->tabs, true);
        this->tabs->addTab(list, name);
        this->lists.push_back(list);
    }
    this->youtube =
        new ChannelList(Source::YouTube, window, watchView, this->tabs, true);
    this->tabs->addTab(this->youtube, "YouTube");
    splitter->addWidget(this->tabs);

    auto *resultsList =
        new ChannelList(Source::Search, window, watchView, this->results, true);
    this->lists.push_back(resultsList);
    auto *resultsLayout = new QVBoxLayout(this->results);
    resultsLayout->setContentsMargins(0, 4, 0, 0);
    resultsLayout->addWidget(new QLabel("All of Twitch"));
    resultsLayout->addWidget(resultsList, 1);
    this->results->hide();
    splitter->addWidget(this->results);

    auto *top = new QHBoxLayout;
    top->addWidget(this->search, 1);
    top->addWidget(this->alerts);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addLayout(top);
    layout->addWidget(splitter, 1);

    QObject::connect(this->search, &QLineEdit::textChanged, this,
                     &StreamSidebar::updateQuery);
    QObject::connect(this->search, &QLineEdit::returnPressed, this,
                     &StreamSidebar::submitQuery);
    QObject::connect(this->tabs, &QTabWidget::currentChanged, this,
                     &StreamSidebar::updateQuery);
    this->updateQuery();

    QObject::connect(this->alerts, &QToolButton::clicked, this,
                     &StreamSidebar::showAlerts);
    QObject::connect(&AlertCenter::instance(), &AlertCenter::changed, this,
                     &StreamSidebar::updateAlerts);
    QObject::connect(&AlertCenter::instance(), &AlertCenter::activated, this,
                     [this](const auto &alert) {
                         // Other windows have their own sidebar
                         if (this->window() == this->mainWindow)
                         {
                             this->openAlert(alert);
                         }
                     });
    this->updateAlerts();
    this->themeChangedEvent();
}

void StreamSidebar::focusSearch()
{
    this->search->setFocus();
    this->search->selectAll();
}

void StreamSidebar::themeChangedEvent()
{
    BaseWidget::themeChangedEvent();
    this->alerts->setIcon(QIcon(this->theme->isLightTheme()
                                    ? ":/buttons/alerts-lightMode.svg"
                                    : ":/buttons/alerts-darkMode.svg"));
}

void StreamSidebar::updateQuery()
{
    const auto query = this->search->text();
    const bool isYouTube = this->tabs->currentWidget() == this->youtube;
    const bool isLink = query.contains("://") || query.contains("youtu");
    this->search->setPlaceholderText(
        isYouTube ? "Search YouTube or paste a link" : "Search Twitch");
    const bool searchTwitch =
        !isYouTube && !isLink && !query.trimmed().isEmpty();
    this->results->setVisible(searchTwitch);
    for (auto *list : this->lists)
    {
        list->setQuery(isYouTube || isLink ? QString{} : query);
    }
    this->youtube->setQuery(isYouTube ? query : QString{});
}

void StreamSidebar::submitQuery()
{
    const auto query = this->search->text();
    const bool isYouTube = this->tabs->currentWidget() == this->youtube;
    // "@name" might be a search on Twitch
    const auto link =
        isYouTube || query.contains('/') ? youtube::parse(query) : QString{};
    if (!link.isEmpty())
    {
        this->tabs->setCurrentWidget(this->youtube);
        this->search->clear();
        this->youtube->openYouTube(link);
        return;
    }
    if (isYouTube)
    {
        this->youtube->searchYouTube();
    }
}

void StreamSidebar::updateAlerts()
{
    const int unread = AlertCenter::instance().unread();
    this->alerts->setText(unread > 0 ? QString::number(unread) : QString{});
    this->alerts->setToolButtonStyle(unread > 0 ? Qt::ToolButtonTextBesideIcon
                                                : Qt::ToolButtonIconOnly);
}

void StreamSidebar::showAlerts()
{
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);

    auto &center = AlertCenter::instance();
    if (center.alerts().empty())
    {
        menu->addAction("No new alerts")->setEnabled(false);
    }
    for (const auto &alert :
         center.alerts() | std::views::reverse | std::views::take(12))
    {
        auto text = alert.title + " - " + alert.text;
        if (text.size() > 70)
        {
            text = text.left(69) + QChar(0x2026);
        }
        // Otherwise, this underlines the next letter
        text.replace('&', "&&");
        menu->addAction(
            QLocale().toString(alert.time.time(), QLocale::ShortFormat) + "  " +
                text,
            this, [this, alert] {
                this->openAlert(alert);
            });
    }
    if (!center.alerts().empty())
    {
        menu->addAction("Clear alerts", &center, &AlertCenter::clear);
    }
    menu->addSeparator();

    menu->addAction("Open whispers", this, &StreamSidebar::openWhispers);
    menu->addAction("Open drops inventory in browser", this, [] {
        QDesktopServices::openUrl(
            QUrl("https://www.twitch.tv/drops/inventory"));
    });
    menu->addSeparator();

    const auto addToggle = [menu](const QString &text, BoolSetting &setting) {
        auto *action = menu->addAction(text);
        action->setCheckable(true);
        action->setChecked(setting);
        QObject::connect(action, &QAction::triggered, [&setting](bool checked) {
            setting = checked;
        });
    };
    addToggle("Alert when followed or watchlist channels go live",
              getSettings()->alertLive);
    addToggle("Alert for whispers", getSettings()->alertWhispers);
    addToggle("Also show desktop notifications", getSettings()->alertPopups);

    center.markAsRead();
    menu->popup(this->alerts->mapToGlobal(QPoint(0, this->alerts->height())));
}

void StreamSidebar::openAlert(const AlertCenter::Alert &alert)
{
    auto *window = this->window();
    if (window->isMinimized())
    {
        window->showNormal();
    }
    window->raise();
    window->activateWindow();

    switch (alert.kind)
    {
        case AlertCenter::Kind::Live:
            this->watchView->watch(alert.login);
            break;
        case AlertCenter::Kind::Whisper:
            this->openWhispers();
            break;
    }
}

void StreamSidebar::openWhispers()
{
    this->mainWindow->showTabs();
    auto &notebook = this->mainWindow->getNotebook();
    for (int i = 0; i < notebook.getPageCount(); ++i)
    {
        auto *page = dynamic_cast<SplitContainer *>(notebook.getPageAt(i));
        if (page == nullptr)
        {
            continue;
        }
        for (auto *split : page->getSplits())
        {
            if (split->getChannel()->getType() == Channel::Type::TwitchWhispers)
            {
                notebook.select(page);
                page->setSelected(split);
                return;
            }
        }
    }
    notebook.addPage(true)->appendNewSplit(false)->setChannel(
        getApp()->getTwitch()->getWhispersChannel());
}

}  // namespace chatterino
