#pragma once
/* Task de rede (Core 1): sobe Wi-Fi -> NTP -> MQTT e depois se encerra.
 * Reconexões posteriores são tratadas pelos próprios módulos. */
void network_task(void *pvParameters);
