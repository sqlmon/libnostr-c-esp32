/*
 * On-target smoke test.
 *
 * Built by CI and, under QEMU, actually run. That distinction is the point: the
 * mbedTLS RNG path is compiled only for ESP targets, and until this ran it had
 * never executed anywhere. Three defects reached main through that gap, and
 * each has a case here:
 *
 *   - a self-deadlock, where nostr_init() held its context lock and the RNG
 *     took the same non-recursive lock
 *   - an unsynchronised mbedtls_ctr_drbg_random() draw, whose internal mutex
 *     compiles out because ESP-IDF leaves MBEDTLS_THREADING_C off
 *   - a >1024-byte regression, since mbedtls_ctr_drbg_random() refuses more
 *     than MBEDTLS_CTR_DRBG_MAX_REQUEST and does not split internally
 *
 * The host suite covers the same logic against mbedTLS 2.x. This covers the 3.x
 * ESP-IDF actually ships, on the FreeRTOS scheduler the race needs.
 *
 * Each check is a Unity test (the Unity bundled with ESP-IDF), so failures are
 * counted and summarised. The tests run in order and later ones use the state
 * earlier ones leave behind, as the checks did before.
 *
 * The result is one line. CI greps for it, so a silent hang or a crash is a
 * failure rather than a pass.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "nostr.h"
#include "unity.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#define DRAW_TASKS 4
#define DRAWS_PER_TASK 16
#define DRAW_LEN 32

static uint8_t g_draws[DRAW_TASKS][DRAWS_PER_TASK][DRAW_LEN];
static int g_task_failures[DRAW_TASKS];
static SemaphoreHandle_t g_done;
static int g_started;
static uint8_t g_big[4096];

void setUp(void) {}
void tearDown(void) {}

static int all_zero(const uint8_t *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (b[i]) return 0;
    }
    return 1;
}

static void draw_task(void *arg) {
    int t = (int)(intptr_t)arg;
    for (int i = 0; i < DRAWS_PER_TASK; i++) {
        if (nostr_random_bytes(g_draws[t][i], DRAW_LEN) != 1) {
            g_task_failures[t]++;
        }
    }
    xSemaphoreGive(g_done);
    vTaskDelete(NULL);
}

/* Stack measurements (M3 step 7). Each case runs in a roomy task so it cannot
 * overflow, prints the most stack it used, and fails cleanly if less than 1 KB
 * stays free. Both run straight after test_nostr_init, before any other draw in
 * app_main, so the first case is the first random draw after init: on the
 * secp256k1 backend nostr_init() seeds the RNG, so this draw should not pay the
 * seeding cost (about 500 bytes, README "ESP-IDF stack requirement"). */
#define MEASURE_TASK_STACK 8192
#define MEASURE_MIN_FREE 1024

typedef int (*measured_fn)(void);
static SemaphoreHandle_t g_measure_done;
static measured_fn g_measure_fn;
static volatile int g_measure_rc;
static volatile UBaseType_t g_measure_free_min;

static void measure_task(void *arg) {
    (void)arg;
    g_measure_rc = g_measure_fn();
    g_measure_free_min = uxTaskGetStackHighWaterMark(NULL); /* bytes on ESP-IDF */
    xSemaphoreGive(g_measure_done);
    vTaskDelete(NULL);
}

static void run_measured_in(const char *label, measured_fn fn, uint32_t stack) {
    g_measure_fn = fn;
    g_measure_rc = -1;
    g_measure_done = xSemaphoreCreateBinary();
    TEST_ASSERT_NOT_NULL(g_measure_done);
    TEST_ASSERT_EQUAL_INT(pdPASS, xTaskCreate(measure_task, "measure", stack, NULL, 5, NULL));
    TEST_ASSERT_EQUAL_INT(pdTRUE, xSemaphoreTake(g_measure_done, pdMS_TO_TICKS(10000)));
    vSemaphoreDelete(g_measure_done);
    printf("STACK %s: used %u of %u bytes\n", label,
           (unsigned)(stack - g_measure_free_min), (unsigned)stack);
    TEST_ASSERT_EQUAL_INT(1, g_measure_rc);
    TEST_ASSERT_GREATER_OR_EQUAL_UINT(MEASURE_MIN_FREE, g_measure_free_min);
}

static void run_measured(const char *label, measured_fn fn) {
    run_measured_in(label, fn, MEASURE_TASK_STACK);
}

/* Deadlock case: nostr_init() seeds through the same path the RNG uses. A
 * regression here hangs rather than fails, which is why CI bounds the run.
 * It runs in a measured task, so its own stack is reported too (on the
 * secp256k1 backend it seeds the RNG and randomises the secp256k1 context). */
static int init_once(void) {
    return nostr_init() == NOSTR_OK;
}

static void test_nostr_init(void) {
    size_t before = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
    run_measured("nostr_init", init_once);
    /* The measuring task deleted itself; its stack is freed by the idle task. */
    vTaskDelay(pdMS_TO_TICKS(10));
    size_t after = heap_caps_get_free_size(MALLOC_CAP_DEFAULT);
    printf("HEAP nostr_init: free before %u, after %u, used %d bytes\n",
           (unsigned)before, (unsigned)after, (int)before - (int)after);
}

