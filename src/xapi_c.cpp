// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// The XJ380 client API, one C function per syscall number.
//
// These are the same entry points XJ380's own user/xapi provides (same names,
// same argument order, same use of enter_syscall), which is what lets ported
// sources call xapi_DrawRect() and keep the coordinates they already had. The
// difference is who answers: here it is XSKKPI, not XJ380's kernel.

#include "xskkpi/xskkpi.h"

#include <cstdarg>
#include <cstdio>

using namespace xskkpi;

extern "C" {

// --- console ---------------------------------------------------------------

void xapi_Output(char* str) { enter_syscall(XAPI_OUTPUT, (uint64_t)str, 0, 0, 0, 0, 0); }

void xapi_Printline(char* str) { enter_syscall(XAPI_PRINTLINE, (uint64_t)str, 0, 0, 0, 0, 0); }

void xapi_Printf(char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    enter_syscall(XAPI_PRINTF, (uint64_t)buf, 0, 0, 0, 0, 0);
}

void xapi_Endline(void) { enter_syscall(XAPI_ENDLINE, 0, 0, 0, 0, 0, 0); }

// --- files -----------------------------------------------------------------

XFILE* xapi_OpenFile(char* path) {
    return (XFILE*)enter_syscall(XAPI_OPEN_FILE, (uint64_t)path, 0, 0, 0, 0, 0);
}

void xapi_CloseFile(XFILE* fsptr) {
    enter_syscall(XAPI_CLOSE_FILE, (uint64_t)fsptr, 0, 0, 0, 0, 0);
}

uint64_t xapi_ReadFile(char* filename, char* buffer, uint64_t size, uint64_t offset) {
    return enter_syscall(XAPI_READ_FILE, (uint64_t)filename, (uint64_t)buffer, size, offset, 0, 0);
}

uint64_t xapi_WriteFile(char* filename, char* buffer, uint64_t size, uint64_t offset) {
    return enter_syscall(XAPI_WRITE_FILE, (uint64_t)filename, (uint64_t)buffer, size, offset, 0, 0);
}

uint64_t xapi_CreateFile(char* filename) {
    return enter_syscall(XAPI_CREATE_FILE, (uint64_t)filename, 0, 0, 0, 0, 0);
}

uint64_t xapi_Mkdir(char* path) { return enter_syscall(XAPI_MAKEDIR, (uint64_t)path, 0, 0, 0, 0, 0); }

uint64_t xapi_Rmdir(char* path) { return enter_syscall(XAPI_REMOVEDIR, (uint64_t)path, 0, 0, 0, 0, 0); }

uint64_t xapi_DeleteFile(char* path) {
    return enter_syscall(XAPI_DELETE_FILE, (uint64_t)path, 0, 0, 0, 0, 0);
}

uint64_t xapi_RenameFile(char* old_path, char* new_path) {
    return enter_syscall(XAPI_RENAME_FILE, (uint64_t)old_path, (uint64_t)new_path, 0, 0, 0, 0);
}

void xapi_SearchFile(char* path, int32_t* count, XAPIT_DirNode** dir) {
    enter_syscall(XAPI_SEARCH_FILE, (uint64_t)path, (uint64_t)count, (uint64_t)dir, 0, 0, 0);
}

void xapi_SearchFile_freem(XAPIT_DirNode* dir, int32_t count) {
    enter_syscall(XAPI_SEARCH_FILE_FREEM, (uint64_t)dir, (uint64_t)count, 0, 0, 0, 0);
}

// --- processes -------------------------------------------------------------

uint64_t xapi_Fork(void) { return enter_syscall(XAPI_FORK, 0, 0, 0, 0, 0, 0); }

uint64_t xapi_Execve(char* path, char** argv, char** envp) {
    return enter_syscall(XAPI_EXECVE, (uint64_t)path, (uint64_t)argv, (uint64_t)envp, 0, 0, 0);
}

uint64_t xapi_Run(char* path) { return enter_syscall(XAPI_RUN, (uint64_t)path, 0, 0, 0, 0, 0); }

uint64_t xapi_RunArgs(char* path, char** argv) {
    return enter_syscall(XAPI_RUN_ARGS, (uint64_t)path, (uint64_t)argv, 0, 0, 0, 0);
}

uint64_t xapi_RunEnv(char* path, char** argv, char** envp) {
    return enter_syscall(XAPI_RUN_ENV, (uint64_t)path, (uint64_t)argv, (uint64_t)envp, 0, 0, 0);
}

uint64_t xapi_GetTaskList(XapiTaskInfo* buffer, uint64_t max_count) {
    return enter_syscall(XAPI_GET_TASK_LIST, (uint64_t)buffer, max_count, 0, 0, 0, 0);
}

uint64_t xapi_KillProcess(uint64_t pid) {
    return enter_syscall(XAPI_KILL_PROCESS, pid, 0, 0, 0, 0, 0);
}

void xapi_Sleep(uint64_t ms) { enter_syscall(XAPI_SLEEP, ms, 0, 0, 0, 0, 0); }

// --- time / machine / identity --------------------------------------------

uint64_t xapi_GetTime(void) { return enter_syscall(XAPI_GET_TIME, 0, 0, 0, 0, 0, 0); }

uint64_t xapi_GetTimeNano(void) { return enter_syscall(XAPI_GET_TIME_NANO, 0, 0, 0, 0, 0, 0); }

void xapi_GetTimeX(void* tt) { enter_syscall(XAPI_GET_TIME_X, (uint64_t)tt, 0, 0, 0, 0, 0); }

void xapi_GetSystemVersion(char* str) {
    enter_syscall(XAPI_GET_VERSION, (uint64_t)str, 0, 0, 0, 0, 0);
}

void xapi_GetCurrentUser(xapi_type_UserInfo* dst) {
    enter_syscall(XAPI_GET_CURRENT_USER, (uint64_t)dst, 0, 0, 0, 0, 0);
}

uint64_t xapi_GetCpuModel(char* str) { return enter_syscall(XAPI_GET_CPU_MODEL, (uint64_t)str, 0, 0, 0, 0, 0); }

uint64_t xapi_GetMemorySize(void) { return enter_syscall(XAPI_GET_MEMORY_SIZE, 0, 0, 0, 0, 0, 0); }

uint64_t xapi_GetSystemStats(XapiSystemStats* out) {
    return enter_syscall(XAPI_GET_SYSTEM_STATS, (uint64_t)out, 0, 0, 0, 0, 0);
}

void xapi_Broken(char* info) { enter_syscall(XAPI_BROKEN, (uint64_t)info, 0, 0, 0, 0, 0); }

void xapi_SendAppMessage(char* title, char* text) {
    enter_syscall(XAPI_SEND_APP_MSG, (uint64_t)title, (uint64_t)text, 0, 0, 0, 0);
}

// --- notifications ---------------------------------------------------------

uint64_t xapi_SendNotification(const XApiNotificationRequest* req) {
    return enter_syscall(XAPI_NOTIFY_SEND, (uint64_t)req, 0, 0, 0, 0, 0);
}

uint64_t xapi_SetNotifyPrcor(XApiNotifyPrcor func) {
    return enter_syscall(XAPI_NOTIFY_SET_PROCOR, (uint64_t)func, 0, 0, 0, 0, 0);
}

// --- windows --------------------------------------------------------------

void xapi_CreateWindow(HDLE* handle, XWINDOW* xwin) {
    enter_syscall(XAPI_CREATE_WINDOW, (uint64_t)handle, (uint64_t)xwin, 0, 0, 0, 0);
}

// An icon is metadata for the shell, not a drawing operation: accept it so a
// ported app does not branch, but the desktop owns window chrome here.
void xapi_SetIcon(HDLE handle, char* path) {
    (void)handle;
    (void)path;
}

void xapi_SetWindowTitle(HDLE handle, char* str) {
    enter_syscall(XAPI_SET_WINDOW_TITLE, (uint64_t)handle, (uint64_t)str, 0, 0, 0, 0);
}

void xapi_CloseWindow(HDLE handle) { enter_syscall(XAPI_CLOSE_WINDOW, (uint64_t)handle, 0, 0, 0, 0, 0); }

void xapi_GetWindowSize(HDLE handle, uint64_t* width, uint64_t* height) {
    enter_syscall(XAPI_GET_WIN_SZIE, (uint64_t)handle, (uint64_t)width, (uint64_t)height, 0, 0, 0);
}

void xapi_SetMsgProc(HDLE handle, MsgPrcor func) {
    enter_syscall(XAPI_SET_MSH_PROCOR, (uint64_t)handle, (uint64_t)func, 0, 0, 0, 0);
}

// XJ380 exposes the setter under both spellings; apps in its tree call this one.
void SetMsgPrcor(HDLE handle, MsgPrcor func) { xapi_SetMsgProc(handle, func); }

// --- drawing --------------------------------------------------------------

void xapi_DrawPoint(HDLE handle, uint32_t x, uint32_t y, uint32_t color) {
    enter_syscall(XAPI_DRAW_POINT, (uint64_t)handle, x, y, color, 0, 0);
}

void xapi_DrawLine(HDLE handle, uint32_t x1, uint32_t y1, uint32_t x2, uint32_t y2, uint32_t color) {
    enter_syscall(XAPI_DRAW_LINE, (uint64_t)handle, x1, y1, x2, y2, color);
}

void xapi_DrawRect(HDLE handle, uint32_t x1, uint32_t y1, uint32_t x2, uint32_t y2, uint32_t color,
                   bool fill) {
    enter_syscall(fill ? XAPI_DRAW_RECT_FILL : XAPI_DRAW_RECT, (uint64_t)handle, x1, y1, x2, y2,
                  color);
}

void xapi_DrawCircle(HDLE handle, uint32_t x, uint32_t y, uint32_t radius, uint32_t color,
                     bool fill) {
    enter_syscall(fill ? XAPI_DRAW_CIRCLE_FILL : XAPI_DRAW_CIRCLE, (uint64_t)handle, x, y, radius,
                  color, 0);
}

void xapi_DrawText(HDLE handle, uint32_t x, uint32_t y, char* str, uint32_t size, uint32_t color) {
    enter_syscall(XAPI_DRAW_TEXT, (uint64_t)handle, x, y, (uint64_t)str, size, color);
}

void xapi_DrawSWText(HDLE handle, uint32_t x, uint32_t y, char* str, uint32_t color) {
    enter_syscall(XAPI_DRAW_TEXT_SW, (uint64_t)handle, x, y < 2 ? y : y - 2, (uint64_t)str, 10,
                  color);
}

// xapi_CalcTextWidth lives in text.cpp: it answers through the same text ABI
// the layout helpers use, so width and rasterization can never disagree.

// --- pictures -------------------------------------------------------------
// xapi_DrawBMP / DrawPNG / DrawPicture differ only in which decoder XJ380's
// kernel would have picked; here one image layer answers all three.

void xapi_DrawBMP(HDLE handle, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                  char* path) {
    enter_syscall(XAPI_DRAW_BMP, (uint64_t)handle, x, y, width, height, (uint64_t)path);
}

void xapi_DrawPNG(HDLE handle, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                  char* path) {
    enter_syscall(XAPI_DRAW_PNG, (uint64_t)handle, x, y, width, height, (uint64_t)path);
}

void xapi_DrawPicture(HDLE handle, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                      char* path) {
    enter_syscall(XAPI_DRAW_PICTURE, (uint64_t)handle, x, y, width, height, (uint64_t)path);
}

bool xapi_LoadPicture(XCOLORA* buffer, uint32_t width, uint32_t height, char* path) {
    return enter_syscall(XAPI_LOAD_PICTURE, (uint64_t)buffer, width, height, (uint64_t)path, 0,
                         0) == 0;
}

void xapi_GetPicSize(uint32_t* width, uint32_t* height, char* path) {
    if (width) *width = 0;
    if (height) *height = 0;
    enter_syscall(XAPI_GET_PIC_SIZE, (uint64_t)width, (uint64_t)height, (uint64_t)path, 0, 0, 0);
}

// --- surfaces -------------------------------------------------------------

void xapi_ReadBuffer(HDLE handle, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                     void* buffer) {
    enter_syscall(XAPI_READBUFFER, (uint64_t)handle, x, y, width, height, (uint64_t)buffer);
}

void xapi_WriteBuffer(HDLE handle, uint32_t x, uint32_t y, uint32_t width, uint32_t height,
                      void* buffer) {
    enter_syscall(XAPI_WRITEBUFFER, (uint64_t)handle, x, y, width, height, (uint64_t)buffer);
}

void xapi_RefreshWindow(HDLE handle) {
    enter_syscall(XAPI_REFRESH_WINDOW, (uint64_t)handle, 0, 0, 0, 0, 0);
}

void xapi_RefreshPartWindow(HDLE handle, uint32_t x1, uint32_t y1, uint32_t x2, uint32_t y2) {
    enter_syscall(XAPI_REFRESH_PART_WINDOW, (uint64_t)handle, x1, y1, x2, y2, 0);
}

// --- text input boxes ------------------------------------------------------

uint64_t xapi_PutTextInputBox(HDLE handle, uint64_t x, uint64_t y, uint64_t width, char* text) {
    return enter_syscall(XAPI_PUT_TEXT_INBOX, (uint64_t)handle, x, y, width, (uint64_t)text, 0);
}

void xapi_GetTextInputBox(uint64_t id, char* text) {
    enter_syscall(XAPI_GET_TEXT_INBOX, id, (uint64_t)text, 0, 0, 0, 0);
}

void xapi_DeleteTextInputBox(uint64_t id) {
    enter_syscall(XAPI_DEL_TEXT_INBOX, id, 0, 0, 0, 0, 0);
}

// --- additive window control ----------------------------------------------

int64_t xapi_WindowControl(HDLE handle, uint32_t operation, uint32_t argument) {
    return (int64_t)enter_syscall(XAPI_WINDOW_CONTROL, (uint64_t)handle, operation, argument, 0, 0,
                                  0);
}

// --- controls -------------------------------------------------------------

void xapi_Button(HDLE handle, uint32_t x, uint32_t y, uint64_t CRLid, char* text) {
    enter_syscall(XAPI_BUTTON, (uint64_t)handle, x, y, CRLid, (uint64_t)text, 0);
}

void xapi_DeleteButton(HDLE handle, uint64_t CRLid) {
    enter_syscall(XAPI_DELETE_BUTTON, (uint64_t)handle, CRLid, 0, 0, 0, 0);
}

void xapi_PutSwitch(HDLE handle, uint32_t x, uint32_t y, uint64_t status, uint64_t CRLid) {
    enter_syscall(XAPI_PUT_SWITCH, (uint64_t)handle, x, y, status, CRLid, 0);
}

void xapi_SetSwitch(HDLE handle, uint64_t CRLid, uint64_t status) {
    enter_syscall(XAPI_SET_SWITCH, (uint64_t)handle, CRLid, status, 0, 0, 0);
}

}  // extern "C"
