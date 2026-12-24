// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "NativeActivation.h"
#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QStandardPaths>
#include <QTest>
#include <QUuid>
using namespace Kwi;
class ActivationTest : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void exactForwarding(){
        QCoreApplication::setApplicationName(QStringLiteral("kwing-activation-test-")+QUuid::createUuid().toString(QUuid::WithoutBraces));
        NativeActivation primary;
        QCOMPARE(primary.prepare(),NativeActivation::Role::Primary);
        QStringList received;QString directory;
        primary.setHandler([&](const QStringList &args,const QString &cwd){received=args;directory=cwd;return 2;});
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(),{QStringLiteral("--sender"),QCoreApplication::applicationName(),QStringLiteral("a spaced argument"),QStringLiteral("quote\" and \\"),QString{}});
        QTRY_COMPARE_WITH_TIMEOUT(child.state(),QProcess::NotRunning,15000);
        QCOMPARE(child.exitStatus(),QProcess::NormalExit);
        QCOMPARE(child.exitCode(),2);
        QCOMPARE(received,QStringList({QStringLiteral("kwing"),QStringLiteral("a spaced argument"),QStringLiteral("quote\" and \\"),QString{}}));
        QCOMPARE(directory,QDir::currentPath());
    }
};
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);QStandardPaths::setTestModeEnabled(true);
    const auto args=app.arguments();
    if(args.size()==6&&args[1]==QLatin1String("--sender")){
        QCoreApplication::setApplicationName(args[2]);NativeActivation secondary;
        if(secondary.prepare()!=NativeActivation::Role::Secondary)return 9;
        return secondary.forward({QStringLiteral("kwing"),args[3],args[4],args[5]},QDir::currentPath());
    }
    ActivationTest test;return QTest::qExec(&test,argc,argv);
}
#include "nativeactivationtest.moc"