static int first_draw(void) {
    uint8_t buf[32];
    return nostr_random_bytes(buf, sizeof(buf)) == 1;
}

static int sign_and_verify(void) {
    static const char privkey_hex[] =
        "b7e151628aed2a6abf7158809cf4f3c762e7160f38b4da56a784d9045190cfef"; /* BIP-340 row 1 */
    nostr_keypair kp;
    nostr_event *ev = NULL;
    int created = 0;
    int ok = 0;
    nostr_keypair_init(&kp);
    /* nostr_event_create can leave ev pointing at freed memory when it fails
     * (UPSTREAM.md #13), so destroy only an event that was created. */
    if (nostr_keypair_from_private_hex(&kp, privkey_hex) == NOSTR_OK &&
        (created = (nostr_event_create(&ev) == NOSTR_OK)) &&
        nostr_event_set_content(ev, "measured") == NOSTR_OK) {
        ev->kind = 1;
        ev->created_at = 1700000000;
        ok = nostr_event_sign(ev, &kp.privkey) == NOSTR_OK &&
             nostr_event_verify(ev) == NOSTR_OK;
    }
    if (created) nostr_event_destroy(ev);
    nostr_keypair_destroy(&kp);
    return ok;
}

/* Separate steps (M3 step 9): the key and event are prepared outside the
 * measured task, so each task does one thing only. */
static const char g_fixed_privkey_hex[] =
    "b7e151628aed2a6abf7158809cf4f3c762e7160f38b4da56a784d9045190cfef"; /* BIP-340 row 1 */
static nostr_keypair g_fixed_kp;
static nostr_event *g_fixed_ev;

static int key_generation(void) {
    nostr_keypair kp;
    nostr_keypair_init(&kp);
    int ok = nostr_keypair_generate(&kp) == NOSTR_OK;
    nostr_keypair_destroy(&kp);
    return ok;
}

static int sign_only(void) {
    return nostr_event_sign(g_fixed_ev, &g_fixed_kp.privkey) == NOSTR_OK;
}

static int verify_only(void) {
    return nostr_event_verify(g_fixed_ev) == NOSTR_OK;
}

static void test_stack_of_the_first_draw_after_init(void) {
    run_measured("first draw after init", first_draw);
}

static void test_stack_of_key_generation(void) {
    run_measured("key generation", key_generation);
}

static void test_stack_of_signing(void) {
    nostr_keypair_init(&g_fixed_kp);
    TEST_ASSERT_EQUAL_INT(NOSTR_OK, nostr_keypair_from_private_hex(&g_fixed_kp, g_fixed_privkey_hex));
    /* Set g_fixed_ev only after a successful create (UPSTREAM.md #13). */
    nostr_event *ev = NULL;
    TEST_ASSERT_EQUAL_INT(NOSTR_OK, nostr_event_create(&ev));
    g_fixed_ev = ev;
    g_fixed_ev->kind = 1;
    g_fixed_ev->created_at = 1700000000;
    TEST_ASSERT_EQUAL_INT(NOSTR_OK, nostr_event_set_content(g_fixed_ev, "measured"));
    run_measured("signing only", sign_only);
}

static void test_stack_of_verifying(void) {
    TEST_ASSERT_NOT_NULL(g_fixed_ev);
    run_measured("verifying only", verify_only);
    nostr_event_destroy(g_fixed_ev);
    g_fixed_ev = NULL;
    nostr_keypair_destroy(&g_fixed_kp);
}

static void test_stack_of_sign_and_verify(void) {
    run_measured("sign and verify", sign_and_verify);
}

/* Same work in a bigger task: if the figure above were a measuring artefact
 * (for example a fixed-size buffer), it would change with the task size. */
static void test_stack_of_sign_and_verify_in_a_12kb_task(void) {
    run_measured_in("sign and verify (12 KB task)", sign_and_verify, 12288);
}

static void test_draw_after_init_does_not_deadlock_and_fills_the_buffer(void) {
    uint8_t buf[DRAW_LEN];
    memset(buf, 0, sizeof(buf));
    TEST_ASSERT_EQUAL_INT(1, nostr_random_bytes(buf, sizeof(buf)));
    TEST_ASSERT_FALSE_MESSAGE(all_zero(buf, sizeof(buf)), "buffer is all zeros");
}

/* Chunking case: one request past MBEDTLS_CTR_DRBG_MAX_REQUEST. An
 * unchunked implementation fails here while passing every 32-byte draw. */
static void test_draw_of_4096_bytes_succeeds(void) {
    memset(g_big, 0, sizeof(g_big));
    TEST_ASSERT_EQUAL_INT(1, nostr_random_bytes(g_big, sizeof(g_big)));
}

static void test_bytes_past_the_1024_byte_drbg_limit_are_filled(void) {
    TEST_ASSERT_FALSE(all_zero(g_big + 1024, sizeof(g_big) - 1024));
}

/* Race case: concurrent draws on a dual-core part. Without an external lock
 * two tasks can be handed the same AES-CTR block, so duplicates are the
 * observable symptom. */
