// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// An XJ380 application, as it is written, against libxsk.
//
// Only XJ380's own include names are used. Nothing here mentions xskkpi, XJGUI
// or Linux: if this file builds and links, a ported application does not need a
// single source edit beyond providing main().

#include "libsys.h"
#include "xguiapi.h"
#include "xwindow_control.h"

#include <cstdio>
#include <cstring>

static HDLE g_win = nullptr;
static int g_events = 0;

static void on_message(UINT64 type, UINT64 h, UINT64 l) {
    (void)h;
    (void)l;
    ++g_events;
    if (type == MSG_CLOSE) {
        xapi_CloseWindow(g_win);
        g_win = nullptr;
    }
}

int main(int argc, char** argv) {
    const bool headless = argc > 1 && std::strcmp(argv[1], "--headless") == 0;
    bool box_ok = true;

    if (!headless) {
        XWINDOW w{};
        w.width = 320;
        w.height = 200;
        w.title = (char*)"compat";
        xapi_CreateWindow(&g_win, &w);
        if (!g_win) return 1;
        xapi_SetMsgProc(g_win, on_message);
        xapi_DrawText(g_win, 12, 12, (char*)"libxsk", 14, 0x1F6FB2);
        xapi_RefreshWindow(g_win);
        // Text input box round-trip: Put returns an id, Get reads it back.
        const uint64_t box = xapi_PutTextInputBox(g_win, 12, 40, 160, (char*)"seed");
        char got[256] = {0};
        xapi_GetTextInputBox(box, got);
        box_ok = box != 0 && std::strcmp(got, "seed") == 0;
        std::printf("text box: id=%llu get=\"%s\"\n", (unsigned long long)box, got);
        xapi_DeleteTextInputBox(box);

        xapi_Sleep(200);
    }

    // Additive window control: report capability, do not invent it.
    int64_t q = -1, caps = -1, unsupported = 0, bad_arg = 0;
    if (g_win) {
        q = xapi_WindowControl(g_win, XWINDOW_QUERY, 0);
        caps = xapi_WindowControl(0, XWINDOW_FULLSCREEN_CAPABILITIES, 0);
        unsupported = xapi_WindowControl(g_win, XWINDOW_MAXIMIZE, 0);
        bad_arg = xapi_WindowControl(g_win, XWINDOW_MOVE, 7);
        std::printf("window control: QUERY=%lld CAPS=%lld MAXIMIZE=%lld MOVE(7)=%lld\n",
                    (long long)q, (long long)caps, (long long)unsupported, (long long)bad_arg);
    }

    char version[128] = {0};
    xapi_GetSystemVersion(version);
    XApiNotificationRequest note{};
    note.title = (char*)"libxsk";
    note.text = (char*)"header compatibility test";
    note.builtin_icon = XNOTIFY_ICON_INFO;
    const uint64_t id = xapi_SendNotification(&note);

    std::printf("libxsk headers OK: %s (window events %d, notification %lld)\n", version, g_events,
                (long long)id);
    bool ok = std::strstr(version, "XSKKPI") != nullptr && box_ok;
    // QUERY must advertise client decoration and nothing it cannot do; a
    // capability probe must answer zero rather than promise fullscreen.
    if (q >= 0) ok = ok && ((q & XWINDOW_STATE_CLIENT_DECORATED) != 0) &&
                      ((q & XWINDOW_STATE_FULLSCREEN) == 0) && caps == 0 &&
                      unsupported < 0 && bad_arg < 0;
    return ok ? 0 : 1;
}
