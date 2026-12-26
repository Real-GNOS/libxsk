// SPDX-License-Identifier: Apache-2.0
// Modified by Yinyuan34513. See NOTICE for full attribution.

// XAPI notifications -> the desktop's notification service.
//
// XJ380 routes notifications to its own shell. On Linux the equivalent already
// exists and is already installed on essentially every distribution, so instead
// of growing a notification daemon of our own this hands the request to
// notify-send(1) (libnotify). Where libnotify is absent, gdbus(1) is used to
// call org.freedesktop.Notifications.Notify directly - gdbus ships with glib,
// which is a harder dependency of X11 desktops than libnotify is. If neither
// exists the call fails with -ENOSYS and is counted as a gap, which is the
// truthful answer on a machine with no notification service at all.
//
// Actions: notify-send prints the chosen action name on stdout when the user
// clicks an action button. A forked supervisor reads that line and pushes
// "<notification-id> <action-id>" into a non-blocking pipe; pump() drains the
// pipe and calls the XApiNotifyPrcor the application registered.

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "internal.h"

namespace xskkpi {
namespace detail {
namespace {

std::mutex g_mu;
XApiNotifyPrcor g_cb = nullptr;
uint64_t g_next_id = 1;
int g_queue_w = -1;  // write end, held by us and inherited by supervisors
int g_queue_r = -1;  // read end, drained by pump()
uint64_t g_sent = 0;
uint64_t g_failed = 0;

// Builtin icons map onto the freedesktop names every theme has.
const char* icon_name(uint64_t builtin) {
    switch (builtin) {
        case XNOTIFY_ICON_INFO: return "dialog-information";
        case XNOTIFY_ICON_SUCCESS: return "dialog-information";
        case XNOTIFY_ICON_WARNING: return "dialog-warning";
        case XNOTIFY_ICON_ERROR: return "dialog-error";
        case XNOTIFY_ICON_APP: return "application-x-executable";
        default: return nullptr;
    }
}

bool is_executable(const char* path) { return ::access(path, X_OK) == 0; }

// notify-send lives in /usr/bin or /usr/local/bin on every distribution that
// has it; searching by hand beats depending on the caller's PATH, which a
// ported XJ380 app may not have.
const char* find_notifier() {
    if (is_executable("/usr/bin/notify-send")) return "/usr/bin/notify-send";
    if (is_executable("/usr/local/bin/notify-send")) return "/usr/local/bin/notify-send";
    if (is_executable("/bin/notify-send")) return "/bin/notify-send";
    if (is_executable("/usr/bin/gdbus")) return "/usr/bin/gdbus";
    if (is_executable("/bin/gdbus")) return "/bin/gdbus";
    return nullptr;
}

bool ensure_queue() {
    if (g_queue_r >= 0) return true;
    int p[2];
    if (::pipe(p) != 0) return false;
    ::fcntl(p[0], F_SETFL, O_NONBLOCK);
    ::fcntl(p[1], F_SETFL, O_NONBLOCK);
    g_queue_r = p[0];
    g_queue_w = p[1];
    return true;
}

void supervise(char** argv, uint64_t id) {
    // Child: run the notifier with stdout on a pipe we own, so an action click
    // comes back as a line we can attribute to this notification.
    int out[2];
    if (::pipe(out) != 0) ::_exit(1);
    const pid_t pid = ::fork();
    if (pid == 0) {
        ::dup2(out[1], 1);
        // A library has no business writing to the application's stderr: a
        // machine with no notification daemon must fail quietly, and the caller
        // already learns about it from the return value.
        const int devnull = ::open("/dev/null", O_WRONLY);
        if (devnull >= 0) ::dup2(devnull, 2);
        ::close(out[0]);
        ::close(out[1]);
        ::execv(argv[0], argv);
        ::_exit(127);
    }
    ::close(out[1]);
    char line[64];
    ssize_t n;
    while ((n = ::read(out[0], line, sizeof(line) - 1)) > 0) {
        line[n] = '\0';
        // notify-send prints the action name; translate "-a0" style back to the
        // id the application gave us.
        uint64_t action = 0;
        if (std::strncmp(line, "a0", 2) == 0) action = 1;
        else if (std::strncmp(line, "a1", 2) == 0) action = 2;
        if (action && g_queue_w >= 0) {
            char msg[64];
            const int len = std::snprintf(msg, sizeof(msg), "%llu %llu\n",
                                          (unsigned long long)id, (unsigned long long)action);
            const ssize_t ignored = ::write(g_queue_w, msg, (size_t)len);
            (void)ignored;
        }
    }
    ::close(out[0]);
    ::waitpid(pid, nullptr, 0);
    ::_exit(0);
}

uint64_t send(const char* title, const char* text, uint64_t builtin_icon, const char* icon_path,
              const char* a0_text, uint64_t a0_id, const char* a1_text, uint64_t a1_id) {
    const char* tool = find_notifier();
    if (!tool) {
        std::fprintf(stderr, "xskkpi: no notifier (notify-send/gdbus); dropping \"%s\"\n",
                     title ? title : "");
        std::lock_guard<std::mutex> lk(g_mu);
        ++g_failed;
        return enosys();
    }
    std::lock_guard<std::mutex> lk(g_mu);
    if (!ensure_queue()) return enosys();
    const uint64_t id = g_next_id++;

    const bool is_send = std::strstr(tool, "notify-send") != nullptr;
    const char* icon = icon_path && icon_path[0] ? icon_path : icon_name(builtin_icon);

    std::string cmd = tool;
    if (is_send) {
        cmd += " -a XJ380";
        if (icon) {
            cmd += " -i ";
            cmd += icon;
        }
        if (a0_text && a0_text[0]) {
            cmd += " -A a0=";
            cmd += a0_text;
        }
        if (a1_text && a1_text[0]) {
            cmd += " -A a1=";
            cmd += a1_text;
        }
    } else {
        // gdbus call --session --dest org.freedesktop.Notifications
        //   --object-path /org/freedesktop/Notifications
        //   --method org.freedesktop.Notifications.Notify
        //   app icon summary body actions hints timeout
        cmd += " call --session --dest org.freedesktop.Notifications"
               " --object-path /org/freedesktop/Notifications"
               " --method org.freedesktop.Notifications.Notify XJ380 \"";
        cmd += icon ? icon : "";
        cmd += "\" \"";
        cmd += title ? title : "";
        cmd += "\" \"";
        cmd += text ? text : "";
        cmd += "\" [] {} 5000";
    }
    if (is_send) {
        cmd += " \"";
        cmd += title ? title : "";
        cmd += "\" \"";
        cmd += text ? text : "";
        cmd += "\"";
    }

    // argv is built from a quoted command line; keep it simple and let the shell
    // do the quoting (there is no shell in XJ380 either, but a notification body
    // is free text and not worth a hand-rolled tokenizer).
    char** argv = (char**)std::calloc(4, sizeof(char*));
    argv[0] = (char*)"/bin/sh";
    argv[1] = (char*)"-c";
    argv[2] = (char*)cmd.c_str();
    argv[3] = nullptr;

    const pid_t pid = ::fork();
    if (pid == 0) {
        ::signal(SIGCHLD, SIG_DFL);
        supervise(argv, id);
        ::_exit(0);
    }
    std::free(argv);
    if (pid < 0) {
        ++g_failed;
        return enosys();
    }
    ++g_sent;
    return id;
}

}  // namespace

uint64_t notify_call(uint64_t n, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5,
                     uint64_t a6) {
    (void)a2; (void)a3; (void)a4; (void)a5; (void)a6;
    switch (n) {
        case XAPI_NOTIFY_SET_PROCOR: {
            std::lock_guard<std::mutex> lk(g_mu);
            g_cb = (XApiNotifyPrcor)a1;
            return 0;
        }
        case XAPI_NOTIFY_SEND: {
            const XApiNotificationRequest* req = (const XApiNotificationRequest*)a1;
            if (!req) return fail(EINVAL);
            return send(req->title, req->text, req->builtin_icon, req->icon_path, req->action0_text,
                        req->action0_id, req->action1_text, req->action1_id);
        }
        case XAPI_SEND_APP_MSG: {
            // XJ380's "app message" is title+text and nothing else: the same
            // notification, with the informational icon.
            return send((const char*)a1, (const char*)a2, XNOTIFY_ICON_INFO, nullptr, nullptr, 0,
                        nullptr, 0);
        }
        default: return enosys();
    }
}

// Called from pump(): turn queued action clicks into XApiNotifyPrcor calls.
void notify_pump() {
    if (g_queue_r < 0) return;
    char buf[256];
    ssize_t n;
    while ((n = ::read(g_queue_r, buf, sizeof(buf) - 1)) > 0) {
        buf[n] = '\0';
        uint64_t id = 0, action = 0;
        if (std::sscanf(buf, "%llu %llu", (unsigned long long*)&id,
                        (unsigned long long*)&action) != 2)
            continue;
        XApiNotifyPrcor cb;
        {
            std::lock_guard<std::mutex> lk(g_mu);
            cb = g_cb;
        }
        if (cb) cb(id, action);
    }
}

}  // namespace detail
}  // namespace xskkpi
