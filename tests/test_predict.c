#include <check.h>
#include <stdlib.h>
#include <stdbool.h>
#include "../src/predict.h"

char *set_predictive(long long d);
char *set_predict_horizon(long long s);
char *set_predict_model(long long d);
char *set_predict_risk(long long p);
bool predict_check_config(void);
#include <string.h>
#include <stdio.h>

static void setup(void) { predict_reset(); }

START_TEST(test_not_ready_until_enough_samples)
{
  for (int i = 0; i < 5; i++) predict_observe(50.0, 1 + i, 3, 20);
  ck_assert(!predict_ready());
  ck_assert(predict_free_pct(60) > 49.9 && predict_free_pct(60) < 50.1);
}
END_TEST

START_TEST(test_falling_series_forecasts_lower)
{
  for (int i = 0; i < 40; i++) predict_observe(60.0 - i, 1 + i, 3, 20);
  ck_assert(predict_ready());
  ck_assert(predict_slope() < 0.0);
  ck_assert(predict_free_pct(30) < predict_free_pct(0) - 5.0);
}
END_TEST

START_TEST(test_flat_series_has_near_zero_slope)
{
  for (int i = 0; i < 60; i++) predict_observe(40.0, 1 + i, 3, 20);
  ck_assert(predict_slope() > -0.01 && predict_slope() < 0.01);
}
END_TEST

START_TEST(test_forecast_is_clamped)
{
  for (int i = 0; i < 30; i++) predict_observe(30.0 - i, 1 + i, 3, 20);
  ck_assert(predict_free_pct(100000) >= 0.0);
  predict_reset();
  for (int i = 0; i < 30; i++) predict_observe(60.0 + i, 1 + i, 3, 20);
  ck_assert(predict_free_pct(100000) <= 100.0);
}
END_TEST

START_TEST(test_clock_gap_resets_model)
{
  for (int i = 0; i < 30; i++) predict_observe(50.0, 1 + i, 3, 20);
  predict_observe(10.0, 5000, 3, 20);
  ck_assert(!predict_ready());
}
END_TEST

START_TEST(test_same_tick_is_ignored)
{
  predict_observe(50.0, 10, 3, 20);
  predict_observe(10.0, 10, 3, 20);
  ck_assert(predict_free_pct(0) > 49.9);
}
END_TEST

START_TEST(test_config_setters)
{
  ck_assert(predictive_enabled());
  set_predictive(0);
  ck_assert(!predictive_enabled());
  set_predictive(1);
  set_predict_horizon(90);
  ck_assert(predictive_enabled());
  ck_assert_int_eq(predict_horizon_secs(), 90);
}
END_TEST

START_TEST(test_alloc_early_when_trend_crosses_limit)
{
  strcpy(set_predict_model(0), "trend");
  set_predict_horizon(60);
  for (int i = 0; i < 60; i++) predict_observe(60.0 - 0.5 * i, 1 + i, 3, 20);
  ck_assert(predict_alloc_early(20));
  ck_assert(predict_hold_dealloc(60));
}
END_TEST

START_TEST(test_no_alloc_early_when_flat)
{
  strcpy(set_predict_model(0), "trend");
  for (int i = 0; i < 60; i++) predict_observe(50.0, 1 + i, 3, 20);
  ck_assert(!predict_alloc_early(20));
  ck_assert(!predict_hold_dealloc(60));
}
END_TEST

START_TEST(test_seasonal_anticipates_learned_drop)
{
  // Free space is 50% in the first 10-minute slot and 10% in the second.
  // Two passes teach the profile; the trend model alone sees a flat 50%.
  strcpy(set_predict_model(0), "seasonal");
  set_predict_horizon(600);
  time_t t = 1;
  for (int pass = 0; pass < 2; pass++)
    for (int sec = 0; sec < 1200; sec++)
    {
      if (pass == 1 && sec > 300) break;
      predict_observe(sec < 600 ? 50.0 : 10.0, t++, sec, 20);
    }
  ck_assert(predict_alloc_early(20));

  strcpy(set_predict_model(0), "trend");
  ck_assert(!predict_alloc_early(20));
}
END_TEST

