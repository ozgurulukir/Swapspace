/*
This file is part of Swapspace.

Copyright (C) 2005,2006, Software Industry Industry Promotion Agency (SIPA)
Copyright (C) 2010, Jeroen T. Vermeulen
Written by Jeroen T. Vermeulen.

Swapspace is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

Swapspace is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with swapspace; if not, write to the Free Software
Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA
*/

#include "env.h"

#include <stdio.h>

#include "log.h"
#include "main.h"
#include "bandit.h"
#include "memory.h"
#include "state.h"
#include "support.h"
#include "swaps.h"

/* The allocation/deallocation algorithm is driven by a state machine.
 */

/* TODO: Adaptive cooldown_time?
 * Extend cooldown time if a swapfile is allocated shortly after deallocation in
 * "overfed" state (say, within another timeout period), or if one is
 * deallocated shortly (say, at most two timeout periods) after having been
 * allocated.
 * Reduce cooldown time if "hungry" and/or "overfed" states consistently timeout
 * too soon (say, X times in the first half of the timeout period but never in
 * the second)
 */

/// Minimum cooldown time before returning to "steady state" allocation policy
static time_t cooldown_time = 600;
static time_t cooldown_max = 1200;
static time_t adaptive_cd = 600;

static time_t timer = 0;

static time_t last_alloc_tick = 0;
static time_t last_dealloc_tick = 0;
static int thrash_count = 0;

static void adaptive_cooldown_update(bool did_alloc, bool did_dealloc)
{
  if (did_alloc) last_alloc_tick = runclock;
  if (did_dealloc) last_dealloc_tick = runclock;

  if (last_alloc_tick > 0 && last_dealloc_tick > 0)
  {
    time_t gap = last_alloc_tick > last_dealloc_tick
        ? last_alloc_tick - last_dealloc_tick
        : last_dealloc_tick - last_alloc_tick;

    if (bandit_enabled())
    {
      const bool flapped = gap < adaptive_cd;
      thrash_count = flapped ? thrash_count + 1 : 0;
      bandit_reward(flapped);
      adaptive_cd = cooldown_time * bandit_choose() / 100;
      if (adaptive_cd > cooldown_max) adaptive_cd = cooldown_max;
      if (adaptive_cd < cooldown_time) adaptive_cd = cooldown_time;
      return;
    }

    if (gap < adaptive_cd)
    {
      thrash_count++;
      adaptive_cd = adaptive_cd * 3 / 2;
      if (adaptive_cd > cooldown_max) adaptive_cd = cooldown_max;
    }
    else
    {
      thrash_count = 0;
    }
  }

  if (thrash_count == 0 && adaptive_cd > cooldown_time)
  {
    adaptive_cd = adaptive_cd * 2 / 3;
    if (adaptive_cd < cooldown_time) adaptive_cd = cooldown_time;
  }
}

static inline void timer_reset(void) { timer = adaptive_cd; }
static inline void timer_tick(void) { --timer; }
static inline bool timer_timeout(void) { return timer <= 0; }

#ifndef NO_CONFIG
char *set_cooldown(long long duration)
{
  cooldown_time = (time_t)duration;
  adaptive_cd = cooldown_time;
  if (cooldown_time > cooldown_max) cooldown_max = cooldown_time;
  timer_reset();
  return NULL;
}
#endif


/// State machine describing transitions in allocation policy
enum State
{
  st_diet,	// Ran into disk limit; don't allocate
  st_hungry,	// Want more, or at least don't consider deallocation
  st_steady,	// Entirely neutral
  st_overfed	// Waiting to see if it's okay to deallocate
};

static const char *Statenames[] =
{
  "diet",
  "hungry",
  "steady",
  "overfed"
};


static enum State the_state = st_hungry;
static bool need_diet = false;
static memsize_t oldreqbytes = 0;
static int diet_fail_count = 0;
#define DIET_BACKOFF_MAX 64

void request_diet(void) { need_diet = true; }

