/*
 * Keys, signing and verifying through the public functions only, so the same
 * checks run with either crypto backend (secp256k1 or noscrypt).
 *
 * Public keys come from the official BIP-340 vectors (vectors/bip340, pinned by
 * commit, BSD-2-Clause; see vectors/bip340/NOTICE.md). The known event was
 * made by nostr-tools, an independent implementation (vectors/nostr-event).
 */
#include "unity.h"
#include <stdio.h>
#include <string.h>
#include "../include/nostr.h"
#include "vectors/bip340/bip340_vectors.h"
#include "vectors/nostr-event/known_event.h"

#ifndef TEST_RUNNER_INCLUDED
void setUp(void) {}
void tearDown(void) {}
#endif

static void hex_to_bytes_or_fail(const char *hex, uint8_t *out, size_t out_len)
{
    TEST_ASSERT_EQUAL_size_t(out_len * 2, strlen(hex));
    for (size_t i = 0; i < out_len; i++) {
        unsigned int byte;
        TEST_ASSERT_EQUAL_INT(1, sscanf(hex + 2 * i, "%2x", &byte));
        out[i] = (uint8_t)byte;
    }
}

#ifdef HAVE_CJSON
static nostr_event *parsed_known_event(void)
{
    nostr_event *event = NULL;
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_from_json(KNOWN_EVENT_JSON, &event));
    TEST_ASSERT_NOT_NULL(event);
    return event;
}
#endif

/* libnostr-c must read nostr-tools' event exactly and compute the same id from
 * its own serialization (line break, quote, backslash, tab, é, an emoji and a
 * control character in the content; a quote and é in a tag). */
static void test_nostr_tools_event_has_the_same_id(void)
{
#ifdef HAVE_CJSON
    nostr_event *event = parsed_known_event();
    uint8_t expected_id[32], expected_pubkey[32], expected_sig[64];
    hex_to_bytes_or_fail(KNOWN_EVENT_ID, expected_id, 32);
    hex_to_bytes_or_fail(KNOWN_EVENT_PUBKEY, expected_pubkey, 32);
    hex_to_bytes_or_fail(KNOWN_EVENT_SIG, expected_sig, 64);
    TEST_ASSERT_EQUAL_STRING(KNOWN_EVENT_CONTENT, event->content);
    TEST_ASSERT_EQUAL_size_t(3, event->tags_count);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected_pubkey, event->pubkey.data, 32);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected_sig, event->sig, 64);

    memset(event->id, 0, sizeof(event->id));
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_compute_id(event));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected_id, event->id, 32);
    nostr_event_destroy(event);
#else
    TEST_IGNORE_MESSAGE("nostr_event_from_json needs cJSON");
#endif
}

static void test_nostr_tools_event_verifies(void)
{
#ifdef HAVE_CJSON
    nostr_event *event = parsed_known_event();
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_verify(event));
    nostr_event_destroy(event);
#else
    TEST_IGNORE_MESSAGE("nostr_event_from_json needs cJSON");
#endif
}

static void test_nostr_tools_event_with_one_changed_character_is_rejected(void)
{
#ifdef HAVE_CJSON
    nostr_event *event = parsed_known_event();
    char *e_acute = strstr(event->content, "\303\251");
    TEST_ASSERT_NOT_NULL(e_acute);
    e_acute[1] = (char)0xa8; /* é -> è */
    TEST_ASSERT_EQUAL(NOSTR_ERR_INVALID_EVENT, nostr_event_verify(event));
    nostr_event_destroy(event);
#else
    TEST_IGNORE_MESSAGE("nostr_event_from_json needs cJSON");
#endif
}

static nostr_event *signed_event(nostr_keypair *keypair)
{
    nostr_event *event = NULL;
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_keypair_generate(keypair));
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_create(&event));
    event->kind = 1;
    event->created_at = 1700000000;
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_set_content(event, "M3 known-event test"));
    const char *tag[] = { "t", "m3" };
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_add_tag(event, tag, 2));
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_sign(event, &keypair->privkey));
    return event;
}

