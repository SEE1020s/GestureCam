#pragma once

/* =====================================================================
 *  Servidor web = API de vídeo/controle.
 *  Nenhuma interface aqui: o site é o index.html do usuário.
 *  TODAS as respostas têm Access-Control-Allow-Origin: * para que
 *  qualquer página (file://, localhost, outro host) consuma a API.
 * ===================================================================*/
#include "esp_http_server.h"
#include "esp_camera.h"
#include "img_converters.h"
#include <WiFi.h>

#include "camera_pins.h"
#include "camera_config.h"
#include "wifi_manager.h"

static httpd_handle_t httpdMain   = NULL;
static httpd_handle_t httpdStream = NULL;

static char              lastGesture[24] = "none";
static SemaphoreHandle_t gMutex          = NULL;

/* ---------------- Inicialização da câmera ---------------- */
bool initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0    = Y2_GPIO_NUM;  config.pin_d1    = Y3_GPIO_NUM;
  config.pin_d2    = Y4_GPIO_NUM;  config.pin_d3    = Y5_GPIO_NUM;
  config.pin_d4    = Y6_GPIO_NUM;  config.pin_d5    = Y7_GPIO_NUM;
  config.pin_d6    = Y8_GPIO_NUM;  config.pin_d7    = Y9_GPIO_NUM;
  config.pin_xclk  = XCLK_GPIO_NUM;
  config.pin_pclk  = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href  = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn  = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = CAMERA_XCLK_HZ;
  config.pixel_format = PIXFORMAT_JPEG;

  if (psramFound()) {
    config.frame_size   = CAMERA_FRAMESIZE;
    config.jpeg_quality = CAMERA_JPEG_QUALITY;
    config.fb_count     = CAMERA_FB_COUNT;
    config.fb_location  = CAMERA_FB_IN_PSRAM;
    config.grab_mode    = CAMERA_GRAB_LATEST;
  } else {
    config.frame_size   = FRAMESIZE_VGA;
    config.jpeg_quality = 24;
    config.fb_count     = 1;
    config.fb_location  = CAMERA_FB_IN_DRAM;
    config.grab_mode    = CAMERA_GRAB_WHEN_EMPTY;
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("[CAM] esp_camera_init falhou: 0x%x\n", err);
    return false;
  }

  sensor_t *s = esp_camera_sensor_get();
  s->set_hmirror(s, 0);
  s->set_vflip(s, 1);
  s->set_whitebal(s, 1);
  s->set_awb_gain(s, 1);
  return true;
}

/* ---------------- Stream MJPEG (porta 81) ---------------- */
#define PART_BOUNDARY "123456789000000000000987654321"
static const char* STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* STREAM_BOUNDARY     = "\r\n--" PART_BOUNDARY "\r\n";
static const char* STREAM_PART         = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

esp_err_t stream_handler(httpd_req_t *req) {
  camera_fb_t *fb = NULL;
  uint8_t  *jpg_buf = NULL;
  size_t    jpg_len = 0;
  char      part_buf[64];
  esp_err_t res = ESP_OK;

  httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");   // ← ESSENCIAL
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");

  while (true) {
    fb = esp_camera_fb_get();
    if (!fb) { res = ESP_FAIL; break; }

    if (fb->format == PIXFORMAT_JPEG) {
      jpg_len = fb->len;
      jpg_buf = fb->buf;
    } else {
      bool ok = frame2jpg(fb, CAMERA_JPEG_QUALITY, &jpg_buf, &jpg_len);
      esp_camera_fb_return(fb);
      fb = NULL;
      if (!ok) { res = ESP_FAIL; break; }
    }

    size_t hlen = snprintf(part_buf, sizeof(part_buf), STREAM_PART, jpg_len);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, part_buf, hlen);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char*)jpg_buf, jpg_len);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, STREAM_BOUNDARY, strlen(STREAM_BOUNDARY));

    if (fb) { esp_camera_fb_return(fb); fb = NULL; jpg_buf = NULL; }
    else if (jpg_buf) { free(jpg_buf); jpg_buf = NULL; }

    if (res != ESP_OK) break;
  }
  return res;
}