static void state_to(enum State s)
{
#ifndef NO_CONFIG
  if (verbose) logm(LOG_DEBUG,"%s -> %s",Statenames[the_state],Statenames[s]);
#endif
  the_state = s;
  timer_reset();
}


void handle_requirements(void)
{
  if (unlikely(need_diet))
  {
    need_diet = false;
    state_to(st_diet);
    return;
  }

  /* Sample thrashing for this tick, but do not act on it yet.
   * Regression note (47b67bb/7469e37): thrashing used to be checked here,
   * before memory_target(), and parked the daemon in st_diet for a whole
   * adaptive cooldown (up to 1200s).  Under memory pressure pswpin rises
   * precisely when more swap is needed, so allocation stayed suppressed
   * exactly when apps needed it and the OOM killer struck instead.
   * Thrashing is a symptom of too little swap, not a reason to withhold
   * it: urgent allocation below therefore takes precedence.  The gate
   * only suppresses deallocation/state transitions for this tick.
   * st_diet remains reserved for genuine allocation failure (alloc_swapfile
   * -> request_diet) and explicit diet requests.
   */
  const bool thrashing = unlikely(check_thrashing());

  const memsize_t reqbytes = memory_target();
  if (unlikely(reqbytes == MEMSIZE_ERROR)) return;
#ifndef NO_CONFIG
  if (verbose && reqbytes != oldreqbytes)
	  logm(LOG_DEBUG,"Required Bytes: %lld", reqbytes);
#endif
  timer_tick();

  // Allocation: need more memory and not in diet state.
  // Checked before the thrashing gate so pressure always allocates promptly.
  if (unlikely(reqbytes > 0) && likely(the_state != st_diet))
  {
    if (likely(alloc_swapfile(reqbytes)))
    {
      adaptive_cooldown_update(true, false);
      state_to(st_hungry);
    }
    oldreqbytes = reqbytes;
    return;
  }

  // Thrashing: don't shrink swap or change state this tick, but don't
  // enter st_diet either (see above) -- allocation resumes next tick
  // as soon as memory_target() asks for it, timer is not reset.
  if (unlikely(thrashing))
  {
#ifndef NO_CONFIG
    if (verbose) logm(LOG_NOTICE, "Thrashing detected, halting deallocation");
#endif
    oldreqbytes = reqbytes;
    return;
  }

  // Timeout: timer expired, handle state transition
  if (unlikely(timer_timeout()))
  {
#ifndef NO_CONFIG
    if (verbose) logm(LOG_DEBUG,"Timeout");
#endif
    if (unlikely(the_state == st_overfed))
    {
      adaptive_cooldown_update(false, true);
      free_swapfile(-reqbytes);
    }
    state_to(st_steady);
    oldreqbytes = reqbytes;
    return;
  }

  // Per-state logic
  switch (the_state)
  {
  case st_diet:
    if (unlikely(reqbytes < 0))
    {
      free_swapfile(-reqbytes);
      diet_fail_count = 0;
    }
    else if (reqbytes > 0)
    {
      if (diet_fail_count < DIET_BACKOFF_MAX) diet_fail_count++;
    }
    break;
  case st_hungry:
    break;
  case st_steady:
    if (unlikely(reqbytes < 0)) state_to(st_overfed);
    break;
  case st_overfed:
    if (unlikely(reqbytes >= 0)) state_to(st_steady);
    break;
  }
  oldreqbytes = reqbytes;
}


void dump_state(void)
{
  logm(LOG_INFO, "state: %s", Statenames[the_state]);
  if (timer > 0) logm(LOG_INFO, "timer: %ld", (long)timer);
  if (adaptive_cd != cooldown_time)
    logm(LOG_INFO, "adaptive cooldown: %ld (base: %ld)", (long)adaptive_cd, (long)cooldown_time);
  if (thrash_count > 0)
    logm(LOG_INFO, "thrash count: %d", thrash_count);
  if (diet_fail_count > 0)
    logm(LOG_INFO, "diet fail count: %d", diet_fail_count);
}
