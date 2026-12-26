// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// An XSKKPI demo: a window drawn *only* through xapi_* calls.
//
// Nothing here includes an XJGUI header. That is the point of the exercise: the
// code below is what an XJ380 application looks like, and XSKKPI is the only
// thing standing between it and Linux.

#include "x3api.h"

#include <cstdio>
#include <cstring>

namespace {

HDLE g_win = nullptr;
int g_clicks = 0;
int g_ticks = 0;
uint64_t g_notify = 0;
uint64_t g_box = 0;
XAPIT_DirNode* g_entries = nullptr;
int32_t g_entry_count = 0;

// XJ380 colours: 0xRRGGBB, no alpha.
constexpr uint32_t kHeader = 0x1F6FB2;
constexpr uint32_t kPanel = 0xFFFFFF;
constexpr uint32_t kLine = 0xC7CCD4;
constexpr uint32_t kInk = 0x1B1E23;
constexpr uint32_t kDim = 0x6B7480;
constexpr uint32_t kAccent = 0x2D7FF9;

void draw() {
    if (!g_win) return;

    // sheet
    xapi_DrawRect(g_win, 0, 0, 460, 299, kPanel, true);

    // header band + title
    xapi_DrawRect(g_win, 0, 0, 460, 46, kHeader, true);
    xapi_DrawText(g_win, 14, 14, (char*)"XSKKPI", 16, 0xFFFFFF);
    xapi_DrawText(g_win, 96, 18, (char*)"xapi -> Linux syscalls", 10, 0xD6E6F5);

    // version + machine, straight from the translated syscalls
    char version[128] = {0};
    xapi_GetSystemVersion(version);
    char cpu[128] = {0};
    xapi_GetCpuModel(cpu);

    xapi_DrawText(g_win, 14, 62, version, 10, kInk);
    xapi_DrawText(g_win, 14, 80, cpu, 10, kDim);
    char buf[128];
    std::snprintf(buf, sizeof(buf), "memory %llu MiB   uptime %llu ms",
                  (unsigned long long)(xapi_GetMemorySize() / (1024 * 1024)),
                  (unsigned long long)xapi_GetTime());
    xapi_DrawText(g_win, 14, 98, buf, 10, kDim);

    if (g_notify) {
        std::snprintf(buf, sizeof(buf), "notify #%llu sent", (unsigned long long)g_notify);
        xapi_DrawText(g_win, 78, 112, buf, 10, kDim);
    }

    // a live counter: the clock is the only thing that changes
    std::snprintf(buf, sizeof(buf), "%02d", g_ticks);
    xapi_DrawRect(g_win, 14, 132, 60, 160, 0xF2F6FB, true);
    xapi_DrawRect(g_win, 14, 132, 60, 160, kAccent, false);
    xapi_DrawText(g_win, 26, 136, buf, 14, kAccent);

    // click counter (proves messages arrive through MsgPrcor)
    std::snprintf(buf, sizeof(buf), "clicks %d", g_clicks);
    xapi_DrawText(g_win, 74, 136, buf, 12, kInk);
    xapi_DrawText(g_win, 74, 154, (char*)"click / type a key / q to quit", 10, kDim);

    // /proc listing: file API translated onto getdents64
    xapi_DrawRect(g_win, 14, 174, 446, 174, kLine, true);
    xapi_DrawText(g_win, 14, 180, (char*)"/proc", 10, kDim);
    int shown = 0;
    for (int32_t i = 0; i < g_entry_count && shown < 3; ++i) {
        std::snprintf(buf, sizeof(buf), "%s%s", g_entries[i].filename,
                      g_entries[i].filetype == 1 ? "/" : "");
        xapi_DrawText(g_win, 24, 196 + shown * 16, buf, 10, kInk);
        ++shown;
    }

    // Text field: the control draws itself, and GetTextInputBox is how an
    // XJ380 application reads what the user typed.
    xapi_DrawText(g_win, 14, 252, (char*)"text field", 10, kDim);
    if (g_box) {
        char typed[256] = {0};
        xapi_GetTextInputBox(g_box, typed);
        std::snprintf(buf, sizeof(buf), "get -> %zu B", std::strlen(typed));
        xapi_DrawText(g_win, 250, 112, buf, 10, kDim);
    }

    xapi_RefreshWindow(g_win);
}

void on_message(uint64_t type, uint64_t h, uint64_t l) {
    switch (type) {
        case MSG_LBUTTON:
            (void)h;
            (void)l;
            ++g_clicks;
            draw();
            break;
        case MSG_CHAR:
            if (l == 'q' || l == 27) {
                xapi_CloseWindow(g_win);
                g_win = nullptr;
            } else {
                ++g_clicks;
                draw();
            }
            break;
        case MSG_CLOSE:
            xapi_CloseWindow(g_win);
            g_win = nullptr;
            break;
        default: break;
    }
}

}  // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;

    XWINDOW desc{};
    desc.width = 460;
    desc.height = 300;
    desc.title = (char*)"XSKKPI";
    desc.sets = XWIN_NORMAL;
    xapi_CreateWindow(&g_win, &desc);
    if (!g_win) {
        std::fprintf(stderr, "xskkpi-demo: no window (no display?)\n");
        return 1;
    }
    xapi_SetMsgProc(g_win, on_message);
    xapi_SearchFile((char*)"/proc", &g_entry_count, &g_entries);

    // A notification through the desktop's own notifier. Actions come back as
    // XApiNotifyPrcor calls, delivered by pump() inside xapi_Sleep() - the same
    // path window messages take.
    xapi_SetNotifyPrcor([](uint64_t id, uint64_t action) {
        std::printf("xskkpi-demo: action %llu on notification %llu\n", (unsigned long long)action,
                    (unsigned long long)id);
        std::fflush(stdout);
        ++g_clicks;
    });
    XApiNotificationRequest note{};
    note.key = 1;
    note.title = (char*)"XSKKPI";
    note.text = (char*)"xapi_* ran on Linux syscalls; this is the desktop notifier";
    note.builtin_icon = XNOTIFY_ICON_INFO;
    note.action0_text = (char*)"OK";
    note.action0_id = 7;
    note.action1_text = (char*)"Show";
    note.action1_id = 8;
    g_notify = xapi_SendNotification(&note);

    // A text field with initial content. Click it, type, and the label above
    // shows the read-back.
    g_box = xapi_PutTextInputBox(g_win, 78, 250, 200, (char*)"type here");

    draw();

    while (g_win) {
        xapi_Sleep(50);  // also pumps messages on this side of the ABI
        ++g_ticks;
        draw();
    }

    if (g_entries) xapi_SearchFile_freem(g_entries, g_entry_count);
    xskkpi::stats_dump(stderr);
    return 0;
}
