#pragma once

/* =====================================================================
 *  Wi-Fi Manager — NVS (Preferences) + Access Point + Captive Portal
 *  Única página HTML que vive no chip (necessária no modo AP).
 * ===================================================================*/
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>

#define AP_SSID                 "ESP32-GestureCam"
#define AP_PASS                 "12345678"  // mínimo 8 caracteres (ou "" = rede aberta)
#define WIFI_CONNECT_TIMEOUT_MS 20000
#define DNS_PORT                53

static Preferences prefs;
static WebServer   portal(80);
static DNSServer   dnsServer;

void setLED(bool on);   // implementado no GestureCam.ino

/* ----------------- Página mínima do portal (AP) ----------------- */
const char PAGE_SETUP[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="pt-BR"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Configurar Wi-Fi</title>
<style>
body{font-family:system-ui;background:#0d1117;color:#e6edf3;display:flex;justify-content:center;padding:24px}
.card{background:#161b22;border:1px solid #30363d;border-radius:14px;padding:22px;max-width:380px;width:100%}
h2{font-size:1.1rem;margin-bottom:4px}p{color:#8b949e;font-size:.8rem;margin-bottom:14px}
label{display:block;font-size:.8rem;margin:12px 0 4px;color:#8b949e}
input{width:100%;padding:10px;border-radius:8px;border:1px solid #30363d;background:#0d1117;color:#e6edf3;font-size:.95rem}
button{margin-top:14px;width:100%;padding:12px;border:0;border-radius:8px;background:#238636;color:#fff;font-weight:700;font-size:1rem;cursor:pointer}
button.sec{background:#21262d;margin-top:0}
#nets{margin-top:8px;font-size:.85rem}
.net{padding:8px;border:1px solid #30363d;border-radius:8px;margin-top:6px;cursor:pointer;display:flex;justify-content:space-between}
.net:hover{border-color:#58a6ff}
</style></head><body><div class="card">
<h2>📶 ESP32-GestureCam</h2>
<p>Selecione a rede e informe a senha. As credenciais ficam salvas no chip (NVS).</p>
<button class="sec" onclick="scan()">🔍 Procurar redes</button>
<div id="nets"></div>
<form action="/save" method="POST">
  <label>SSID (nome da rede)</label><input name="ssid" id="ssid" required maxlength="32">
  <label>Senha</label><input name="pass" type="password" maxlength="64">
  <button type="submit">Salvar e conectar</button>
</form></div>
<script>
async function scan(){
  const el=document.getElementById('nets');
  el.innerHTML='<p style="margin-top:8px">Procurando...</p>';
  try{
    const list=await (await fetch('/scan')).json();
    el.innerHTML=list.length?list.map(n=>
      `<div class="net" onclick="document.getElementById('ssid').value=this.dataset.s">
       <span>${n.s}</span><span>${n.r} dBm ${n.q?'🔒':''}</span></div>`).join('')
      :'<p>Nenhuma rede encontrada.</p>';
  }catch(e){el.innerHTML='<p>Falha ao varrer.</p>';}
}
</script></body></html>
)rawliteral";

/* ----------------- Credenciais na NVS ----------------- */
bool loadCreds(String &ssid, String &pass) {
  prefs.begin("gc-wifi", true);
  ssid = prefs.getString("ssid", "");
  pass = prefs.getString("pass", "");
  prefs.end();
  return ssid.length() > 0;
}

void saveCreds(const String &ssid, const String &pass) {
  prefs.begin("gc-wifi", false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.end();
}

void clearCreds() {
  prefs.begin("gc-wifi", false);
  prefs.clear();
  prefs.end();
}

/* ----------------- Conexão em modo estação ----------------- */
bool connectWiFi() {
  String ssid, pass;
  if (!loadCreds(ssid, pass)) {
    Serial.println("[NET] Nenhuma credencial salva → modo configuração.");
    return false;
  }
  Serial.printf("[NET] Conectando em \"%s\"", ssid.c_str());
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("gesturecam");
  WiFi.setSleep(false);               // essencial para streaming
  WiFi.begin(ssid.c_str(), pass.c_str());

  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_CONNECT_TIMEOUT_MS) {
    delay(400);
    Serial.print(".");
  }
  Serial.println();
  return WiFi.status() == WL_CONNECTED;
}

/* ----------------- Handlers do portal ----------------- */
void handlePortalRoot()  { portal.send_P(200, "text/html", PAGE_SETUP); }

void handleScan() {
  int n = WiFi.scanComplete();
  if (n <= 0) {
    if (n == WIFI_SCAN_FAILED) WiFi.scanNetworks(true);
    portal.send(200, "application/json", "[]");
    return;
  }
  String json = "[";
  for (int i = 0; i < n && i < 15; i++) {
    if (i) json += ",";
    String s = WiFi.SSID(i);
    s.replace("\\", "\\\\"); s.replace("\"", "\\\"");
    s.replace("<", "&lt;");  s.replace(">", "&gt;");
    json += "{\"s\":\"" + s + "\",\"r\":" + String(WiFi.RSSI(i)) +
            ",\"q\":" + String(WiFi.encryptionType(i) != WIFI_AUTH_OPEN) + "}";
  }
  json += "]";
  WiFi.scanDelete();
  WiFi.scanNetworks(true);
  portal.send(200, "application/json", json);
}

void handleSave() {
  String ssid = portal.arg("ssid");
  String pass = portal.arg("pass");
  if (ssid.length() == 0) {
    portal.send(400, "text/html",
      "<meta charset='utf-8'><h3>SSID obrigatório.</h3><a href='/'>voltar</a>");
    return;
  }
  saveCreds(ssid, pass);
  portal.send(200, "text/html",
    "<meta charset='utf-8'><body style='font-family:system-ui;background:#0d1117;"
    "color:#e6edf3;display:grid;place-items:center;height:100vh'>"
    "<div style='text-align:center'><h2>&#10004; Credenciais salvas</h2>"
    "<p>Conectando em <b>" + ssid + "</b>... reiniciando.</p></div></body>");
  Serial.println("[NET] Credenciais salvas → reiniciando...");
  delay(1500);
  ESP.restart();
}

void handleNotFound() {
  portal.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
  portal.send(302, "text/plain", "");
}

/* ----------------- Loop do portal (bloqueante) ----------------- */
void startConfigPortal() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.disconnect();
  WiFi.softAP(AP_SSID, AP_PASS);
  delay(150);

  IPAddress apIP = WiFi.softAPIP();
  dnsServer.start(DNS_PORT, "*", apIP);
  Serial.printf("\n[AP] Portal de configuração: http://%s\n", apIP.toString().c_str());
  Serial.printf("[AP] Rede: \"%s\" | senha: \"%s\"\n", AP_SSID, AP_PASS);

  portal.on("/",     HTTP_GET,  handlePortalRoot);
  portal.on("/scan", HTTP_GET,  handleScan);
  portal.on("/save", HTTP_POST, handleSave);
  portal.on("/save", HTTP_GET,  handlePortalRoot);
  portal.onNotFound(handleNotFound);
  portal.begin();
  WiFi.scanNetworks(true);

  bool led = false;
  uint32_t tLed = 0;
  while (true) {
    dnsServer.processNextRequest();
    portal.handleClient();
    if (millis() - tLed > 350) { tLed = millis(); led = !led; setLED(led); }
    delay(2);
  }
}