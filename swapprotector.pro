QT += core gui widgets
CONFIG += c++11

SOURCES += \
    main.cpp \
    mainwindow.cpp \
    swapmonitor.cpp

HEADERS += \
    mainwindow.h \
    swapmonitor.h \
    processinfo.h

# Opcjonalnie: instalacja
target.path = /usr/local/bin
INSTALLS += target

