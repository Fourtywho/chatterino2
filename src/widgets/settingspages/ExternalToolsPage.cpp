// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "widgets/settingspages/ExternalToolsPage.hpp"

#include "controllers/spellcheck/SpellChecker.hpp"
#include "singletons/Paths.hpp"
#include "singletons/Settings.hpp"
#include "util/Clipboard.hpp"
#include "util/Helpers.hpp"
#include "util/ImageUploader.hpp"
#include "util/SettingsTransfer.hpp"
#include "util/StreamLink.hpp"
#include "widgets/settingspages/SettingWidget.hpp"

#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>

#include <algorithm>

namespace chatterino {

namespace {

inline const QStringList STREAMLINK_QUALITY = {
    "Choose", "Source", "High", "Medium", "Low", "Audio only",
};

void exportImageUploaderSettings(QWidget *parent)
{
    const auto &s = *getSettings();

    QJsonObject settingsObj = imageuploader::detail::exportSettings(s);
    QJsonDocument doc(settingsObj);
    crossPlatformCopy(doc.toJson(QJsonDocument::Indented));

    QMessageBox::information(
        parent, "Settings Exported",
        "Image uploader settings have been copied to clipboard as JSON.");
}

void importImageUploaderSettings(QWidget *parent)
{
    QString clipboardText = getClipboardText().trimmed();

    auto res = imageuploader::detail::validateImportJson(clipboardText);
    if (!res)
    {
        QMessageBox::warning(
            parent, "Import Failed",
            QString("Error validating image uploader import: %1.")
                .arg(res.error()));
        return;
    }
    const auto &settingsObj = *res;

    int ret = QMessageBox::question(
        parent, "Import Settings",
        "This will overwrite your current image uploader settings. Continue?",
        QMessageBox::Yes | QMessageBox::No);

    if (ret != QMessageBox::Yes)
    {
        return;
    }

    auto &s = *getSettings();
    if (imageuploader::detail::importSettings(settingsObj, s))
    {
        QMessageBox::information(
            parent, "Import Successful",
            "Image uploader settings have been imported successfully!");
    }
    else
    {
        QMessageBox::warning(
            parent, "Import Failed",
            "No valid image uploader settings found in the JSON.");
    }
}

}  // namespace

namespace {

void exportSettings(QWidget *parent)
{
    const auto path = QFileDialog::getSaveFileName(
        parent, "Export settings",
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) +
            "/chatterino-watch-settings.json",
        "Settings (*.json)");
    if (path.isEmpty())
    {
        return;
    }
    const auto error = transfer::exportTo(path);
    if (error.isEmpty())
    {
        QMessageBox::information(
            parent, "Export settings",
            "Saved to " + QDir::toNativeSeparators(path) +
                "\n\nYour Twitch login and API keys aren't in this file.");
    }
    else
    {
        QMessageBox::warning(parent, "Export settings", error);
    }
}

void importSettings(QWidget *parent)
{
    const auto path = QFileDialog::getOpenFileName(
        parent, "Import settings",
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        "Settings (*.json)");
    if (path.isEmpty())
    {
        return;
    }
    const auto preview = transfer::open(path);
    if (!preview.error.isEmpty())
    {
        QMessageBox::warning(parent, "Import settings", preview.error);
        return;
    }

    QMessageBox box(
        QMessageBox::Question, "Import settings",
        "What do you want to import?\n\n\"Everything\" replaces your current "
        "settings, tabs and watchlists, then restarts Chatterino. Your login "
        "stays the same.\n\n\"Only watchlists\" adds the channels to your "
        "current ones.",
        QMessageBox::Cancel, parent);
    auto *everything =
        box.addButton("Everything", QMessageBox::DestructiveRole);
    auto *watchlists =
        box.addButton("Only watchlists", QMessageBox::AcceptRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == watchlists)
    {
        const int added = transfer::importWatchlists(preview);
        QMessageBox::information(parent, "Import settings",
                                 QString("Added %1 channels.").arg(added));
    }
    else if (box.clickedButton() == everything)
    {
        const auto error = transfer::importOnNextStart(path);
        if (!error.isEmpty())
        {
            QMessageBox::warning(parent, "Import settings", error);
            return;
        }
        transfer::requestRestart();
    }
}

}  // namespace

ExternalToolsPage::ExternalToolsPage()
    : view(GeneralPageView::withoutNavigation(this))
{
    auto *y = new QVBoxLayout;
    auto *x = new QHBoxLayout;
    x->addWidget(this->view);
    auto *z = new QFrame;
    z->setLayout(x);
    y->addWidget(z);
    this->setLayout(y);

    this->initLayout(*this->view);
}