/* ---------------- "/" → mini página só com o IP (ajuda) ---------------- */
esp_err_t root_handler(httpd_req_t *req) {
  char page[320];
  snprintf(page, sizeof(page),
    "<!DOCTYPE html><html lang='pt-BR'><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>ESP32-S3 GestureCam</title></head>"
    "<body style=\"font-family:system-ui;background:#0d1117;color:#e6edf3;"
    "display:grid;place-items:center;height:100vh;margin:0;text-align:center\">"
    "<div><h2>ESP32-S3 GestureCam</h2>"
    "<p>IP deste dispositivo: <b>%s</b></p>"
    "<p>Abra o arquivo <b>index.html</b> no seu navegador e informe este IP.</p>"
    "<p style='font-size:.85em;color:#8b949e'>Stream: http://%s:81/stream</p></div></body></html>",
    WiFi.localIP().toString().c_str(), WiFi.localIP().toString().c_str());
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, page, HTTPD_RESP_USE_STRLEN);
}

/* ---------------- Snapshot JPEG único ---------------- */
esp_err_t capture_handler(httpd_req_t *req) {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) { httpd_resp_send_500(req); return ESP_FAIL; }
  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  esp_err_t res = httpd_resp_send(req, (const char*)fb->buf, fb->len);
  esp_camera_fb_return(fb);
  return res;
}

/* ---------------- Status em JSON ---------------- */
esp_err_t status_handler(httpd_req_t *req) {
  char json[320];
  char gesture[24];
  if (gMutex && xSemaphoreTake(gMutex, pdMS_TO_TICKS(100))) {
    strlcpy(gesture, lastGesture, sizeof(gesture));
    xSemaphoreGive(gMutex);
  } else {
    strlcpy(gesture, lastGesture, sizeof(gesture));
  }
  snprintf(json, sizeof(json),
    "{\"ip\":\"%s\",\"ssid\":\"%s\",\"rssi\":%d,\"heap\":%u,\"psram\":%u,"
    "\"gesture\":\"%s\",\"uptime\":%u}",
    WiFi.localIP().toString().c_str(), WiFi.SSID().c_str(),
    WiFi.RSSI(), (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram(),
    gesture, (unsigned)(millis() / 1000));
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

/* ---------------- Recebe gesto de cliente externo (Python etc.) ---------------- */
esp_err_t gesture_handler(httpd_req_t *req) {
  char body[64] = {0};
  size_t len = req->content_len;
  if (len == 0 || len > sizeof(body) - 1) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "corpo invalido");
    return ESP_FAIL;
  }
  int ret = httpd_req_recv(req, body, len);
  if (ret <= 0) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "sem dados");
    return ESP_FAIL;
  }
  body[ret] = 0;
  for (int i = ret - 1; i >= 0; i--) {
    if (body[i] == '\n' || body[i] == '\r' || body[i] == ' ') body[i] = 0;
    else break;
  }
  if (gMutex) xSemaphoreTake(gMutex, portMAX_DELAY);
  strlcpy(lastGesture, body, sizeof(lastGesture));
  if (gMutex) xSemaphoreGive(gMutex);
  Serial.printf("[IA] Gesto recebido de cliente externo: %s\n", body);
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
}

/* ---------------- Controle da câmera ---------------- */
static framesize_t parseFramesize(const char *v) {
  if      (!strcmp(v, "qqvga")) return FRAMESIZE_QQVGA;
  else if (!strcmp(v, "vga"))   return FRAMESIZE_VGA;
  else if (!strcmp(v, "svga"))  return FRAMESIZE_SVGA;
  else if (!strcmp(v, "xga"))   return FRAMESIZE_XGA;
  else if (!strcmp(v, "hd"))    return FRAMESIZE_HD;
  else if (!strcmp(v, "sxga"))  return FRAMESIZE_SXGA;
  else if (!strcmp(v, "uxga"))  return FRAMESIZE_UXGA;
  else if (!strcmp(v, "fhd"))   return FRAMESIZE_FHD;
  else if (!strcmp(v, "qxga"))  return FRAMESIZE_QXGA;
  return FRAMESIZE_INVALID;
}

