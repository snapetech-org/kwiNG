// SPDX-License-Identifier: GPL-3.0-only
#include "ProjectTools.h"
#include <QApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QtWebEngineQuick>
#include <memory>

class CloudWebTest : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void isolatedBlankViewer(){
        Kwi::ProjectTools tools;
        QVERIFY(tools.embeddedWebAvailable());
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.loadFromModule(QStringLiteral("io.github.snapetech_org.kwing"),QStringLiteral("CloudWebConsole"));
        QTRY_VERIFY(component.status()!=QQmlComponent::Loading);
        QVERIFY2(component.isReady(),qPrintable(component.errorString()));
        std::unique_ptr<QObject> object(component.createWithInitialProperties({
            {QStringLiteral("providerTools"),QVariant::fromValue(&tools)},
            {QStringLiteral("providerId"),QStringLiteral("aws")},
            {QStringLiteral("connectToProvider"),false}}));
        QVERIFY2(object,qPrintable(component.errorString()));
        auto *item=qobject_cast<QQuickItem*>(object.get());QVERIFY(item);
        QQuickWindow window;window.resize(800,600);
        item->setParentItem(window.contentItem());item->setSize(QSizeF(800,600));window.show();
        auto *view=object->findChild<QObject*>(QStringLiteral("embeddedProviderWebView"));QVERIFY(view);
        auto *profile=view->property("profile").value<QObject*>();QVERIFY(profile);
        QVERIFY(profile->property("offTheRecord").toBool());
        QTRY_COMPARE(view->property("url").toUrl(),QUrl(QStringLiteral("about:blank")));
        QVERIFY(!view->property("settings").value<QObject*>()->property("javascriptCanAccessClipboard").toBool());
        QCOMPARE(tools.cloudWebOrigin(QStringLiteral("aws"),QUrl(QStringLiteral("https://console.aws.amazon.com/"))),QStringLiteral("https://console.aws.amazon.com"));
        QVERIFY(!tools.cloudWebNavigationAllowed(QStringLiteral("aws"),QUrl(QStringLiteral("https://console.aws.amazon.com.evil.example/")),true));
        item->setParentItem(nullptr);window.hide();
    }
};
int main(int argc,char **argv){
    QTemporaryDir state;if(!state.isValid())return 1;
    qputenv("XDG_CONFIG_HOME",state.filePath(QStringLiteral("config")).toUtf8());
    qputenv("XDG_CACHE_HOME",state.filePath(QStringLiteral("cache")).toUtf8());
    qputenv("XDG_DATA_HOME",state.filePath(QStringLiteral("data")).toUtf8());
    QtWebEngineQuick::initialize();
    QApplication application(argc,argv);
    application.setQuitOnLastWindowClosed(false);
    CloudWebTest test;return QTest::qExec(&test,argc,argv);
}
#include "cloudwebtest.moc"
