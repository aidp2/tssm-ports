#ifndef IDESKTOPUPDATE_H
#define IDESKTOPUPDATE_H

#include <cstdio>

void iDesktopUpdateStartup();
// `played`: the game ran and is ending the normal way.
void iDesktopUpdateShutdown(bool played);
// Why the last update did not go in, for the player. Empty when there is nothing to say.
const char* iDesktopUpdateResult();
FILE* iDesktopUpdateOpen(const char* path, const char* mode);
void iDesktopUpdateRemove(const char* path);
#endif
