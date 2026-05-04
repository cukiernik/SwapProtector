#include "mainwindow.h"
#include "swapmonitor.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QCheckBox>
#include <QSpinBox>
#include <QLabel>
#include <QTableWidget>
#include <QHeaderView>
#include <QStatusBar>
#include <QFrame>
#include <QTimer>
#include <QShowEvent>
#include <QCloseEvent>

#include <unistd.h>

static constexpr double GiB = 1024.0 * 1024.0 * 1024.0;

// Element tabeli sortujący numerycznie wg Qt::UserRole (double)
class NumericTableWidgetItem : public QTableWidgetItem {
public:
    NumericTableWidgetItem(const QString &text, double value)
        : QTableWidgetItem(text)
    {
        setData(Qt::UserRole, value);
    }

    bool operator<(const QTableWidgetItem &other) const override
    {
        return data(Qt::UserRole).toDouble() < other.data(Qt::UserRole).toDouble();
    }
};

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    m_mon = new SwapMonitor(this);
    buildUI();

    connect(m_mon, &SwapMonitor::refreshed, this, &MainWindow::refresh);
    connect(m_mon, &SwapMonitor::stopped,   this, &MainWindow::onStopped);
    connect(m_mon, &SwapMonitor::resumed,   this, &MainWindow::onResumed);
    connect(m_mon, &SwapMonitor::error,     this, &MainWindow::onError);

    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, m_mon, &SwapMonitor::update);
}

// okno ma się pokazać najpierw, dopiero potem start update/timer
void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);

    static bool first = true;
    if (!first) return;
    first = false;

    statusBar()->showMessage("Ładowanie...");

    QTimer::singleShot(1, this, [this](){
        m_mon->update();
        m_timer->start(8000);
        statusBar()->clearMessage();
    });
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    event->accept();
}

void MainWindow::buildUI()
{
    setWindowTitle("Swap Protector");
    resize(1050, 720);

    auto *root = new QWidget;
    setCentralWidget(root);
    auto *vbox = new QVBoxLayout(root);
    vbox->setContentsMargins(8, 8, 8, 8);

    // kontrola
    auto *ctrl = new QGroupBox("Kontrola");

    // podsumowanie
    m_info = new QLabel;
    m_info->setFrameStyle(QFrame::Panel | QFrame::Sunken);
    m_info->setStyleSheet("font:bold 13px; padding:4px;");
    vbox->addWidget(m_info);

    auto *hlay = new QHBoxLayout(ctrl);

    auto *autoCb = new QCheckBox("Automatyczne wstrzymywanie");
    autoCb->setChecked(false);
    connect(autoCb, &QCheckBox::toggled, m_mon, &SwapMonitor::setAutoManage);
    hlay->addWidget(autoCb);

    hlay->addStretch();
    hlay->addWidget(new QLabel("Odświeżanie (s):"));
    auto *sp = new QSpinBox;
    sp->setRange(1, 60);
    sp->setValue(8);
    connect(sp, &QSpinBox::valueChanged, this, [this](int v){
        m_timer->setInterval(v * 1000);
    });
    hlay->addWidget(sp);

    vbox->addWidget(ctrl);


    // procesy
    auto *procLabel = new QLabel("Procesy:");
    procLabel->setStyleSheet("font:bold 12px; margin-top:6px;");
    vbox->addWidget(procLabel);

    m_processTable = new QTableWidget;
    m_processTable->setColumnCount(7);
    m_processTable->setHorizontalHeaderLabels(
        {"Swap [GiB]", "Poprz. [GiB]", "Delta [GiB]", "Trend", "Stan", "PID", "Nazwa"});
    m_processTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_processTable->setAlternatingRowColors(true);
    m_processTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_processTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_processTable->setSortingEnabled(true);
    vbox->addWidget(m_processTable);

    // swap volumes
    auto *swapLabel = new QLabel("Swap volumes:");
    swapLabel->setStyleSheet("font:bold 12px; margin-top:6px;");
    vbox->addWidget(swapLabel);

    m_swapTable = new QTableWidget;
    m_swapTable->setColumnCount(2);
    m_swapTable->setHorizontalHeaderLabels({ "Wolne [GiB]","Nazwa"});
    m_swapTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_swapTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_swapTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_swapTable->setFixedHeight(150);
    vbox->addWidget(m_swapTable);

    if (geteuid() != 0)
        statusBar()->showMessage("Uruchom jako root (sudo) dla pełnej kontroli procesów");
}

void MainWindow::refresh()
{
    const double totGiB = m_mon->totalSwap() / GiB;
    const double usedGiB = m_mon->usedSwap() / GiB;
    const double pct = totGiB > 0 ? usedGiB / totGiB * 100.0 : 0.0;

    m_info->setText(
        QString("Swap: %1 / %2 GiB (%3 %) | Volumes: %4")
            .arg(usedGiB, 0, 'f', 3)
            .arg(totGiB, 0, 'f', 3)
            .arg(pct, 0, 'f', 1)
            .arg(m_mon->swapVolumes().size()));

    fillSwapTable();
    fillProcessTable();
}

