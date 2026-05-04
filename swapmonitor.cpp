#include "swapmonitor.h"

#include <QFile>
#include <QDir>
#include <QRegularExpression>

#include <signal.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <climits>

static const QRegularExpression reMeminfo(R"(^(\w+):\s+(\d+))");   // SwapTotal / SwapFree
static const QRegularExpression reSpaces(R"(\s+)");

// /proc is virtual; use readAll()
static QString readFileText(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    const QByteArray data = f.readAll();
    return QString::fromLocal8Bit(data);
}

SwapMonitor::SwapMonitor(QObject *parent) : QObject(parent)
{
    m_selfPid = (pid_t)getpid();
}

SwapMonitor::~SwapMonitor()
{
    // Wznow WSZYSTKIE procesy zatrzymane przez nas
    for (auto it = m_procs.constBegin(); it != m_procs.constEnd(); ++it) {
        const int pid = it.key();
        if (pid == m_selfPid) continue;
        if (it->isStopped && it->stoppedByUs) {
            ::kill(pid, SIGCONT);
        }
    }
}

void SwapMonitor::setAutoManage(bool on)
{
    m_auto = on;
}

void SwapMonitor::update()
{
    readSwapVolumes();
    readSwapGlobal();
    readProcs();
    act();
    emit refreshed();
}

void SwapMonitor::readSwapVolumes()
{
    m_volumes.clear();

    const QString data = readFileText("/proc/swaps");
    if (data.isEmpty())
        return;

    const QStringList lines = data.split('\n');

    for (int i = 1; i < lines.size(); ++i) { // pomiń nagłówek
        const QString ln = lines[i].trimmed();
        if (ln.isEmpty()) continue;

        const QStringList cols = ln.split(reSpaces, Qt::SkipEmptyParts);
        if (cols.size() < 4) continue;

        SwapVolume sv;
        sv.name   = cols[0];
        sv.sizeKB = cols[2].toLongLong();
        sv.usedKB = cols[3].toLongLong();
        m_volumes.push_back(sv);
    }
}

void SwapMonitor::readSwapGlobal()
{
    m_totalKB = 0;
    m_usedKB  = 0;

    const QString data = readFileText("/proc/meminfo");
    if (data.isEmpty())
        return;

    long totalKB = 0;
    long freeKB  = 0;

    const QStringList lines = data.split('\n');
    for (const QString &ln : lines) {
        const auto m = reMeminfo.match(ln);
        if (!m.hasMatch()) continue;

        const QString key = m.captured(1);
        const long val = m.captured(2).toLong();

        if (key == "SwapTotal") totalKB = val;
        else if (key == "SwapFree") freeKB = val;
    }

    m_totalKB = totalKB;
    m_usedKB  = totalKB - freeKB;
}

void SwapMonitor::readProcs()
{
    QMap<int, ProcessInfo> fresh;

    QDir proc("/proc");
    const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);

    for (const QString &entry : entries) {
        bool ok = false;
        const int pid = entry.toInt(&ok);
        if (!ok) continue;

        ProcessInfo pi;
        pi.pid = pid;

        // ---- /proc/[pid]/status ----
        const QString status = readFileText(QString("/proc/%1/status").arg(pid));
        if (!status.isEmpty()) {
            const QStringList lines = status.split('\n');
            for (const QString &ln : lines) {
                if (ln.startsWith("Name:")) {
                    pi.name = ln.section('\t', 1).trimmed();
                } else if (ln.startsWith("VmSwap:")) {
                    // "VmSwap:     1234 kB"
                    const QString num = ln.split(reSpaces, Qt::SkipEmptyParts).value(1);
                    pi.currentSwap = num.toLongLong() * 1024LL;
                }
            }
        }

        // ---- /proc/[pid]/stat ----
        const QString stat = readFileText(QString("/proc/%1/stat").arg(pid)).trimmed();
        if (!stat.isEmpty()) {
            const int rp = stat.lastIndexOf(')');
            if (rp >= 0 && rp + 2 < stat.size()) {
                pi.state = stat[rp + 2].toLatin1();
                pi.isStopped = (pi.state == 'T');
            }
        }

        // ---- poprzednie wartości + stoppedByUs ----
        if (m_procs.contains(pid)) {
            const auto &old = m_procs[pid];
            pi.previousSwap = old.currentSwap;
            pi.stoppedByUs  = old.stoppedByUs;
        } else {
            pi.previousSwap = 0;
            pi.stoppedByUs  = false;
        }

        // jeśli proces nie jest zatrzymany, nie traktujemy go jako "stoppedByUs"
        if (!pi.isStopped)
            pi.stoppedByUs = false;

        fresh.insert(pid, pi);
    }

    m_procs = std::move(fresh);
}

