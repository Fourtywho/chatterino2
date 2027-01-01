// SPDX-FileCopyrightText: 2018 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#include "util/StreamLink.hpp"

#include "Application.hpp"
#include "common/LinkParser.hpp"
#include "common/QLogging.hpp"
#include "common/Version.hpp"
#include "providers/youtube/YouTube.hpp"
#include "singletons/Paths.hpp"
#include "singletons/Settings.hpp"
#include "singletons/WindowManager.hpp"
#include "util/CombinePath.hpp"
#include "widgets/dialogs/QualityPopup.hpp"
#include "widgets/dialogs/StreamLinkErrorPopup.hpp"
#include "widgets/Notebook.hpp"
#include "widgets/splits/Split.hpp"
#include "widgets/Window.hpp"

#include <QDir>
#include <QErrorMessage>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStringBuilder>

#include <functional>

namespace {

using namespace chatterino;

void showStreamlinkNotFoundError()
{
    static auto *msg = new QErrorMessage;
    msg->setWindowTitle("Chatterino - streamlink not found");

    if (getSettings()->streamlinkUseCustomPath)
    {
        msg->showMessage("Unable to find Streamlink executable\nMake sure "
                         "your custom path is pointing to the DIRECTORY "
                         "where the streamlink executable is located");
    }
    else
    {
        msg->showMessage(
            "Unable to find Streamlink executable.\nIf you have Streamlink "
            "installed, you might need to enable the custom path option");
    }
}

QProcess *createStreamlinkProcess()
{
    auto *p = new QProcess;

    const auto path = getStreamlinkPath();

    if (Version::instance().isFlatpak())
    {
        p->setProgram("flatpak-spawn");
        p->setArguments({"--host", path});
    }
    else
    {
        p->setProgram(path);
    }

    p->setProcessChannelMode(QProcess::MergedChannels);

    QObject::connect(p, &QProcess::errorOccurred, [=](auto err) {
        if (err == QProcess::FailedToStart)
        {
            showStreamlinkNotFoundError();
        }
        else
        {
            qCWarning(chatterinoStreamlink) << "Error occurred" << err;
        }

        p->deleteLater();
    });

    QObject::connect(
        p,
        static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(
            &QProcess::finished),
        [=](int /*exitCode*/, QProcess::ExitStatus /*exitStatus*/) {
            p->deleteLater();
        });

    return p;
}

/// Creates a list of qualities for Streamlink to try in order, e.g. "720p60" ->
/// "720p60,720p30,720p,540p60,...,best"
QString withFallbacks(const QString &quality)
{
    static const QRegularExpression regex("^(\\d+)p");
    const auto match = regex.match(quality);
    if (!match.hasMatch())
    {
        return quality + ",best";
    }

    const auto maxHeight = match.capturedView(1).toInt();
    QStringList qualities{quality};
    for (const int height : {1440, 1080, 936, 900, 720, 540, 480, 360, 160})
    {
        if (height > maxHeight)
        {
            continue;
        }
        for (const auto *fps : {"p60", "p30", "p"})
        {
            qualities << QString::number(height) + fps;
        }
    }
    qualities << "best";
    qualities.removeDuplicates();
    return qualities.join(',');
}

struct PreferredQuality {
    QString quality;
    QStringList args;
};

PreferredQuality getPreferredQuality()
{
    const auto preferredQuality = getSettings()->preferredQuality.getEnum();

    QStringList args;

    // Quality converted from Chatterino format to Streamlink format
    QString quality;
    // Streamlink qualities to exclude
    QString exclude;

    if (preferredQuality == StreamLinkPreferredQuality::High)
    {
        exclude = ">720p30";
        quality = "high,best";
    }
    else if (preferredQuality == StreamLinkPreferredQuality::Medium)
    {
        exclude = ">540p30";
        quality = "medium,best";
    }
    else if (preferredQuality == StreamLinkPreferredQuality::Low)
    {
        exclude = ">360p30";
        quality = "low,best";
    }
    else if (preferredQuality == StreamLinkPreferredQuality::AudioOnly)
    {
        quality = "audio,audio_only";
    }
    else
    {
        quality = "best";
    }
    if (!exclude.isEmpty())
    {
        args << "--stream-sorting-excludes" << exclude;
    }

    return {.quality = quality, .args = args};
}

}  // namespace

