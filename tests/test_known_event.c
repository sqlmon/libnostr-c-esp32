/*
 * Keys, signing and verifying through the public functions only, so the same
 * checks run with either crypto backend (secp256k1 or noscrypt).
 *
 * Public keys come from the official BIP-340 vectors (vectors/bip340, pinned by
 * commit, BSD-2-Clause; see vectors/bip340/NOTICE.md).
 */
#include "unity.h"
#include <stdio.h>
#include <string.h>
#include "../include/nostr.h"
#include "vectors/bip340/bip340_vectors.h"

void setUp(void) {}
void tearDown(void) {}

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

int main(void)
{
    if (nostr_init() != NOSTR_OK) {
        printf("nostr_init failed\n");
        return 1;
    }
    UNITY_BEGIN();
    RUN_TEST(test_bip340_secret_keys_give_the_official_public_keys);
    RUN_TEST(test_fresh_key_signs_and_verifies);
    RUN_TEST(test_changed_content_is_rejected);
    RUN_TEST(test_flipped_signature_bit_is_rejected);
    RUN_TEST(test_backend_label_matches_the_build);
    int failures = UNITY_END();
    nostr_cleanup();
    return failures;
}
