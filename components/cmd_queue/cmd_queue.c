/**
 * @file cmd_queue.c
 * @brief FIFO command queue drained by a single worker task. See cmd_queue.h.
 *
 * Design: the FreeRTOS queue holds pointers to cmd_job_t records that live on
 * the submitting task's stack. A FreeRTOS queue is FIFO, and there is only one
 * consumer, so jobs run exactly in the order they were enqueued. Each job
 * carries its own binary semaphore that the worker gives once the job is done,
 * waking exactly the task that submitted it.
 *
 * Logging (tag "cmd_queue"): every job gets a sequence number. Enqueue, start
 * and completion are logged at DEBUG with queue wait and run times; jobs that
 * fail, run longer than SLOW_JOB_MS, or cannot be queued are logged at WARN.
 * Enable details with esp_log_level_set("cmd_queue", ESP_LOG_DEBUG).
 */
#include "cmd_queue.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "cmd_queue";

#define SLOW_JOB_MS 1000  /**< Jobs running longer than this are logged at WARN. */

/** One pending command. Owned by (and stored on the stack of) the submitter. */
typedef struct {
    cmd_fn_t fn;             /**< Work to execute. */
    void *ctx;               /**< Argument for fn. */
    esp_err_t result;        /**< fn's return value, written by the worker. */
    SemaphoreHandle_t done;  /**< Given by the worker after result is written. */
    uint32_t seq;            /**< Sequence number, for correlating log lines. */
    int64_t queued_us;       /**< esp_timer time when the job was enqueued. */
} cmd_job_t;

static QueueHandle_t s_queue;  /**< Holds cmd_job_t pointers; NULL until started. */
static TaskHandle_t s_worker;  /**< Used to detect re-entrant submissions. */
static uint32_t s_next_seq;    /**< Next job sequence number (only for logs). */

/** Worker loop: pop the oldest job, run it, publish the result, wake the submitter. */
static void worker_task(void *arg)
{
    cmd_job_t *job;
    for (;;) {
        if (xQueueReceive(s_queue, &job, portMAX_DELAY) == pdTRUE) {
            const uint32_t seq = job->seq;
            const int64_t start_us = esp_timer_get_time();
            ESP_LOGD(TAG, "#%lu start (waited %lld ms, %u more queued)", (unsigned long)seq,
                     (long long)(start_us - job->queued_us) / 1000,
                     (unsigned)uxQueueMessagesWaiting(s_queue));
            const esp_err_t result = job->fn(job->ctx);
            job->result = result;
            const int64_t run_ms = (esp_timer_get_time() - start_us) / 1000;
            /* Log from locals: once `done` is given, `job` may no longer exist. */
            if (result != ESP_OK) {
                ESP_LOGW(TAG, "#%lu failed: %s (%lld ms)", (unsigned long)seq, esp_err_to_name(result),
                         (long long)run_ms);
            } else if (run_ms > SLOW_JOB_MS) {
                ESP_LOGW(TAG, "#%lu slow: %lld ms", (unsigned long)seq, (long long)run_ms);
            } else {
                ESP_LOGD(TAG, "#%lu done (%lld ms)", (unsigned long)seq, (long long)run_ms);
            }
            /* After this give, the submitter may return and its stack (and the
             * job) disappear, so the job must not be touched again here. */
            xSemaphoreGive(job->done);
        }
    }
}

esp_err_t cmd_queue_start(const cmd_queue_config_t *cfg)
{
    if (s_queue) {
        ESP_LOGW(TAG, "already started");
        return ESP_ERR_INVALID_STATE;
    }
    cmd_queue_config_t def = CMD_QUEUE_DEFAULT_CONFIG();
    if (!cfg) {
        cfg = &def;
    }

    /* Items are pointers, not whole jobs: cheap to copy and the job (with its
     * result) stays where the submitter can read it. */
    s_queue = xQueueCreate(cfg->depth, sizeof(cmd_job_t *));
    if (!s_queue) {
        ESP_LOGE(TAG, "queue alloc failed (depth %u)", (unsigned)cfg->depth);
        return ESP_ERR_NO_MEM;
    }

    BaseType_t core = cfg->core_id < 0 ? tskNO_AFFINITY : cfg->core_id;
    if (xTaskCreatePinnedToCore(worker_task, "cmd_queue", cfg->stack_size, NULL, cfg->priority,
                                &s_worker, core) != pdPASS) {
        vQueueDelete(s_queue);
        s_queue = NULL;
        ESP_LOGE(TAG, "worker task create failed (stack %u)", (unsigned)cfg->stack_size);
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "started (depth %u, stack %u, prio %u, core %d)", (unsigned)cfg->depth,
             (unsigned)cfg->stack_size, (unsigned)cfg->priority, (int)cfg->core_id);
    return ESP_OK;
}

esp_err_t cmd_queue_run(cmd_fn_t fn, void *ctx, uint32_t enqueue_timeout_ms)
{
    if (!s_queue || !fn) {
        ESP_LOGE(TAG, "run rejected: %s", !s_queue ? "not started" : "NULL fn");
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskGetCurrentTaskHandle() == s_worker) {
        /* A command submitting another command would wait for itself forever. */
        ESP_LOGE(TAG, "run rejected: re-entrant call from the worker task");
        return ESP_ERR_INVALID_STATE;
    }

    /* Statically allocated semaphore: no heap allocation per command, and its
     * storage shares the job's lifetime on this stack frame. */
    StaticSemaphore_t done_buf;
    cmd_job_t job = {
        .fn = fn,
        .ctx = ctx,
        .result = ESP_FAIL,
        .done = xSemaphoreCreateBinaryStatic(&done_buf),
        .seq = __atomic_fetch_add(&s_next_seq, 1, __ATOMIC_RELAXED),
        .queued_us = esp_timer_get_time(),
    };
    cmd_job_t *job_ptr = &job;

    TickType_t ticks = enqueue_timeout_ms == CMD_QUEUE_WAIT_FOREVER ? portMAX_DELAY
                                                                    : pdMS_TO_TICKS(enqueue_timeout_ms);
    if (xQueueSend(s_queue, &job_ptr, ticks) != pdTRUE) {
        /* Never queued, so the worker will never see this job. */
        ESP_LOGW(TAG, "#%lu not queued: queue full for %lu ms", (unsigned long)job.seq,
                 (unsigned long)enqueue_timeout_ms);
        vSemaphoreDelete(job.done);
        return ESP_ERR_TIMEOUT;
    }

    ESP_LOGD(TAG, "#%lu queued by '%s'", (unsigned long)job.seq, pcTaskGetName(NULL));

    /* Queued: we must wait unconditionally, because the worker will write to
     * `job` (on this stack) when it gets to it. */
    xSemaphoreTake(job.done, portMAX_DELAY);
    vSemaphoreDelete(job.done);
    return job.result;
}
