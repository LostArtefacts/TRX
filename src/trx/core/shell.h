#pragma once

#include <trx/core/utils.h>

void Shell_ExitSystem(const char *message);
void Shell_ExitSystemEx(const char *log_message, const char *dialog_message);
void Shell_ExitSystemFmt(const char *fmt, ...) PRINTF_FORMAT(1, 2);
