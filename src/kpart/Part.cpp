// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "Part.h"

#include "DesktopIntegration.h"
#include "PresetProperties.h"
#include "Session.h"
#include "TabModel.h"
#include "TerminalTab.h"
#include "TerminalSession.h"
#include "TerminalView.h"
#include "settings/TerminalPresets.h"
#include "settings/TerminalSettings.h"
#include "ui/LinkActions.h"
#include "ui/SettingsDialog.h"
#include "ui/TabIcons.h"
#include "ui/TerminalWidget.h"
#include "ui/TextFormatting.h"
#include "ui/WebShortcuts_p.h"

#include <KActionCollection>
#include <KColorScheme>
#include <KColorUtils>
#include <KIO/KUriFilterSearchProviderActions>
#include <KLocalizedString>
#include <KMessageBox>
#include <KStandardActions>
#include <KXMLGUIClient>
#include <KXMLGUIFactory>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFontMetrics>
#include <QIcon>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QPalette>
#include <QPoint>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>
#include <QWidgetAction>
#include <QtGlobal>
#include <algorithm>
#include <optional>
#include <unistd.h>
#include <utility>

namespace Kwi
{
class Part::Page final : public QWidget
{
public:
    explicit Page(QWidget *parent)
        : QWidget{parent}
        , terminal{new TerminalWidget}
    {
        setFocusPolicy(Qt::StrongFocus);
        auto *contents = new QVBoxLayout(this);
        contents->setContentsMargins(0, 0, 0, 0);
    }

    ~Page() override
    {
        // Delete the detached Quick widget even if reattachment never ran.
        delete terminal;
    }

    void detach()
    {
        if (terminal->parentWidget() != this) {
            return;
        }

        const bool focused{hasFocus() || window()->focusWidget() == terminal};
        setFocusProxy(nullptr);
        layout()->removeWidget(terminal);
        terminal->hide();
        terminal->setParent(nullptr);

        // Yakuake can request focus through this cached pointer while Quick is detached.
        terminal->setFocusProxy(this);

        if (focused) {
            setFocus(Qt::OtherFocusReason);
        }
    }

    void attach()
    {
        if (terminal->parentWidget() == this) {
            return;
        }

        const bool focused{hasFocus() || window()->focusWidget() == this};
        terminal->setFocusProxy(nullptr);
        layout()->addWidget(terminal);
        setFocusProxy(terminal);
        terminal->show();

        if (focused) {
            terminal->setFocus(Qt::OtherFocusReason);
        }
    }

    TerminalWidget *const terminal;
};

namespace
{
class TerminalActionsClient final : public KXMLGUIClient
{
    Q_DISABLE_COPY_MOVE(TerminalActionsClient)

public:
    TerminalActionsClient()
    {
        setComponentName(QStringLiteral("kwipart"), i18nd("kwi", "kwiNG Terminal"));

        // Dolphin builds against our QTabWidget, where a MenuBar would cover the terminal.
        setXML(QStringLiteral("<gui name=\"kwipart\" version=\"1\" translationDomain=\"kwi\"/>"));
    }
};
}

Part::Part(QWidget *, QObject *parent, const KPluginMetaData &metadata, const QVariantList &)
    : KParts::ReadOnlyPart{parent, metadata}
    , m_settings{new TerminalSettings(this)}
    , m_presets{new TerminalPresets(m_settings, this)}
    , m_sessions{new TabModel(m_settings, m_presets, this)}
    , m_desktop{new DesktopIntegration(m_sessions, DesktopIntegration::Mode::Embedded, this)}
    , m_tabs{new QTabWidget}
    , m_terminalClient{std::make_unique<TerminalActionsClient>()}
{
    setComponentName(QStringLiteral("kwipart"), i18nd("kwi", "kwiNG Terminal"));
    setWidget(m_tabs);
    m_tabs->setObjectName(QStringLiteral("kwiPartTabs"));
    m_tabs->setAccessibleName(i18ndc("kwi", "@info:accessibility", "Terminal tabs"));
    m_tabs->setAccessibleDescription(i18ndc("kwi", "@info:accessibility", "Use the Previous Tab and Next Tab actions to move between terminal sessions."));
    m_tabs->setDocumentMode(true);
    m_tabs->setTabsClosable(true);
    m_tabs->setUsesScrollButtons(true);
    m_tabs->setTabBarAutoHide(m_settings->autoHideTabBar());
    connect(m_settings, &TerminalSettings::autoHideTabBarChanged, m_tabs, [this] {
        m_tabs->setTabBarAutoHide(m_settings->autoHideTabBar());
    });
    m_tabs->tabBar()->installEventFilter(this);
    m_tabs->setMovable(true);
    m_tabs->installEventFilter(this);

    const auto updateTabPosition = [this] {
        const auto position{m_settings->tabBarPosition()};
        m_tabs->setTabPosition(position == TerminalSettings::Left ? QTabWidget::West
                               : position == TerminalSettings::Bottom ? QTabWidget::South : QTabWidget::North);
    };

    connect(m_settings, &TerminalSettings::tabBarPositionChanged, m_tabs, updateTabPosition);
    updateTabPosition();

    connect(m_tabs, &QObject::destroyed, this, [this] {
        m_destroying = true;
        m_pages.clear();
        m_tabs = nullptr;
    });

    insertChildClient(m_terminalClient.get());
    m_terminalClient->actionCollection()->addAssociatedWidget(m_tabs);
    setupActions();

    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (!m_syncingTabs) {
            m_sessions->activateSession(m_pages.key(static_cast<Page *>(m_tabs->widget(index))));
        }
    });

    connect(m_tabs, &QTabWidget::tabCloseRequested, m_sessions, [this](int index) {
        m_sessions->closeTab(index);
    });

    connect(m_tabs->tabBar(), &QTabBar::tabMoved, this, [this](int from, int to) {
        if (m_syncingTabs) return;
        auto *moved = m_sessions->tabAt(from);
        m_sessions->moveTab(from, to);
        // A drag across the pin boundary can be clamped without moving any model rows.
        syncTabOrder(m_sessions->indexOfTab(moved));
    });
    connect(m_tabs, &QTabWidget::tabBarDoubleClicked, this, [this](int index) {
        if (index < 0) newTab();
        else renameSession(m_pages.key(static_cast<Page *>(m_tabs->widget(index))));
    });
    m_tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);

    connect(m_tabs->tabBar(), &QWidget::customContextMenuRequested, this, [this](QPoint position) {
        const int index{m_tabs->tabBar()->tabAt(position)};

        tabContextMenu(m_tabs->tabBar()->mapToGlobal(position), index < 0 ? nullptr : m_pages.key(static_cast<Page *>(m_tabs->widget(index))));
    });

    connect(m_sessions, &TabModel::rowsMoved, this, [this](const QModelIndex &, int from, int, const QModelIndex &, int destination) {
        // TabModel moves one row at a time. Qt reports the destination before removal.
        syncTabOrder(destination > from ? destination - 1 : destination);
    });
    connect(m_sessions, &TabModel::sessionAdded, this, &Part::addSessionWidget);
    connect(m_sessions, &TabModel::sessionRemoved, this, &Part::removeSessionWidget);
    connect(m_sessions, &TabModel::currentIndexChanged, this, &Part::activateSession);
    connect(m_sessions, &TabModel::allClosed, this, &QObject::deleteLater);
    connect(m_sessions, &TabModel::closeConfirmationRequested, this, [this](quint64 requestId, TabModel::CloseScope scope, const QString &title) {
        if (scope == TabModel::CloseScope::Tab || scope == TabModel::CloseScope::Session || scope == TabModel::CloseScope::Tabs) {
            showCloseConfirmation(requestId, title, scope == TabModel::CloseScope::Tabs);
        }
    });

    connect(qApp, &QApplication::focusChanged, this, &Part::updateHostFocus);
    connect(m_desktop, &DesktopIntegration::errorChanged, this, [this] {
        if (activeWidget()) {
            activeWidget()->setHostError(m_desktop->errorString());
        }
    });

    connect(m_desktop, &DesktopIntegration::sessionActivationRequested, this, [this](TerminalSession *session) {
        if (auto *page = m_pages.value(session)) {
            page->setFocus(Qt::OtherFocusReason);
        }

        updateHostFocus();
    });

    // Leave the first session dormant so the host can attach a PTY or choose a program.
    addSession({}, {}, false);
}

Part::~Part()
{
    m_destroying = true;

    // Hosts may disconnect widget signals before teardown, so unplug the clients here.
    if (factory()) {
        factory()->removeClient(this);
    }

    // Release the scene before its sessions, unless the host already deleted widget().
    if (widget()) {
        delete widget();
    }

    m_pages.clear();
    removeChildClient(m_terminalClient.get());
    delete m_desktop;
    delete m_sessions;
}

