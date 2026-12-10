#ifndef IDESKTOPUPDATE_H
#define IDESKTOPUPDATE_H

#include <cstdio>

void iDesktopUpdateStartup();
void iDesktopUpdateShutdown();
FILE* iDesktopUpdateOpen(const char* path, const char* mode);
void iDesktopUpdateRemove(const char* path);
#endif