namespace chatterino {

QString getStreamlinkPath()
{
    if (getSettings()->streamlinkUseCustomPath)
    {
        const QString path = getSettings()->streamlinkPath;
        return path.trimmed() % "/" % STREAMLINK_BINARY_NAME;
    }

    return STREAMLINK_BINARY_NAME.toString();
}

QString findMpv()
{
    // "Copy as path" in the Windows explorer adds quotes
    auto custom = getSettings()->mpvPath.getValue().trimmed();
    custom.remove('"');
    if (!custom.isEmpty())
    {
        const QFileInfo info(custom);
        const auto path = QStandardPaths::findExecutable(
            info.isDir() ? QDir(custom).filePath("mpv") : custom);
        if (!path.isEmpty())
        {
            return path;
        }
    }

    const auto inPath = QStandardPaths::findExecutable("mpv");
    if (!inPath.isEmpty())
    {
        return inPath;
    }

#ifdef Q_OS_WIN
    for (const auto *root : {"HKEY_CURRENT_USER", "HKEY_LOCAL_MACHINE"})
    {
        const QSettings registry(
            QString(root) + R"(\Software\Microsoft\Windows\CurrentVersion)"
                            R"(\App Paths\mpv.exe)",
            QSettings::NativeFormat);
        auto path = registry.value(".").toString();
        path.remove('"');
        if (QFileInfo(path).isFile())
        {
            return path;
        }
    }

    const auto localAppData = qEnvironmentVariable("LOCALAPPDATA");
    for (const auto &directory : {
             qEnvironmentVariable("ProgramFiles"),
             qEnvironmentVariable("ProgramW6432"),
             qEnvironmentVariable("ProgramFiles(x86)"),
             localAppData + "/Programs",
             localAppData + "/Microsoft/WinGet/Packages",
         })
    {
        if (directory.isEmpty())
        {
            continue;
        }
        const auto candidates = QDir(directory).entryInfoList(
            {"*mpv*"}, QDir::Dirs | QDir::NoDotAndDotDot);
        for (const auto &candidate : candidates)
        {
            const QFileInfo exe(
                QDir(candidate.absoluteFilePath()).filePath("mpv.exe"));
            if (exe.isFile())
            {
                return exe.absoluteFilePath();
            }
        }
    }
#endif

    return {};
}

QStringList getStreamlinkArguments(const QString &channelLogin,
                                   const QString &qualityOverride)
{
    // Without this, only H.264 is available, which is usually limited to 1080p.
    // It comes first, so that the user's options can override it.
    QStringList args{"--twitch-supported-codecs", "h264,h265,av1"};
    args << QProcess::splitCommand(getSettings()->streamlinkOpts.getValue());
    args << (youtube::isYouTube(channelLogin) ? youtube::url(channelLogin)
                                              : "twitch.tv/" + channelLogin)
         << (qualityOverride.isEmpty() ? "best"
                                       : withFallbacks(qualityOverride));
    return args;
}

QString getStreamlinkPluginDirectory()
{
    // Streamlink runs all files in this directory. If this doesn't work with a
    // future version, only the delay isn't shown.
    static const QByteArray plugin = R"(# Written by Chatterino Watch
try:
    import logging
    from datetime import timedelta

    from streamlink.stream.hls import HLSStreamWriter

    _log = logging.getLogger("streamlink.chatterino")
    _write = HLSStreamWriter.write

    def write(self, segment, result, *data):
        returned = _write(self, segment, result, *data)
        try:
            is_map = bool(data and data[0])
            if segment.date and not is_map and not self.should_filter_segment(segment):
                end = segment.date + timedelta(seconds=segment.duration)
                _log.info(f"segment-end {end.timestamp():.3f}")
        except Exception:
            pass
        return returned

    HLSStreamWriter.write = write
except Exception:
    pass
)";