TerminalSession *Part::activeSession() const
{
    return m_sessions->currentSession();
}

TerminalWidget *Part::activeWidget() const
{
    auto *page = m_pages.value(activeSession());

    return page && page->terminal->terminalView() ? page->terminal : nullptr;
}

void Part::addSession(const QString &presetName, const QString &directory, bool start)
{
    if (!directory.isEmpty() && (!QDir::isAbsolutePath(directory) || directory.contains(QChar::Null))) {
        return;
    }

    auto ownedSession = std::make_unique<TerminalSession>(m_settings, m_presets);

    if (!presetName.isEmpty() && !ownedSession->setCurrentPreset(presetName)) {
        return;
    }

    LaunchRequest request{};
    request.directory = directory;
    request.contextDirectory = currentWorkingDirectory();
    auto *session = ownedSession.release();
    m_launchRequests.insert(session, request);
    m_sessions->adoptSession(session);

    if (start) {
        QTimer::singleShot(0, session, [this, session] {
            startShell(session);
        });
    }
}

void Part::addSessionWidget(TerminalSession *session)
{
    auto *container = new Page(m_tabs);
    auto *page = container->terminal;

    if (!m_embeddingPending) {
        container->attach();
    }

    page->setObjectName(QStringLiteral("kwiPartTerminal"));
    page->installEventFilter(this);
    page->setSession(session);
    m_pages.insert(session, container);
    m_syncingTabs = true;
    auto *tab = m_sessions->tabForSession(session);
    m_tabs->insertTab(m_sessions->indexOfTab(tab), container, QString{});
    m_syncingTabs = false;

    connect(
        page,
        &TerminalWidget::overrideShortcut,
        this,
        [this](QKeyEvent *event, bool &override) {
            // Preserve Part shortcuts even when Kate reserves the other terminal keys.
            const QKeySequence pressed{event->keyCombination()};
            const auto actions = m_terminalClient->actionCollection()->actions();

            for (auto *action : actions) {
                if (!action->isEnabled()) {
                    continue;
                }

                const auto shortcuts = action->shortcuts();

                if (std::ranges::any_of(shortcuts, [&pressed](const QKeySequence &shortcut) {
                        return pressed.matches(shortcut) != QKeySequence::NoMatch;
                    })) {
                    override = false;

                    return;
                }
            }

            Q_EMIT overrideShortcut(event, override);
        },
        Qt::DirectConnection);

    connect(page, &TerminalWidget::canFindNextChanged, this, &Part::updateActions);
    connect(page, &TerminalWidget::contextMenuRequested, this, &Part::contextMenu);
    connect(page, &TerminalWidget::linkActivated, m_desktop, &DesktopIntegration::openUrl);
    connect(page, &TerminalWidget::pasteConfirmationRequested, this, [this](Session *origin, const QString &text,
                                                                             bool multiline, bool controlCodes, bool large) {
        auto *dialog = new QMessageBox(QMessageBox::Warning,
                                       i18nd("kwi", "Review Paste"),
                                       i18nd("kwi", "Pasting this text may run commands."),
                                       QMessageBox::Ok | QMessageBox::Cancel,
                                       widget()->window());
        dialog->setAttribute(Qt::WA_DeleteOnClose);

        connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
        dialog->setTextFormat(Qt::PlainText);
        dialog->setDetailedText(TextFormatting::escapeBidiControls(origin ? origin->sanitizedPasteText(text) : text));
        QStringList reasons;
        if (multiline) reasons.append(i18nd("kwi", "The paste contains multiple lines."));
        if (controlCodes) reasons.append(i18nd("kwi", "Terminal control characters will be removed before pasting."));
        if (large) reasons.append(i18nd("kwi", "The paste is larger than 16 KiB and may take time to process."));
        dialog->setInformativeText(reasons.join(QLatin1Char('\n')));
        dialog->setDefaultButton(QMessageBox::Cancel);
        dialog->button(QMessageBox::Ok)->setText(i18nd("kwi", "Paste"));
        auto *doNotAskAgain = new QCheckBox(i18ndc("kwi", "@option:check", "Do not ask again"), dialog);
        doNotAskAgain->setEnabled(!m_settings->isConfirmMultilinePasteImmutable());
        const auto terminalSession = qobject_cast<TerminalSession *>(origin);
        const bool privilegeBoundary = terminalSession && terminalSession->privilegeBoundary();
        const QString reviewedContext = terminalSession ? terminalSession->contextRevision() : QString{};
        const QString reviewedMode = origin ? origin->pasteContext() : QString{};
        if (multiline && !controlCodes && !large && !privilegeBoundary) dialog->setCheckBox(doNotAskAgain);
        const QPointer<Session> target{origin};

        connect(dialog, &QMessageBox::finished, this, [this, target, text, doNotAskAgain, multiline, controlCodes, large,
                                                        privilegeBoundary, reviewedContext, reviewedMode](int result) {
            const auto current = qobject_cast<TerminalSession *>(target.data());
            if (result == QMessageBox::Ok && current && activeSession() == target
                && current->contextRevision() == reviewedContext && current->pasteContext() == reviewedMode
                && target->pasteApprovedText(text)) {
                if (multiline && !controlCodes && !large && !privilegeBoundary && doNotAskAgain->isChecked()) {
                    m_settings->setConfirmMultilinePaste(false);
                    if (!m_settings->saveChanges()) m_settings->setConfirmMultilinePaste(true);
                }
            }
        });

        dialog->open();
    });

    connect(tab, &TerminalTab::titleChanged, container, [this, session, tab] {
        if (m_destroying) {
            return;
        }

        updateTabAppearance(session);

        if (activeSession() == session) {
            Q_EMIT setWindowCaption(tab->title());
        }
    });

    connect(session, &Session::foregroundCommandChanged, container, [this, session, tab] {
        // Kate AppOutput uses this signal to refresh process state even with a fixed caption.
        if (!m_destroying && activeSession() == session) {
            Q_EMIT setWindowCaption(tab->title());
        }
    });

    connect(session, &TerminalSession::workingDirectoryChanged, this, [this, session](const QString &directory) {
        if (activeSession() == session) {
            Q_EMIT currentDirectoryChanged(directory);
        }
    });

    connect(session, &TerminalSession::activityDetected, this, [this, session] {
        if (activeSession() == session) {
            Q_EMIT activityDetected();
        }
    });

    connect(session, &TerminalSession::silenceDetected, this, [this, session] {
        if (activeSession() == session) {
            Q_EMIT silenceDetected();
        }
    });

    connect(session, &TerminalSession::monitoringChanged, this, &Part::updateActions);
    const auto updateTab = [this, session] {
        updateTabAppearance(session);
    };

    connect(tab, &TerminalTab::appearanceChanged, container, updateTab);
    connect(tab, &TerminalTab::organizationChanged, container, updateTab);
    connect(tab, &TerminalTab::organizationChanged, this, &Part::updateActions);
    connect(session, &TerminalSession::iconNameChanged, container, updateTab);
    connect(session, &Session::programStatusChanged, container, updateTab);
    connect(m_settings, &TerminalSettings::showTabStatusIconsChanged, container, updateTab);
    connect(session, &TerminalSession::unreadOutputChanged, container, updateTab);
    connect(session, &TerminalSession::privatePaneChanged, container, updateTab);
    connect(session, &TerminalSession::readOnlyChanged, container, updateTab);
    updateTab();

    connect(session, &TerminalSession::readOnlyChanged, this, &Part::updateActions);
    connect(session, &Session::activeChanged, this, &Part::updateActions);
    connect(session, &Session::alternateScreenChanged, this, &Part::updateActions);

    if (auto *terminal = page->terminalView()) {
        connect(terminal, &TerminalView::selectionChanged, this, &Part::updateActions);
        connect(terminal, &TerminalView::keyboardSelectionChanged, this, &Part::updateActions);
        connect(terminal, &TerminalView::activeFocusChanged, this, &Part::updateActions);
        connect(terminal, &QObject::destroyed, this, &Part::updateActions);
    }

    activateSession();
}

// Keep user text literal for accessibility and filtering. Only Qt widget
// captions and actions interpret ampersands as mnemonic markers.
static QString tabLabel(const TerminalTab *tab)
{
    const auto label = tab->group().isEmpty() ? tab->title() : tab->group() + QStringLiteral(" · ") + tab->title();
    return label.isEmpty() ? i18ndc("kwi", "@info:accessibility", "Terminal") : label;
}

