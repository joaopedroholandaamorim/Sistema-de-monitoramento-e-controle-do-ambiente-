#pragma once
#include <stdint.h>

/*
 * Contador de pessoas leve para a ESP32-CAM (escala 0.20 - 64x48 pixels).
 */

// Quadro de entrada (QVGA, grayscale) e resolucao de trabalho (64x48)
#define CT_SRC_W 320
#define CT_SRC_H 240
#define CT_W     64
#define CT_H     48

// Linha diagonal em MILESIMOS da imagem (0..1000)
#define CT_P1X 0
#define CT_P1Y 0
#define CT_P2X 1000
#define CT_P2Y 1000
// Um ponto que fica do lado da PORTA da linha (milesimos)
#define CT_PORTA_X 200
#define CT_PORTA_Y 50

// Parametros do algoritmo (validados para escala 0.20 no contar.py)
#define CT_BANDA          3    // zona morta ao redor da linha
#define CT_LIMIAR         20   // diferenca minima de brilho
#define CT_ALFA_NUM       1    // velocidade do fundo: 1/256 ~ 0.0039
#define CT_AREA_MIN       30   // area minima do blob (px em 64x48)
#define CT_DIST_MAX       20   // deslocamento maximo do centroide por quadro (px)
#define CT_FALTAS_MAX     6    // quadros sem ver um rastro antes de descarta-lo
#define CT_AQUECIMENTO    15   // quadros iniciais (entrada vazia) para montar o fundo
#define CT_LUZ_GLOBAL_PCT 45   // % da imagem mudando = mudanca de luz global
#define CT_AREA_PESSOA    750  // area de 1 pessoa em 64x48; para dividir grupos colados

typedef struct {
    int32_t entradas;
    int32_t saidas;
    int32_t ocupacao;   // entradas - saidas, nunca abaixo de 0
    int32_t fps_x10;    // FPS do processamento x10
    int32_t proc_us;    // tempo medio de processamento por quadro (microssegundos)
} contador_estado_t;

void contador_init(void);
void contador_processar(const uint8_t *quadro_gray_320x240);
void contador_zerar(void);        // zera entradas e saidas
void contador_recalibrar(void);   // refaz o fundo
contador_estado_t contador_estado(void);