/*
 * nostr_init() on the secp256k1 backend randomises the secp256k1 context
 * (secp256k1_context_randomize, side-channel protection for signing), so it
 * must draw random bytes and must fail cleanly when that draw fails.
 *
 * OpenSSL builds only: the test replaces OpenSSL's random source to count
 * draws and to make them fail. Test-only, deterministic bytes.
 */
#define OPENSSL_SUPPRESS_DEPRECATED /* RAND_set_rand_method, test-only */
#include "unity.h"
#include <stdio.h>
#include <string.h>
#include <openssl/rand.h>
#include "../include/nostr.h"

/* The shared context pointer in src/key.c (secp256k1_context is a typedef of
 * this struct), so the test can see what other tasks would see mid-init. */
extern struct secp256k1_context_struct *secp256k1_ctx;

static int draws;
static int fail_draws;
static unsigned char next_byte;
static int watch_ctx;            /* record secp256k1_ctx during draws */
static int ctx_published_during_draw;

static int test_bytes(unsigned char *buf, int num)
{
    draws++;
    if (watch_ctx && secp256k1_ctx != NULL) ctx_published_during_draw = 1;
    if (fail_draws) return 0;
    for (int i = 0; i < num; i++) buf[i] = next_byte++;
    return 1;
}

static int test_status(void) { return !fail_draws; }

static const RAND_METHOD test_rand = { NULL, test_bytes, NULL, NULL, test_bytes, test_status };

void setUp(void)
{
    draws = 0;
    fail_draws = 0;
    watch_ctx = 0;
    ctx_published_during_draw = 0;
    TEST_ASSERT_EQUAL_INT(1, RAND_set_rand_method(&test_rand));
}

void tearDown(void)
{
    nostr_cleanup();
    RAND_set_rand_method(NULL); /* back to OpenSSL's own generator */
}

static void test_init_draws_random_bytes_for_the_context(void)
{
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_init());
    TEST_ASSERT_GREATER_OR_EQUAL_INT(1, draws);
}

static void test_init_after_cleanup_randomises_again(void)
{
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_init());
    int after_first = draws;
    nostr_cleanup();
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_init());
    TEST_ASSERT_GREATER_THAN_INT(after_first, draws);
}

static void test_init_fails_cleanly_when_the_random_draw_fails(void)
{
    fail_draws = 1;
    TEST_ASSERT_NOT_EQUAL(NOSTR_OK, nostr_init());

    /* Nothing is left half set up or locked: with a working source, init,
     * signing and verifying succeed. */
    fail_draws = 0;
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_init());
    nostr_keypair keypair;
    nostr_event *event = NULL;
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_keypair_generate(&keypair));
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_create(&event));
    event->kind = 1;
    event->created_at = 1700000000;
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_set_content(event, "init entropy test"));
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_sign(event, &keypair.privkey));
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_verify(event));
    nostr_event_destroy(event);
}

/* nostr_init draws the randomisation seed while it is setting up the context.
 * Signing and verifying read secp256k1_ctx without the init lock, so the
 * context must not be visible to them until it is randomised. */
static void test_context_is_published_only_after_randomisation(void)
{
    TEST_ASSERT_NULL(secp256k1_ctx);
    watch_ctx = 1;
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_init());
    watch_ctx = 0;
    TEST_ASSERT_GREATER_OR_EQUAL_INT(1, draws);
    TEST_ASSERT_FALSE_MESSAGE(ctx_published_during_draw, "secp256k1_ctx was visible before randomisation finished");
    TEST_ASSERT_NOT_NULL(secp256k1_ctx);
}

static void test_failed_init_never_publishes_a_context(void)
{
    fail_draws = 1;
    watch_ctx = 1;
    TEST_ASSERT_NOT_EQUAL(NOSTR_OK, nostr_init());
    watch_ctx = 0;
    TEST_ASSERT_FALSE_MESSAGE(ctx_published_during_draw, "secp256k1_ctx was visible during a failing init");
    TEST_ASSERT_NULL(secp256k1_ctx);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_draws_random_bytes_for_the_context);
    RUN_TEST(test_init_after_cleanup_randomises_again);
    RUN_TEST(test_init_fails_cleanly_when_the_random_draw_fails);
    RUN_TEST(test_context_is_published_only_after_randomisation);
    RUN_TEST(test_failed_init_never_publishes_a_context);
    return UNITY_END();
}