static QString literal(QString value)
{
    return value.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

void Part::updateTabAppearance(TerminalSession *session)
{
    if (m_destroying) {
        return;
    }

    QColor color;
    auto *tab = m_sessions->tabForSession(session);
    if (!tab || !m_pages.contains(session)) return;
    const int index{m_tabs->indexOf(m_pages.value(session))};
    if (index < 0) return;
    QString accessibleName = tabLabel(tab);
    m_tabs->setTabText(index, literal(session->hasUnreadOutput() ? QStringLiteral("● ") + accessibleName : accessibleName));
    for (auto side : {QTabBar::LeftSide, QTabBar::RightSide}) {
        if (auto *button = m_tabs->tabBar()->tabButton(index, side)) button->setEnabled(!tab->pinned());
    }
    QStringList statusHints;
    if (tab->pinned()) {
        const auto hint = i18ndc("kwi", "@info:tooltip", "Pinned tab — unpin to close");
        statusHints.append(hint);
        accessibleName += QStringLiteral(", ") + hint;
    }

    if (session->privatePane()) {
        accessibleName = i18ndc("kwi", "@info:accessibility", "%1, private session", accessibleName);
        statusHints.append(i18ndc("kwi", "@info:tooltip", "Private session"));
    }

    if (session->isReadOnly()) {
        accessibleName = i18ndc("kwi", "@info:accessibility", "%1, read-only", accessibleName);
        statusHints.append(i18ndc("kwi", "@info:tooltip", "Read-only"));
    }

    if (session->hasUnreadOutput()) {
        const auto &palette = m_tabs->palette();
        const QColor activeColor{KColorScheme{palette.currentColorGroup(), KColorScheme::Window}.foreground(KColorScheme::ActiveText).color()};
        // HACK: Use a 50/50 blend of normal and active text colors. This works
        // around many (especially light) color schemes not providing pleasing
        // contrast between `activeTextColor` and the background. It's not great
        // to let the color schemes get away with this, but it's pragmatic for
        // now. On the back of Union theming, we may revisit tab button theming
        // later on and perhaps move toward background effects.
        color = KColorUtils::mix(palette.text().color(), activeColor);
        accessibleName = i18ndc("kwi", "@info:accessibility", "%1, new output", accessibleName);
        statusHints.append(i18ndc("kwi", "@info:tooltip", "New output"));
    }

    QIcon icon;

    if (session->bellPending()) {
        accessibleName = i18ndc("kwi", "@info:accessibility", "%1, terminal bell", accessibleName);
        statusHints.prepend(i18ndc("kwi", "@info:tooltip", "Terminal bell"));
        icon = TabIcons::bell();
    } else if (m_settings->showTabStatusIcons() || !tab->customIcon().isEmpty()) {
        const auto program = session->programStatusIcon();
        const auto status = session->attention() || program.isEmpty() ? session->iconName() : program;
        icon = TabIcons::terminal(m_settings->showTabStatusIcons() ? status : QString{}, tab->customIcon());
    }
    if (m_settings->showTabStatusIcons()) {
        const auto description = session->programStatusDescription();
        if (!description.isEmpty()) {
            statusHints.append(description);
            accessibleName += QStringLiteral(", ") + description;
        }
    }

    if (!tab->tabColor().isEmpty()) {
        // Keep the label and unread-output colours legible on any host palette.
        const auto size = m_tabs->iconSize().expandedTo(QSize(16, 16));
        const auto scale = m_tabs->devicePixelRatioF();
        QPixmap badge(size * scale);
        badge.setDevicePixelRatio(scale);
        badge.fill(Qt::transparent);
        QPainter painter(&badge);
        icon.paint(&painter, 0, 0, size.width(), size.height());
        painter.setPen(m_tabs->palette().windowText().color());
        painter.setBrush(QColor(tab->tabColor()));
        painter.drawEllipse(0, size.height() - 7, 6, 6);
        painter.end();
        icon = QIcon(badge);
    }
    statusHints.append(i18ndc("kwi", "@info:tooltip", "Right-click for tab options or double-click to rename. Press Shift+F10 for the menu."));
    m_tabs->setTabIcon(index, icon);
    m_tabs->tabBar()->setTabTextColor(index, color);
    m_tabs->tabBar()->setAccessibleTabName(index, accessibleName);
    m_tabs->setTabToolTip(index, TextFormatting{}.plainTextToHtml(statusHints.join(QStringLiteral(", "))));
}

void Part::removeSessionWidget(TerminalSession *session)
{
    if (m_destroying) {
        return;
    }

    m_pendingPtys.remove(session);
    m_launchRequests.remove(session);
    auto *page = m_pages.take(session);

    if (!page) {
        return;
    }

    m_syncingTabs = true;
    m_tabs->removeTab(m_tabs->indexOf(page));
    m_syncingTabs = false;
    delete page;
}

void Part::syncTabOrder(int index)
{
    if (m_destroying || m_syncingTabs || index < 0 || index >= m_sessions->count() || m_tabs->count() != m_sessions->count()) return;
    const int actual = m_tabs->indexOf(m_pages.value(m_sessions->tabAt(index)->currentSession()));
    if (actual < 0 || actual == index) return;
    m_syncingTabs = true;
    m_tabs->tabBar()->moveTab(actual, index);
    m_syncingTabs = false;
}

void Part::activateSession()
{
    if (m_destroying) {
        return;
    }

    auto *page = m_pages.value(activeSession());

    if (page) {
        m_syncingTabs = true;
        m_tabs->setCurrentWidget(page);
        m_syncingTabs = false;
        m_tabs->setFocusProxy(page);

        // Hotspot installs a filter on widget()->focusWidget() before showing the Part.
        // Set the proxy's focus now so that lookup succeeds.
        page->setFocus(Qt::OtherFocusReason);

        Q_EMIT setWindowCaption(m_sessions->currentTab()->title());

        const auto directory = currentWorkingDirectory();

        if (!directory.isEmpty()) {
            Q_EMIT currentDirectoryChanged(directory);
        }
    }

    updateActions();
    updateHostFocus();
}

void Part::startShell(TerminalSession *session, const QString &directory)
{
    auto *page = m_pages.value(session);

    if (!session || !page || !page->terminal->terminalView()
        || (session->state() != Session::State::NotStarted && session->state() != Session::State::Failed)) {
        return;
    }

    auto request = m_launchRequests.value(session);

    if (!directory.isEmpty()) {
        request.directory = directory;
    }

    auto launch = resolveLaunch(session->launchSettings(), request);
    launch.environmentChanges.insert(QStringLiteral("KWI_SESSION_ID"), std::nullopt);
    const auto pty = m_pendingPtys.take(session);
    page->terminal->setHostError({});
    session->start(launch, pty.fileDescriptor());
}

void Part::startProgram(const QString &program, const QStringList &arguments)
{
    auto *session = activeSession();

    if (!session || !activeWidget() || (session->state() != Session::State::NotStarted && session->state() != Session::State::Failed)) {
        return;
    }

    if (program.isEmpty()) {
        startShell(session);

        return;
    }

    // Konsole's published callers supply argv[0], unlike QProcess.
    auto request = m_launchRequests.value(session);
    request.command = QStringList{program} + (arguments.isEmpty() ? QStringList{} : arguments.mid(1));
    auto launch = resolveLaunch(session->launchSettings(), request);
    launch.environmentChanges.insert(QStringLiteral("KWI_SESSION_ID"), std::nullopt);
    const auto pty = m_pendingPtys.take(session);
    activeWidget()->setHostError({});
    session->start(launch, pty.fileDescriptor());
}

void Part::showShellInDir(const QString &directory)
{
    startShell(activeSession(), directory);
}

void Part::sendInput(const QString &text)
{
    if (auto *session = activeSession()) {
        session->sendInput(text);
    }
}

int Part::terminalProcessId()
{
    return activeSession() ? activeSession()->processId() : 0;
}

int Part::foregroundProcessId()
{
    const QPointer<TerminalSession> session{activeSession()};

    if (session) {
        // Hosts use this query to decide whether sending shell commands is safe.
        session->refreshProcessInfo();
    }

    return session ? session->foregroundCommandId() : -1;
}

QString Part::foregroundProcessName()
{
    const QPointer<TerminalSession> session{activeSession()};

    if (session) {
        session->refreshProcessInfo();
    }

    return session ? session->foregroundCommandName() : QString{};
}

QString Part::currentWorkingDirectory() const
{
    return activeSession() ? activeSession()->workingDirectory() : QString{};
}

QStringList Part::availableProfiles() const
{
    return m_presets->names();
}

QString Part::currentProfileName() const
{
    return activeSession() ? activeSession()->currentPresetName() : QString{};
}

bool Part::setCurrentProfile(const QString &name)
{
    return activeSession() && activeSession()->setCurrentPreset(name);
}

QVariant Part::profileProperty(const QString &name) const
{
    return PresetProperties::property(activeSession(), name);
}

void Part::createSession(const QString &presetName, const QString &directory)
{
    addSession(presetName, directory, true);
}

void Part::newTab()
{
    const QString selected{currentProfileName()};
    addSession(m_presets->preset(selected) ? selected : m_presets->defaultPresetName(), {}, true);
}

void Part::setMonitorSilenceEnabled(bool enabled)
{
    if (auto *session = activeSession()) {
        session->setMonitorSilence(enabled);
    }
}

void Part::setMonitorActivityEnabled(bool enabled)
{
    if (auto *session = activeSession()) {
        session->setMonitorActivity(enabled);
    }
}

bool Part::isBlurEnabled()
{
    return m_settings->backgroundBlur() && m_settings->backgroundOpacity() < 1.0;
}

void Part::openTeletype(int fd, bool runShell)
{
    auto *session = activeSession();

    if (!session || !activeWidget() || (session->state() != Session::State::NotStarted && session->state() != Session::State::Failed)) {
        return;
    }

    const QDBusUnixFileDescriptor pty{fd};

    if (!pty.isValid() || !isatty(pty.fileDescriptor())) {
        activeWidget()->setHostError(i18nd("kwi", "The supplied terminal descriptor is invalid."));

        return;
    }

    activeWidget()->setHostError({});
    m_pendingPtys.remove(session);

    if (runShell) {
        m_pendingPtys.insert(session, pty);

        // Allow startProgram() in the same host call to override the default shell.
        if (m_tabs->isVisible()) {
            QTimer::singleShot(0, session, [this, session] {
                startShell(session);
            });
        }
    } else {
        session->attachTeletype(pty.fileDescriptor());
    }
}

bool Part::openFile()
{
    return false;
}

bool Part::openUrl(const QUrl &url)
{
    setUrl(url);

    Q_EMIT started(nullptr);

    showShellInDir(url.isLocalFile() ? url.toLocalFile() : QDir::homePath());

    Q_EMIT completed();

    return true;
}

void Part::showSettings(QWidget *parent)
{
    SettingsDialog::showDialog(parent ? parent : widget()->window(), m_settings, m_presets);
}

void Part::showManageProfilesDialog(QWidget *parent)
{
    SettingsDialog::showDialog(parent ? parent : widget()->window(), m_settings, m_presets, currentProfileName(), SettingsDialog::Page::Presets);
}

void Part::showEditCurrentProfileDialog(QWidget *parent)
{
    SettingsDialog::showDialog(parent ? parent : widget()->window(), m_settings, m_presets, currentProfileName(), SettingsDialog::Page::Presets);
}

void Part::setContextMenuAdditionalActions(const QList<QAction *> &actions)
{
    m_additionalActions.clear();

    for (auto *action : actions) {
        if (action) {
            m_additionalActions.append(action);
        }
    }
}

void Part::setupActions()
{
    auto *collection = m_terminalClient->actionCollection();
    const auto add = [this, collection](const char *id, const QString &text, const char *icon, const QKeySequence &shortcut, auto callback) {
        auto *action = collection->addAction(QString::fromLatin1(id));
        action->setText(text);
        action->setIcon(QIcon::fromTheme(QString::fromLatin1(icon)));

        if (!shortcut.isEmpty()) {
            KActionCollection::setDefaultShortcut(action, shortcut);
        }

        connect(action, &QAction::triggered, this, callback);

        return action;
    };

    auto *selection = add("selection-mode", i18ndc("kwi", "@action", "Keyboard Selection Mode"), "edit-select",
                          QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D), [this] {
        if (auto *page = activeWidget()) {
            page->setFocus(Qt::ShortcutFocusReason);
            page->terminalView()->toggleSelectionMode();
            updateActions();
        }
    });
    selection->setCheckable(true);
    selection->setAutoRepeat(false);
    selection->setStatusTip(i18ndc("kwi", "@info:status", "Use the arrow keys to select text, Enter to copy or Escape to cancel."));

    add("terminal-help", i18ndc("kwi", "@action", "Terminal Help…"), "help-contents",
        QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F1), [this, collection] {
        auto *dialog = new QDialog(widget()->window());
        dialog->setObjectName(QStringLiteral("embeddedTerminalHelp"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
        dialog->setWindowTitle(i18ndc("kwi", "@title:window", "Terminal Help"));
        auto *layout = new QVBoxLayout(dialog);
        auto *guide = new QTextBrowser(dialog);
        guide->setAccessibleName(dialog->windowTitle());
        guide->setOpenExternalLinks(false);
        QStringList sections{
            i18ndc("kwi", "@info", "Press Shift+F10 in the terminal for its menu. Tab Options and Tab Bar Options work even when the bar is hidden."),
            i18ndc("kwi", "@info", "In keyboard selection mode use the arrows to select, Enter to copy or Escape to cancel. The shell does not receive these keys."),
            i18ndc("kwi", "@info", "Read-only terminals still receive output. Turn off Read-Only Terminal before typing or pasting. Paste can run commands immediately."),
            i18ndc("kwi", "@info", "The bell marks tabs that need attention. A dot marks unread output. Pinned tabs must be unpinned before closing."),
            i18ndc("kwi", "@title", "Terminal shortcuts")
        };
        for (const auto &action : collection->actions()) {
            QStringList keys;
            for (const auto &key : action->shortcuts()) {
                if (!key.isEmpty()) keys.append(key.toString(QKeySequence::NativeText));
            }
            if (!keys.isEmpty()) {
                sections.append(action->text().remove(QLatin1Char('&')) + QStringLiteral(" — ") + keys.join(QStringLiteral(", ")));
            }
        }
        guide->setPlainText(sections.join(QStringLiteral("\n\n")));
        layout->addWidget(guide);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
        connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
        layout->addWidget(buttons);
        dialog->resize(guide->fontMetrics().averageCharWidth() * 65, guide->fontMetrics().height() * 22);
        dialog->open();
        guide->setFocus(Qt::PopupFocusReason);
    })->setAutoRepeat(false);

    auto *copy = collection->addAction(KStandardActions::Copy, this, [this] {
        if (activeWidget()) {
            activeWidget()->terminalView()->copy();
        }
    });

    KActionCollection::setDefaultShortcut(copy, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C));

    add("copy-output", i18ndc("kwi", "@action", "Copy Last Command Output"), "edit-copy", {}, [this] {
        if (activeWidget() && !activeWidget()->terminalView()->copyCommandOutput()) {
            KMessageBox::information(widget()->window(), i18ndc("kwi", "@info", "No command output is marked by the shell in retained history."));
        }
    });

    add("select-output", i18ndc("kwi", "@action", "Select Last Command Output"), "edit-select-all", {}, [this] {
        if (activeWidget() && !activeWidget()->terminalView()->selectCommandOutput()) {
            KMessageBox::information(widget()->window(), i18ndc("kwi", "@info", "No marked command output is available in retained history."));
        }
    });

    auto *paste = collection->addAction(KStandardActions::Paste, this, [this] {
        if (activeWidget()) {
            activeWidget()->terminalView()->paste();
        }
    });

    KActionCollection::setDefaultShortcuts(paste, {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V), QKeySequence(Qt::SHIFT | Qt::Key_Insert)});

    add("paste-selection", i18nd("kwi", "Paste Selection"), "edit-paste", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Insert), [this] {
        if (activeWidget()) {
            activeWidget()->terminalView()->pasteSelection();
        }
    });

    auto *selectAll = collection->addAction(KStandardActions::SelectAll, this, [this] {
        if (activeWidget()) {
            activeWidget()->terminalView()->selectAll();
        }
    });

    KActionCollection::setDefaultShortcuts(selectAll, {});

    add("scroll_line_up", i18ndc("kwi", "@action", "Scroll Up One Line"), "go-up", QKeySequence(Qt::SHIFT | Qt::Key_Up), [this] {
        if (activeWidget()) {
            activeWidget()->terminalView()->scrollLines(-1);
        }
    });

    add("scroll_line_down", i18ndc("kwi", "@action", "Scroll Down One Line"), "go-down", QKeySequence(Qt::SHIFT | Qt::Key_Down), [this] {
        if (activeWidget()) {
            activeWidget()->terminalView()->scrollLines(1);
        }
    });

    add("scroll_page_up", i18ndc("kwi", "@action", "Scroll Up One Page"), "go-up", QKeySequence(Qt::SHIFT | Qt::Key_PageUp), [this] {
        if (activeWidget()) {
            activeWidget()->terminalView()->scrollPages(-1);
        }
    });

    add("scroll_page_down", i18ndc("kwi", "@action", "Scroll Down One Page"), "go-down", QKeySequence(Qt::SHIFT | Qt::Key_PageDown), [this] {
        if (activeWidget()) {
            activeWidget()->terminalView()->scrollPages(1);
        }
    });

    auto *find = collection->addAction(KStandardActions::Find, this, [this] {
        if (activeWidget()) {
            activeWidget()->showFind();
        }
    });

    KActionCollection::setDefaultShortcut(find, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F));

    collection->addAction(KStandardActions::FindNext, this, [this] {
        if (activeWidget()) {
            activeWidget()->findNext();
        }
    });

    collection->addAction(KStandardActions::FindPrev, this, [this] {
        if (activeWidget()) {
            activeWidget()->findNext(false);
        }
    });

    auto *saveAs = collection->addAction(KStandardActions::SaveAs, this, [this] {
        saveOutput();
    });

    saveAs->setText(i18ndc("kwi", "@action", "Save Output As…"));
    KActionCollection::setDefaultShortcut(saveAs, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));

    add("clear-history", i18nd("kwi", "Clear Scrollback"), "edit-clear-history", {}, [this] {
        reviewHistoryChange(false);
    });

    add("clear-history-and-reset", i18ndc("kwi", "@action", "Reset Terminal"), "edit-clear-history", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K), [this] {
        reviewHistoryChange(true);
    });

    collection->addAction(KStandardActions::ZoomIn, this, [this] {
        if (activeWidget()) {
            activeWidget()->terminalView()->zoomIn();
        }
    });

    collection->addAction(KStandardActions::ZoomOut, this, [this] {
        if (activeWidget()) {
            activeWidget()->terminalView()->zoomOut();
        }
    });

    add("zoom_reset", i18nd("kwi", "Reset Zoom"), "zoom-original", QKeySequence(Qt::CTRL | Qt::Key_0), [this] {
        if (activeWidget()) {
            activeWidget()->terminalView()->resetZoom();
        }
    });

    add("open-browser", i18ndc("kwi", "@action", "Open Current Directory"), "folder-open", {}, [this] {
        m_desktop->openCurrentDirectory(activeSession());
    });

    auto *readOnly = add("view-readonly", i18ndc("kwi", "@action", "Read-Only Terminal"), "object-locked", {}, [this](bool enabled) {
        if (activeSession()) {
            activeSession()->setReadOnly(enabled);
        }
    });

    readOnly->setCheckable(true);
    auto *activity = add("monitor-activity", i18nd("kwi", "Monitor for Activity"), "notifications", {}, [this](bool enabled) {
        setMonitorActivityEnabled(enabled);
    });

    activity->setCheckable(true);
    auto *silence = add("monitor-silence", i18nd("kwi", "Monitor for Silence"), "notifications", {}, [this](bool enabled) {
        setMonitorSilenceEnabled(enabled);
    });

    silence->setCheckable(true);
    // Leave session creation and naming shortcuts to the host.
    add("new-tab", i18nd("kwi", "New Tab"), "tab-new", {}, [this] {
        newTab();
    });

    add("rename-session", i18nd("kwi", "Rename Tab…"), "edit-rename", QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_S), [this] {
        renameSession(activeSession());
    });

    auto *nextTab = add("next-tab", i18nd("kwi", "Next Tab"), "go-next", {}, [this] {
        if (m_tabs->count()) {
            m_tabs->setCurrentIndex((m_tabs->currentIndex() + 1) % m_tabs->count());
        }
    });
    nextTab->setStatusTip(i18ndc("kwi", "@info:status", "Select the next terminal tab."));

    KActionCollection::setDefaultShortcuts(nextTab, {QKeySequence(Qt::SHIFT | Qt::Key_Right), QKeySequence(Qt::CTRL | Qt::Key_PageDown)});

    auto *previousTab = add("previous-tab", i18nd("kwi", "Previous Tab"), "go-previous", {}, [this] {
        if (m_tabs->count()) {
            m_tabs->setCurrentIndex((m_tabs->currentIndex() + m_tabs->count() - 1) % m_tabs->count());
        }
    });
    previousTab->setStatusTip(i18ndc("kwi", "@info:status", "Select the previous terminal tab."));

    KActionCollection::setDefaultShortcuts(previousTab, {QKeySequence(Qt::SHIFT | Qt::Key_Left), QKeySequence(Qt::CTRL | Qt::Key_PageUp)});

    add("close-session", i18nd("kwi", "Close Tab"), "tab-close", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W), [this] {
        m_sessions->closeTab(m_sessions->currentIndex());
    });

    add("options_configure", i18nd("kwi", "Configure kwiNG…"), "configure", QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Comma), [this] {
        showSettings();
    });

    // Keep KonsolePart's Profile action IDs for host and saved-shortcut compatibility.
    add("manage-profiles", i18nd("kwi", "Manage Presets…"), "configure", {}, [this] {
        showManageProfilesDialog(widget()->window());
    });

    add("edit-current-profile", i18nd("kwi", "Edit Current Preset…"), "document-edit", {}, [this] {
        showEditCurrentProfileDialog(widget()->window());
    });

    const auto actions = collection->actions();

    for (auto *action : actions) {
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    }

    // Give host KShortcutsDialog saves a separate config group to avoid host action IDs.
    collection->setConfigGroup(QStringLiteral("KwiTerminalShortcuts"));
    collection->readSettings();
}

