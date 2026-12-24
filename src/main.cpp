// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "DesktopIntegration.h"
#include "TerminalAutomation.h"
#include "WindowManager.h"
#include "WorkflowStore.h"
#include "kwi-config.h"
#include "kwi-version.h"
#include "settings/TerminalPaletteModel.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"

#include <KAboutData>
#include <KColorSchemeManager>
#include <KConfigGroup>
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
#include "NativeActivation.h"
#else
#include <KDBusService>
#endif
#include <KLocalizedString>
#include <KSharedConfig>
#include <KirigamiAppDefaults>
#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QLatin1Char>
#include <QLatin1String>
#include <QQuickWindow>
#include <QString>
#include <QStringList>
#include <QUuid>
#include <optional>
#include <utility>

namespace
{
[[nodiscard]] std::optional<Qt::Edge> splitEdge(const QString &direction)
{
    if (direction == QLatin1String("right")) {
        return Qt::RightEdge;
    }

    if (direction == QLatin1String("below")) {
        return Qt::BottomEdge;
    }

    if (direction == QLatin1String("left")) {
        return Qt::LeftEdge;
    }

    if (direction == QLatin1String("above")) {
        return Qt::TopEdge;
    }

    return std::nullopt;
}

[[nodiscard]] QString commandLineError(const QCommandLineParser &parser)
{
    const auto command = parser.positionalArguments();

    const bool sshProject=parser.isSet(QStringLiteral("ssh-project"));
    const bool remoteDir=parser.isSet(QStringLiteral("remote-workdir"));
    if(sshProject||remoteDir){
        if(!sshProject||!remoteDir||!command.isEmpty()||parser.isSet(QStringLiteral("execute"))
            ||parser.isSet(QStringLiteral("workdir"))||parser.isSet(QStringLiteral("preset"))
            ||parser.isSet(QStringLiteral("summon"))||parser.isSet(QStringLiteral("split"))||parser.isSet(QStringLiteral("target"))
            ||Kwi::WorkflowStore::remoteProjectCommand(parser.value(QStringLiteral("ssh-project")),parser.value(QStringLiteral("remote-workdir"))).isEmpty())
            return i18n("--ssh-project requires a valid SSH destination and --remote-workdir absolute POSIX path, without other command, preset, local path or split options.");
    }
    if (parser.isSet(QStringLiteral("summon")) && (!command.isEmpty() || parser.isSet(QStringLiteral("execute"))
        || parser.isSet(QStringLiteral("workdir")) || parser.isSet(QStringLiteral("preset")) || parser.isSet(QStringLiteral("hold"))
        || parser.isSet(QStringLiteral("new-tab")) || parser.isSet(QStringLiteral("fullscreen"))
        || parser.isSet(QStringLiteral("split")) || parser.isSet(QStringLiteral("target")) || parser.isSet(QStringLiteral("tab-title")))) {
        return i18n("--summon is a standalone quick terminal action and cannot launch a command or be combined with other launch options.");
    }
    if (parser.isSet(QStringLiteral("execute")) && (command.isEmpty() || command.constFirst().isEmpty())) {
        return i18n("-e requires a program.");
    }

    if (parser.isSet(QStringLiteral("preset")) && parser.value(QStringLiteral("preset")).isEmpty()) {
        return i18n("--preset requires a preset name.");
    }

    const bool split{parser.isSet(QStringLiteral("split"))};
    const bool target{parser.isSet(QStringLiteral("target"))};

    if (split && !target) {
        return i18n("--split requires --target.");
    }

    if (target && !split) {
        return i18n("--target requires --split.");
    }

    if (split) {
        if (!splitEdge(parser.value(QStringLiteral("split")))) {
            return i18n("Unknown split direction: %1.", parser.value(QStringLiteral("split")));
        }

        if (QUuid::fromString(parser.value(QStringLiteral("target"))).isNull()) {
            return i18n("--target requires a valid session ID.");
        }

        if (parser.isSet(QStringLiteral("new-tab")) || parser.isSet(QStringLiteral("fullscreen")) || parser.isSet(QStringLiteral("tab-title"))) {
            return i18n("--split cannot be combined with --new-tab, --fullscreen, or --tab-title.");
        }
    }

    return {};
}

[[nodiscard]] Kwi::LaunchOptions launchOptions(const QCommandLineParser &parser, const QString &callerDirectory)
{
    Kwi::LaunchOptions options{};

    auto command = parser.positionalArguments();

    if (!command.isEmpty()) {
        options.launch.command = std::move(command);
    }

    const QString directory{parser.value(QStringLiteral("workdir"))};

    if (!directory.isEmpty()) {
        options.launch.directory = QDir(callerDirectory).absoluteFilePath(directory);
    }

    options.launch.contextDirectory = callerDirectory;
    options.presetName = parser.value(QStringLiteral("preset"));
    if(parser.isSet(QStringLiteral("ssh-project"))){
        options.launch.command=Kwi::WorkflowStore::remoteProjectCommand(parser.value(QStringLiteral("ssh-project")),parser.value(QStringLiteral("remote-workdir")));
        options.launch.container=QString{};
        options.presetName=Kwi::TerminalPresets::builtinPresetName();
        options.hold=true;
    }
    options.title = parser.value(QStringLiteral("tab-title"));
    options.hold = options.hold || parser.isSet(QStringLiteral("hold"));
    options.newTab = parser.isSet(QStringLiteral("new-tab"));
    options.fullscreen = parser.isSet(QStringLiteral("fullscreen"));
    options.quickTerminal = parser.isSet(QStringLiteral("summon"));
    options.splitEdge = splitEdge(parser.value(QStringLiteral("split")));
    options.targetId = QUuid::fromString(parser.value(QStringLiteral("target")));

    return options;
}
}

