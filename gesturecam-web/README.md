# GestureCam

Câmera com reconhecimento de gestos no navegador, baseada no **ESP32-S3 (WROOM-1 N16R8 · 16 MB de flash / 8 MB de PSRAM)** e no módulo de câmera **OV3660**.

O ESP32 roda a API HTTP (porta 80) e um stream MJPEG dedicado (porta 81); a página web (`index.html`) é aberta no navegador e executa o **MediaPipe Hands** (WASM) sobre o stream para rastrear a mão e reconhecer gestos — o processamento pesado acontece no navegador, não no microcontrolador.

## Wi-Fi: rede pessoal ou rede da escola

O sketch **não** salva credenciais no código. No primeiro boot (ou quando a conexão falha) o ESP32 abre o access point **`ESP32-GestureCam`** (senha `12345678`) com um portal de configuração em `http://192.168.4.1`. As credenciais ficam gravadas na NVS do chip.

O portal aceita dois perfis de rede:

| Perfil | O portal pede | Autenticação usada |
| --- | --- | --- |
| **Pessoal** (WPA/WPA2/WPA3-PSK) | SSID + senha | PSK comum |
| **Escola/Trabalho** (WPA2/WPA3-Enterprise · 802.1X) | SSID + **usuário** + senha | EAP-PEAP/MSCHAPv2 (`WiFi.begin(ssid, WPA2_AUTH_PEAP, usuário, usuário, senha)`) |

### Conectando na rede da escola (eduroam, rede institucional etc.)

1. Ligue o ESP32 dentro do alcance da rede da escola e conecte-se ao AP `ESP32-GestureCam`.
2. Abra `http://192.168.4.1`, clique em **Procurar redes** e toque na rede da escola. Redes com login/senha (802.1X) aparecem com a etiqueta **ENTERPRISE**, e o campo de usuário é exibido automaticamente.
3. Informe o **usuário** (o mesmo login que você usa no celular/computador, ex.: `aluno@escola.edu.br`) e a **senha** institucional, e salve.

Observações:

- A primeira conexão 802.1X é mais lenta que uma PSK (handshake EAP + DHCP), então nesse modo o tempo limite de conexão é de **40 s**.
- Se a instituição usar método EAP diferente (TTLS, ou TLS com certificados), troque a constante `WPA2_AUTH_PEAP` em `GestureCamera/wifi_manager.h` (`WPA2_AUTH_TTLS` / `WPA2_AUTH_TLS`).
- Como na maioria das integrações PEAP, o ESP32 não valida o certificado RADIUS do servidor (não há CA configurada).
- Se as credenciais mudarem (ex.: troca de senha semestral), a conexão falha, o dispositivo reinicia e o portal reabre. Também dá para apagar as credenciais pela API: `http://<ip-do-esp32>/reset`.

## Estrutura

| Arquivo | Papel |
| --- | --- |
| `GestureCamera/GestureCamera.ino` | Boot, watchdog de conexão, LED de status |
| `GestureCamera/wifi_manager.h` | Portal cativo + credenciais na NVS (PSK e Enterprise/802.1X) |
| `GestureCamera/camera_config.h` | Parâmetros da câmera (framesize, qualidade, LED) |
| `GestureCamera/camera_pins.h` | Pinos da câmera no ESP32-S3 |
| `GestureCamera/camera_server.h` | API HTTP (:80) + stream MJPEG (:81) |
| `GestureCamera/partitions.csv` | Partição custom para flash de 16 MB |
| `GestureCamera/ci.yml` | Config de CI para `arduino/compile-sketches` |
| `index.html`, `index-v2.html`, `index-v3.html` | Página web que consome a API (abrir no navegador) |

## Compilar

Arduino IDE 2.x + Boards Manager **"esp32 by Espressif Systems"** (compilado no core 4.0.0; compatível com 3.x e 2.x):

- Placa: **ESP32S3 Dev Module**
- PSRAM: **OPI PSRAM** · Flash Size: **16MB** · Partition Scheme: **Custom** (usa o `partitions.csv` do sketch) · Flash Mode: **QIO**

Ao abrir, o portal também mostra o IP do dispositivo na rede da escola; use-o na página `index.html`.
