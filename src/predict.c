/*
This file is part of Swapspace.

Swapspace is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.
*/

#include "env.h"

#include <math.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "opts.h"
#include "predict.h"

#define ALPHA 0.3           // Holt level smoothing
#define BETA 0.1            // Holt slope smoothing
#define MIN_SAMPLES 10      // observations before trend forecasts are trusted
#define MAX_GAP_SECS 120    // longer gap (suspend, clock jump) resets the model
#define SLOT_SECS 600       // seasonal profile resolution (10 minutes)
#define SLOTS (86400 / SLOT_SECS)
#define SEASON_ALPHA 0.05   // per-slot profile learning rate
#define SEASON_MIN_HITS 30  // samples a profile slot needs before it counts
#define MAX_HORIZON 600
#define RING (MAX_HORIZON + 2)
#define NFEAT 4
#define LOGIT_LR 0.3
#define LOGIT_MIN_TRAINED 100

enum model { m_trend, m_seasonal, m_logistic };

static bool enabled = true;
static int risk_threshold_pct = 60;
static int horizon = 60;
static char model_name[16] = "trend";

static double level = 0.0;
static double slope = 0.0;
static int samples = 0;
static time_t last_time = 0;

static double profile[SLOTS];
static int profile_hits[SLOTS];
static int cur_secs = 0;  // seconds since local midnight

static struct { time_t t; double x[NFEAT]; } ring[RING];
static int ring_head = 0, ring_len = 0;
static double weights[NFEAT];
static int trained = 0;
static int last_low = 20;  // lower_freelimit seen at the latest observation

static enum model current_model(void)
{
  if (!strcmp(model_name, "seasonal")) return m_seasonal;
  if (!strcmp(model_name, "logistic")) return m_logistic;
  return m_trend;
}

#ifndef NO_CONFIG
char *set_predictive(long long on) { enabled = (on != 0); return NULL; }
char *set_predict_risk(long long pct) { risk_threshold_pct = (int)pct; return NULL; }
char *set_predict_horizon(long long seconds) { horizon = (int)seconds; return NULL; }
char *set_predict_model(long long dummy) { (void)dummy; return model_name; }

bool predict_check_config(void)
{
  CHECK_CONFIG_ERR(strcmp(model_name, "trend") && strcmp(model_name, "seasonal")
      && strcmp(model_name, "logistic"));
  CHECK_CONFIG_ERR(risk_threshold_pct < 1 || risk_threshold_pct > 99);
  CHECK_CONFIG_ERR(horizon < 1 || horizon > MAX_HORIZON);
  return true;
}
#endif

bool predictive_enabled(void) { return enabled; }
int predict_horizon_secs(void) { return horizon; }

void predict_reset(void)
{
  level = slope = 0.0;
  samples = 0;
  last_time = 0;
  ring_head = ring_len = 0;
}

static double sigmoid(double z) { return 1.0 / (1.0 + exp(-z)); }

static void features(double x[NFEAT])
{
  double s = slope * horizon / 100.0;
  if (s > 1.0) s = 1.0;
  if (s < -1.0) s = -1.0;
  x[0] = 1.0;
  x[1] = level / 100.0;
  x[2] = s;
  // Distance of the linear forecast from the lower limit, in units of 20 points
  x[3] = (level + slope * horizon - last_low) / 20.0;
}

static double score(const double x[NFEAT])
{
  double z = 0.0;
  for (int i = 0; i < NFEAT; i++) z += weights[i] * x[i];
  return sigmoid(z);
}

static void train_logistic(double free_pct, time_t now, int low_limit)
{
  double x[NFEAT];
  features(x);
  ring[(ring_head + ring_len) % RING].t = now;
  memcpy(ring[(ring_head + ring_len) % RING].x, x, sizeof(x));
  if (ring_len < RING) ring_len++; else ring_head = (ring_head + 1) % RING;

  // Label each stored sample once its forecast horizon has elapsed
  const double label = (free_pct < low_limit) ? 1.0 : 0.0;
  while (ring_len > 0 && ring[ring_head].t <= now - horizon)
  {
    const double err = label - score(ring[ring_head].x);
    for (int i = 0; i < NFEAT; i++) weights[i] += LOGIT_LR * err * ring[ring_head].x[i];
    if (trained < INT_MAX) trained++;
    ring_head = (ring_head + 1) % RING;
    ring_len--;
  }
}