    static const QString directory = [] {
        const auto path = combinePath(getApp()->getPaths().miscDirectory,
                                      "StreamlinkPlugins");
        QDir().mkpath(path);
        QFile file(combinePath(path, "chatterino_watch.py"));
        if (!file.open(QIODevice::WriteOnly) || file.write(plugin) < 0)
        {
            return QString{};
        }
        return path;
    }();
    return directory;
}

void getStreamQualities(const QString &channelURL,
                        std::function<void(QStringList)> cb)
{
    auto *p = createStreamlinkProcess();

    QObject::connect(
        p,
        static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(
            &QProcess::finished),
        [=](int exitCode, QProcess::ExitStatus /*exitStatus*/) {
            if (exitCode != 0)
            {
                qCWarning(chatterinoStreamlink) << "Got error code" << exitCode;
                // return;
            }
            QString output = QString(p->readAllStandardOutput());
            QString lastLine = output.trimmed().split('\n').last().trimmed();
            if (!lastLine.startsWith("Available streams: "))
            {
                StreamLinkErrorPopup::showError(channelURL, output);
                return;
            }

            QStringList options;
            QStringList split =
                lastLine.right(lastLine.length() - 19).split(", ");

            for (auto i = split.length() - 1; i >= 0; i--)
            {
                QString option = split.at(i);
                if (option == "best)")
                {
                    // As it turns out, sometimes, one quality option can
                    // be the best and worst quality at the same time.
                    // Since we start loop from the end, we can check
                    // that and act accordingly
                    option = split.at(--i);
                    // "900p60 (worst"
                    options << option.left(option.length() - 7);
                }
                else if (option.endsWith(" (worst)"))
                {
                    options << option.left(option.length() - 8);
                }
                else if (option.endsWith(" (best)"))
                {
                    options << option.left(option.length() - 7);
                }
                else
                {
                    options << option;
                }
            }

            cb(options);
        });

    p->setArguments(p->arguments() +
                    QStringList{channelURL, "--default-stream=KKona"});

    p->start();
}

void openStreamlink(const QString &url, const QString &quality,
                    QStringList extraArguments)
{
    auto *proc = createStreamlinkProcess();
    QObject::connect(proc, &QProcess::finished,
                     [=](int exitCode, QProcess::ExitStatus /*exitStatus*/) {
                         if (exitCode != 0)
                         {
                             StreamLinkErrorPopup::showError(
                                 url, proc->readAllStandardOutput());
                         }
                     });

    auto arguments = proc->arguments()
                     << std::move(extraArguments) << url << quality;

    // Remove empty arguments before appending additional streamlink options
    // as the options might purposely contain empty arguments
    arguments.removeAll(QString());

    QString additionalOptions = getSettings()->streamlinkOpts.getValue();
    arguments << QProcess::splitCommand(additionalOptions);

    proc->setArguments(arguments);
    proc->start();
}

void openStreamlinkForChannelOrUrl(const QString &channelOrUrl)
{
    static const QString INFO_TEMPLATE("Opening %1 in Streamlink ...");

    SplitContainer *currentPage = getApp()
                                      ->getWindows()
                                      ->getLastSelectedWindow()
                                      ->getNotebook()
                                      .getSelectedPage();
    if (currentPage != nullptr)
    {
        auto *currentSplit = currentPage->getSelectedSplit();
        if (currentSplit != nullptr)
        {
            currentSplit->getChannel()->addSystemMessage(
                INFO_TEMPLATE.arg(channelOrUrl));
        }
    }

    QString url;
    if (linkparser::parse(channelOrUrl).has_value())
    {
        url = channelOrUrl;
    }
    else
    {
        url = "twitch.tv/" + channelOrUrl;
    }

    auto preferredQuality = getSettings()->preferredQuality.getEnum();

    if (preferredQuality == StreamLinkPreferredQuality::Choose)
    {
        getStreamQualities(url, [=](QStringList qualityOptions) {
            QualityPopup::showDialog(url, qualityOptions);
        });

        return;
    }

    const auto [quality, args] = getPreferredQuality();
    openStreamlink(url, quality, args);
}

}  // namespace chatterino
