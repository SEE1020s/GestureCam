/**********************************************************************
 *  ESP32-S3 GestureCam · OV3660 + Wi-Fi Manager + MJPEG + MediaPipe
 *  Placa: ESP32-S3 N16R8 (16MB Flash / 8MB PSRAM)
 *
 *  Fluxo:
 *   1. Boot → tenta conectar no Wi-Fi salvo na NVS (Preferences)
 *   2. Sem credenciais ou falha → AP "ESP32-GestureCam"
 *      com captive portal em http://192.168.4.1
 *   3. Conectado → servidor web (:80) + stream MJPEG dedicado (:81)
 *   4. O navegador roda MediaPipe Hands (WASM) sobre o stream
 **********************************************************************/
#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include "esp_camera.h"

#include "camera_pins.h"
#include "camera_config.h"
#include "wifi_manager.h"
#include "camera_server.h"

uint32_t lastCheckMs     = 0;
uint32_t lastConnectedMs = 0;

void setLED(bool on) {
  if (STATUS_LED_GPIO < 0) return;
  digitalWrite(STATUS_LED_GPIO, on ? HIGH : LOW);
}

void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println("\n\n=== ESP32-S3 GestureCam · OV3660 + MediaPipe ===");

  if (STATUS_LED_GPIO >= 0) pinMode(STATUS_LED_GPIO, OUTPUT);

  if (psramFound()) {
    Serial.printf("[MEM] PSRAM OK: %u bytes (%u livres)\n",
                  ESP.getPsramSize(), ESP.getFreePsram());
  } else {
    Serial.println("[MEM] ATENÇÃO: PSRAM não encontrada! "
                   "Verifique a opção 'OPI PSRAM' em Ferramentas.");
  }

  if (!initCamera()) {
    Serial.println("[CAM] Init falhou (conferir pinos/alimentação). Reiniciando em 5s...");
    delay(5000);
    ESP.restart();
  }
  Serial.println("[CAM] Câmera iniciada.");

  if (connectWiFi()) {
    Serial.print("[NET] Conectado! IP: ");
    Serial.println(WiFi.localIP());
    startCameraServer();
    if (MDNS.begin("gesturecam")) {
      MDNS.addService("http", "tcp", 80);
      Serial.println("[NET] Acesse o website local.");
    }
    setLED(true);                      // aceso fixo = conectado
    lastConnectedMs = millis();
  } else {
    // Não retorna: fica no captive portal até salvar + reiniciar
    startConfigPortal();
  }
}

void loop() {
  uint32_t now = millis();
  if (now - lastCheckMs > 10000) {          // watchdog de conexão a cada 10s
    lastCheckMs = now;
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("[NET] Wi-Fi caiu — tentando reconectar...");
      WiFi.reconnect();
      if (now - lastConnectedMs > 60000) {  // 60s sem rede → reinicia (fallback: portal)
        Serial.println("[NET] Sem conexão por 60s → reiniciando...");
        ESP.restart();
      }
    } else {
      lastConnectedMs = now;
    }
  }
}