void Part::updateActions()
{
    if (m_destroying) {
        return;
    }

    auto *collection = m_terminalClient->actionCollection();
    auto *session = activeSession();

    const auto actions = collection->actions();

    for (auto *action : actions) {
        action->setEnabled(session != nullptr && activeWidget() != nullptr);
    }

    collection->action(QStringLiteral("close-session"))->setEnabled(m_sessions->currentTab() && !m_sessions->currentTab()->pinned());
    const bool multipleTabs{m_tabs->count() > 1};
    collection->action(QStringLiteral("next-tab"))->setEnabled(multipleTabs);
    collection->action(QStringLiteral("previous-tab"))->setEnabled(multipleTabs);
    collection->action(QStringLiteral("edit_copy"))->setEnabled(activeWidget() && activeWidget()->terminalView()->hasSelection());

    if (!session || !activeWidget()) {
        return;
    }

    auto *terminal = activeWidget()->terminalView();
    const bool canFindNext = activeWidget()->canFindNext();
    collection->action(QStringLiteral("edit_find_next"))->setEnabled(canFindNext);
    collection->action(QStringLiteral("edit_find_prev"))->setEnabled(canFindNext);

    const bool canScrollHistory{terminal->hasActiveFocus() && !session->alternateScreen() && !terminal->keyboardSelectionMode()};

    for (const auto *id : {"scroll_line_up", "scroll_line_down", "scroll_page_up", "scroll_page_down"}) {
        collection->action(QString::fromLatin1(id))->setEnabled(canScrollHistory);
    }

    collection->action(QStringLiteral("selection-mode"))->setChecked(terminal->keyboardSelectionMode());
    collection->action(QStringLiteral("view-readonly"))->setChecked(session->isReadOnly());
    collection->action(QStringLiteral("monitor-activity"))->setChecked(session->monitorActivity());
    collection->action(QStringLiteral("monitor-silence"))->setChecked(session->monitorSilence());

    const bool canPaste{session->isActive() && !session->isReadOnly()};
    collection->action(QStringLiteral("edit_paste"))->setEnabled(canPaste);
    collection->action(QStringLiteral("paste-selection"))->setEnabled(canPaste);
}

