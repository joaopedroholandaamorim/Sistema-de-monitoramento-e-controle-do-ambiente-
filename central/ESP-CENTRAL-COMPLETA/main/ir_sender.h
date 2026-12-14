#pragma once
/* Adaptador entre a malha de controle e o driver IR (main/ir/, COOLIX, RMT).
 * Cada temperatura enviada é um quadro COOLIX completo (estado inteiro): liga o ar, modo COOL, TEMP e
 * ventilador MAX (ver IR_utils.h). */
#include <stdbool.h>

/* Inicia o driver IR (GPIO/core em app_config.h). Chamar uma única vez, no boot.
 * Bloqueia até o RMT estar pronto. Retorna false se o IR ficou indisponível. */
bool ir_sender_start(void);

/* Emite o setpoint IR_SEND_COUNT vezes (2) pela mesma saída, com IR_SEND_GAP_MS (200 ms) entre as emissões.
 * Bloqueia ~IR_SEND_GAP_MS*(IR_SEND_COUNT-1). Retorna true se a 1ª emissão foi aceita pelo driver
 * (falha nas seguintes só é registrada no log); false = nada saiu (driver pronto? fila cheia?). */
bool ir_sender_send_setpoint(int temp_c);
