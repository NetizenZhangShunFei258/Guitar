#include "web_ui.h"

#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "lwip/sockets.h"
#include "lwip/netdb.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <string.h>
#include <stdio.h>

#define WIFI_AP_SSID    "GuitarTuner"
#define WIFI_AP_PASS    "12345678"
#define WIFI_AP_CHANNEL 1
#define WIFI_MAX_CONN   4
#define HTTP_PORT       80

static const char *TAG = "WEB";

static volatile bool s_ap_started = false;
static SemaphoreHandle_t s_json_mutex = NULL;
static char s_json[4096] = {0};
static bool s_json_ready = false;
static char s_ip[16] = "192.168.4.1";
static int s_manual_idx = -1;

static const char HTML_PAGE[] =
"<!DOCTYPE html><html><head><meta charset=UTF-8>"
"<meta name=viewport content='width=device-width,initial-scale=1'>"
"<title>Guitar Tuner</title><style>"
"*{margin:0;padding:0;box-sizing:border-box}"
"body{background:#0a0c1c;color:#d2e1ff;font-family:system-ui;padding:12px}"
"h1{text-align:center;font-size:20px;color:#ffd228;margin-bottom:8px}"
"#freq{text-align:center;font-size:48px;font-weight:bold;line-height:1.2}"
"#cents{text-align:center;font-size:28px;margin:4px 0 12px}"
"canvas{display:block;width:100%;height:200px;border:1px solid #1e2256;border-radius:6px}"
"#strings{display:flex;justify-content:space-around;margin:12px 0 4px}"
".str{padding:6px 8px;border-radius:6px;font-size:12px;text-align:center;min-width:46px;cursor:pointer;transition:.15s}"
".str:active{transform:scale(.95)}"
".str div:nth-child(1){font-size:16px;font-weight:bold}"
".str.active{background:#ffd228;color:#0a0c1c}"
"#ip{text-align:center;font-size:11px;color:#505680;margin-top:8px}"
"#autoBtn{margin:8px auto;display:block;padding:6px 20px;border-radius:6px;border:1px solid #ffd228;background:transparent;color:#ffd228;font-size:14px;cursor:pointer;transition:.15s}"
"#autoBtn:active{transform:scale(.95)}"
"#autoBtn.on{background:#ffd228;color:#0a0c1c}"
"</style></head><body>"
"<h1>Guitar Tuner</h1>"
"<div id=freq>-- Hz</div><div id=cents>--</div>"
"<canvas id=c></canvas>"
"<div id=strings>"
"<div class=str id=s0><div>E2</div>82.4</div>"
"<div class=str id=s1><div>A2</div>110</div>"
"<div class=str id=s2><div>D3</div>146.8</div>"
"<div class=str id=s3><div>G3</div>196</div>"
"<div class=str id=s4><div>B3</div>246.9</div>"
"<div class=str id=s5><div>E4</div>329.6</div>"
"</div>"
"<button id=autoBtn>Auto</button>"
"<div id=ip>Waiting for data...</div>"
"<script>"
"var c=document.getElementById('c');var ctx=c.getContext('2d');"
"var bw=c.width=c.clientWidth*2;c.height=200*2;ctx.scale(2,2);"
"var M=[];for(var i=0;i<100;i++)M[i]=0;"
"var MARK=[21,28,37,49,62,82];"
"function draw(){"
"ctx.fillStyle='#0a0c1c';ctx.fillRect(0,0,bw/2,200);"
"var W=bw/2;var H=180;"
"ctx.strokeStyle='#1e2256';ctx.lineWidth=1;"
"for(var i=0;i<100;i++){var h=M[i]*H;"
"ctx.fillStyle='rgb('+(50+h*200|0)+','+(180+h*70|0)+','+(40+h*10|0)+')';"
"if(h>0)ctx.fillRect(i*W/100,H-h,W/100,h);"
"}"
"for(var i=0;i<MARK.length;i++){"
"var x=Math.round(MARK[i]*W/400);"
"ctx.strokeStyle='#ffd228';ctx.lineWidth=1;"
"ctx.beginPath();ctx.moveTo(x,0);ctx.lineTo(x,H);ctx.stroke();"
"ctx.strokeStyle='#505680';ctx.lineWidth=1;"
"}"
"requestAnimationFrame(draw);}"
"draw();"
"var es=new EventSource('/stream');"
"es.onmessage=function(e){"
"try{var d=JSON.parse(e.data);"
"document.getElementById('freq').textContent=d.freq.toFixed(1)+' Hz';"
"var cs=d.cents;var csStr=cs>0?'+'+cs.toFixed(1):cs.toFixed(1);"
"document.getElementById('cents').textContent=csStr+' cent';"
"document.getElementById('cents').style.color=Math.abs(cs)<3?'#32e050':Math.abs(cs)<10?'#ffd228':'#ff5050';"
"document.getElementById('ip').textContent=d.ip;"
"var isAuto=d.mode=='auto';"
"document.getElementById('autoBtn').className=isAuto?'on':'';"
"if(isAuto)document.getElementById('autoBtn').textContent='Auto';"
"for(var i=0;i<6;i++){"
"document.getElementById('s'+i).className='str'+(i==d.str&&isAuto?' active':'');"
"}"
"if(d.mag){for(var i=0;i<100&&i<d.mag.length;i++)M[i]=Math.max(M[i]*0.8,d.mag[i]);}"
"}catch(e){}};"
"es.onerror=function(){setTimeout(function(){location.reload()},2000)};"
"for(var i=0;i<6;i++){"
"(function(n){"
"document.getElementById('s'+n).onclick=function(){"
"fetch('/select?idx='+n);"
"var a=document.getElementById('autoBtn');a.className='';a.textContent='Manual (tap for auto)';"
"for(var j=0;j<6;j++)document.getElementById('s'+j).className='str';"
"this.className='str active';"
"};"
"})(i);"
"}"
"document.getElementById('autoBtn').onclick=function(){fetch('/auto')};"
"</script></body></html>";

