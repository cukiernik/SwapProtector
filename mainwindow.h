#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTimer>

class QTableWidget;
class QLabel;
class QCheckBox;
class QSpinBox;
class SwapMonitor;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
private slots:
    void refresh();
    void onStopped(int pid, const QString &name, qint64 mb);
    void onResumed(int pid, const QString &name, qint64 mb);
    void onError(const QString &msg);

private:
    void buildUI();
    void fillSwapTable();
    void fillProcessTable();

    SwapMonitor  *m_mon   = nullptr;
    QTimer       *m_timer = nullptr;
    QTableWidget *m_swapTable    = nullptr;
    QTableWidget *m_processTable = nullptr;
    QLabel       *m_info = nullptr;
};

#endif
