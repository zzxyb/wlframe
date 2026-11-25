/**
 * @file        timer.h
 * @brief       Linux timer implementation for wlframe.
 * @details     This file provides the timerfd-based timer constructor shared by the
 *              Wayland and XCB backends. Timer file descriptors are monitored through
 *              the backend event loop alongside native display events.
 * @author      YaoBing Xiao
 * @date        2026-11-25
 * @version     v1.0
 * @par Copyright(c):
 * @par History:
 *      version: v1.0, YaoBing Xiao, 2026-11-25, initial version\n
 */

#ifndef PLATFORM_LINUX_TIMER_H
#define PLATFORM_LINUX_TIMER_H

#include "wlf/utils/wlf_timer.h"

/**
 * @brief Creates an inactive Linux timer using the monotonic clock.
 *
 * The timer is monitored through the backend's file descriptor event sources.
 * The backend owns the timer and releases it during teardown if it has not
 * already been explicitly destroyed.
 *
 * @param backend Wayland or XCB backend whose event loop drives the timer.
 * @return Created timer, or NULL if allocation, timerfd creation, or registration fails.
 */
struct wlf_timer *wlf_linux_timer_create(struct wlf_backend *backend);

#endif // PLATFORM_LINUX_TIMER_H
