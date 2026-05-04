#ifndef PROCESSINFO_H
#define PROCESSINFO_H

#include <QString>

struct SwapVolume {
    QString name;
    qint64  sizeKB = 0;
    qint64  usedKB = 0;

    qint64 freeKB() const { return sizeKB - usedKB; }
    double freeMB() const { return freeKB() / 1024.0; }
};

struct ProcessInfo {
    int     pid          = 0;
    QString name;
    qint64  currentSwap  = 0;
    qint64  previousSwap = 0;
    bool    isStopped    = false;
    bool    stoppedByUs  = false;
    char    state        = 0;

    // --- nowe pola dla sortowania w kolejności odzyskiwania ---
    static inline int s_lastResumedIndex = 0;  // indeks w liście posortowanej

    bool   isIncreasing() const { return currentSwap > previousSwap; }
    qint64 diff()          const { return currentSwap - previousSwap; }
};

#endif