void MainWindow::fillSwapTable()
{
    m_swapTable->setSortingEnabled(false);
    m_swapTable->setRowCount(0);

    for (const SwapVolume &v : m_mon->swapVolumes()) {
        const int r = m_swapTable->rowCount();
        m_swapTable->insertRow(r);

        m_swapTable->setItem(r, 1, new QTableWidgetItem(v.name));

        // freeGiB = (sizeKB - usedKB) * 1024 / GiB
        const double freeGiB = (double)(v.sizeKB - v.usedKB) * 1024.0 / GiB;
        m_swapTable->setItem(r, 0, new NumericTableWidgetItem(QString::number(freeGiB, 'f', 3), freeGiB));
    }

    if (m_mon->swapVolumes().isEmpty()) {
        m_swapTable->insertRow(0);
        auto *msg = new QTableWidgetItem("Brak swap");
        msg->setTextAlignment(Qt::AlignCenter);
        m_swapTable->setItem(0, 0, msg);
        m_swapTable->setSpan(0, 0, 1, 2);
    }
    m_swapTable->sortByColumn(0, Qt::DescendingOrder);
    m_swapTable->setSortingEnabled(true);
}

void MainWindow::fillProcessTable()
{
    m_processTable->setSortingEnabled(false);
    m_processTable->setRowCount(0);

    for (auto it = m_mon->processes().constBegin();
         it != m_mon->processes().constEnd(); ++it)
    {
        const ProcessInfo &p = it.value();

        const int r = m_processTable->rowCount();
        m_processTable->insertRow(r);

        // Swap [GiB] — sort: stopped first, then biggest swap
        const double swapGiB = p.currentSwap / GiB;
        //const double group = p.isStopped ? 0.0 : 1.0;
        const double sortKey = /*group * 1e12 */- swapGiB; // największy swap => najmniejszy sortKey
        m_processTable->setItem(r, 0, new NumericTableWidgetItem(QString::number(swapGiB, 'f', 3), sortKey));

        // Poprzedni [GiB]
        const double prevGiB = p.previousSwap / GiB;
        m_processTable->setItem(r, 1, new NumericTableWidgetItem(QString::number(prevGiB, 'f', 3), prevGiB));

        // Delta [GiB]
        const double dGiB = (p.currentSwap - p.previousSwap) / GiB;
        auto *di = new NumericTableWidgetItem(QString::number(dGiB, 'f', 3), dGiB);
        if      (dGiB > 0) { di->setBackground(Qt::red);       di->setForeground(Qt::white); }
        else if (dGiB < 0) { di->setBackground(Qt::darkGreen); di->setForeground(Qt::white); }
        m_processTable->setItem(r, 2, di);

        // Trend
        QString arrow;
        if      (p.currentSwap > p.previousSwap) arrow = QStringLiteral("\u2191");
        else if (p.currentSwap < p.previousSwap) arrow = QStringLiteral("\u2193");
        else                                     arrow = QStringLiteral("\u2192");
        m_processTable->setItem(r, 3, new QTableWidgetItem(arrow));

        // Stan
        auto *si = new QTableWidgetItem(p.isStopped ? "STOP" : "RUN");
        if (p.isStopped) {
            si->setBackground(Qt::yellow);
            si->setForeground(Qt::black);
        }
        m_processTable->setItem(r, 4, si);

        // PID
        m_processTable->setItem(r, 5, new NumericTableWidgetItem(QString::number(p.pid), (double)p.pid));

        // Nazwa
        m_processTable->setItem(r, 6, new QTableWidgetItem(p.name));

    }

    m_processTable->setSortingEnabled(true);
    // sortKey: stopped first, then biggest swap
    m_processTable->sortByColumn(0, Qt::AscendingOrder);
}

void MainWindow::onStopped(int pid, const QString &n, qint64 mb)
{
    const double gb = (double)mb / 1024.0; // sygnał nadal podaje MB
    statusBar()->showMessage(QString("Zatrzymano PID %1 (%2) swap=%3 GiB")
                                 .arg(pid).arg(n).arg(gb, 0, 'f', 3), 6000);
}

void MainWindow::onResumed(int pid, const QString &n, qint64 mb)
{
    const double gb = (double)mb / 1024.0; // sygnał nadal podaje MB
    statusBar()->showMessage(QString("Wznowiono PID %1 (%2) swap=%3 GiB")
                                 .arg(pid).arg(n).arg(gb, 0, 'f', 3), 6000);
}

void MainWindow::onError(const QString &msg)
{
    statusBar()->showMessage("BŁĄD: " + msg, 8000);
}