void Part::renameSession(TerminalSession *target)
{
    const QPointer<TerminalTab> tab = m_sessions->tabForSession(target);
    if (!tab) return;
    auto *dialog = new QInputDialog(widget()->window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
    dialog->setWindowTitle(i18nd("kwi", "Rename Tab"));
    dialog->setLabelText(i18nd("kwi", "Tab name"));
    dialog->setTextValue(tab->customTitle());
    if (auto *field = dialog->findChild<QLineEdit *>()) {
        field->setMaxLength(128);
        field->setPlaceholderText(target->title());
    }
    if (auto *label = dialog->findChild<QLabel *>()) {
        label->setTextFormat(Qt::PlainText);
        label->setText(i18nd("kwi", "Rename “%1”\nLeave empty to follow the pane title (%2).", tab->title(), target->title()));
    }
    connect(dialog, &QInputDialog::textValueSelected, this, [this, tab](const QString &title) {
        if (tab && m_sessions->indexOfTab(tab) >= 0) tab->setCustomTitle(title);
    });
    connect(tab, &QObject::destroyed, dialog, &QDialog::reject);
    dialog->open();
}

void Part::tabContextMenu(QPoint position, TerminalSession *target)
{
    auto *menu = new QMenu(widget());
    menu->setObjectName(target ? QStringLiteral("tabContextMenu") : QStringLiteral("tabStripContextMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const auto addRecent = [this, menu] {
        auto *recent = menu->addMenu(i18ndc("kwi", "@title:menu", "Recently Closed Tabs"));
        const auto entries = m_sessions->closedTabs();
        recent->setEnabled(!entries.isEmpty());
        for (const auto &entry : entries) {
            const auto data = entry.toMap();
            const auto id = data.value(QStringLiteral("id")).toString();
            const auto path = data.value(QStringLiteral("directories")).toStringList().join(QStringLiteral(", "));
            const auto label = data.value(QStringLiteral("label")).toString() + QStringLiteral(" — ") + path;
            recent->addAction(literal(label), this, [this, id] {
                m_sessions->reopenClosedTab(id);
            })->setEnabled(data.value(QStringLiteral("available")).toBool());
        }
        if (!entries.isEmpty()) {
            recent->addSeparator();
            recent->addAction(i18ndc("kwi", "@action", "Clear Recently Closed Tabs"), m_sessions, &TabModel::clearClosedTabs);
        }
    };
    if (!target) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("tab-new")), i18ndc("kwi", "@action", "New Tab"), this, &Part::newTab);
        auto *presets = menu->addMenu(i18ndc("kwi", "@title:menu", "New Tab with Preset"));
        const auto names = m_presets->names();
        for (const auto &name : names) {
            presets->addAction(literal(name), this, [this, name] { createSession(name); });
        }
        addRecent();
        connect(m_sessions, &TabModel::countChanged, menu, &QMenu::close);
        auto *select = menu->addMenu(i18ndc("kwi", "@title:menu", "Search Tabs"));
        auto *search = new QLineEdit(select);
        search->setPlaceholderText(i18ndc("kwi", "@info:placeholder", "Filter tabs by name or group"));
        search->setAccessibleName(search->placeholderText());
        auto *filter = new QWidgetAction(select);
        filter->setDefaultWidget(search);
        select->addAction(filter);
        for (int i = 0; i < m_sessions->count(); ++i) {
            const QPointer<TerminalTab> tab = m_sessions->tabAt(i);
            auto *action = select->addAction(literal(tabLabel(tab)), this, [this, tab] {
                if (tab) m_sessions->activateSession(tab->currentSession());
            });
            connect(search, &QLineEdit::textChanged, action, [action, tab](const QString &query) {
                action->setVisible(tab && tabLabel(tab).contains(query, Qt::CaseInsensitive));
            });
            const auto update = [action, tab, search] {
                const auto label = tabLabel(tab);
                action->setText(literal(label));
                action->setVisible(label.contains(search->text(), Qt::CaseInsensitive));
            };
            connect(tab, &TerminalTab::titleChanged, action, update);
            connect(tab, &TerminalTab::organizationChanged, action, update);
        }
        connect(select, &QMenu::aboutToShow, search, [search] { search->setFocus(Qt::PopupFocusReason); });
        connect(search, &QLineEdit::returnPressed, select, [select, filter, menu] {
            for (auto *action : select->actions()) {
                if (action != filter && action->isVisible()) {
                    action->trigger();
                    select->close();
                    menu->close();
                    break;
                }
            }
        });
        auto *order = menu->addMenu(i18ndc("kwi", "@title:menu", "Sort Tabs"));
        order->addAction(i18ndc("kwi", "@action", "By Group"), this, [this] { m_sessions->sortTabs(QStringLiteral("group")); });
        order->addAction(i18ndc("kwi", "@action", "By Title"), this, [this] { m_sessions->sortTabs(QStringLiteral("title")); });
        order->addAction(i18ndc("kwi", "@action", "By Recent Use"), this, [this] { m_sessions->sortTabs(QStringLiteral("recent")); });
        auto *positions = menu->addMenu(i18ndc("kwi", "@title:menu", "Tab Bar Position"));
        positions->setEnabled(!m_settings->isTabBarPositionImmutable());
        const auto addPosition = [this, positions](const QString &name, TerminalSettings::TabBarPosition value) {
            auto *action = positions->addAction(name, this, [this, value] {
                m_settings->setTabBarPosition(value);
                m_settings->saveChanges();
            });
            action->setCheckable(true);
            action->setChecked(m_settings->tabBarPosition() == value);
        };
        addPosition(i18ndc("kwi", "@action", "Top"), TerminalSettings::Top);
        addPosition(i18ndc("kwi", "@action", "Bottom"), TerminalSettings::Bottom);
        addPosition(i18ndc("kwi", "@action", "Left"), TerminalSettings::Left);
        auto *hide = menu->addAction(i18ndc("kwi", "@action", "Hide Tab Bar for Single Tabs"), this, [this](bool checked) {
            m_settings->setAutoHideTabBar(checked);
            m_settings->saveChanges();
        });
        hide->setObjectName(QStringLiteral("autoHideTabBarAction"));
        hide->setCheckable(true);
        hide->setChecked(m_settings->autoHideTabBar());
        hide->setEnabled(!m_settings->isAutoHideTabBarImmutable());
        menu->popup(position);
        return;
    }

    const QPointer<TerminalSession> session{target};
    const QPointer<TerminalTab> tab = m_sessions->tabForSession(session);
    if (!tab) {
        menu->deleteLater();
        return;
    }
    connect(tab, &QObject::destroyed, menu, &QMenu::close);
    connect(m_sessions, &TabModel::countChanged, menu, &QMenu::close);
    connect(m_sessions, &TabModel::pinBoundaryChanged, menu, &QMenu::close);
    connect(m_sessions, &TabModel::rowsMoved, menu, &QMenu::close);
    const auto *collection = m_terminalClient->actionCollection();
    const auto *rename = collection->action(QStringLiteral("rename-session"));
    menu->addAction(rename->icon(), rename->text(), this, [this, session] { if (session) renameSession(session); });
    auto *resetTitle = menu->addAction(i18ndc("kwi", "@action", "Use Automatic Title"), tab, [tab] {
        tab->setCustomTitle({});
    });
    resetTitle->setObjectName(QStringLiteral("tabContextResetTitle"));
    resetTitle->setEnabled(!tab->customTitle().isEmpty());
    if (!tab->launchTitle().isEmpty() && tab->launchTitle() != tab->customTitle()) {
        menu->addAction(i18ndc("kwi", "@action", "Restore Launch Name"), tab, [tab] { tab->setCustomTitle(tab->launchTitle()); });
    }

    auto *appearance = menu->addMenu(i18ndc("kwi", "@title:menu", "Tab Appearance"));
    appearance->addAction(i18ndc("kwi", "@action", "Choose Tab Colour…"), this, [this, tab] {
        if (!tab) return;
        auto *dialog = new QColorDialog(tab->tabColor().isEmpty() ? m_tabs->palette().highlight().color() : QColor(tab->tabColor()), widget());
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(dialog, &QColorDialog::colorSelected, tab, [tab](const QColor &value) { tab->setTabColor(value.name()); });
        dialog->open();
    });
    appearance->addAction(i18ndc("kwi", "@action", "Clear Tab Colour"), tab, [tab] { tab->setTabColor({}); })->setEnabled(!tab->tabColor().isEmpty());
    appearance->addSeparator();
    const auto addIcon = [appearance, tab](const QString &name, const QString &label) {
        auto *action = appearance->addAction(TabIcons::terminal({}, name), label, tab, [tab, name] { tab->setCustomIcon(name); });
        action->setCheckable(true);
        action->setObjectName(QStringLiteral("tabIconChoice-") + name);
        action->setChecked(tab->customIcon() == name);
    };
    addIcon({}, i18ndc("kwi", "@action", "Automatic Icon"));
    const auto choices = TabIcons::choices();
    for (const auto &choice : choices) {
        const auto icon = choice.toMap();
        addIcon(icon.value(QStringLiteral("name")).toString(), icon.value(QStringLiteral("label")).toString());
    }

    menu->addSeparator();
    const bool local = !m_sessions->localTabDirectory(session).isEmpty();
    menu->addAction(i18ndc("kwi", "@action", "New Tab Here"), this, [this, session] { m_sessions->newTabHere(session); })->setEnabled(local);
    menu->addAction(i18ndc("kwi", "@action", "Duplicate Tab Layout"), this, [this, tab] { m_sessions->duplicateTab(tab); })->setEnabled(m_sessions->canDuplicateTab(tab));
    auto *tools = menu->addMenu(i18ndc("kwi", "@title:menu", "Session"));
    tools->addAction(i18ndc("kwi", "@action", "Copy Working Directory"), this, [this, session] { m_sessions->copyTabDirectory(session); })->setEnabled(local);
    tools->addAction(i18ndc("kwi", "@action", "Open Folder"), this, [this, session] { m_desktop->openTabDirectory(session); })->setEnabled(local);
    auto *activity = tools->addAction(i18ndc("kwi", "@action", "Monitor for Activity"), session, &TerminalSession::setMonitorActivity);
    activity->setCheckable(true);
    activity->setEnabled(session->isActive());
    activity->setChecked(session->monitorActivity());
    auto *silence = tools->addAction(i18ndc("kwi", "@action", "Monitor for Silence"), session, &TerminalSession::setMonitorSilence);
    silence->setCheckable(true);
    silence->setEnabled(session->isActive());
    silence->setChecked(session->monitorSilence());
    if (session->attention()) {
        menu->addAction(i18ndc("kwi", "@action", "Dismiss Alert"), this, [this, session] { m_desktop->dismissAlert(session); });
    }
    auto *groups = menu->addMenu(i18ndc("kwi", "@title:menu", "Group"));
    const auto names = m_sessions->tabGroups();
    for (const auto &name : names) {
        auto *action = groups->addAction(literal(name), this, [this, tab, name] { m_sessions->setTabGroup(tab, name); });
        action->setCheckable(true);
        action->setChecked(tab->group() == name);
    }
    groups->addAction(i18ndc("kwi", "@action", "New Group…"), this, [this, tab] {
        if (!tab) return;
        auto *dialog = new QInputDialog(widget());
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(i18nd("kwi", "New Group"));
        dialog->setLabelText(i18nd("kwi", "Group name"));
        dialog->setTextValue({});
        if (auto *field = dialog->findChild<QLineEdit *>()) field->setMaxLength(48);
        connect(dialog, &QInputDialog::textValueSelected, this, [this, tab](const QString &name) {
            if (tab && !name.trimmed().isEmpty()) m_sessions->setTabGroup(tab, name);
        });
        dialog->open();
    });
    groups->addAction(i18ndc("kwi", "@action", "Remove from Group"), this, [this, tab] { m_sessions->setTabGroup(tab, {}); })->setEnabled(!tab->group().isEmpty());
    menu->addAction(tab->pinned() ? i18ndc("kwi", "@action", "Unpin Tab") : i18ndc("kwi", "@action", "Pin Tab"), this, [this, tab] {
        if (tab) m_sessions->setTabPinned(tab, !tab->pinned());
    })->setObjectName(QStringLiteral("tabContextPin"));
    const bool vertical = m_tabs->tabPosition() == QTabWidget::West;
    const bool reversed = !vertical && m_tabs->isRightToLeft();
    const auto index = m_sessions->indexOfTab(tab);
    const int boundary = m_sessions->pinnedCount();
    const auto previous = vertical ? i18ndc("kwi", "@action", "Move Tab Up") : reversed ? i18ndc("kwi", "@action", "Move Tab Right") : i18ndc("kwi", "@action", "Move Tab Left");
    const auto next = vertical ? i18ndc("kwi", "@action", "Move Tab Down") : reversed ? i18ndc("kwi", "@action", "Move Tab Left") : i18ndc("kwi", "@action", "Move Tab Right");
    menu->addAction(previous, this, [this, tab] {
        const int from = m_sessions->indexOfTab(tab);
        m_sessions->moveTab(from, from - 1);
    })->setEnabled(index > (tab->pinned() ? 0 : boundary));
    menu->addAction(next, this, [this, tab] {
        const int from = m_sessions->indexOfTab(tab);
        m_sessions->moveTab(from, from + 1);
    })->setEnabled(index + 1 < (tab->pinned() ? boundary : m_sessions->count()));
    addRecent();
    menu->addSeparator();
    const auto *close = collection->action(QStringLiteral("close-session"));
    menu->addAction(close->icon(), close->text(), this, [this, tab] {
        m_sessions->closeTab(m_sessions->indexOfTab(tab));
    })->setEnabled(!tab->pinned());
    menu->addAction(i18ndc("kwi", "@action", "Close Other Tabs…"), this, [this, tab] {
        m_sessions->requestCloseTabs(tab, false);
    })->setEnabled(m_sessions->closeCandidateCount(tab, false) > 0);
    const auto following = vertical ? i18ndc("kwi", "@action", "Close Tabs Below…") : reversed ? i18ndc("kwi", "@action", "Close Tabs to the Left…") : i18ndc("kwi", "@action", "Close Tabs to the Right…");
    menu->addAction(following, this, [this, tab] {
        m_sessions->requestCloseTabs(tab, true);
    })->setEnabled(m_sessions->closeCandidateCount(tab, true) > 0);
    menu->popup(position);
}

