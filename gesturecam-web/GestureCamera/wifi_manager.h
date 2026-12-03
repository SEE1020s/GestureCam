#pragma once

/* =====================================================================
 *  Wi-Fi Manager — NVS (Preferences) + Access Point + Captive Portal
 *  Dois perfis de rede suportados:
 *   · Pessoal (WPA/WPA2/WPA3-PSK) → apenas senha
 *   · Escolar/Corporativa (WPA2/WPA3-Enterprise · 802.1X) →
 *     usuário + senha (EAP-PEAP/MSCHAPv2 — padrão de redes como eduroam)
 *  Única página HTML que vive no chip (necessária no modo AP).
 * ===================================================================*/
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>

/* A API EAP muda de nome entre versões do core (ESP-IDF 4.x ↔ 5.x) */
#if __has_include(<esp_eap_client.h>)
  #define GC_EAP_V5 1
  #include <esp_eap_client.h>             // core 3.x/4.x (ESP-IDF ≥ 5)
#else
  #define GC_EAP_V5 0
  #include <esp_wpa2.h>                   // core 2.x (ESP-IDF 4.x)
#endif

/* No core 3.x+ o suporte Enterprise depende da configuração de build
   (CONFIG_ESP_WIFI_ENTERPRISE_SUPPORT — padrão "y" nos builds oficiais). */
#if GC_EAP_V5 && !defined(CONFIG_ESP_WIFI_ENTERPRISE_SUPPORT)
  #define GC_WIFI_ENTERPRISE_OK 0
#else
  #define GC_WIFI_ENTERPRISE_OK 1
#endif

