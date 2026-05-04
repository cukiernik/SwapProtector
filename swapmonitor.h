#ifndef SWAPMONITOR_H
#define SWAPMONITOR_H

#include <QObject>
#include <QMap>
#include <QVector>
#include "processinfo.h"

class SwapMonitor : public QObject {
    Q_OBJECT
public:
    explicit SwapMonitor(QObject *parent = nullptr);
    ~SwapMonitor();

    void update();
    void setAutoManage(bool on);

    const QMap<int, ProcessInfo>   &processes()   const { return m_procs; }
    const QVector<SwapVolume>      &swapVolumes() const { return m_volumes; }
    qint64 totalSwap() const { return m_totalKB * 1024LL; }
    qint64 usedSwap()  const { return m_usedKB  * 1024LL; }
    // QList<int> getSortedStoppedIds();
signals:
    void refreshed();
    void stopped(int pid, const QString &name, qint64 swapMB);
    void resumed(int pid, const QString &name, qint64 swapMB);
    void error(const QString &msg);

private:
    void readSwapVolumes();
    void readSwapGlobal();
    void readProcs();
    void act();

    QMap<int, ProcessInfo> m_procs;
    QVector<SwapVolume>    m_volumes;
    long m_totalKB = 0;
    long m_usedKB  = 0;
    bool m_auto    = false;
    unsigned m_resumeOffset;
    __pid_t m_selfPid;
};

#endif
