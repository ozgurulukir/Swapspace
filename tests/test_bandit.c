#include <check.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "../src/bandit.h"

static void setup(void) { bandit_reset(); }

START_TEST(test_choose_returns_known_multiplier)
{
  for (int i = 0; i < 50; i++)
  {
    int m = bandit_choose();
    ck_assert(m == 100 || m == 150 || m == 200 || m == 300);
    bandit_reward(false);
  }
}
END_TEST

START_TEST(test_reward_updates_pulls_and_value)
{
  bandit_choose();
  bandit_reward(true);
  int total = 0;
  for (int a = 0; a < bandit_arm_count(); a++) total += bandit_arm_pulls(a);
  ck_assert_int_eq(total, 1);
}
END_TEST

START_TEST(test_prefers_arm_that_avoids_flapping)
{
  // Only the 200% arm (index 2) and 300% arm settle; shorter ones flap.
  for (int i = 0; i < 400; i++)
  {
    int m = bandit_choose();
    bandit_reward(m < 200);
  }
  int best = 0;
  for (int a = 1; a < bandit_arm_count(); a++)
    if (bandit_arm_value(a) > bandit_arm_value(best)) best = a;
  ck_assert_int_eq(best, 2);
  ck_assert(bandit_arm_pulls(2) > bandit_arm_pulls(0));
}
END_TEST

START_TEST(test_policy_validation)
{
  ck_assert(!bandit_enabled());
  strcpy(set_cooldown_policy(0), "nope");
  ck_assert(!bandit_check_config());
  strcpy(set_cooldown_policy(0), "bandit");
  ck_assert(bandit_check_config());
  ck_assert(bandit_enabled());
}
END_TEST

START_TEST(test_epsilon_validation)
{
  strcpy(set_cooldown_policy(0), "bandit");
  set_bandit_epsilon(80);
  ck_assert(!bandit_check_config());
  set_bandit_epsilon(10);
  ck_assert(bandit_check_config());
}
END_TEST

int main(void)
{
  Suite *s = suite_create("bandit");
  TCase *tc = tcase_create("core");
  tcase_add_checked_fixture(tc, setup, NULL);
  tcase_add_test(tc, test_choose_returns_known_multiplier);
  tcase_add_test(tc, test_reward_updates_pulls_and_value);
  tcase_add_test(tc, test_prefers_arm_that_avoids_flapping);
  tcase_add_test(tc, test_policy_validation);
  tcase_add_test(tc, test_epsilon_validation);
  suite_add_tcase(s, tc);
  SRunner *sr = srunner_create(s);
  srunner_run_all(sr, CK_NORMAL);
  int f = srunner_ntests_failed(sr);
  srunner_free(sr);
  return f ? EXIT_FAILURE : EXIT_SUCCESS;
}