void SwapMonitor::act()
{
    if (!m_auto) return;

    // nigdy nie dotykaj siebie (i dodatkowo się nie „wznawiaj”)
    m_selfPid = (pid_t)getpid();

    QList<int> rising;          // rośnie swap i nie jest zatrzymany
    QList<int> stoppedByUs;     // zatrzymane przez nas

    for (auto it = m_procs.constBegin(); it != m_procs.constEnd(); ++it) {
        const int pid = it.key();
        if (pid == m_selfPid) continue;

        if (it->isIncreasing() && !it->isStopped)
            rising.append(pid);

        if (it->isStopped && it->stoppedByUs)
            stoppedByUs.append(pid);
    }

    // 1) ZATRZYMUJEMY DRUGIE ZADANIE Z NAJWIĘKSZYM SWAP (pomijając zawieszone)
    if (rising.size() > 1) {
        // Znajdź dwa zadania z największym swapem spośród rosnących
        int firstPid = -1;
        qint64 firstSwap = -1;
        int secondPid = -1;
        qint64 secondSwap = -1;

        for (int p : rising) {
            const auto& proc = m_procs[p];
            qint64 swap = proc.currentSwap;

            if (swap > firstSwap) {
                // Nowy największy, stary największy zostaje drugim
                secondSwap = firstSwap;
                secondPid = firstPid;
                firstSwap = swap;
                firstPid = p;
            } else if (swap > secondSwap) {
                // Nowy drugi największy
                secondSwap = swap;
                secondPid = p;
            }
        }

        // Zatrzymaj drugie zadanie z największym swapem
        if (secondPid != -1) {
            int p = secondPid;
            qInfo()<<p<<"\t"<<m_procs[p].name;
            if (::kill(p, SIGSTOP) == 0) {
                m_procs[p].isStopped = true;
                m_procs[p].stoppedByUs = true;
                m_procs[p].state = 'T';
                emit stopped(p, m_procs[p].name, m_procs[p].currentSwap / 1048576);
            } else {
                emit error(QString("SIGSTOP PID %1: %2").arg(p).arg(QString::fromLocal8Bit(strerror(errno))));
            }
        }

        return; // w tym cyklu nie wznawiaj niczego
    }

    // 2) jeśli nikt nie rośnie i są zawieszone -> WZNÓW 1/cykl: najmniejszy swap
    if (rising.isEmpty() && !stoppedByUs.isEmpty()) {
        int victim = -1;
        qint64 mnSwap = LLONG_MAX;

        for (int p : stoppedByUs) {
            const qint64 s = m_procs[p].currentSwap;
            if (s < mnSwap) { mnSwap = s; victim = p; }
        }

        if (victim > 0) {
            qDebug()<<"SIGCONT "<<victim<<"\t"<<m_procs[victim].name;
            if (::kill(victim, SIGCONT) == 0) {
                m_procs[victim].isStopped = false;
                m_procs[victim].stoppedByUs = false;
                emit resumed(victim, m_procs[victim].name, mnSwap / 1048576);
            } else {
                emit error(QString("SIGCONT PID %1: %2").arg(victim).arg(QString::fromLocal8Bit(strerror(errno))));
            }
        }
    }

    // rising.size()==1 -> nic nie rób (zgodnie z wymaganiem)
}