esp_err_t control_handler(httpd_req_t *req) {
  char qry[96] = {0}, var[24] = {0}, val[24] = {0};
  if (httpd_req_get_url_query_str(req, qry, sizeof(qry)) != ESP_OK ||
      httpd_query_key_value(qry, "var", var, sizeof(var)) != ESP_OK ||
      httpd_query_key_value(qry, "val", val, sizeof(val)) != ESP_OK) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "use ?var=&val=");
    return ESP_FAIL;
  }
  sensor_t *s = esp_camera_sensor_get();
  if (!s) { httpd_resp_send_500(req); return ESP_FAIL; }

  if (!strcmp(var, "framesize")) {
    framesize_t fs = parseFramesize(val);
    if (fs == FRAMESIZE_INVALID) {
      httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "framesize invalido");
      return ESP_FAIL;
    }
    s->set_framesize(s, fs);
  } else if (!strcmp(var, "quality")) {
    s->set_quality(s, constrain(atoi(val), 10, 40));
  } else if (!strcmp(var, "hmirror")) {
    s->set_hmirror(s, atoi(val));
  } else if (!strcmp(var, "vflip")) {
    s->set_vflip(s, atoi(val));
  } else {
    httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "var desconhecida");
    return ESP_FAIL;
  }
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
}

/* ---------------- /stream na porta 80 → redireciona p/ 81 ---------------- */
esp_err_t stream_redirect_handler(httpd_req_t *req) {
  char host[80];
  if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK) {
    strlcpy(host, WiFi.localIP().toString().c_str(), sizeof(host));
  }
  char *c = strchr(host, ':');
  if (c) *c = 0;
  char loc[96];
  snprintf(loc, sizeof(loc), "http://%s:81/stream", host);
  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", loc);
  return httpd_resp_send(req, NULL, 0);
}

/* ---------------- /reset → apaga NVS e reabre o portal ---------------- */
esp_err_t reset_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_send(req, "<h2>Credenciais apagadas. Reiniciando no modo configuração...</h2>",
                  HTTPD_RESP_USE_STRLEN);
  clearCreds();
  delay(800);
  ESP.restart();
  return ESP_OK;
}

/* ---------------- Registro e partida ---------------- */
void registerUri(httpd_handle_t h, const char *uri, httpd_method_t m,
                 esp_err_t (*fn)(httpd_req_t*)) {
  httpd_uri_t u = { .uri = uri, .method = m, .handler = fn, .user_ctx = NULL };
  httpd_register_uri_handler(h, &u);
}

void startCameraServer() {
  gMutex = xSemaphoreCreateMutex();

  httpd_config_t cfgMain = HTTPD_DEFAULT_CONFIG();
  cfgMain.server_port = 80;
  cfgMain.ctrl_port   = 32768;
  cfgMain.stack_size  = 8192;
  cfgMain.lru_purge_enable = true;
  if (httpd_start(&httpdMain, &cfgMain) == ESP_OK) {
    registerUri(httpdMain, "/",        HTTP_GET,  root_handler);
    registerUri(httpdMain, "/stream",  HTTP_GET,  stream_redirect_handler);
    registerUri(httpdMain, "/capture", HTTP_GET,  capture_handler);
    registerUri(httpdMain, "/status",  HTTP_GET,  status_handler);
    registerUri(httpdMain, "/control", HTTP_GET,  control_handler);
    registerUri(httpdMain, "/gesture", HTTP_POST, gesture_handler);
    registerUri(httpdMain, "/reset",   HTTP_GET,  reset_handler);
    Serial.println("[SRV] API HTTP na porta 80");
  }

  httpd_config_t cfgStream = HTTPD_DEFAULT_CONFIG();
  cfgStream.server_port = 81;
  cfgStream.ctrl_port   = 32769;
  cfgStream.stack_size  = 8192;
  if (httpd_start(&httpdStream, &cfgStream) == ESP_OK) {
    registerUri(httpdStream, "/stream", HTTP_GET, stream_handler);
    Serial.println("[SRV] Stream MJPEG na porta 81");
  }
}