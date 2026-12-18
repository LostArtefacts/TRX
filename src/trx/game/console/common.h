#pragma once

#include <trx/core/log.h>
#include <trx/core/utils.h>
#include <trx/core/vector.h>
#include <trx/game/console/types.h>

#include <stddef.h>
#include <stdint.h>

#define Console_Log(level, ...)                                                \
    Console_LogImpl(level, __FILE__, __LINE__, __func__, __VA_ARGS__)
#define Console_Info(...) Console_Log(LOG_LEVEL_INFO, __VA_ARGS__)
#define Console_Warn(...) Console_Log(LOG_LEVEL_WARNING, __VA_ARGS__)
#define Console_Error(...) Console_Log(LOG_LEVEL_ERROR, __VA_ARGS__)

// Logs and displays the message in the console, even when no command is
// running. Use when nothing else shows the message to the player.
// Other levels need their own macro.
#define Console_ShowError(...)                                                 \
    Console_ShowImpl(LOG_LEVEL_ERROR, __FILE__, __LINE__, __func__, __VA_ARGS__)

void Console_Open(void);
void Console_Close(void);
bool Console_IsOpened(void);

void Console_LogImpl(
    LOG_LEVEL level, const char *file, int line, const char *func,
    const char *fmt, ...) PRINTF_FORMAT(5, 6);
void Console_ShowImpl(
    LOG_LEVEL level, const char *file, int line, const char *func,
    const char *fmt, ...) PRINTF_FORMAT(5, 6);
void Console_Clear(void);

// Starts collecting console log text. Only one capture can be active.
void Console_BeginCapture(void);

// Stops collection and returns the text, one line per message. The caller frees
// it.
char *Console_EndCapture(void);
COMMAND_RESULT Console_Eval(const char *cmdline);

// Controls whether console commands emit log events to the UI console
void Console_SetVerbose(bool verbose);
bool Console_IsVerbose(void);