void Part::contextMenu(QPoint position, const QUrl &link)
{
    auto *menu = new QMenu(widget());
    menu->setObjectName(QStringLiteral("terminalContextMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const auto add = [this, menu](const char *id) {
        menu->addAction(m_terminalClient->actionCollection()->action(QString::fromLatin1(id)));
    };

    if (!link.isEmpty()) {
        auto *links = new LinkActions(menu);
        links->refresh(link, m_desktop);

        menu->addActions(links->actions());

        if (!links->applications().isEmpty()) {
            auto *openWith = menu->addMenu(QIcon::fromTheme(QStringLiteral("system-run")), links->menuTitle());
            openWith->addActions(links->applications());
            openWith->addSeparator();
            openWith->addAction(links->chooserAction());
        }

        menu->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), i18ndc("kwi", "@action", "Copy Link"), this, [this, link] {
            if (activeWidget()) {
                activeWidget()->terminalView()->copyLink(link);
            }
        });

        menu->addSeparator();
    }

    add("edit_copy");
    add("copy-output");
    add("select-output");
    add("edit_paste");
    add("edit_select_all");
    add("selection-mode");
    menu->addSeparator();
    add("edit_find");

    if (activeWidget() && webShortcutsEnabled()) {
        auto *webShortcuts = new KIO::KUriFilterSearchProviderActions{menu};
        webShortcuts->setSelectedText(activeWidget()->terminalView()->selectedText());
        webShortcuts->addWebShortcutsToMenu(menu);
    }

    menu->addSeparator();
    add("open-browser");
    menu->addSeparator();
    add("view-readonly");
    menu->addSeparator();
    const QPointer<TerminalSession> pane{activeSession()};
    menu->addAction(i18ndc("kwi", "@action", "Tab Options…"), this, [this, position, pane] {
        if (pane) tabContextMenu(position, pane);
    })->setObjectName(QStringLiteral("tabOptionsAction"));
    menu->addAction(i18ndc("kwi", "@action", "Tab Bar Options…"), this, [this, position] {
        tabContextMenu(position, nullptr);
    })->setObjectName(QStringLiteral("tabBarOptionsAction"));
    menu->addSeparator();
    if (auto *page = activeWidget()) {
        auto *view = page->terminalView();
        auto *font = menu->addMenu(i18ndc("kwi", "@title:menu", "Font Size"));
        font->setObjectName(QStringLiteral("fontSizeMenu"));
        font->addAction(i18ndc("kwi", "@action", "Zoom In"), view, &TerminalView::zoomIn);
        font->addAction(i18ndc("kwi", "@action", "Zoom Out"), view, &TerminalView::zoomOut);
        font->addAction(i18ndc("kwi", "@action", "Reset Zoom"), view, &TerminalView::resetZoom);
        font->addSeparator();
        font->addAction(i18ndc("kwi", "@action", "Default Font Size…"), this, [this] {
            showSettings();
        });
        auto *save = font->addAction(i18ndc("kwi", "@action", "Use Current Font Size as Default"), this, [this, target = QPointer<TerminalView>(view)] {
            if (target && !m_settings->saveFontSize(target->effectiveFontPointSize())) {
                KMessageBox::error(widget()->window(), i18ndc("kwi", "@info", "Could not save the default font size. Check your configuration file permissions."));
            }
        });
        save->setObjectName(QStringLiteral("saveFontSizeAction"));
        save->setEnabled(!m_settings->fontSizeLocked()
                         && (m_settings->followsSystemFontSize() || view->effectiveFontPointSize() != m_settings->fontPointSize()));
    }
    add("options_configure");
    add("terminal-help");

    if (!m_additionalActions.isEmpty()) {
        menu->addSeparator();
    }

    for (const auto &action : std::as_const(m_additionalActions)) {
        if (action) {
            menu->addAction(action);
        }
    }

    menu->popup(position);
}

