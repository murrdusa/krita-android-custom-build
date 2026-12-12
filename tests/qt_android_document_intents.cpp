// SPDX-License-Identifier: GPL-2.0-or-later
#include <QApplication>
#include <QEventLoop>
#include <QTimer>
#include <QWidget>
#include <QStringList>
#include "mobile_core/android_document_intents.cpp"

class FakeIntentHost final : public MobileDocumentHostPort {
public:
    bool busy=false;
    mutable bool repeatDuringOpen=false;
    mutable QStringList attempts;
    bool available() const override {return true;}
    bool readyToOpen() const override {return !busy;}
    bool attachNewDocument(KisDocument *) const override {return false;}
    bool save(KisDocument *,bool) const override {return false;}
    bool openFile(const QString &path) const override {
        attempts.append(path);
        if(repeatDuringOpen) {
            repeatDuringOpen=false;
            MobileAndroidDocumentIntents::enqueue(path);
        }
        return path!=QStringLiteral("invalid.kra");
    }
};

static void settle(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms,&loop,&QEventLoop::quit);
    loop.exec();
}

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    using Intents=MobileAndroidDocumentIntents;
    if(!Intents::active())return 9;
    if(!Intents::enqueue(QStringLiteral("first.kra")))return 10;
    Intents::activate();
    QWidget window;
    auto host=QSharedPointer<FakeIntentHost>::create();
    host->busy=true;
    Intents::enqueue(QStringLiteral("first.kra"));
    Intents::enqueue(QStringLiteral("first.kra"));
    if(Intents::attachAndOpen(&window,host)!=0)return 1;
    settle(300);
    if(!host->attempts.isEmpty())return 2;
    host->busy=false;
    settle(350);
    if(host->attempts!=QStringList{QStringLiteral("first.kra")})return 3;
    host->busy=true;
    Intents::enqueue(QStringLiteral("invalid.kra"));
    Intents::enqueue(QStringLiteral("second.kra"));
    settle(100);
    if(host->attempts.size()!=1)return 4;
    host->busy=false;
    settle(350);
    const QStringList expected{QStringLiteral("first.kra"),QStringLiteral("invalid.kra"),QStringLiteral("second.kra")};
    if(host->attempts!=expected)return 5;
    settle(300);
    if(host->attempts!=expected)return 6;
    host->busy=true;
    Intents::enqueue(QStringLiteral("replacement.kra"));
    settle(50);
    QWidget replacement;
    auto newHost=QSharedPointer<FakeIntentHost>::create();
    if(Intents::attachAndOpen(&replacement,newHost)!=1)return 7;
    settle(350);
    if(host->attempts!=expected || newHost->attempts!=QStringList{QStringLiteral("replacement.kra")})return 8;
    newHost->repeatDuringOpen=true;
    Intents::enqueue(QStringLiteral("duplicate.kra"));
    settle(50);
    if(newHost->attempts.count(QStringLiteral("duplicate.kra"))!=1)return 11;
    // The same file can still be deliberately reopened after completion.
    Intents::enqueue(QStringLiteral("duplicate.kra"));
    settle(50);
    if(newHost->attempts.count(QStringLiteral("duplicate.kra"))!=2)return 12;
    return 0;
}
