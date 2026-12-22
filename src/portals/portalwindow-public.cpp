#include <QDialog>

// Qt's public window API cannot import foreign Wayland handles on all supported releases.
void linkPortalWindow(QDialog *, QString, QString) {}
bool requestPortalToken(QDialog *) { return false; }