void predict_observe(double free_pct, time_t now, int secs_of_day, int low_limit)
{
  if (secs_of_day < 0 || secs_of_day >= 86400) secs_of_day = 0;
  last_low = low_limit;

  if (samples == 0)
  {
    level = free_pct;
    slope = 0.0;
    samples = 1;
    last_time = now;
    cur_secs = secs_of_day;
    return;
  }

  const time_t dt = now - last_time;
  if (dt <= 0) return;  // several calls in one tick: keep the first
  if (dt > MAX_GAP_SECS)
  {
    predict_reset();
    predict_observe(free_pct, now, secs_of_day, low_limit);
    return;
  }

  const double prev = level;
  level = ALPHA * free_pct + (1.0 - ALPHA) * (prev + slope * dt);
  slope = BETA * ((level - prev) / dt) + (1.0 - BETA) * slope;
  last_time = now;
  cur_secs = secs_of_day;
  if (samples < MIN_SAMPLES) samples++;

  // Time-of-day profile: seed with the first observation, then smooth
  const int slot = secs_of_day / SLOT_SECS;
  if (profile_hits[slot] == 0) profile[slot] = free_pct;
  else profile[slot] += SEASON_ALPHA * (free_pct - profile[slot]);
  if (profile_hits[slot] < INT_MAX) profile_hits[slot]++;

  if (current_model() == m_logistic) train_logistic(free_pct, now, low_limit);
}

static double clamp_pct(double p) { return p < 0.0 ? 0.0 : (p > 100.0 ? 100.0 : p); }

bool predict_ready(void)
{
  if (samples < MIN_SAMPLES) return false;
  switch (current_model())
  {
  case m_logistic: return trained >= LOGIT_MIN_TRAINED;
  case m_seasonal: return true;  // falls back to trend until the profile fills
  default: return true;
  }
}

double predict_slope(void) { return slope; }

double predict_free_pct(int secs)
{
  if (samples < MIN_SAMPLES || secs <= 0) return level;
  return clamp_pct(level + slope * secs);
}

double predict_risk(void)
{
  double x[NFEAT];
  features(x);
  return score(x);
}

/// Profile value at `secs` of the day, interpolated between slot centres
static bool profile_at(int secs, double *out)
{
  double p = (double)secs / SLOT_SECS - 0.5;
  if (p < 0.0) p += SLOTS;
  const int i0 = (int)p;
  const int i1 = (i0 + 1) % SLOTS;
  const double frac = p - i0;
  if (profile_hits[i0] < SEASON_MIN_HITS) return false;
  if (frac > 1e-9 && profile_hits[i1] < SEASON_MIN_HITS) return false;
  *out = profile[i0] * (1.0 - frac) + profile[i1] * frac;
  return true;
}

/// Expected profile change between now and `horizon` seconds ahead, if known
static bool seasonal_delta(double *delta)
{
  double now_v, ahead_v;
  if (!profile_at(cur_secs, &now_v) ||
      !profile_at((cur_secs + horizon) % 86400, &ahead_v))
    return false;
  *delta = ahead_v - now_v;
  return true;
}

/// Forecast under the selected non-logistic model
static double forecast(void)
{
  double f = predict_free_pct(horizon);
  double d;
  if (current_model() == m_seasonal && seasonal_delta(&d))
    f = clamp_pct(level + d + (slope < 0.0 ? slope * horizon : 0.0));
  return f;
}

bool predict_alloc_early(int low_limit)
{
  if (!predict_ready()) return false;
  if (current_model() == m_logistic) return predict_risk() > risk_threshold_pct / 100.0;
  const bool shrinking = slope < 0.0 || current_model() == m_seasonal;
  return shrinking && forecast() < low_limit;
}

bool predict_hold_dealloc(int upper_limit)
{
  if (!predict_ready()) return false;
  if (current_model() == m_logistic) return predict_risk() > risk_threshold_pct / 100.0;
  return forecast() < level && forecast() <= upper_limit;
}