static void test_semaphore_created(void) {
    memset(g_draws, 0, sizeof(g_draws));
    memset(g_task_failures, 0, sizeof(g_task_failures));
    g_done = xSemaphoreCreateCounting(DRAW_TASKS, 0);
    TEST_ASSERT_NOT_NULL(g_done);
}

static void test_all_draw_tasks_were_created(void) {
    g_started = 0;
    /* The tasks give this semaphore when they finish. */
    TEST_ASSERT_NOT_NULL_MESSAGE(g_done, "no semaphore to report on");
    for (int t = 0; t < DRAW_TASKS; t++) {
        /* 4096 is generous on purpose: ctr_drbg_reseed_internal puts a
         * 384-byte seed buffer on the caller's stack, plus the entropy gather. */
        if (xTaskCreate(draw_task, "draw", 4096, (void *)(intptr_t)t, 5, NULL) == pdPASS) {
            g_started++;
        }
    }
    /* Unchecked, a failed create meant one fewer xSemaphoreGive and a
     * portMAX_DELAY wait that never returns: a CI timeout with no message,
     * which is the failure mode this whole file exists to avoid. */
    TEST_ASSERT_EQUAL_INT(DRAW_TASKS, g_started);
}

static void test_every_draw_task_finished_within_the_timeout(void) {
    int joined = 0;
    for (int t = 0; t < g_started; t++) {
        /* Bounded rather than portMAX_DELAY, so a task that hangs reports a
         * missing result instead of stalling the run to the job timeout. */
        if (xSemaphoreTake(g_done, pdMS_TO_TICKS(10000)) == pdTRUE) {
            joined++;
        }
    }
    TEST_ASSERT_EQUAL_INT(g_started, joined);
}

static void test_every_concurrent_draw_reported_success(void) {
    int draw_errors = 0;
    for (int t = 0; t < DRAW_TASKS; t++) draw_errors += g_task_failures[t];
    TEST_ASSERT_EQUAL_INT(0, draw_errors);
}

static void test_no_concurrent_draw_returned_all_zeros(void) {
    const int total = DRAW_TASKS * DRAWS_PER_TASK;
    const uint8_t *flat = (const uint8_t *)g_draws;
    int zero = 0;
    for (int i = 0; i < total; i++) {
        if (all_zero(flat + (size_t)i * DRAW_LEN, DRAW_LEN)) zero++;
    }
    TEST_ASSERT_EQUAL_INT(0, zero);
}

static void test_no_two_concurrent_draws_returned_identical_bytes(void) {
    const int total = DRAW_TASKS * DRAWS_PER_TASK;
    const uint8_t *flat = (const uint8_t *)g_draws;
    int dup = 0;
    for (int i = 0; i < total; i++) {
        for (int j = i + 1; j < total; j++) {
            if (memcmp(flat + (size_t)i * DRAW_LEN,
                       flat + (size_t)j * DRAW_LEN, DRAW_LEN) == 0) dup++;
        }
    }
    TEST_ASSERT_EQUAL_INT(0, dup);
}

/* M3: the same BIP-340 vector and known-event tests the Mac runs, compiled from
 * tests/test_bip340.c and tests/test_known_event.c (see main/CMakeLists.txt). */
void run_bip340_tests(void);
void run_known_event_tests(void);

/* The public API the RNG feeds. */
static void test_nostr_keypair_generate(void) {
    nostr_keypair kp;
    int rc = nostr_keypair_generate(&kp);
    nostr_keypair_destroy(&kp);
    TEST_ASSERT_EQUAL_INT(NOSTR_OK, rc);
}

void app_main(void) {
    printf("SMOKE-BEGIN\n");

    UNITY_BEGIN();
    RUN_TEST(test_nostr_init);
    RUN_TEST(test_stack_of_the_first_draw_after_init);
    RUN_TEST(test_stack_of_key_generation);
    RUN_TEST(test_stack_of_signing);
    RUN_TEST(test_stack_of_verifying);
    RUN_TEST(test_stack_of_sign_and_verify);
    RUN_TEST(test_stack_of_sign_and_verify_in_a_12kb_task);
    RUN_TEST(test_draw_after_init_does_not_deadlock_and_fills_the_buffer);
    RUN_TEST(test_draw_of_4096_bytes_succeeds);
    RUN_TEST(test_bytes_past_the_1024_byte_drbg_limit_are_filled);
    RUN_TEST(test_semaphore_created);
    RUN_TEST(test_all_draw_tasks_were_created);
    RUN_TEST(test_every_draw_task_finished_within_the_timeout);
    RUN_TEST(test_every_concurrent_draw_reported_success);
    RUN_TEST(test_no_concurrent_draw_returned_all_zeros);
    RUN_TEST(test_no_two_concurrent_draws_returned_identical_bytes);
    RUN_TEST(test_nostr_keypair_generate);
    run_bip340_tests();
    run_known_event_tests();
    int failures = UNITY_END();

    if (failures == 0) {
        printf("SMOKE-PASS\n");
    } else {
        printf("SMOKE-FAIL-TOTAL %d\n", failures);
    }
}
