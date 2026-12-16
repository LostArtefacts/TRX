#include <trx/core/log.h>

#include <backtrace-supported.h>
#include <backtrace.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void M_ErrorCallback(void *data, const char *msg, int errnum)
{
    LOG_ERROR("%s", msg);
}

static int M_StackTrace(
    void *data, uintptr_t pc, const char *filename, int lineno,
    const char *func_name)
{
    if (filename) {
        LOG_ERROR(
            "0x%08zX: %s (%s:%d)", pc, func_name ? func_name : "???",
            filename ? filename : "???", lineno);
    } else {
        LOG_ERROR("0x%08zX: %s", pc, func_name ? func_name : "???");
    }
    return 0;
}

static void M_WalkStack(void)
{
    struct backtrace_state *const state = backtrace_create_state(
        nullptr, BACKTRACE_SUPPORTS_THREADS, M_ErrorCallback, nullptr);
    backtrace_full(state, 1, M_StackTrace, M_ErrorCallback, nullptr);
}

static void M_SignalHandler(int sig)
{
    LOG_ERROR("== CRASH REPORT ==");
    LOG_ERROR("SIGNAL: %d", sig);
    LOG_ERROR("STACK TRACE:");
    M_WalkStack();
    Log_Flush();
    exit(EXIT_FAILURE);
}

void Log_StackTrace(void)
{
    M_WalkStack();
}

void Log_Init_Extra(const char *path)
{
    signal(SIGSEGV, M_SignalHandler);
    signal(SIGFPE, M_SignalHandler);
    signal(SIGILL, M_SignalHandler);
}

void Log_Shutdown_Extra(void)
{
}

bool Log_ShouldUseAnsiColors(void)
{
    return isatty(fileno(stdout));
}