/* BIP-340 rows 0-3 have 32-byte secret keys whose x-only public keys are given. */
static void test_bip340_secret_keys_give_the_official_public_keys(void)
{
    int checked = 0;
    for (size_t i = 0; i < BIP340_VECTOR_COUNT; i++) {
        const bip340_vector *v = &bip340_vectors[i];
        if (!v->can_sign || v->msg_len != 32) continue;
        nostr_privkey privkey;
        nostr_keypair keypair;
        char label[32];
        snprintf(label, sizeof(label), "BIP-340 row %d", v->index);
        memcpy(privkey.data, v->seckey, sizeof(privkey.data));
        TEST_ASSERT_EQUAL_MESSAGE(NOSTR_OK, nostr_keypair_from_private_key(&keypair, &privkey), label);
        TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(v->pubkey, keypair.pubkey.data, 32, label);
        checked++;
    }
    TEST_ASSERT_EQUAL_INT(4, checked);
}

static void test_fresh_key_signs_and_verifies(void)
{
    nostr_keypair keypair;
    nostr_event *event = signed_event(&keypair);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(keypair.pubkey.data, event->pubkey.data, 32);
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_verify(event));
    nostr_event_destroy(event);
}

static void test_changed_content_is_rejected(void)
{
    nostr_keypair keypair;
    nostr_event *event = signed_event(&keypair);
    TEST_ASSERT_EQUAL(NOSTR_OK, nostr_event_set_content(event, "M3 known-event test, changed"));
    TEST_ASSERT_EQUAL(NOSTR_ERR_INVALID_EVENT, nostr_event_verify(event));
    nostr_event_destroy(event);
}

static void test_flipped_signature_bit_is_rejected(void)
{
    nostr_keypair keypair;
    nostr_event *event = signed_event(&keypair);
    event->sig[10] ^= 0x01;
    TEST_ASSERT_EQUAL(NOSTR_ERR_INVALID_SIGNATURE, nostr_event_verify(event));
    nostr_event_destroy(event);
}

/* The reported backend must match what was compiled in. */
static void test_backend_label_matches_the_build(void)
{
    const char *info = nostr_feature_crypto_backend_info();
    TEST_ASSERT_NOT_NULL(info);
#if defined(NOSTR_FEATURE_CRYPTO_NOSCRYPT)
    TEST_ASSERT_EQUAL_STRING("noscrypt (preferred)", info);
#elif defined(NOSTR_FEATURE_CRYPTO_SECP256K1) && defined(HAVE_SCHNORRSIG_SIGN32)
    TEST_ASSERT_EQUAL_STRING("secp256k1 (with schnorr support)", info);
#else
    TEST_IGNORE_MESSAGE("secp256k1 found without its schnorrsig check passing (see UPSTREAM.md #2)");
#endif
}

/* Also called by the ESP-IDF smoke app, inside its own UNITY_BEGIN/UNITY_END,
 * after nostr_init(). */
void run_known_event_tests(void)
{
    /* Report this file in failure messages, not the runner that called us. */
    UnitySetTestFile(__FILE__);
    RUN_TEST(test_nostr_tools_event_has_the_same_id);
    RUN_TEST(test_nostr_tools_event_verifies);
    RUN_TEST(test_nostr_tools_event_with_one_changed_character_is_rejected);
    RUN_TEST(test_bip340_secret_keys_give_the_official_public_keys);
    RUN_TEST(test_fresh_key_signs_and_verifies);
    RUN_TEST(test_changed_content_is_rejected);
    RUN_TEST(test_flipped_signature_bit_is_rejected);
    RUN_TEST(test_backend_label_matches_the_build);
}

#ifndef TEST_RUNNER_INCLUDED
int main(void)
{
    if (nostr_init() != NOSTR_OK) {
        printf("nostr_init failed\n");
        return 1;
    }
    UNITY_BEGIN();
    run_known_event_tests();
    int failures = UNITY_END();
    nostr_cleanup();
    return failures;
}
#endif
