#ifndef SWAPSPACE_BANDIT_H
#define SWAPSPACE_BANDIT_H

#include <stdbool.h>

/* Optional cooldown tuning by an epsilon-greedy multi-armed bandit.
 * Arms are cooldown multipliers; reward is +1 for a settled outcome and -1
 * for alloc/dealloc flapping, with a small penalty for long cooldowns.
 */

/// Pick the multiplier (percent of the base cooldown) for the next period.
int bandit_choose(void);

/// Report the outcome of the period started by the last bandit_choose().
void bandit_reward(bool flapped);

/// Forget everything learned so far.
void bandit_reset(void);

/// Arm count and per-arm statistics, for tests and diagnostics.
int bandit_arm_count(void);
int bandit_arm_pulls(int arm);
double bandit_arm_value(int arm);

#ifndef NO_CONFIG
char *set_cooldown_policy(long long dummy);
char *set_bandit_epsilon(long long pct);
bool bandit_check_config(void);
#endif

bool bandit_enabled(void);

#endif
