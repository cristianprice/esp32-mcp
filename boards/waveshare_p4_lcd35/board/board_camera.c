/*
 * board_api camera for the Waveshare ESP32-P4 board: OV5647 on MIPI-CSI through
 * esp_video (V4L2), ISP output RGB565 at the sensor's native 1280x960.
 *
 * esp_video's VIDIOC_DQBUF blocks forever and has no select()/O_NONBLOCK, so a
 * dedicated task owns the blocking calls and callers wait with a timeout. The
 * task also stops streaming after an idle period and restarts it on demand.
 */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "board_api.h"
#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "esp_video_device.h"
#include "esp_video_init.h"
#include "esp_ipa.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "linux/videodev2.h"

#define BUFFER_COUNT 2
#define WARMUP_FRAMES 20  /* Auto exposure / white balance settle after STREAMON. */
#define STALE_FRAMES BUFFER_COUNT
#define IDLE_STOP_MS 10000

static const char *TAG = "board_cam";

#define SENSOR_NAME "OV5647"

/* Generated OV5647 IPA tuning compiled into this component (see CMakeLists.txt). */
const esp_ipa_config_t *board_ipa_get_config(const char *name);

/* Mirrors esp_video's private esp_video_isp_config_t (private_include/esp_video_pipeline_isp.h). */
typedef struct {
    const char *isp_dev;
    const char *cam_dev;
    const esp_ipa_config_t *ipa_config;
} board_isp_config_t;
esp_err_t esp_video_isp_pipeline_init(const board_isp_config_t *config);

/* Auto exposure / white balance / denoise run in esp_video's ISP pipeline task. */
static void start_isp_pipeline(void)
{
    const board_isp_config_t cfg = {
        .isp_dev = ESP_VIDEO_ISP1_DEVICE_NAME,
        .cam_dev = ESP_VIDEO_MIPI_CSI_DEVICE_NAME,
        .ipa_config = board_ipa_get_config(SENSOR_NAME),
    };
    if (!cfg.ipa_config) {
        ESP_LOGW(TAG, "no IPA tuning for " SENSOR_NAME "; images will be uncorrected");
        return;
    }
    esp_err_t err = esp_video_isp_pipeline_init(&cfg);
    if (err == ESP_ERR_INVALID_STATE) {
        return; /* Already started by esp_video_init(). */
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "ISP pipeline start failed: %s", esp_err_to_name(err));
    }
}

static SemaphoreHandle_t s_busy;      /* Held by a caller from capture to release. */
static SemaphoreHandle_t s_done;      /* Given by the task when a request finishes. */
static TaskHandle_t s_task;
static int s_fd = -1;
static uint8_t *s_buf[BUFFER_COUNT];
static struct v4l2_buffer s_held;
static bool s_holding, s_streaming, s_ready, s_stalled;
static esp_err_t s_result;
static uint16_t s_width, s_height;
static uint32_t s_stride;
static const char *s_error;

static bool xioctl(int request, void *arg, const char *what)
{
    if (ioctl(s_fd, request, arg) != 0) {
        ESP_LOGE(TAG, "%s failed", what);
        return false;
    }
    return true;
}

static bool queue_buffer(uint32_t index)
{
    struct v4l2_buffer buf = {
        .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP, .index = index,
    };
    return xioctl(VIDIOC_QBUF, &buf, "QBUF");
}

static bool dequeue(struct v4l2_buffer *buf)
{
    *buf = (struct v4l2_buffer){.type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP};
    return xioctl(VIDIOC_DQBUF, buf, "DQBUF");
}

static bool stream(bool on)
{
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (!xioctl(on ? VIDIOC_STREAMON : VIDIOC_STREAMOFF, &type, on ? "STREAMON" : "STREAMOFF")) {
        return false;
    }
    s_streaming = on;
    if (!on) {
        /* STREAMOFF returns buffers to the application; hand them back for the next start. */
        for (uint32_t i = 0; i < BUFFER_COUNT; i++) {
            queue_buffer(i);
        }
    }
    return true;
}

