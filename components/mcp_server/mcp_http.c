/**
 * @file mcp_http.c
 * @brief MCP Streamable HTTP transport on esp_http_server.
 *
 * POST /mcp     JSON-RPC message or batch -> application/json reply (or 202)
 * GET  /mcp     405: no server-initiated SSE stream
 * DELETE /mcp   200: sessions are stateless, nothing to tear down
 * OPTIONS /mcp  CORS preflight
 * GET  /        plain-text info page
 *
 * Bodies are received into PSRAM up to CONFIG_MCP_MAX_BODY_KB. Each body is
 * executed as one cmd_queue job, so tool calls are serialized with every
 * other device command in arrival order.
 */
#include "mcp_internal.h"

#include <stdio.h>
#include <string.h>
#include "cmd_queue.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "sdkconfig.h"

static const char *TAG = "mcp_http";

#define MAX_BODY ((size_t)CONFIG_MCP_MAX_BODY_KB * 1024)
#define RECV_TIMEOUT_RETRIES 5

static httpd_handle_t s_server;
static char s_session_id[33];
static uint32_t s_req_count;

typedef struct {
    const char *body;
    size_t len;
    char *out;
    size_t out_len;
} job_t;

static esp_err_t run_job(void *ctx)
{
    job_t *job = ctx;
    mcp_rpc_handle(job->body, job->len, &job->out, &job->out_len);
    return ESP_OK;
}

static void set_common_headers(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Mcp-Session-Id", s_session_id);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Expose-Headers", "Mcp-Session-Id");
}

static esp_err_t send_json(httpd_req_t *req, const char *status, const char *json, size_t len)
{
    set_common_headers(req);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, (ssize_t)len);
}

/** Sends a transport-level JSON-RPC error (id null) with the given HTTP status. */
static esp_err_t send_rpc_error(httpd_req_t *req, const char *status, int code, const char *msg)
{
    ESP_LOGW(TAG, "%s: %s", status, msg);
    char *json = mcp_rpc_error_json(code, msg);
    esp_err_t err;
    if (json) {
        err = send_json(req, status, json, strlen(json));
        mcp_free(json);
    } else {
        httpd_resp_set_status(req, status);
        err = httpd_resp_send(req, NULL, 0);
    }
    return err;
}

/** Receives exactly `len` bytes, tolerating a few socket timeouts. */
static esp_err_t recv_body(httpd_req_t *req, char *buf, size_t len)
{
    size_t got = 0;
    int timeouts = 0;
    while (got < len) {
        int n = httpd_req_recv(req, buf + got, len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts <= RECV_TIMEOUT_RETRIES) {
            ESP_LOGD(TAG, "recv timeout at %u/%u, retrying", (unsigned)got, (unsigned)len);
            continue;
        }
        if (n <= 0) {
            ESP_LOGW(TAG, "recv failed at %u/%u B (%d)", (unsigned)got, (unsigned)len, n);
            return ESP_FAIL;
        }
        got += (size_t)n;
    }
    return ESP_OK;
}

static esp_err_t post_mcp(httpd_req_t *req)
{
    uint32_t n = ++s_req_count;
    size_t len = req->content_len;
    ESP_LOGD(TAG, "#%lu POST /mcp %u B", (unsigned long)n, (unsigned)len);

    if (len == 0) {
        return send_rpc_error(req, "411 Length Required", -32600,
                              "Request body with Content-Length required");
    }
    if (len > MAX_BODY) {
        char msg[96];
        snprintf(msg, sizeof(msg), "Request body %u B exceeds the %u B limit", (unsigned)len,
                 (unsigned)MAX_BODY);
        return send_rpc_error(req, "413 Payload Too Large", -32600, msg);
    }
    char *body = mcp_alloc(len + 1);
    if (!body) {
        return send_rpc_error(req, "503 Service Unavailable", -32603,
                              "Out of memory receiving request");
    }
    int64_t t0 = esp_timer_get_time();
    if (recv_body(req, body, len) != ESP_OK) {
        mcp_free(body);
        return ESP_FAIL;  /* closes the socket */
    }
    body[len] = '\0';
    int64_t t_recv = esp_timer_get_time();

    job_t job = {.body = body, .len = len};
    esp_err_t err = cmd_queue_run(run_job, &job, CONFIG_MCP_QUEUE_WAIT_MS);
    mcp_free(body);
    if (err != ESP_OK) {
        mcp_free(job.out);
        return send_rpc_error(req, "503 Service Unavailable", -32603,
                              "Device busy: command queue full");
    }
    int64_t t_exec = esp_timer_get_time();

    if (!job.out) {
        /* Only notifications / responses: acknowledge without a body. */
        set_common_headers(req);
        httpd_resp_set_status(req, "202 Accepted");
        err = httpd_resp_send(req, NULL, 0);
    } else {
        err = send_json(req, "200 OK", job.out, job.out_len);
        mcp_free(job.out);
    }
    ESP_LOGI(TAG, "#%lu %u B in -> %u B out (recv %lld, exec %lld, send %lld ms)%s",
             (unsigned long)n, (unsigned)len, (unsigned)job.out_len,
             (long long)(t_recv - t0) / 1000, (long long)(t_exec - t_recv) / 1000,
             (long long)(esp_timer_get_time() - t_exec) / 1000,
             err == ESP_OK ? "" : " SEND FAILED");
    return err;
}

