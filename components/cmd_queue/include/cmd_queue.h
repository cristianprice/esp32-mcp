/**
 * @file cmd_queue.h
 * @brief Ordered, serialized command execution.
 *
 * Every command submitted with cmd_queue_run() is executed on a single worker
 * task, strictly in FIFO (arrival) order and one at a time. The HTTP/MCP
 * transport submits each request here so that:
 *   - requests arriving on different sockets/tasks never interleave,
 *   - commands are applied in the order they were received (e.g. "create
 *     widget" always happens before "update widget"),
 *   - long operations (camera capture, large LVGL renders) cannot race with
 *     each other.
 *
 * The submitting task blocks until its command has finished and receives the
 * command's return value, so request handlers can stay simple and synchronous.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief A unit of work executed on the queue's worker task.
 *
 * @param ctx Caller-owned context passed unchanged to the function. It may
 *            carry both inputs and output buffers.
 * @return Any esp_err_t; it is returned to the submitter by cmd_queue_run().
 */
typedef esp_err_t (*cmd_fn_t)(void *ctx);

/** @brief Worker and queue configuration for cmd_queue_start(). */
typedef struct {
    size_t depth;          /**< Max commands waiting to run; extra submitters block. */
    uint32_t stack_size;   /**< Worker task stack size in bytes; must fit the deepest command. */
    int priority;          /**< FreeRTOS priority of the worker task. */
    int core_id;           /**< Core to pin the worker to, or -1 for no affinity. */
} cmd_queue_config_t;

/** Reasonable defaults: 16 pending commands, 8 KB stack, priority 5, any core. */
#define CMD_QUEUE_DEFAULT_CONFIG() { \
    .depth = 16,                     \
    .stack_size = 8192,              \
    .priority = 5,                   \
    .core_id = -1,                   \
}

/** Pass as enqueue_timeout_ms to wait indefinitely for a free queue slot. */
#define CMD_QUEUE_WAIT_FOREVER UINT32_MAX

/**
 * @brief Creates the queue and starts the worker task.
 *
 * @param cfg Configuration, or NULL for CMD_QUEUE_DEFAULT_CONFIG().
 * @return ESP_OK, ESP_ERR_INVALID_STATE if already started, or ESP_ERR_NO_MEM.
 */
esp_err_t cmd_queue_start(const cmd_queue_config_t *cfg);

/**
 * @brief Enqueues fn(ctx) and blocks until it has run.
 *
 * Timeout semantics: @p enqueue_timeout_ms bounds only the wait for a free
 * slot when the queue is full. Once the command is queued, the caller always
 * waits for it to complete. This guarantees @p ctx can safely live on the
 * caller's stack (the worker never touches it after the caller returns), but
 * it also means every command must finish in bounded time.
 *
 * Must not be called from inside a command (i.e. from the worker task): the
 * worker would wait on itself, so this returns ESP_ERR_INVALID_STATE instead.
 *
 * @return The command's own return value, ESP_ERR_TIMEOUT if the queue stayed
 *         full, or ESP_ERR_INVALID_STATE if not started / called re-entrantly.
 */
esp_err_t cmd_queue_run(cmd_fn_t fn, void *ctx, uint32_t enqueue_timeout_ms);

#ifdef __cplusplus
}
#endif