#define AP_SSID                     "ESP32-GestureCam"
#define AP_PASS                     "12345678"  // mínimo 8 caracteres (ou "" = rede aberta)
#define WIFI_CONNECT_TIMEOUT_MS      20000       // redes pessoais (PSK)
#define WIFI_ENT_CONNECT_TIMEOUT_MS  40000       // 802.1X: handshake EAP + DHCP é lento
#define DNS_PORT                     53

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
input,select{width:100%;padding:10px;border-radius:8px;border:1px solid #30363d;background:#0d1117;color:#e6edf3;font-size:.95rem}
button{margin-top:14px;width:100%;padding:12px;border:0;border-radius:8px;background:#238636;color:#fff;font-weight:700;font-size:1rem;cursor:pointer}
button.sec{background:#21262d;margin-top:0}
#nets{margin-top:8px;font-size:.85rem}
.net{padding:8px;border:1px solid #30363d;border-radius:8px;margin-top:6px;cursor:pointer;display:flex;justify-content:space-between;gap:8px}
.net:hover{border-color:#58a6ff}
.ent{color:#f0b72f;font-size:.68rem;font-weight:700;border:1px solid #f0b72f;border-radius:4px;padding:0 4px}
small{color:#8b949e;font-size:.72rem;display:block;margin-top:10px}
</style></head><body><div class="card">
<h2>📶 ESP32-GestureCam</h2>
<p>Selecione a rede e informe as credenciais. Elas ficam salvas no chip (NVS).</p>
<button class="sec" onclick="scan()">🔍 Procurar redes</button>
<div id="nets"></div>
<form action="/save" method="POST">
  <label>SSID (nome da rede)</label><input name="ssid" id="ssid" required maxlength="32">
  <label>Tipo de rede</label>
  <select name="mode" id="mode" onchange="modeChanged()">
    <option value="psk">Pessoal — só senha (casa, celular)</option>
    <option value="ent">Escola/Trabalho — Enterprise (usuário + senha)</option>
  </select>
  <div id="userBox">
    <label>Usuário (login da rede, ex.: aluno@escola.edu.br)</label>
    <input name="user" id="user" maxlength="64">
  </div>
  <label>Senha</label><input name="pass" type="password" maxlength="64">
  <button type="submit">Salvar e conectar</button>
</form>
<small>Redes escolares/empresariais (eduroam, 802.1X) pedem login e senha:
escolha "Escola/Trabalho" e use o mesmo usuário/senha do celular/computador.</small>
</div>
<script>
var nets=[];
function modeChanged(){
  var ent=document.getElementById('mode').value==='ent';
  document.getElementById('userBox').style.display=ent?'block':'none';
  document.getElementById('user').required=ent;
}
function pick(i){
  document.getElementById('ssid').value=nets[i].s;
  document.getElementById('mode').value=nets[i].e?'ent':'psk';
  modeChanged();
}
async function scan(t){
  t=t||0;
  var el=document.getElementById('nets');
  el.innerHTML='<p style="margin-top:8px">Procurando...</p>';
  try{
    var list=await (await fetch('/scan')).json();
    if(!list.length&&t<4){setTimeout(function(){scan(t+1)},1500);return;}
    nets=list;
    el.innerHTML=list.length?list.map(function(n,i){
      return '<div class="net" onclick="pick('+i+')">'
        +'<span>'+n.s+(n.e?' <span class="ent" title="Rede 802.1X (usuário+senha)">ENTERPRISE</span>':'')
        +'</span><span>'+n.r+' dBm '+(n.q?'🔒':'')+'</span></div>';}).join('')
      :'<p>Nenhuma rede encontrada.</p>';
  }catch(e){el.innerHTML='<p>Falha ao varrer.</p>';}
}
modeChanged();
</script></body></html>
)rawliteral";

/* ----------------- Credenciais na NVS ----------------- */
struct WifiCreds {
  String ssid;
  String pass;
  String user;         // login da rede (usado em Enterprise/802.1X)
  bool   ent = false;  // true = rede escolar/corporativa (WPA2/WPA3-Enterprise)
};

bool loadCreds(WifiCreds &c) {
  prefs.begin("gc-wifi", true);
  c.ssid = prefs.getString("ssid", "");
  c.pass = prefs.getString("pass", "");
  c.user = prefs.getString("user", "");
  c.ent  = prefs.getUChar("ent", 0) == 1;
  prefs.end();
  return c.ssid.length() > 0;
}

void saveCreds(const WifiCreds &c) {
  prefs.begin("gc-wifi", false);
  prefs.putString("ssid", c.ssid);
  prefs.putString("pass", c.pass);
  prefs.putString("user", c.user);
  prefs.putUChar("ent", c.ent ? 1 : 0);
  prefs.end();
}

void clearCreds() {
  prefs.begin("gc-wifi", false);
  prefs.clear();
  prefs.end();
}

/* ----------------- Conexão em modo estação ----------------- */

/* Limpa credenciais EAP que tenham ficado gravadas no IDF/NVS
   (necessário ao trocar de rede escolar → rede pessoal). */
static void disableEnterprise() {
#if GC_EAP_V5
  esp_wifi_sta_enterprise_disable();
#else
  esp_wifi_sta_wpa2_ent_disable();
#endif
}

bool connectWiFi() {
  WifiCreds c;
  if (!loadCreds(c)) {
    Serial.println("[NET] Nenhuma credencial salva → modo configuração.");
    return false;
  }
  /* salvou como Enterprise sem usuário → cai para o modo pessoal */
  if (c.ent && c.user.length() == 0) c.ent = false;

  WiFi.mode(WIFI_STA);
  WiFi.setHostname("gesturecam");
  WiFi.setSleep(false);               // essencial para streaming

  uint32_t timeout = WIFI_CONNECT_TIMEOUT_MS;

  if (c.ent) {
#if GC_WIFI_ENTERPRISE_OK
    Serial.printf("[NET] \"%s\" · WPA2/WPA3-Enterprise (802.1X · PEAP/MSCHAPv2) · usuário \"%s\"\n",
                  c.ssid.c_str(), c.user.c_str());
    /* Redes que pedem login+senha (eduroam etc.): EAP-PEAP com a
       identidade externa recebendo o mesmo login (prática padrão). */
    WiFi.begin(c.ssid, WPA2_AUTH_PEAP, c.user, c.user, c.pass);
    timeout = WIFI_ENT_CONNECT_TIMEOUT_MS;   // handshake EAP é mais lento
#else
    Serial.println("[NET] Este core não foi compilado com suporte Enterprise — tentando PSK.");
    WiFi.begin(c.ssid.c_str(), c.pass.c_str());
#endif
  } else {
    disableEnterprise();
    Serial.printf("[NET] Conectando em \"%s\"", c.ssid.c_str());
    WiFi.begin(c.ssid.c_str(), c.pass.c_str());
  }

  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeout) {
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
    auto auth = WiFi.encryptionType(i);
    bool ent = (auth == WIFI_AUTH_ENTERPRISE) || (auth == WIFI_AUTH_WPA3_ENT_192);
    json += "{\"s\":\"" + s + "\",\"r\":" + String(WiFi.RSSI(i)) +
            ",\"q\":" + String(auth != WIFI_AUTH_OPEN) +
            ",\"e\":" + String(ent ? 1 : 0) + "}";
  }
  json += "]";
  WiFi.scanDelete();
  WiFi.scanNetworks(true);
  portal.send(200, "application/json", json);
}

void handleSave() {
  WifiCreds c;
  c.ssid = portal.arg("ssid");
  c.pass = portal.arg("pass");
  c.user = portal.arg("user");
  c.user.trim();
  c.ent  = portal.arg("mode") == "ent";

  if (c.ssid.length() == 0) {
    portal.send(400, "text/html",
      "<meta charset='utf-8'><h3>SSID obrigatório.</h3><a href='/'>voltar</a>");
    return;
  }
  if (c.ent && c.user.length() == 0) {
    portal.send(400, "text/html",
      "<meta charset='utf-8'><h3>Rede escolar (Enterprise) exige também o usuário.</h3>"
      "<a href='/'>voltar</a>");
    return;
  }

  saveCreds(c);
  String modo = c.ent ? ("Enterprise · " + c.user) : String("modo pessoal");
  portal.send(200, "text/html",
    "<meta charset='utf-8'><body style='font-family:system-ui;background:#0d1117;"
    "color:#e6edf3;display:grid;place-items:center;height:100vh'>"
    "<div style='text-align:center'><h2>&#10004; Credenciais salvas</h2>"
    "<p>Conectando em <b>" + c.ssid + "</b> (" + modo + ")... reiniciando.</p></div></body>");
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
