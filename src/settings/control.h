#pragma once
#include "../common/ui.h"
QWidget *defaultAppsPage();
QWidget *fileTypesPage();
QWidget *drivesPage();
QWidget *diskPage();
QWidget *audioControls();
QWidget *bluetoothPage();
L systemTool(S role);
void configureDrives(QObject *owner);
void integrationChecks();
int openLocation(S path);
int openTerminal();
int controlCenter(S section);

QIcon controlIcon(S name);
