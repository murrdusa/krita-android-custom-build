/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QDebug>
#include "mobile_core/tool_return.h"
static void require(bool ok,const char *why){if(!ok)qFatal("Tool return regression: %s",why);}
int main()
{
    const QString brush="KritaShape/KisToolBrush",fill="KisToolFill",lasso="KisToolSelectOutline",rectangle="KisToolRectangle";
    const QStringList tools{brush,fill,lasso,rectangle};
    MobileToolReturn session;
    session.changed(brush,false,true);
    // The manager now reports Fill, so the old Brush must come from history.
    session.changed(fill,false);session.changed(lasso,true);
    require(session.take(lasso,tools)==brush,"direct tool changes lost original brush");
    session.enterMenu(fill);session.changed(rectangle,true);
    require(session.take(rectangle,tools)==fill,"tool menu did not restore its entry tool");
    session.changed(fill,true,true);
    require(session.take(fill,tools)==brush,"restoration recaptured the tool being closed");
    session.enterMenu(fill);require(session.take(fill,tools)==brush,"close remained stuck on the active tool");
    session.enterMenu("removed/plugin");require(session.take(lasso,tools)==brush,"missing tool did not fall back safely");
    session.enterMenu(fill);session.clear();require(session.take(rectangle,tools)==brush,"document change retained old menu history");
    session.enterMenu(fill);require(session.take(lasso,{lasso}).isEmpty(),"unavailable tools should request native brush fallback");
    qInfo("PASS: tool close restores menu origin or Brush and clears stale/invalid history");
}
