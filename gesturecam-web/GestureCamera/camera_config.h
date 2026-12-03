#pragma once

// ================== PARÂMETROS DA CÂMERA (OV3660) ==================
// OV3660 suporta até QXGA (2048x1536). Para stream fluido: SVGA ou XGA.
#define CAMERA_FRAMESIZE     FRAMESIZE_SVGA
#define CAMERA_JPEG_QUALITY  12        // 10 = melhor qualidade · 35 = mais leve/rápido
#define CAMERA_FB_COUNT      2         // 2 framebuffers em PSRAM = stream estável
#define CAMERA_XCLK_HZ       16500000  // 20 MHz

// LED de status da placa (use -1 se não houver LED ou houver conflito de GPIO)
#define STATUS_LED_GPIO      2