void Part::saveOutput()
{
    const QPointer<TerminalSession> session{activeSession()};
    auto *dialog = new QFileDialog(widget()->window(), i18nd("kwi", "Save Terminal Output"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);

    connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
    dialog->setAcceptMode(QFileDialog::AcceptSave);
    dialog->setNameFilter(i18nd("kwi", "Text Files (*.txt)"));
    dialog->setDefaultSuffix(QStringLiteral("txt"));

    connect(dialog, &QFileDialog::urlSelected, this, [this, session](const QUrl &url) {
        if (session) {
            m_desktop->saveOutput(url, session);
        }
    });

    dialog->open();
}

void Part::reviewHistoryChange(bool reset)
{
    const QPointer<TerminalSession> target{activeSession()};
    if (!target) return;
    const auto action = reset ? i18ndc("kwi", "@action", "Reset Terminal") : i18nd("kwi", "Clear Scrollback");
    auto *dialog = new QMessageBox(QMessageBox::Warning, action, QString{}, QMessageBox::Ok | QMessageBox::Cancel, widget()->window());
    dialog->setObjectName(QStringLiteral("historyChangeReview"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setTextFormat(Qt::PlainText);
    dialog->setText(i18ndc("kwi", "@info", "Pane %1", TextFormatting::escapeBidiControls(target->title())));
    dialog->setInformativeText(reset
        ? i18ndc("kwi", "@info", "Reset the terminal state and discard screen contents and scrollback. This cannot be undone.")
        : i18ndc("kwi", "@info", "Discard this pane’s scrollback permanently. Save any output you need first."));
    dialog->button(QMessageBox::Ok)->setText(action);
    dialog->setDefaultButton(QMessageBox::Cancel);
    connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
    connect(m_sessions, &TabModel::currentSessionChanged, dialog, &QMessageBox::reject);
    connect(dialog, &QMessageBox::finished, this, [this, target, reset](int answer) {
        if (answer != QMessageBox::Ok || !target || activeSession() != target) return;
        if (reset) target->resetTerminal();
        else target->clearScrollback();
    });
    dialog->open();
}

void Part::showCloseConfirmation(quint64 requestId, const QString &title, bool multiple)
{
    auto *dialog = new QMessageBox(QMessageBox::Warning,
                                   multiple ? i18ndc("kwi", "@title:window", "Close Tabs?") : i18ndc("kwi", "@title:window", "Close Tab?"),
                                   QString{},
                                   QMessageBox::Yes | QMessageBox::Cancel,
                                   widget()->window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);

    connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
    dialog->setTextFormat(Qt::PlainText);
    const QFontMetrics metrics{dialog->fontMetrics()};
    const QString displayTitle{metrics.elidedText(title, Qt::ElideMiddle, metrics.averageCharWidth() * 60)};
    dialog->setText(multiple ? title : i18nd("kwi", "Closing “%1” will stop its running command.", displayTitle));
    dialog->button(QMessageBox::Yes)->setText(multiple ? i18ndc("kwi", "@action:button", "Close Tabs") : i18ndc("kwi", "@action:button", "Close Tab"));
    dialog->setDefaultButton(QMessageBox::Cancel);
    auto *doNotAskAgain = new QCheckBox(i18ndc("kwi", "@option:check", "Do not ask again"), dialog);
    doNotAskAgain->setEnabled(!m_settings->isConfirmCloseRunningImmutable());
    if (multiple) doNotAskAgain->hide();
    else dialog->setCheckBox(doNotAskAgain);
    const auto cancelled = connect(m_sessions, &TabModel::closeConfirmationCancelled, dialog, [dialog, requestId](quint64 cancelledId) {
        if (requestId == cancelledId) {
            dialog->reject();
        }
    });

    connect(dialog, &QMessageBox::finished, this, [this, requestId, doNotAskAgain, cancelled](int result) {
        disconnect(cancelled);

        if (result == QMessageBox::Yes) {
            m_sessions->confirmClose(requestId, doNotAskAgain->isChecked());
        } else {
            m_sessions->cancelClose(requestId);
        }
    });

    dialog->open();
}

void Part::updateHostWindow()
{
    if (widget() && widget()->window()) {
        m_desktop->setWindow(widget()->window()->windowHandle());
    }
}

void Part::updateHostFocus()
{
    auto *page = activeWidget();
    m_desktop->setSessionFocused(!m_destroying && page && page->isVisible() && (page->hasFocus() || page->isAncestorOf(QApplication::focusWidget())));
}

void Part::scrollTabBar(const QWheelEvent &wheel)
{
    auto *bar = m_tabs->tabBar();
    const bool vertical = m_tabs->tabPosition() == QTabWidget::West;
    const bool pixels = !wheel.pixelDelta().isNull();
    const QPoint delta = pixels ? wheel.pixelDelta() : wheel.angleDelta();
    const bool horizontal = !vertical && qAbs(delta.x()) > qAbs(delta.y());
    const int distance = horizontal ? (bar->isRightToLeft() ? delta.x() : -delta.x()) : -delta.y();
    if (wheel.phase() == Qt::ScrollBegin || wheel.phase() == Qt::ScrollEnd || distance * m_tabWheelRemainder < 0) {
        m_tabWheelRemainder = 0;
    }
    if (!distance) {
        return;
    }

    // QTabBar has no public scroll offset. Its scroll buttons keep their
    // logical names even in a sidebar or after a layout direction change.
    const auto name = distance > 0 ? QStringLiteral("ScrollRightButton") : QStringLiteral("ScrollLeftButton");
    auto *button = bar->findChild<QToolButton *>(name, Qt::FindDirectChildrenOnly);
    if (!button || !button->isVisible() || !button->isEnabled()) {
        m_tabWheelRemainder = 0;
        return;
    }

    const int step = pixels ? qMax(1, bar->fontMetrics().lineSpacing()) : QWheelEvent::DefaultDeltasPerStep;
    m_tabWheelRemainder += qreal(distance) / step;
    const int steps = int(m_tabWheelRemainder);
    m_tabWheelRemainder -= steps;
    for (int i = 0; i < qAbs(steps) && button->isEnabled(); ++i) {
        button->click();
    }
}

bool Part::eventFilter(QObject *object, QEvent *event)
{
    if (!m_destroying && object == m_tabs->tabBar()) {
        if (event->type() == QEvent::Wheel) {
            scrollTabBar(*static_cast<QWheelEvent *>(event));
            event->accept();
            return true;
        }
        if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
            const auto key = static_cast<QKeyEvent *>(event)->keyCombination();
            if (key == QKeyCombination(Qt::ShiftModifier, Qt::Key_F10) || key == QKeyCombination(Qt::Key_Menu)) {
                event->accept();
                if (event->type() == QEvent::KeyPress) {
                    auto *bar = m_tabs->tabBar();
                    tabContextMenu(bar->mapToGlobal(bar->tabRect(bar->currentIndex()).bottomLeft()), activeSession());
                }
                return true;
            }
        }
        return KParts::ReadOnlyPart::eventFilter(object, event);
    }
    if (!m_destroying && object == m_tabs && event->type() == QEvent::PaletteChange) {
        for (auto it = m_pages.cbegin(); it != m_pages.cend(); ++it) {
            updateTabAppearance(it.key());
        }
    }

    if (!m_destroying && object != m_tabs && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (auto *page = activeWidget(); page && page == object && page->terminalView() && page->terminalView()->reservesShortcut(*key)) {
            // Let TerminalWidget claim the override and deliver the press to Quick.
            m_shortcutOrigin.clear();
            return false;
        }
        const QKeySequence pressed{key->keyCombination()};

        if (event->type() == QEvent::ShortcutOverride) {
            m_shortcutOrigin = object;
            m_negotiatedShortcut = pressed;
        } else if (m_shortcutOrigin && m_shortcutOrigin != object && m_negotiatedShortcut == pressed) {
            // Kate can create a tab during ShortcutOverride. Consume the following
            // key press so it neither reaches the new terminal nor opens another tab.
            m_shortcutOrigin.clear();
            event->accept();

            return true;
        }

        const auto actions = m_terminalClient->actionCollection()->actions();

        for (auto *action : actions) {
            if (!action->isEnabled() || !action->isVisible()) {
                continue;
            }

            const auto shortcuts = action->shortcuts();

            if (std::ranges::any_of(shortcuts, [&pressed](const QKeySequence &shortcut) {
                    return shortcut.count() == 1 && pressed.matches(shortcut) == QKeySequence::ExactMatch;
                })) {
                // Accept terminal actions before Qt reports ambiguity with host shortcuts.
                // Leave multi-chord sequences to Qt's shortcut engine.
                event->accept();

                if (event->type() == QEvent::KeyPress) {
                    m_shortcutOrigin.clear();
                    action->trigger();
                }

                return true;
            }
        }

        if (event->type() == QEvent::KeyPress) {
            m_shortcutOrigin.clear();
        }
    }

    if (!m_destroying && object == m_tabs && event->type() == QEvent::ParentChange) {
        // Attaching Quick can recreate the native window and reenter the host's
        // showEvent before its Part pointer is assigned. Defer until it returns.
        for (auto *page : std::as_const(m_pages)) {
            page->detach();
        }

        if (!m_embeddingPending) {
            m_embeddingPending = true;
            QTimer::singleShot(0, this, [this] {
                m_embeddingPending = false;

                if (m_destroying) {
                    return;
                }

                for (auto *page : std::as_const(m_pages)) {
                    page->attach();
                }

                updateHostWindow();
                updateHostFocus();
            });
        }
    }

    if (!m_destroying && object == m_tabs
        && (event->type() == QEvent::Show || event->type() == QEvent::Hide || event->type() == QEvent::ParentChange || event->type() == QEvent::WinIdChange)) {
        updateHostWindow();
        updateHostFocus();

        if (event->type() == QEvent::Show) {
            const QPointer<TerminalSession> session{activeSession()};
            QTimer::singleShot(0, this, [this, session] {
                if (session) {
                    startShell(session);
                }
            });
        }
    }

    return KParts::ReadOnlyPart::eventFilter(object, event);
}
}
