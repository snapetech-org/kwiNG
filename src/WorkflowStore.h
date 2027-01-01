// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once
#include <optional>

#include <QColor>
#include <QString>
#include <QByteArray>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QUrl>

namespace Kwi::WorkflowStore
{
struct OutputWatchStyle {
    std::optional<QColor> foreground;
    std::optional<QColor> background;
    std::optional<bool> bold;
    std::optional<bool> italic;
    std::optional<bool> underline;
    std::optional<bool> strike;
};

// Store only user-authored text and explicit SSH destinations. No credentials,
// input history or automatically captured terminal output enter this store.
enum class Kind { Snippets, Hosts, SerialProfiles, OutputWatchRecipes, MacroRecipes, Workgroups };
constexpr qsizetype MaxText = 16384;
[[nodiscard]] QVariantList entries(Kind kind);
[[nodiscard]] QVariantList filterSshHosts(const QString &groupPath, const QString &tagQuery);
[[nodiscard]] bool save(Kind kind, const QString &name, const QString &value);
[[nodiscard]] bool saveSnippet(const QString &name, const QString &text, const QString &group, const QStringList &tags);
[[nodiscard]] bool saveSshHost(const QString &name, const QString &destination, const QString &groupPath, const QStringList &tags,
                               const QString &userOverride = {}, int portOverride = 0, const QString &jumpHostOverride = {},
                               const QString &environmentRules = {}, const QString &identityFileOverride = {},
                               bool useDefaultIdentity = false, const QString &proxyType = {}, const QString &proxyHost = {},
                               int proxyPort = 0, bool useDefaultProxy = false);
[[nodiscard]] bool saveSshGroupSettings(const QString &groupPath, const QString &user, int port, const QString &jumpHost,
                                        const QString &environmentRules = {}, const QString &identityFile = {},
                                        bool useDefaultIdentity = false, const QString &proxyType = {}, const QString &proxyHost = {},
                                        int proxyPort = 0, bool useDefaultProxy = false);
[[nodiscard]] QStringList sshGroupPaths();
[[nodiscard]] QVariantMap sshGroupSettings(const QString &groupPath);
[[nodiscard]] QVariantMap resolveSshSettings(const QString &groupPath, const QString &userOverride, int portOverride,
                                             const QString &jumpHostOverride, const QString &destination,
                                             const QString &environmentRules = {}, const QString &identityFileOverride = {},
                                             bool useDefaultIdentity = false, const QString &proxyType = {},
                                             const QString &proxyHost = {}, int proxyPort = 0, bool useDefaultProxy = false);
[[nodiscard]] QString canonicalSshIdentityFilePath(const QString &path);
[[nodiscard]] QString canonicalSshProxyHost(const QString &host);
[[nodiscard]] bool sshProxyHelperAvailable();
[[nodiscard]] bool saveNew(Kind kind, const QString &name, const QString &value);
[[nodiscard]] bool validMacroRecipe(const QString &value);
[[nodiscard]] bool validWorkgroupRecipe(const QString &value);
[[nodiscard]] QVariantList workgroupRecipes();
[[nodiscard]] QVariantList workgroupClippingArchives(const QString &name, const QString &revision);
[[nodiscard]] bool saveWorkgroupClippingArchives(const QString &name, const QString &revision, const QVariantList &archives);
[[nodiscard]] bool removeWorkgroupClippingArchives(const QString &name);
[[nodiscard]] bool saveWorkgroupRecipe(const QString &name, const QVariantList &sessions, const QString &revision,
                                       bool autoReviewWhenIdle = false, bool autoSendClippingsWhenIdle = false,
                                       const QStringList &mainToolbarItems = {}, bool configureMainToolbar = false,
                                       const QVariantMap &mainToolbarShortcuts = {},
                                       const QString &mainFileCommand = {}, const QString &mainUsageCommand = {},
                                       int mainUsageInterval = 60);
[[nodiscard]] QVariantMap parseWorkgroupUsageOutput(const QByteArray &output);
[[nodiscard]] bool removeWorkgroupRecipe(const QString &name, const QString &revision);
[[nodiscard]] QVariantList workgroupReviewPrompts();
[[nodiscard]] bool saveWorkgroupReviewPrompt(const QString &name, const QString &text);
[[nodiscard]] bool removeWorkgroupReviewPrompt(const QString &name);
[[nodiscard]] QString workgroupReviewSystemPrompt();
[[nodiscard]] QString workgroupReviewSystemPromptFile();
[[nodiscard]] bool saveWorkgroupReviewSystemPrompt(const QString &text);
[[nodiscard]] QString workgroupReviewSettingsFile();
[[nodiscard]] QString workgroupReviewModel();
[[nodiscard]] bool saveWorkgroupReviewModel(const QString &model);
[[nodiscard]] bool remove(Kind kind, const QString &name);
[[nodiscard]] bool exportFile(Kind kind, const QUrl &file);
[[nodiscard]] QByteArray portableEntry(Kind kind, const QString &name);
[[nodiscard]] QVariantMap reviewImportBytes(Kind kind, const QByteArray &bytes);
[[nodiscard]] bool importBytes(Kind kind, const QByteArray &bytes, const QString &revision, const QStringList &selected, bool replace);
[[nodiscard]] QVariantMap reviewImport(Kind kind, const QUrl &file);
[[nodiscard]] bool importFile(Kind kind, const QUrl &file, const QString &revision, const QStringList &selected, bool replace);
[[nodiscard]] bool validName(const QString &name);
[[nodiscard]] bool validText(const QString &text);
[[nodiscard]] bool validWatchPhrase(const QString &phrase);
[[nodiscard]] bool validWatchPattern(const QString &pattern);
[[nodiscard]] bool validWatchJobFilter(const QString &jobName);
[[nodiscard]] bool validWatchConditions(const QStringList &phrases, const QString &mode);
[[nodiscard]] std::optional<OutputWatchStyle> parseOutputWatchStyle(const QString &value);
[[nodiscard]] std::optional<QByteArray> expandOutputWatchInjectedData(const QString &valueTemplate, const QStringList &captures);
[[nodiscard]] bool validWatchAction(const QString &action, const QString &valueTemplate, const QString &variableName);
[[nodiscard]] bool validWatchEvent(const QString &eventType, const QString &eventFilter);
[[nodiscard]] bool saveComposedWatchRecipe(const QString &name, const QStringList &phrases, const QString &mode, bool repeat, const QString &revision);
[[nodiscard]] bool saveComposedWatchRecipe(const QString &name, const QStringList &phrases, const QString &mode, bool repeat,
    const QString &action, const QString &valueTemplate, const QString &variableName, bool stopProcessing, const QString &revision);
[[nodiscard]] QVariantList outputWatchRecipes();
[[nodiscard]] QVariantList macroRecipes();
[[nodiscard]] QVariantList orderedMacroSteps(const QVariantList &steps);
// Nullopt indicates incompatible or invalid declarations. Empty is a valid unparameterized recipe.
[[nodiscard]] std::optional<QVariantMap> macroInputs(const QVariantList &steps);
[[nodiscard]] bool saveMacroRecipe(const QString &name,const QVariantList &steps,const QString &revision);
[[nodiscard]] bool removeMacroRecipe(const QString &name,const QString &revision);
[[nodiscard]] bool saveOutputWatchRecipe(const QString &name, const QString &phrase, bool repeat, const QString &revision);
[[nodiscard]] bool saveRegexWatchRecipe(const QString &name, const QString &pattern, bool repeat, const QString &revision);
[[nodiscard]] bool saveRegexWatchRecipe(const QString &name, const QString &pattern, bool repeat, const QString &action,
    const QString &valueTemplate, const QString &variableName, bool stopProcessing, const QString &revision,
    bool instant = false, const QString &jobFilter = {});
[[nodiscard]] bool saveEventWatchRecipe(const QString &name,const QString &eventType,const QString &eventFilter,bool repeat,
    const QString &action,const QString &valueTemplate,const QString &variableName,bool stopProcessing,const QString &revision);
[[nodiscard]] bool removeOutputWatchRecipe(const QString &name, const QString &revision);
// Inspect and expand explicitly typed command parameters.
[[nodiscard]] QVariantMap templateInfo(const QString &text);
[[nodiscard]] QVariantMap expandTemplate(const QString &text, const QStringList &values, bool rawAccepted);
[[nodiscard]] bool validDestination(const QString &destination);
[[nodiscard]] QStringList sshAliases();
[[nodiscard]] QStringList sshAliasesFrom(const QString &file, const QString &baseDirectory);
[[nodiscard]] QString remoteProgram(const QString &mode);
[[nodiscard]] bool validSshProfile(const QString &destination, const QString &user, int port, const QString &jumpHost);
[[nodiscard]] bool validSshEnvironmentRules(const QString &rules);
[[nodiscard]] bool validSshEnvironment(const QStringList &environment);
[[nodiscard]] QStringList sshProfileArguments(const QString &destination, const QString &user = {}, int port = 0,
                                               const QString &jumpHost = {}, const QStringList &environment = {},
                                               const QString &identityFile = {}, const QString &proxyType = {},
                                               const QString &proxyHost = {}, int proxyPort = 0);
[[nodiscard]] QStringList reconnectingSshCommand(const QString &destination, const QString &user = {}, int port = 0,
                                                  const QString &jumpHost = {}, const QStringList &environment = {},
                                                  const QString &identityFile = {}, const QString &proxyType = {},
                                                  const QString &proxyHost = {}, int proxyPort = 0);
[[nodiscard]] QStringList remoteProjectCommand(const QString &destination,const QString &directory);
[[nodiscard]] QString workgroupWaitForChangesCommand(const QString &command);
[[nodiscard]] QString workgroupReviewCommand(const QString &command, const QString &prompt, const QString &model = {},
                                             const QString &systemPromptFile = {}, const QString &settingsFile = {});
[[nodiscard]] QString workgroupFileCommand(const QString &command, const QString &file, const QString &baseRevision);
[[nodiscard]] QStringList workgroupSshCommand(const QString &destination, int port, const QString &directory, const QString &command,
                                               bool waitForChanges = false);
[[nodiscard]] QStringList wslProjectCommand(const QString &distro,const QString &directory);
[[nodiscard]] QStringList containerProjectCommand(const QString &runtime,const QString &context,const QString &container,const QString &directory);
[[nodiscard]] QString serialProvider();
[[nodiscard]] QVariantList terminalAdvice(const QString &reviewedText,const QString &shell);
[[nodiscard]] QStringList remoteCommand(const QString &mode, const QString &destination, int localPort,
                                        const QString &targetHost, int targetPort, const QString &user = {},
                                        int sshPort = 0, const QString &jumpHost = {}, const QStringList &environment = {},
                                        const QString &identityFile = {}, const QString &proxyType = {},
                                        const QString &proxyHost = {}, int proxyPort = 0);
[[nodiscard]] QStringList muxCommand(const QString &name, bool create);
[[nodiscard]] QStringList muxSessionNames();
[[nodiscard]] bool muxSessionExists(const QString &name);
[[nodiscard]] bool muxSessionsExist(const QStringList &names);
[[nodiscard]] QStringList zellijCommand(const QString &name);
[[nodiscard]] QStringList zellijSessionNames();
[[nodiscard]] bool zellijSessionExists(const QString &name);
[[nodiscard]] bool zellijSessionsExist(const QStringList &names);
[[nodiscard]] QStringList serialDevices();
[[nodiscard]] QVariantList serialProfiles();
// Empty revision creates a new profile; replace/remove must match reviewed data.
[[nodiscard]] bool saveSerialProfile(const QString &name, int baud, int dataBits, int stopBits,
                                     const QString &parity, const QString &flow, const QString &revision);
[[nodiscard]] bool removeSerialProfile(const QString &name, const QString &revision);
[[nodiscard]] bool serialFramingValid(int baud, int dataBits, int stopBits, const QString &parity, const QString &flow);
[[nodiscard]] QStringList serialCommand(const QString &device, int baud, int dataBits = 8, int stopBits = 1,
                                       const QString &parity = QStringLiteral("n"), const QString &flow = QStringLiteral("n"));
[[nodiscard]] QStringList telnetCommand(const QString &host, int port, bool confirmed);
[[nodiscard]] QVariantList parseMuxSessions(const QByteArray &bytes);
[[nodiscard]] QVariantList parseZellijSessions(const QByteArray &bytes);
}