START_TEST(test_seasonal_without_profile_behaves_like_trend)
{
  strcpy(set_predict_model(0), "seasonal");
  set_predict_horizon(60);
  for (int i = 0; i < 60; i++) predict_observe(50.0, 1 + i, i, 20);
  ck_assert(!predict_alloc_early(20));
}
END_TEST

START_TEST(test_logistic_separates_falling_from_flat)
{
  strcpy(set_predict_model(0), "logistic");
  set_predict_horizon(10);
  time_t t = 1;
  double risk_falling = 0.0;
  bool early_falling = false;
  for (int rep = 0; rep < 40; rep++)
  {
    for (int i = 0; i < 40; i++)
    {
      predict_observe(60.0 - 1.5 * i, t++, 3, 20);
      if (rep == 39 && i == 35)
      {
        risk_falling = predict_risk();
        early_falling = predict_alloc_early(20);
      }
    }
    for (int i = 0; i < 40; i++) predict_observe(50.0, t++, 3, 20);
  }
  ck_assert(predict_ready());
  ck_assert(risk_falling > predict_risk());
  ck_assert(risk_falling > 0.6);
  ck_assert(early_falling);
  ck_assert(!predict_alloc_early(20));
}
END_TEST

START_TEST(test_logistic_not_ready_before_training)
{
  strcpy(set_predict_model(0), "logistic");
  set_predict_horizon(10);
  for (int i = 0; i < 40; i++) predict_observe(60.0 - 1.5 * i, 1 + i, 3, 20);
  ck_assert(!predict_ready());
  ck_assert(!predict_alloc_early(20));
}
END_TEST

START_TEST(test_model_name_validation)
{
  strcpy(set_predict_model(0), "bogus");
  ck_assert(!predict_check_config());
  strcpy(set_predict_model(0), "logistic");
  ck_assert(predict_check_config());
}
END_TEST

START_TEST(test_risk_threshold_validation)
{
  strcpy(set_predict_model(0), "trend");
  set_predict_risk(0);
  ck_assert(!predict_check_config());
  set_predict_risk(60);
  ck_assert(predict_check_config());
}
END_TEST

int main(void)
{
  Suite *s = suite_create("predict");
  TCase *tc = tcase_create("core");
  tcase_add_checked_fixture(tc, setup, NULL);
  tcase_add_test(tc, test_not_ready_until_enough_samples);
  tcase_add_test(tc, test_falling_series_forecasts_lower);
  tcase_add_test(tc, test_flat_series_has_near_zero_slope);
  tcase_add_test(tc, test_forecast_is_clamped);
  tcase_add_test(tc, test_clock_gap_resets_model);
  tcase_add_test(tc, test_same_tick_is_ignored);
  tcase_add_test(tc, test_config_setters);
  tcase_add_test(tc, test_alloc_early_when_trend_crosses_limit);
  tcase_add_test(tc, test_no_alloc_early_when_flat);
  tcase_add_test(tc, test_seasonal_anticipates_learned_drop);
  tcase_add_test(tc, test_seasonal_without_profile_behaves_like_trend);
  tcase_add_test(tc, test_logistic_separates_falling_from_flat);
  tcase_add_test(tc, test_logistic_not_ready_before_training);
  tcase_add_test(tc, test_model_name_validation);
  tcase_add_test(tc, test_risk_threshold_validation);
  suite_add_tcase(s, tc);
  SRunner *sr = srunner_create(s);
  srunner_run_all(sr, CK_NORMAL);
  int f = srunner_ntests_failed(sr);
  srunner_free(sr);
  return f ? EXIT_FAILURE : EXIT_SUCCESS;
}
