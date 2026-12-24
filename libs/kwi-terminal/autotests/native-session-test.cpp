// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
#include "Session.h"
#include "ProcessLaunch.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QDir>
#include <QTest>
#include <iostream>
using namespace Kwi;
class NativeSessionTest : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void nativeRendererRoundTrip(){
        Session session;
        TerminalLaunch launch;
        launch.program=QCoreApplication::applicationFilePath();
        launch.arguments={QStringLiteral("--pty-child"),QStringLiteral("literal quoted argument")};
        launch.directory=QDir::tempPath();
        session.resize(100,30);
        QVERIFY(session.start(launch));
        QTRY_COMPARE_WITH_TIMEOUT(session.state(),Session::State::Running,8000);
        QTRY_VERIFY_WITH_TIMEOUT(session.historyText().contains(QStringLiteral("native-renderer-ready")),8000);
        session.resize(80,24);
        QVERIFY(session.sendInput(QStringLiteral("native round trip\r")));
        QTRY_COMPARE_WITH_TIMEOUT(session.state(),Session::State::Exited,8000);
        QVERIFY(session.historyText().contains(QStringLiteral("native-result:native round trip")));
        QCOMPARE(session.exitCode(),37);
    }
};
int main(int argc,char **argv){
    if(argc==3&&std::string(argv[1])=="--pty-child"){
        if(std::string(argv[2])!="literal quoted argument")return 20;
        std::cout<<"native-renderer-ready\n"<<std::flush;
        std::string line;if(!std::getline(std::cin,line))return 21;
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        std::cout<<"native-result:"<<line<<"\n"<<std::flush;return 37;
    }
    QGuiApplication app(argc,argv);
    NativeSessionTest test;return QTest::qExec(&test,argc,argv);
}
#include "native-session-test.moc"