static void sse_task(void *arg)
{
    int fd = (int)arg;
    const char *headers =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/event-stream\r\n"
        "Cache-Control: no-cache\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Connection: keep-alive\r\n\r\n";
    send(fd, headers, strlen(headers), 0);

    while (1) {
        xSemaphoreTake(s_json_mutex, pdMS_TO_TICKS(200));
        if (s_json_ready && s_json[0]) {
            char msg[4608];
            int len = snprintf(msg, sizeof(msg), "data:%s\n\n", s_json);
            xSemaphoreGive(s_json_mutex);
            int sent = send(fd, msg, len, 0);
            if (sent <= 0) break;
        } else {
            xSemaphoreGive(s_json_mutex);
        }
        vTaskDelay(pdMS_TO_TICKS(80));
    }
    close(fd);
    vTaskDelete(NULL);
}

static void http_task(void *arg)
{
    (void)arg;
    int listen_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listen_fd < 0) {
        ESP_LOGE(TAG, "socket failed");
        vTaskDelete(NULL);
        return;
    }

    int opt = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(HTTP_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind failed");
        close(listen_fd);
        vTaskDelete(NULL);
        return;
    }
    listen(listen_fd, 3);

    ESP_LOGI(TAG, "HTTP server on http://%s:%d", s_ip, HTTP_PORT);

    while (1) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(listen_fd, (struct sockaddr *)&client_addr, &client_len);
        if (client_fd < 0) continue;

        char req[512];
        int n = recv(client_fd, req, sizeof(req) - 1, 0);
        if (n <= 0) { close(client_fd); continue; }
        req[n] = '\0';

        if (strstr(req, "GET /stream")) {
            xTaskCreate(sse_task, "sse", 8192, (void *)client_fd, 5, NULL);
        } else if (strstr(req, "GET /select")) {
            const char *p = strstr(req, "?idx=");
            int idx = p ? atoi(p + 5) : -1;
            if (idx >= 0 && idx < 6) s_manual_idx = idx;
            const char *ok = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            send(client_fd, ok, strlen(ok), 0);
            close(client_fd);
        } else if (strstr(req, "GET /auto")) {
            s_manual_idx = -1;
            const char *ok = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            send(client_fd, ok, strlen(ok), 0);
            close(client_fd);
        } else {
            static char resp[8192];
            int len = snprintf(resp, sizeof(resp),
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: text/html; charset=utf-8\r\n"
                "Content-Length: %d\r\n"
                "Connection: close\r\n\r\n%s",
                (int)strlen(HTML_PAGE), HTML_PAGE);
            send(client_fd, resp, len, 0);
            close(client_fd);
        }
    }
}