int main(int argc, char **argv)
{
    // Qt Quick sizes each window's texture atlas after the window, but kwi only puts small icons into it.
    // Qt reads the variables whenever it creates a window, so they stay set.
    // Hardcode the size until Qt has a better solution (QTBUG-150581).
    qputenv("QSG_ATLAS_WIDTH", "512");
    qputenv("QSG_ATLAS_HEIGHT", "512");

    QQuickWindow::setDefaultAlphaBuffer(true);
    QApplication app{argc, argv};
    KirigamiAppDefaults::apply(&app);
    QCoreApplication::setApplicationName(QStringLiteral(KWI_EXECUTABLE));
    QCoreApplication::setOrganizationDomain(QStringLiteral(KWI_ORGANIZATION_DOMAIN));
    QGuiApplication::setDesktopFileName(QStringLiteral(KWI_APP_ID));

    const KConfigGroup appearance{KSharedConfig::openConfig(), QStringLiteral("UiSettings")};
    if (!appearance.hasKey("ColorScheme")) {
        KColorSchemeManager::instance()->activateSchemeId(QStringLiteral("Chocula"));
    }

    Kwi::DesktopIntegration::initializeApplicationIcon();
    KLocalizedString::setApplicationDomain("kwi");

    KAboutData about{QStringLiteral(KWI_EXECUTABLE),
                     QStringLiteral(KWI_DISPLAY_NAME),
                     QStringLiteral(KWI_VERSION_STRING),
                     i18n("SnapeTech’s terminal for desktop workflows"),
                     KAboutLicense::GPL_V2,
                     i18n("© 2026 Kwi contributors and SnapeTech contributors")};
    about.addLicense(KAboutLicense::GPL_V3);
    about.addLicenseTextFile(QStringLiteral(":/kwi/licenses/LicenseRef-KDE-Accepted-GPL.txt"));
    about.addComponent(i18n("Ghostty"), {}, QStringLiteral(KWI_GHOSTTY_VERSION), QStringLiteral("https://ghostty.org"), KAboutLicense::MIT);
    about.setTranslator(i18nc("NAME OF TRANSLATORS", "Your names"), i18nc("EMAIL OF TRANSLATORS", "Your emails"));
    about.setOrganizationDomain(QByteArrayLiteral(KWI_ORGANIZATION_DOMAIN));
    about.setDesktopFileName(QStringLiteral(KWI_APP_ID));
    const QString projectUrl{QStringLiteral("https://github.com/snapetech-org/kwiNG")};
    about.setHomepage(projectUrl);
    about.setBugAddress((projectUrl + QStringLiteral("/issues")).toUtf8());
    about.setUrl(KAboutData::VCSBrowser, projectUrl);
    about.setUrl(KAboutData::Contribute, projectUrl + QStringLiteral("#contributing"));
    about.addCredit(i18n("SnapeTech contributors"), i18n("kwiNG development and maintenance"), {}, projectUrl);
    KAboutData::setApplicationData(about);

    QCommandLineParser parser{};
    about.setupCommandLine(&parser);
    parser.setApplicationDescription(about.shortDescription());
    parser.setOptionsAfterPositionalArgumentsMode(QCommandLineParser::ParseAsPositionalArguments);
    parser.addOption({QStringLiteral("workdir"), i18n("Start in this directory."), i18nc("@info:shell command-line argument", "directory")});
    parser.addOption({QStringLiteral("ssh-project"),i18n("Open an explicitly selected SSH project using the installed OpenSSH client."),QStringLiteral("destination")});
    parser.addOption({QStringLiteral("remote-workdir"),i18n("Absolute POSIX directory for --ssh-project."),QStringLiteral("directory")});
    parser.addOption({QStringLiteral("preset"), i18n("Start with this terminal preset."), i18nc("@info:shell command-line argument", "name")});
    parser.addOption({{QStringLiteral("hold"), QStringLiteral("noclose")}, i18n("Keep the terminal open after its command exits.")});
    parser.addOption({QStringLiteral("new-tab"), i18n("Open a tab in the most recently active window.")});
    parser.addOption({QStringLiteral("summon"), i18n("Show or minimize a dedicated quick terminal window without restarting its sessions.")});
    parser.addOption({QStringLiteral("fullscreen"), i18n("Open the window in full screen.")});
    parser.addOption({QStringLiteral("split"),
                      i18n("Split the target pane (%1).", QStringLiteral("right, below, left, above")),
                      i18nc("@info:shell command-line argument", "direction")});
    parser.addOption({QStringLiteral("target"),
                      i18n("Target the pane identified by %1.", QStringLiteral("KWI_SESSION_ID")),
                      i18nc("@info:shell command-line argument", "id")});
    parser.addOption(
        {{QStringLiteral("T"), QStringLiteral("tab-title")}, i18n("Set the initial tab title."), i18nc("@info:shell command-line argument", "title")});
    parser.addOption({{QStringLiteral("e"), QStringLiteral("execute")}, i18n("Run the specified program.")});
    parser.addPositionalArgument(i18nc("@info:shell command-line argument", "program"),
                                 i18n("Optional program and its arguments."),
                                 i18nc("@info:shell command-line syntax", "[program [arguments…]]"));

    // Handle help/version before forwarding to a running instance.
    parser.process(app);
    about.processCommandLine(&parser);
    const QString error{commandLineError(parser)};

    if (!error.isEmpty()) {
        QCommandLineParser::showMessageAndExit(QCommandLineParser::MessageType::Error, error + QLatin1Char{'\n'}, 2);
    }

    const auto initialOptions = launchOptions(parser, QDir::currentPath());
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    Kwi::NativeActivation service;
    const auto role=service.prepare();
    if(role==Kwi::NativeActivation::Role::Secondary)return service.forward(app.arguments(),QDir::currentPath());
    if(role==Kwi::NativeActivation::Role::Unavailable)return 1;
#else
    KDBusService service{KDBusService::Unique | KDBusService::NoExitOnFailure};
#endif

    Kwi::TerminalSettings settings{};
    Kwi::TerminalPresets presets{&settings};
    Kwi::TerminalPaletteModel palettes{&settings};
    Kwi::WindowManager windows{&settings, &presets, &palettes};

    const auto handleActivation=[&](const QStringList &arguments,const QString &directory) {
        if(!parser.parse(arguments)||!commandLineError(parser).isEmpty())return 2;
        const QString cwd{directory.isEmpty()?QDir::homePath():directory};
        auto options=launchOptions(parser,cwd);
        if(!options.splitEdge)options.newTab=options.newTab||settings.openNewInstancesInTabs();
        return windows.launch(options)?0:1;
    };
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    service.setHandler(handleActivation);
#else
    QObject::connect(&service,&KDBusService::activateRequested,&windows,
        [&](const QStringList &arguments,const QString &directory){service.setExitValue(handleActivation(arguments,directory));},
        Qt::DirectConnection);
#endif

    if (!windows.launch(initialOptions)) {
        return 1;
    }

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
    Kwi::TerminalAutomation automation{windows};
    if (service.isRegistered()) {
        automation.exportOnSessionBus();
    }
#endif

    return app.exec();
}