static esp_err_t open_device(void)
{
    if (bsp_i2c_init() != ESP_OK) {
        s_error = "I2C bus init failed";
        return ESP_FAIL;
    }
    static const esp_video_init_csi_config_t csi = {
        .sccb_config = {.init_sccb = false, .freq = 100000},
        .reset_pin = -1,
        .pwdn_pin = -1,
    };
    esp_video_init_csi_config_t cfg = csi;
    cfg.sccb_config.i2c_handle = bsp_i2c_get_handle();
    const esp_video_init_config_t video = {.csi = &cfg};
    if (esp_video_init(&video) != ESP_OK) {
        s_error = "camera sensor not detected (check the CSI cable)";
        return ESP_ERR_NOT_FOUND;
    }
    start_isp_pipeline();
    s_fd = open(ESP_VIDEO_MIPI_CSI_DEVICE_NAME, O_RDONLY);
    if (s_fd < 0) {
        s_error = "cannot open camera device";
        return ESP_FAIL;
    }
    struct v4l2_format fmt = {.type = V4L2_BUF_TYPE_VIDEO_CAPTURE};
    if (!xioctl(VIDIOC_G_FMT, &fmt, "G_FMT")) {
        s_error = "cannot read camera format";
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "sensor format %ux%u fourcc %.4s", (unsigned)fmt.fmt.pix.width,
             (unsigned)fmt.fmt.pix.height, (const char *)&fmt.fmt.pix.pixelformat);
    if (fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_RGB565) {
        fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_RGB565;
        if (!xioctl(VIDIOC_S_FMT, &fmt, "S_FMT")) {
            static char msg[96];
            int len = snprintf(msg, sizeof(msg), "camera RGB565 output unsupported; formats:");
            for (uint32_t i = 0; i < 8 && len < (int)sizeof(msg) - 6; i++) {
                struct v4l2_fmtdesc desc = {.index = i, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE};
                if (ioctl(s_fd, VIDIOC_ENUM_FMT, &desc) != 0) {
                    break;
                }
                len += snprintf(msg + len, sizeof(msg) - len, " %.4s",
                                (const char *)&desc.pixelformat);
            }
            s_error = msg;
            return ESP_FAIL;
        }
    }
    s_width = fmt.fmt.pix.width;
    s_height = fmt.fmt.pix.height;
    s_stride = fmt.fmt.pix.bytesperline ? fmt.fmt.pix.bytesperline : s_width * 2;
    struct v4l2_requestbuffers req = {
        .count = BUFFER_COUNT, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP,
    };
    if (!xioctl(VIDIOC_REQBUFS, &req, "REQBUFS")) {
        s_error = "cannot allocate camera buffers";
        return ESP_ERR_NO_MEM;
    }
    for (uint32_t i = 0; i < BUFFER_COUNT; i++) {
        struct v4l2_buffer buf = {
            .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP, .index = i,
        };
        if (!xioctl(VIDIOC_QUERYBUF, &buf, "QUERYBUF")) {
            s_error = "cannot query camera buffers";
            return ESP_FAIL;
        }
        s_buf[i] = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED, s_fd, buf.m.offset);
        if (!s_buf[i] || !queue_buffer(i)) {
            s_error = "cannot map camera buffers";
            return ESP_FAIL;
        }
    }
    ESP_LOGI(TAG, "camera ready: %ux%u RGB565", s_width, s_height);
    return ESP_OK;
}