static void wifi_event_handler(void *arg, esp_event_base_t base,
                                int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t *event = (wifi_event_ap_staconnected_t *)data;
        ESP_LOGI(TAG, "Station " MACSTR " joined, AID=%d",
                 MAC2STR(event->mac), event->aid);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STADISCONNECTED) {
        wifi_event_ap_stadisconnected_t *event = (wifi_event_ap_stadisconnected_t *)data;
        ESP_LOGI(TAG, "Station " MACSTR " left, AID=%d",
                 MAC2STR(event->mac), event->aid);
    } else if (base == IP_EVENT && id == IP_EVENT_AP_STAIPASSIGNED) {
        s_ap_started = true;
    }
}

static void wifi_init(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                        &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_AP_STAIPASSIGNED,
                        &wifi_event_handler, NULL, NULL));

    wifi_config_t wifi_cfg = {
        .ap = {
            .ssid = WIFI_AP_SSID,
            .ssid_len = strlen(WIFI_AP_SSID),
            .password = WIFI_AP_PASS,
            .channel = WIFI_AP_CHANNEL,
            .max_connection = WIFI_MAX_CONN,
            .authmode = WIFI_AUTH_WPA2_PSK,
        },
    };
    if (strlen(WIFI_AP_PASS) == 0) {
        wifi_cfg.ap.authmode = WIFI_AUTH_OPEN;
    }

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "WiFi AP started: %s", WIFI_AP_SSID);
}

esp_err_t web_ui_init(void)
{
    s_json_mutex = xSemaphoreCreateMutex();
    if (!s_json_mutex) return ESP_ERR_NO_MEM;

    wifi_init();
    vTaskDelay(pdMS_TO_TICKS(2000));
    xTaskCreate(http_task, "httpd", 10240, NULL, 5, NULL);

    return ESP_OK;
}

void web_ui_update(const fft_result_t *fft, const tuner_result_t *tuner, float rms)
{
    if (!s_json_mutex) return;

    char mag_json[1024] = "";
    int mag_len = fft->magnitude_len;
    if (mag_len > 100) mag_len = 100;

    char *p = mag_json;
    p += snprintf(p, sizeof(mag_json), "[");
    for (int i = 0; i < mag_len; i++) {
        p += snprintf(p, sizeof(mag_json) - (p - mag_json),
                      "%s%.2f", i ? "," : "", (double)fft->magnitude[i]);
    }
    p += snprintf(p, sizeof(mag_json) - (p - mag_json), "]");

    char json[4096];
    snprintf(json, sizeof(json),
        "{\"freq\":%.2f,\"cents\":%.1f,\"conf\":%.2f,\"rms\":%.3f,"
        "\"str\":%d,\"strName\":\"%s\",\"target\":%.2f,\"ip\":\"%s\","
        "\"mode\":\"%s\",\"mag\":%s}",
        (double)fft->freq_hz,
        (double)tuner->cents,
        (double)fft->confidence,
        (double)rms,
        tuner->string_index,
        tuner->string_name,
        (double)tuner->target_hz,
        s_ip,
        s_manual_idx < 0 ? "auto" : "manual",
        mag_json);

    xSemaphoreTake(s_json_mutex, portMAX_DELAY);
    strncpy(s_json, json, sizeof(s_json) - 1);
    s_json_ready = true;
    xSemaphoreGive(s_json_mutex);
}

const char *web_ui_get_ip(void)
{
    return s_ip;
}

int web_ui_get_manual_idx(void)
{
    return s_manual_idx;
}
