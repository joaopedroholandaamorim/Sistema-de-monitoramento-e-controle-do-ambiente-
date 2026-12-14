#include "sensor_json.h"
#include <math.h>
#include <stdio.h>

int sensor_json_build(char *buf, size_t buf_len,
                      uint8_t node, float temp_c, float umidade_pct,
                      double lumi_pct, uint64_t ts_ms)
{
    if (buf == NULL || buf_len == 0 || !isfinite(temp_c) || !isfinite(umidade_pct) || !isfinite(lumi_pct)) {
        return -1;
    }
    int n = snprintf(buf, buf_len,
                     "{\"node\":%u,\"temp\":%.2f,\"umid\":%.2f,\"lumi\":%.2f,\"ts_ms\":%llu}",
                     (unsigned)node, (double)temp_c, (double)umidade_pct,
                     lumi_pct, (unsigned long long)ts_ms);
    return (n < 0 || (size_t)n >= buf_len) ? -1 : n;
}

int setpoint_json_build(char *buf, size_t buf_len, int setpoint_c, uint64_t ts_ms)
{
    if (buf == NULL || buf_len == 0 || ts_ms == 0) return -1;
    int n = snprintf(buf, buf_len, "{\"setpoint\":%d,\"ts_ms\":%llu}", setpoint_c, (unsigned long long)ts_ms);
    return (n < 0 || (size_t)n >= buf_len) ? -1 : n;
}
