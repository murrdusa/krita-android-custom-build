/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once
#include <QString>
#include <QStringList>

class MobileToolReturn final
{
public:
    void clear() {m_origin.clear();m_current.clear();}
    void enterMenu(const QString &current) {m_origin=current;m_current=current;}
    void changed(const QString &current,bool contextVisible,bool restoring=false)
    {
        // KoToolManager updates activeToolId before aboutToChangeTool.
        // Retain the last completed identity instead of querying that signal.
        if(!restoring && current!=m_current &&
           (!contextVisible || m_current.section(QLatin1Char('/'),-1)==QStringLiteral("KisToolBrush")))
            m_origin=m_current;
        m_current=current;
    }
    QString take(const QString &current,const QStringList &available)
    {
        const QString origin=m_origin;
        m_origin.clear();
        if(!origin.isEmpty() && origin!=current && available.contains(origin))return origin;
        for(const auto &tool:available)
            if(tool.section(QLatin1Char('/'),-1)==QStringLiteral("KisToolBrush"))return tool;
        return {};
    }
private:
    QString m_origin,m_current;
};
