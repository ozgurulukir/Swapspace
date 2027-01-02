/*
This file is part of Swapspace.

Swapspace is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "env.h"

#include <stdio.h>
#include <string.h>

#include "bandit.h"
#include "opts.h"

#define NARMS 4
#define LENGTH_PENALTY 0.1

static const int multiplier[NARMS] = { 100, 150, 200, 300 };

static int epsilon_pct = 10;
static char policy_name[16] = "heuristic";
static int pulls[NARMS];
static double value[NARMS];
static int current_arm = 0;
static unsigned int rng = 2463534242u;

#ifndef NO_CONFIG
char *set_cooldown_policy(long long dummy) { (void)dummy; return policy_name; }
char *set_bandit_epsilon(long long pct) { epsilon_pct = (int)pct; return NULL; }

bool bandit_check_config(void)
{
  CHECK_CONFIG_ERR(strcmp(policy_name, "heuristic") && strcmp(policy_name, "bandit"));
  CHECK_CONFIG_ERR(epsilon_pct < 0 || epsilon_pct > 50);
  return true;
}
#endif

bool bandit_enabled(void) { return !strcmp(policy_name, "bandit"); }

// xorshift32: deterministic, no libc state, plenty for exploration
static unsigned int next_random(void)
{
  rng ^= rng << 13;
  rng ^= rng >> 17;
  rng ^= rng << 5;
  return rng;
}

void bandit_reset(void)
{
  memset(pulls, 0, sizeof(pulls));
  memset(value, 0, sizeof(value));
  current_arm = 0;
  rng = 2463534242u;
}

int bandit_choose(void)
{
  int arm = 0;
  if ((int)(next_random() % 100) < epsilon_pct)
    arm = (int)(next_random() % NARMS);
  else
    for (int i = 1; i < NARMS; i++)
    {
      // Untried arms first, then best estimated value
      if (pulls[arm] > 0 && (pulls[i] == 0 || value[i] > value[arm])) arm = i;
    }
  current_arm = arm;
  return multiplier[arm];
}

void bandit_reward(bool flapped)
{
  const double r = (flapped ? -1.0 : 1.0) - LENGTH_PENALTY * current_arm;
  pulls[current_arm]++;
  value[current_arm] += (r - value[current_arm]) / pulls[current_arm];
}

int bandit_arm_count(void) { return NARMS; }
int bandit_arm_pulls(int arm) { return pulls[arm]; }
double bandit_arm_value(int arm) { return value[arm]; }
