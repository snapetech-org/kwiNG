// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once
#include <optional>

#include <QString>
#include <QByteArray>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QUrl>

namespace Kwi::WorkflowStore
{
// Store only user-authored text and explicit SSH destinations. No credentials,
// input history or automatically captured terminal output enter this store.
enum class Kind { Snippets, Hosts, SerialProfiles, OutputWatchRecipes, MacroRecipes, TunnelRecipes };
constexpr qsizetype MaxText = 16384;
[[nodiscard]] QVariantList entries(Kind kind);
[[nodiscard]] bool save(Kind kind, const QString &name, const QString &value);
[[nodiscard]] bool saveSnippet(const QString &name, const QString &text, const QString &group, const QStringList &tags);
[[nodiscard]] bool saveHost(const QString &name, const QString &destination, const QString &group, const QStringList &tags,
                            const QString &identityFile = {}, const QString &certificateFile = {}, const QString &identityAgent = {},
                            int port = 0, bool replaceExisting = true);
[[nodiscard]] QVariantList hostGroups();
[[nodiscard]] QVariantMap hostGroupSettings(const QString &group);
[[nodiscard]] bool saveHostGroup(const QString &group, const QString &user, int port, const QString &jumpHost);
[[nodiscard]] bool saveNew(Kind kind, const QString &name, const QString &value);
[[nodiscard]] bool validMacroRecipe(const QString &value);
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
[[nodiscard]] bool validWatchJobFilter(const QString &filter);
[[nodiscard]] bool validWatchNotificationTemplate(const QString &text);
[[nodiscard]] bool validWatchSendTextTemplate(const QString &text);
[[nodiscard]] bool validWatchTitleTemplate(const QString &text);
[[nodiscard]] bool validWatchStatusColor(const QString &color);
[[nodiscard]] bool validWatchUserVariableName(const QString &name);
[[nodiscard]] bool validWatchHighlightMode(const QString &mode);
[[nodiscard]] bool validWatchHighlightColor(const QString &color);
[[nodiscard]] bool validEventWatch(const QString &eventType, const QString &filter);
[[nodiscard]] bool validWatchConditions(const QStringList &phrases, const QString &mode);
[[nodiscard]] bool saveComposedWatchRecipe(const QString &name, const QStringList &phrases, const QString &mode, bool repeat, const QString &revision, const QString &jobFilter = {});
[[nodiscard]] QVariantList outputWatchRecipes();
[[nodiscard]] QVariantList macroRecipes();
[[nodiscard]] QVariantList tunnelRecipes();
[[nodiscard]] QVariantList orderedMacroSteps(const QVariantList &steps);
// Nullopt indicates incompatible or invalid declarations. Empty is a valid unparameterized recipe.
[[nodiscard]] std::optional<QVariantMap> macroInputs(const QVariantList &steps);
[[nodiscard]] bool saveMacroRecipe(const QString &name,const QVariantList &steps,const QString &revision);
[[nodiscard]] bool removeMacroRecipe(const QString &name,const QString &revision);
[[nodiscard]] bool saveTunnelRecipe(const QString &name, const QString &type, const QString &destination,
                                    int listenPort, const QString &target, int targetPort, bool reconnect,
                                    const QString &revision, const QString &sourcePath = {}, const QString &sourceRevision = {});
[[nodiscard]] bool removeTunnelRecipe(const QString &name, const QString &revision);
[[nodiscard]] bool saveOutputWatchRecipe(const QString &name, const QString &phrase, bool repeat, const QString &revision, const QString &jobFilter = {});
[[nodiscard]] bool saveRegexWatchRecipe(const QString &name, const QString &pattern, bool repeat, bool instant,
                                        const QString &revision, const QString &jobFilter = {},
                                        bool captureOutput = false, bool markOnMatch = false,
                                        const QString &sendTextTemplate = {}, const QString &highlightMode = {},
                                        const QString &highlightForegroundColor = {},
                                        const QString &highlightBackgroundColor = {}, const QString &titleTemplate = {},
                                        const QString &statusTemplate = {}, const QString &statusIndicatorColor = {},
                                        const QString &statusTextColor = {}, bool stopProcessing = false,
                                        const QString &userVariableName = {}, const QString &userVariableTemplate = {});
[[nodiscard]] bool saveEventWatchRecipe(const QString &name, const QString &eventType, const QString &filter,
                                        bool repeat, const QString &revision, const QString &jobFilter = {},
                                        const QString &notificationTemplate = {}, bool markOnMatch = false,
                                        const QString &sendTextTemplate = {}, const QString &titleTemplate = {},
                                        const QString &statusTemplate = {}, const QString &statusIndicatorColor = {},
                                        const QString &statusTextColor = {}, bool stopProcessing = false,
                                        const QString &userVariableName = {}, const QString &userVariableTemplate = {});
[[nodiscard]] bool removeOutputWatchRecipe(const QString &name, const QString &revision);
// Inspect and expand explicitly typed command parameters.
[[nodiscard]] QVariantMap templateInfo(const QString &text);
[[nodiscard]] QVariantMap expandTemplate(const QString &text, const QStringList &values, bool rawAccepted);
[[nodiscard]] bool validDestination(const QString &destination);
[[nodiscard]] QStringList sshAliases();
[[nodiscard]] QStringList sshAliasesFrom(const QString &file, const QString &baseDirectory);
[[nodiscard]] QString remoteProgram(const QString &mode);
[[nodiscard]] QStringList reconnectingSshCommand(const QString &destination);
[[nodiscard]] QStringList savedSshCommand(const QString &name, bool reconnect);
[[nodiscard]] QStringList savedRemoteCommand(const QString &name, const QString &mode, int localPort,
                                             const QString &targetHost, int targetPort);
[[nodiscard]] QVariantList defaultKnownHostFiles();
[[nodiscard]] QVariantMap knownHostKeyReview(const QString &destination, int port, const QString &knownHostsFile = {},
                                             const QString &hostKeyAlias = {});
[[nodiscard]] bool removeKnownHostKeys(const QString &destination, int port, const QString &revision,
                                       bool confirmed, const QString &knownHostsFile = {},
                                       const QString &hostKeyAlias = {});
[[nodiscard]] QStringList remoteProjectCommand(const QString &destination,const QString &directory);
[[nodiscard]] QStringList wslProjectCommand(const QString &distro,const QString &directory);
[[nodiscard]] QStringList containerProjectCommand(const QString &runtime,const QString &context,const QString &container,const QString &directory);
[[nodiscard]] QString serialProvider();
[[nodiscard]] QVariantList terminalAdvice(const QString &reviewedText,const QString &shell);
[[nodiscard]] QStringList remoteCommand(const QString &mode, const QString &destination, int localPort,
                                        const QString &targetHost, int targetPort);
[[nodiscard]] QStringList muxCommand(const QString &name, bool create);
[[nodiscard]] bool muxSessionExists(const QString &name);
[[nodiscard]] bool muxSessionsExist(const QStringList &names);
[[nodiscard]] QStringList zellijCommand(const QString &name);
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
