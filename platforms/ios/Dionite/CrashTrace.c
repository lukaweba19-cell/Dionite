// ============================================================================
// Dionite — CrashTrace.
//
// Minimal C signal handler installed by AppLog. It writes the signal name,
// siginfo code/fault address, the faulting program counter and a backtrace to
// the pre-opened crash.log descriptor using write(2) only, then re-raises the
// signal with the default action so the system crash report still runs.
// ============================================================================
#if defined(__APPLE__)
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 600
#endif
#endif

#include <dlfcn.h>
#include <execinfo.h>
#include <signal.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <ucontext.h>
#endif

static volatile sig_atomic_t gCrashFd = -1;

static void ctWrite(int fd, const char* data, size_t length) {
    if (fd < 0) {
        return;
    }
    while (length > 0) {
        ssize_t written = write(fd, data, length);
        if (written <= 0) {
            return;
        }
        data += (size_t)written;
        length -= (size_t)written;
    }
}

static size_t ctStrlen(const char* text) {
    size_t length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

static void ctPuts(int fd, const char* text) {
    ctWrite(fd, text, ctStrlen(text));
}

static void ctHex(int fd, uintptr_t value) {
    static const char digits[] = "0123456789abcdef";
    char buffer[2 + sizeof(uintptr_t) * 2 + 1];
    int pos = 0;
    buffer[pos++] = '0';
    buffer[pos++] = 'x';
    int started = 0;
    for (int shift = (int)(sizeof(uintptr_t) * 8) - 4; shift >= 0; shift -= 4) {
        unsigned digit = (unsigned)((value >> (unsigned)shift) & 0xFu);
        if (digit != 0 || started || shift == 0) {
            buffer[pos++] = digits[digit];
            started = 1;
        }
    }
    ctWrite(fd, buffer, (size_t)pos);
}

static void ctDec(int fd, long value) {
    char buffer[24];
    int pos = 0;
    unsigned long magnitude;
    if (value < 0) {
        ctWrite(fd, "-", 1);
        magnitude = (unsigned long)(-(value + 1)) + 1u;
    } else {
        magnitude = (unsigned long)value;
    }
    do {
        buffer[pos++] = (char)('0' + (int)(magnitude % 10u));
        magnitude /= 10u;
    } while (magnitude > 0 && pos < (int)sizeof(buffer));
    while (pos > 0) {
        --pos;
        ctWrite(fd, &buffer[pos], 1);
    }
}

static void ctSymbol(int fd, uintptr_t address) {
    Dl_info info;
    if (dladdr((const void*)address, &info) != 0 && info.dli_fname != NULL) {
        const char* base = info.dli_fname;
        for (const char* cursor = info.dli_fname; *cursor != '\0'; ++cursor) {
            if (*cursor == '/') {
                base = cursor + 1;
            }
        }
        ctPuts(fd, base);
        if (info.dli_fbase != NULL) {
            ctPuts(fd, "+");
            ctHex(fd, address - (uintptr_t)info.dli_fbase);
        }
        if (info.dli_sname != NULL) {
            ctPuts(fd, " ");
            ctPuts(fd, info.dli_sname);
        }
    } else {
        ctHex(fd, address);
    }
}

static const char* ctSignalName(int sig) {
    switch (sig) {
        case SIGABRT: return "SIGABRT";
        case SIGILL: return "SIGILL";
        case SIGSEGV: return "SIGSEGV";
        case SIGFPE: return "SIGFPE";
        case SIGBUS: return "SIGBUS";
        case SIGTRAP: return "SIGTRAP";
        default: return "UNKNOWN";
    }
}

static void ctHandler(int sig, siginfo_t* info, void* context) {
    (void)context;
    int fd = (int)gCrashFd;
    ctPuts(fd, "\n=== CRASH: fatal signal ");
    ctPuts(fd, ctSignalName(sig));
    ctPuts(fd, " ===\ncode=");
    ctDec(fd, info != NULL ? (long)info->si_code : 0);
    ctPuts(fd, " addr=");
    ctHex(fd, info != NULL ? (uintptr_t)info->si_addr : 0);
    ctPuts(fd, "\n");

    uintptr_t pc = 0;
#if defined(__APPLE__) && defined(__x86_64__)
    if (context != NULL) {
        const ucontext_t* uc = (const ucontext_t*)context;
        pc = (uintptr_t)uc->uc_mcontext->__ss.__rip;
    }
#elif defined(__APPLE__) && (defined(__arm64__) || defined(__aarch64__))
    if (context != NULL) {
        const ucontext_t* uc = (const ucontext_t*)context;
        pc = (uintptr_t)uc->uc_mcontext->__ss.__pc;
    }
#endif
    if (pc != 0) {
        ctPuts(fd, "fault PC: ");
        ctSymbol(fd, pc);
        ctPuts(fd, "\n");
    }

    void* frames[96];
    int count = backtrace(frames, 96);
    ctPuts(fd, "backtrace:\n");
    for (int index = 0; index < count; ++index) {
        ctPuts(fd, "  #");
        ctDec(fd, (long)index);
        ctPuts(fd, " ");
        ctSymbol(fd, (uintptr_t)frames[index]);
        ctPuts(fd, "\n");
    }
    ctPuts(fd, "=== END CRASH ===\n");

    signal(sig, SIG_DFL);
    raise(sig);
}

void dionite_install_crash_handler(int fd) {
    if (fd < 0) {
        return;
    }
    gCrashFd = fd;
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_sigaction = ctHandler;
    action.sa_flags = SA_SIGINFO;
    sigemptyset(&action.sa_mask);
    const int signals[] = {SIGABRT, SIGILL, SIGSEGV, SIGFPE, SIGBUS, SIGTRAP};
    const size_t count = sizeof(signals) / sizeof(signals[0]);
    for (size_t index = 0; index < count; ++index) {
        sigaction(signals[index], &action, NULL);
    }
}
