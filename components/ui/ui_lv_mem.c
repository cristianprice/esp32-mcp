/**
 * @file ui_lv_mem.c
 * @brief LVGL heap on heap_caps, preferring PSRAM (CONFIG_LV_USE_CUSTOM_MALLOC).
 *
 * Replaces LVGL's fixed builtin pool, so the widget trees, styles, images
 * and canvases an LLM creates are limited only by PSRAM. Boards without
 * PSRAM fall back to internal RAM transparently. Display flush buffers are
 * not affected: the display adapter allocates those itself (DMA-capable).
 *
 * LVGL calls these only from code holding the display lock, so the usage
 * counters need no extra locking.
 */
#include "lvgl.h"

#if LV_USE_STDLIB_MALLOC == LV_STDLIB_CUSTOM

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "ui_engine.h"

static const char *TAG = "ui_lv_mem";

#define LV_CAPS_PREFERRED (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define LV_CAPS_FALLBACK MALLOC_CAP_8BIT

static size_t s_used;      /**< Bytes currently allocated by LVGL. */
static size_t s_max_used;  /**< High-water mark of s_used. */
static size_t s_blocks;    /**< Live allocations. */
static size_t s_failures;  /**< Allocation failures since boot. */

static void account(void *p, bool add)
{
    size_t n = heap_caps_get_allocated_size(p);
    if (add) {
        s_used += n;
        s_blocks++;
        if (s_used > s_max_used) {
            s_max_used = s_used;
        }
    } else {
        s_used -= n;
        s_blocks--;
    }
}

void lv_mem_init(void)
{
    ESP_LOGI(TAG, "LVGL heap: heap_caps, PSRAM preferred (%u KB PSRAM free)",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}

void lv_mem_deinit(void)
{
}

lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes)
{
    LV_UNUSED(mem);
    LV_UNUSED(bytes);
    return NULL;
}

void lv_mem_remove_pool(lv_mem_pool_t pool)
{
    LV_UNUSED(pool);
}

void *lv_malloc_core(size_t size)
{
    void *p = heap_caps_malloc_prefer(size, 2, LV_CAPS_PREFERRED, LV_CAPS_FALLBACK);
    if (p) {
        account(p, true);
    } else {
        s_failures++;
        ESP_LOGW(TAG, "lv_malloc(%u) failed", (unsigned)size);
    }
    return p;
}

void *lv_realloc_core(void *p, size_t new_size)
{
    if (!p) {
        return lv_malloc_core(new_size);
    }
    size_t old = heap_caps_get_allocated_size(p);
    void *np = heap_caps_realloc_prefer(p, new_size, 2, LV_CAPS_PREFERRED, LV_CAPS_FALLBACK);
    if (np) {
        s_used -= old;
        s_used += heap_caps_get_allocated_size(np);
        if (s_used > s_max_used) {
            s_max_used = s_used;
        }
    } else {
        s_failures++;
        ESP_LOGW(TAG, "lv_realloc(%u) failed", (unsigned)new_size);
    }
    return np;
}

void lv_free_core(void *p)
{
    if (p) {
        account(p, false);
        heap_caps_free(p);
    }
}

void lv_mem_monitor_core(lv_mem_monitor_t *mon)
{
    size_t free_b = heap_caps_get_free_size(LV_CAPS_PREFERRED);
    if (free_b == 0) {
        free_b = heap_caps_get_free_size(LV_CAPS_FALLBACK);
    }
    lv_memzero(mon, sizeof(*mon));
    mon->total_size = s_used + free_b;
    mon->free_size = free_b;
    mon->free_biggest_size = heap_caps_get_largest_free_block(LV_CAPS_PREFERRED);
    mon->max_used = s_max_used;
    mon->used_cnt = s_blocks;
    mon->used_pct = mon->total_size ? (uint8_t)(s_used * 100 / mon->total_size) : 0;
}

lv_result_t lv_mem_test_core(void)
{
    return heap_caps_check_integrity_all(true) ? LV_RESULT_OK : LV_RESULT_INVALID;
}

void ui_engine_lv_mem_stats(size_t *used, size_t *max_used, size_t *blocks, size_t *failures)
{
    *used = s_used;
    *max_used = s_max_used;
    *blocks = s_blocks;
    *failures = s_failures;
}

#else

void ui_engine_lv_mem_stats(size_t *used, size_t *max_used, size_t *blocks, size_t *failures)
{
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    *used = mon.total_size - mon.free_size;
    *max_used = mon.max_used;
    *blocks = mon.used_cnt;
    *failures = 0;
}

#endif