static esp_err_t get_mcp(httpd_req_t *req)
{
    /* No server->client stream; MCP allows answering 405 here. */
    set_common_headers(req);
    httpd_resp_set_status(req, "405 Method Not Allowed");
    httpd_resp_set_hdr(req, "Allow", "POST, DELETE, OPTIONS");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t delete_mcp(httpd_req_t *req)
{
    ESP_LOGI(TAG, "session closed by client");
    set_common_headers(req);
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t options_mcp(httpd_req_t *req)
{
    set_common_headers(req);
    httpd_resp_set_status(req, "204 No Content");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "POST, GET, DELETE, OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers",
                       "Content-Type, Accept, Mcp-Session-Id, Mcp-Protocol-Version, Authorization");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t get_root(httpd_req_t *req)
{
    char text[256];
    int n = snprintf(text, sizeof(text),
                     "esp32-mcp: MCP server (Streamable HTTP)\n"
                     "Endpoint: POST /mcp\n"
                     "Tools: %u\n"
                     "Max request body: %u KB\n",
                     (unsigned)mcp_registry_count(), (unsigned)CONFIG_MCP_MAX_BODY_KB);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_send(req, text, n);
}

esp_err_t mcp_server_start(void)
{
    if (s_server) {
        return ESP_OK;
    }
    mcp_mem_init();
    snprintf(s_session_id, sizeof(s_session_id), "%08lx%08lx%08lx%08lx",
             (unsigned long)esp_random(), (unsigned long)esp_random(),
             (unsigned long)esp_random(), (unsigned long)esp_random());

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = CONFIG_MCP_HTTP_PORT;
    cfg.ctrl_port = CONFIG_MCP_HTTP_PORT + 1;  /* avoid clashing with other httpd instances */
    cfg.stack_size = CONFIG_MCP_HTTP_STACK;
    cfg.max_open_sockets = 4;
    cfg.max_uri_handlers = 8;
    cfg.recv_wait_timeout = 10;
    cfg.send_wait_timeout = 10;
    cfg.lru_purge_enable = true;

    esp_err_t err = httpd_start(&s_server, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start on port %d failed: %s", cfg.server_port, esp_err_to_name(err));
        s_server = NULL;
        return err;
    }
    const httpd_uri_t uris[] = {
        {.uri = "/mcp", .method = HTTP_POST, .handler = post_mcp},
        {.uri = "/mcp", .method = HTTP_GET, .handler = get_mcp},
        {.uri = "/mcp", .method = HTTP_DELETE, .handler = delete_mcp},
        {.uri = "/mcp", .method = HTTP_OPTIONS, .handler = options_mcp},
        {.uri = "/", .method = HTTP_GET, .handler = get_root},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        err = httpd_register_uri_handler(s_server, &uris[i]);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "register %s failed: %s", uris[i].uri, esp_err_to_name(err));
        }
    }
    ESP_LOGI(TAG, "MCP server on port %d, %u tools, body limit %u KB, session %s",
             cfg.server_port, (unsigned)mcp_registry_count(), (unsigned)CONFIG_MCP_MAX_BODY_KB,
             s_session_id);
    return ESP_OK;
}

esp_err_t mcp_server_stop(void)
{
    if (!s_server) {
        return ESP_OK;
    }
    esp_err_t err = httpd_stop(s_server);
    s_server = NULL;
    ESP_LOGI(TAG, "MCP server stopped (%s)", esp_err_to_name(err));
    return err;
}

bool mcp_server_is_running(void)
{
    return s_server != NULL;
}
