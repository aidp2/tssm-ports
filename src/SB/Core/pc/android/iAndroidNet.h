// iAndroidNet.h: what co-op on the home network needs from Android, through
// GameActivity.java and CoopNet.java. docs/ANDROID.md, "Co-op".

#ifndef IANDROIDNET_H
#define IANDROIDNET_H

struct iCoopStatus;

// Every frame, on the game's thread (gui/iGuiCoop.cpp, iGui::CoopFrame): asks
// Java for the Wi-Fi locks co-op needs now, when that changes. The multicast
// lock while hosting visibly (many phones' Wi-Fi drops broadcasts without it);
// the low-latency lock while hosting, searching or in a session (a phone
// saving power holds back what is sent to it). Java holds them only while the
// game is in front. The first call also sets the goodbye a fatal box's end
// sends a partner (iAndroidAtEndProcess), within half a second.
//
// Android 17's local-network permission: when co-op starts to need the home
// network (a search: `searching`, the tab's asked and not yet running, or
// running; hosting; joining), the system's prompt, once for that need. TRUE
// in the frame it became allowed after being asked for or refused, so the
// tab searches again.
bool iAndroidNetFrame(const iCoopStatus& st, bool searching);

// TRUE once the local-network permission was refused (asked for and not
// given), until co-op sees it allowed: the tab says where to allow it.
bool iAndroidNetLocalRefused();

enum iAndroidNetKind
{
    IANDROID_NET_NONE,
    IANDROID_NET_WIFI,
    IANDROID_NET_ETHERNET,
    IANDROID_NET_MOBILE,
    IANDROID_NET_OTHER,
};

// The network Android sends through now, for the Co-op tab. A local query,
// at most every two seconds (cached).
iAndroidNetKind iAndroidNetGetKind();

#endif
