/*
 * BIP-340 (Schnorr signatures) official test vectors, run directly against the
 * secp256k1 library this build links. nostr_event_sign() chooses its own
 * aux_rand, so the exact signatures can only be reproduced at this level; the
 * public functions are covered by test_known_event.c.
 *
 * Vectors: vectors/bip340/test-vectors.csv (bitcoin/bips, pinned by commit, BSD-2-Clause;
 * see vectors/bip340/NOTICE.md).
 */
#include "unity.h"
#include <stdio.h>
#include <string.h>
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>
#include "vectors/bip340/bip340_vectors.h"

static secp256k1_context *ctx;

#ifndef TEST_RUNNER_INCLUDED
void setUp(void) {}
void tearDown(void) {}
#endif

static const char *row_label(const bip340_vector *v)
{
    static char label[96];
    snprintf(label, sizeof(label), "BIP-340 row %d (%s)", v->index, v->comment[0] ? v->comment : "no comment");
    return label;
}

/* Verify one row; any failure to parse the public key also counts as "not valid". */
static int verifies(const bip340_vector *v)
{
    secp256k1_xonly_pubkey pubkey;
    if (!secp256k1_xonly_pubkey_parse(ctx, &pubkey, v->pubkey)) {
        return 0;
    }
    return secp256k1_schnorrsig_verify(ctx, v->sig, v->msg, v->msg_len, &pubkey);
}

static void test_vector_file_has_all_19_rows(void)
{
    TEST_ASSERT_EQUAL_size_t(19, BIP340_VECTOR_COUNT);
    for (size_t i = 0; i < BIP340_VECTOR_COUNT; i++) {
        TEST_ASSERT_EQUAL_INT((int)i, bip340_vectors[i].index);
    }
}

/* Rows 0-3: 32-byte messages, signed with schnorrsig_sign32 (what libnostr-c uses). */
static void test_sign32_rows_give_the_official_signatures(void)
{
    int signed_rows = 0;
    for (size_t i = 0; i < BIP340_VECTOR_COUNT; i++) {
        const bip340_vector *v = &bip340_vectors[i];
        if (!v->can_sign || v->msg_len != 32) continue;
        secp256k1_keypair keypair;
        secp256k1_xonly_pubkey xonly;
        uint8_t pub[32], sig[64];
        TEST_ASSERT_TRUE_MESSAGE(secp256k1_keypair_create(ctx, &keypair, v->seckey), row_label(v));
        TEST_ASSERT_TRUE_MESSAGE(secp256k1_keypair_xonly_pub(ctx, &xonly, NULL, &keypair), row_label(v));
        TEST_ASSERT_TRUE_MESSAGE(secp256k1_xonly_pubkey_serialize(ctx, pub, &xonly), row_label(v));
        TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(v->pubkey, pub, 32, row_label(v));
        TEST_ASSERT_TRUE_MESSAGE(secp256k1_schnorrsig_sign32(ctx, sig, v->msg, &keypair, v->aux_rand), row_label(v));
        TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(v->sig, sig, 64, row_label(v));
        signed_rows++;
    }
    TEST_ASSERT_EQUAL_INT(4, signed_rows);
}

/* Rows 15-18: messages of 0, 1, 17 and 100 bytes need the variable-length signer. */
static void test_variable_length_rows_give_the_official_signatures(void)
{
    int signed_rows = 0;
    for (size_t i = 0; i < BIP340_VECTOR_COUNT; i++) {
        const bip340_vector *v = &bip340_vectors[i];
        if (!v->can_sign || v->msg_len == 32) continue;
        secp256k1_keypair keypair;
        secp256k1_schnorrsig_extraparams extra = SECP256K1_SCHNORRSIG_EXTRAPARAMS_INIT;
        uint8_t sig[64];
        extra.ndata = (unsigned char *)v->aux_rand;
        TEST_ASSERT_TRUE_MESSAGE(secp256k1_keypair_create(ctx, &keypair, v->seckey), row_label(v));
        TEST_ASSERT_TRUE_MESSAGE(secp256k1_schnorrsig_sign_custom(ctx, sig, v->msg, v->msg_len, &keypair, &extra), row_label(v));
        TEST_ASSERT_EQUAL_HEX8_ARRAY_MESSAGE(v->sig, sig, 64, row_label(v));
        signed_rows++;
    }
    TEST_ASSERT_EQUAL_INT(4, signed_rows);
}

static void test_valid_rows_verify(void)
{
    int valid_rows = 0;
    for (size_t i = 0; i < BIP340_VECTOR_COUNT; i++) {
        const bip340_vector *v = &bip340_vectors[i];
        if (!v->expected_valid) continue;
        TEST_ASSERT_TRUE_MESSAGE(verifies(v), row_label(v));
        valid_rows++;
    }
    TEST_ASSERT_EQUAL_INT(9, valid_rows);
}

/* Rows 5-14: bad public keys, bad signatures and out-of-range values must all fail. */
static void test_invalid_rows_are_rejected(void)
{
    int invalid_rows = 0;
    for (size_t i = 0; i < BIP340_VECTOR_COUNT; i++) {
        const bip340_vector *v = &bip340_vectors[i];
        if (v->expected_valid) continue;
        TEST_ASSERT_FALSE_MESSAGE(verifies(v), row_label(v));
        invalid_rows++;
    }
    TEST_ASSERT_EQUAL_INT(10, invalid_rows);
}

/* Also called by the ESP-IDF smoke app, inside its own UNITY_BEGIN/UNITY_END. */
void run_bip340_tests(void)
{
    /* Report this file in failure messages, not the runner that called us. */
    UnitySetTestFile(__FILE__);
    ctx = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
    if (!ctx) {
        TEST_FAIL_MESSAGE("secp256k1_context_create failed");
        return;
    }
    RUN_TEST(test_vector_file_has_all_19_rows);
    RUN_TEST(test_sign32_rows_give_the_official_signatures);
    RUN_TEST(test_variable_length_rows_give_the_official_signatures);
    RUN_TEST(test_valid_rows_verify);
    RUN_TEST(test_invalid_rows_are_rejected);
    secp256k1_context_destroy(ctx);
    ctx = NULL;
}

#ifndef TEST_RUNNER_INCLUDED
int main(void)
{
    UNITY_BEGIN();
    run_bip340_tests();
    return UNITY_END();
}
#endif
