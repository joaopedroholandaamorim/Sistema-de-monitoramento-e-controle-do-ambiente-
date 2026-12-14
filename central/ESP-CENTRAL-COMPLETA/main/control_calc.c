#include <math.h>
#include "control_calc.h"
#include "control_params.h"

float ctrl_limit(float v, float lo, float hi)
{
    return (v < lo) ? lo : (v > hi) ? hi : v;
}

float ctrl_calc_dl_ff(float n_med, float n_lag)
{
    return ctrl_limit(CTRL_K_OCC * (n_med - n_lag), -CTRL_DL_FF_LIMIT, CTRL_DL_FF_LIMIT);
}

float ctrl_calc_l_final(float l_fuzzy, float dl_ff)
{
    return ctrl_limit(l_fuzzy + dl_ff, CTRL_L_MIN, CTRL_L_MAX);
}

int ctrl_calc_setpoint(float l_final)
{
    float sp = (float)CTRL_T_MAX_C - (l_final / 100.0f) * (float)(CTRL_T_MAX_C - CTRL_T_MIN_C);
    return (int)lroundf(sp);
}

float ctrl_l_from_setpoint(int setpoint_c)
{
    return ((float)(CTRL_T_MAX_C - setpoint_c) / (float)(CTRL_T_MAX_C - CTRL_T_MIN_C)) * 100.0f;
}
