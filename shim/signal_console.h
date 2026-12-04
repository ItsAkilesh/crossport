/*
 * File: shim/signal_console.h
 * Purpose: Signals that come from the console: Ctrl-C, Ctrl-Break, closing the window, logoff and shutdown
 * Author: Akilesh
 * Date: 2026-12-04
 */

#ifndef CROSSPORT_SIGNAL_CONSOLE_H
#define CROSSPORT_SIGNAL_CONSOLE_H

/* Registers the console control handler. Call once at start. */
void shim_console_signals_install(void);

#endif