/** Runs in the camera task: returns with a fresh frame dequeued into s_held. */
static esp_err_t grab(void)
{
    if (s_holding) {
        /* Left over from a request whose caller timed out. */
        s_holding = false;
        queue_buffer(s_held.index);
    }
    int discard = STALE_FRAMES;
    if (!s_streaming) {
        if (!stream(true)) {
            return ESP_FAIL;
        }
        discard = WARMUP_FRAMES;
    }
    struct v4l2_buffer buf;
    for (int i = 0; i < discard; i++) {
        if (!dequeue(&buf) || !queue_buffer(buf.index)) {
            return ESP_FAIL;
        }
    }
    if (!dequeue(&buf)) {
        return ESP_FAIL;
    }
    s_held = buf;
    s_holding = true;
    return ESP_OK;
}

static void camera_task(void *arg)
{
    s_result = open_device();
    s_ready = s_result == ESP_OK;
    xSemaphoreGive(s_done);
    for (;;) {
        if (!ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(IDLE_STOP_MS))) {
            if (s_ready && s_streaming && xSemaphoreTake(s_busy, 0)) {
                stream(false);
                ESP_LOGI(TAG, "idle: streaming stopped");
                xSemaphoreGive(s_busy);
            }
            continue;
        }
        s_result = s_ready ? grab() : ESP_ERR_INVALID_STATE;
        xSemaphoreGive(s_done);
    }
}

/** Starts the camera task once; the caller holds s_busy. */
static esp_err_t ensure_started(void)
{
    if (s_task) {
        return s_ready ? ESP_OK : ESP_ERR_NOT_FOUND;
    }
    if (xTaskCreate(camera_task, "camera", 6144, NULL, 4, &s_task) != pdPASS) {
        s_error = "cannot start camera task";
        return ESP_ERR_NO_MEM;
    }
    xSemaphoreTake(s_done, portMAX_DELAY);
    return s_ready ? ESP_OK : ESP_ERR_NOT_FOUND;
}

static bool take_busy(void)
{
    static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    taskENTER_CRITICAL(&mux);
    if (!s_busy) {
        s_busy = xSemaphoreCreateMutex();
        s_done = xSemaphoreCreateBinary();
    }
    taskEXIT_CRITICAL(&mux);
    return s_busy && s_done && xSemaphoreTake(s_busy, 0);
}

esp_err_t board_camera_capture(board_camera_frame_t *frame, uint32_t timeout_ms)
{
    if (!take_busy()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_stalled && xSemaphoreTake(s_done, 0)) {
        s_stalled = false; /* The timed-out request has finished since. */
    }
    esp_err_t err = s_stalled ? ESP_ERR_TIMEOUT : ensure_started();
    if (err == ESP_OK) {
        xTaskNotifyGive(s_task);
        if (!xSemaphoreTake(s_done, pdMS_TO_TICKS(timeout_ms))) {
            /* The task is still blocked in DQBUF; refuse captures until it returns. */
            s_stalled = true;
            ESP_LOGE(TAG, "no frame within %u ms", (unsigned)timeout_ms);
            err = ESP_ERR_TIMEOUT;
        } else {
            err = s_result;
        }
    }
    if (err != ESP_OK) {
        xSemaphoreGive(s_busy);
        return err;
    }
    *frame = (board_camera_frame_t){
        .data = s_buf[s_held.index], .width = s_width, .height = s_height, .stride = s_stride,
    };
    return ESP_OK;
}

void board_camera_release(void)
{
    if (s_holding) {
        s_holding = false;
        queue_buffer(s_held.index);
        xSemaphoreGive(s_busy);
    }
}

esp_err_t board_camera_status(board_camera_status_t *status, bool probe)
{
    if (probe && take_busy()) {
        if (!s_stalled) {
            ensure_started();
        }
        xSemaphoreGive(s_busy);
    }
    *status = (board_camera_status_t){
        .ready = s_ready,
        .streaming = s_streaming,
        .sensor = s_ready ? SENSOR_NAME : NULL,
        .format = "rgb565",
        .width = s_width,
        .height = s_height,
        .error = s_stalled ? "camera stalled (no frames)" : s_error,
    };
    return ESP_OK;
}