bool ExternalToolsPage::filterElements(const QString &query)
{
    if (this->view)
    {
        return this->view->filterElements(query) || query.isEmpty();
    }

    return false;
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
void ExternalToolsPage::initLayout(GeneralPageView &layout)
{
    auto &s = *getSettings();

    {
        auto *form = new QFormLayout;
        layout.addTitle("Streamlink");
        layout.addDescription("Streamlink is a command-line utility that pipes "
                              "video streams from "
                              "various services into a video player, such as "
                              "VLC. Make sure to edit "
                              "the configuration file before you use it!");
        layout.addDescription(
            formatRichNamedLink("https://streamlink.github.io/", "Website") +
            " " +
            formatRichNamedLink(
                "https://github.com/streamlink/streamlink/releases/latest",
                "Download") +
            " " +
            formatRichNamedLink("https://streamlink.github.io/cli.html#twitch",
                                "Documentation"));

        SettingWidget::checkbox("Use custom path (Enable if using non-standard "
                                "streamlink installation path)",
                                s.streamlinkUseCustomPath)
            ->addTo(layout);

        layout.addDescription(
            QStringLiteral(
                "Chatterino expects the executable to be called \"%1\".")
                .arg(STREAMLINK_BINARY_NAME));

        layout.addLayout(form);

        SettingWidget::lineEdit(
            "Custom streamlink path", s.streamlinkPath,
            "Path to folder where Streamlink executable can be found")
            ->conditionallyEnabledBy(s.streamlinkUseCustomPath)
            ->addTo(layout, form);

        SettingWidget::dropdown("Preferred quality", s.preferredQuality)
            ->addTo(layout, form);

        SettingWidget::lineEdit("Additional options", s.streamlinkOpts, "")
            ->addTo(layout, form);
    }

    {
        layout.addTitle("Watch layout");
        layout.addDescription(
            "Shows your followed channels and a stream player next to chat in "
            "the main window. Requires Streamlink and mpv.");
        SettingWidget::checkbox(
            "Dock followed channels and stream player (requires restart)",
            s.watchLayout)
            ->addTo(layout);
        SettingWidget::checkbox("Follow raids", s.followRaids)
            ->setTooltip("When the channel you're watching raids another "
                         "channel, switch to that channel.")
            ->addTo(layout);
        SettingWidget::intInput("Catch up when this many seconds are buffered",
                                s.maxStreamBuffer,
                                {
                                    .min = 0,
                                    .max = 300,
                                    .singleStep = 5,
                                    .suffix = " s",
                                })
            ->setTooltip("Skips ahead to live, or reloads the stream if that "
                         "doesn't help. 0 turns this off.")
            ->addTo(layout);

        auto *form = new QFormLayout;
        layout.addLayout(form);
        const auto mpv = findMpv();
        const auto mpvPlaceholder =
            mpv.isEmpty() ? QString("Full path to mpv") : "Found: " + mpv;
        SettingWidget::lineEdit("mpv executable", s.mpvPath, mpvPlaceholder)
            ->addTo(layout, form);

        layout.addDescription(
            "Save all settings, the window layout and your watchlists to a "
            "file. Logins and API keys are never included.");
        auto *exportButton = new QPushButton("Export settings and watchlists");
        auto *importButton = new QPushButton("Import...");
        auto *row = new QHBoxLayout;
        row->addWidget(exportButton);
        row->addWidget(importButton);
        row->addStretch(1);
        layout.addLayout(row);
        QObject::connect(exportButton, &QPushButton::clicked, this, [this] {
            exportSettings(this);
        });
        QObject::connect(importButton, &QPushButton::clicked, this, [this] {
            importSettings(this);
        });
    }

    {
        layout.addTitle("YouTube");
        layout.addDescription(
            "Live streams can be opened by pasting a link in the YouTube tab. "
            "To also search, see who's live and read chat, create a free API "
            "key:<br>1. Create a project in the " +
            formatRichNamedLink("https://console.cloud.google.com/",
                                "Google Cloud console") +
            ".<br>2. Enable \"YouTube Data API v3\" in it.<br>3. Under "
            "Credentials, create an API key and paste it here.<br><br>A key "
            "allows 100 searches and about 5 hours of chat per day.");
        auto *key = new QLineEdit(s.youtubeApiKey.getValue());
        key->setEchoMode(QLineEdit::PasswordEchoOnEdit);
        key->setPlaceholderText("API key");
        QObject::connect(key, &QLineEdit::textEdited, [](const QString &text) {
            getSettings()->youtubeApiKey = text.trimmed();
        });
        layout.addWidget(key, {"youtube", "api key"});
    }

    {
        layout.addTitle("Custom stream player");
        layout.addDescription(
            "You can open Twitch streams directly in any video player that has "
            "built-in Twitch support and its own URI Scheme.\nE.g.: IINA for "
            "macOS and PotPlayer (with extension) for Windows.\n\nWith this "
            "value set, you will get the option to \"Open in custom player\" "
            "when right-clicking a channel header.");

        SettingWidget::lineEdit("Custom stream player URI Scheme",
                                s.customURIScheme, "custom-player-scheme://")
            ->addTo(layout);
    }

    {
        auto *form = new QFormLayout;
        layout.addTitle("Image Uploader");

        layout.addDescription(
            "You can set custom host for uploading images, like imgur.com or "
            "s-ul.eu.<br>Check " +
            formatRichNamedLink("https://chatterino.com/help/image-uploader",
                                "this guide") +
            " for help.");

        SettingWidget::checkbox("Enable image uploader", s.imageUploaderEnabled)
            ->addTo(layout);

        SettingWidget::checkbox("Ask for confirmation when uploading an image",
                                s.askOnImageUpload)
            ->addTo(layout);

        layout.addLayout(form);

        SettingWidget::lineEdit("Request URL", s.imageUploaderUrl)
            ->addTo(layout, form);

        SettingWidget::lineEdit("Form field", s.imageUploaderFormField)
            ->addTo(layout, form);

        SettingWidget::lineEdit("Extra Headers", s.imageUploaderHeaders)
            ->addTo(layout, form);

        SettingWidget::lineEdit("Image link", s.imageUploaderLink)
            ->addTo(layout, form);

        SettingWidget::lineEdit("Deletion link", s.imageUploaderDeletionLink)
            ->addTo(layout, form);

        layout.addDescription(
            "Export your current image uploader settings as JSON to share with "
            "others, or import settings from clipboard (compatible with ShareX "
            ".sxcu format).");

        auto *buttonLayout = new QHBoxLayout;

        auto *importButton = new QPushButton("Import Settings from Clipboard");
        importButton->setToolTip(
            "Import image uploader settings from clipboard JSON");
        QObject::connect(importButton, &QPushButton::clicked, [this]() {
            importImageUploaderSettings(this);
        });
        buttonLayout->addWidget(importButton);

        auto *exportButton = new QPushButton("Export Settings to Clipboard");
        exportButton->setToolTip(
            "Copy current image uploader settings to clipboard as JSON");
        QObject::connect(exportButton, &QPushButton::clicked, [this]() {
            exportImageUploaderSettings(this);
        });
        buttonLayout->addWidget(exportButton);

        buttonLayout->addStretch();
        layout.addLayout(buttonLayout);
    }

#ifdef CHATTERINO_WITH_SPELLCHECK
    {
        // auto *form = new QFormLayout;
        layout.addTitle("Spell checker (experimental)");

        layout.addDescription(
            u"Check the spelling of words in the input box of splits."
            " Chatterino does not include dictionaries - they have to "
            "be downloaded or created manually. Chatterino expects "
            "Hunspell "
            "dictionaries in " %
            formatRichNamedLink(getApp()->getPaths().dictionariesDirectory,
                                getApp()->getPaths().dictionariesDirectory) %
            u". Dictionaries are pairs of .aff (affixes) and .dic (dictionary) "
            u"files.");

        SettingWidget::checkbox("Check spelling by default",
                                s.enableSpellChecking)
            ->setTooltip("Check the spelling of words in the input box of all "
                         "splits by default.")
            ->addTo(layout);
        SettingWidget::intInput("Number of suggestions in context menu",
                                s.nSpellCheckingSuggestions,
                                {
                                    .min = -1,
                                    .max = std::numeric_limits<int>::max(),
                                })
            ->setTooltip(
                "When right-clicking any word, show this many suggestions. If "
                "this is 0, no suggestions will be shown and if it's -1, no "
                "limit is set.")
            ->addTo(layout);

        auto toItem =
            [](const DictionaryInfo &dict) -> std::pair<QString, QVariant> {
            return {
                dict.name,
                dict.path,
            };
        };
        std::vector<std::pair<QString, QVariant>> dictList{{"None", ""}};

        std::ranges::transform(
            getApp()->getSpellChecker()->getAvailableDictionaries(),
            std::back_inserter(dictList), toItem);

        if (dictList.size() > 1)
        {
            SettingWidget::dropdown("Default dictionary (requires restart)",
                                    s.spellCheckingDefaultDictionary, dictList)
                ->addTo(layout);
        }
    }
#endif

    layout.addStretch();
}

}  // namespace chatterino
