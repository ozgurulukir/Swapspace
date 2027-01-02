#ifndef SWAPSPACE_PREDICT_H
#define SWAPSPACE_PREDICT_H

#include <stdbool.h>
#include <time.h>

/* Optional, user-selectable forecasting of free space.
 *
 * All models advise the allocation policy only; threshold checks stay in
 * charge.  Models (predict_model):
 *   trend    - Holt linear smoothing: level + slope extrapolation (default)
 *   seasonal - trend plus a learned 24-hour usage profile (10-minute slots)
 *   logistic - online logistic regression estimating the risk of falling
 *              below lower_freelimit within predict_horizon seconds
 */

/// Feed one observation taken at `now` (seconds), `secs_of_day` after local midnight.
/** `low_limit` is the lower_freelimit percentage (used as training label). */
void predict_observe(double free_pct, time_t now, int secs_of_day, int low_limit);

/// Has the selected model seen enough data to be trusted?
bool predict_ready(void);

/// Should swap be allocated now because free space is forecast to run low?
bool predict_alloc_early(int low_limit);

/// Should deallocation be withheld because free space is forecast to shrink?
bool predict_hold_dealloc(int upper_limit);

/// Smoothed slope in percentage points per second (negative = shrinking).
double predict_slope(void);

/// Forecast of free percentage `secs` ahead under the trend model (0..100).
double predict_free_pct(int secs);

/// Estimated risk (0..1) that free space falls below the lower limit.
double predict_risk(void);

/// Forget everything learned so far.
void predict_reset(void);

#ifndef NO_CONFIG
char *set_predictive(long long on);
char *set_predict_risk(long long pct);
char *set_predict_horizon(long long seconds);
char *set_predict_model(long long dummy);
bool predict_check_config(void);
#endif

bool predictive_enabled(void);
int predict_horizon_secs(void);

#endif
