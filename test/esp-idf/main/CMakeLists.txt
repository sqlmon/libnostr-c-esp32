# The library comes in through EXTRA_COMPONENT_DIRS ../../, and ESP-IDF names a
# component after its folder, so take the name from the checkout rather than
# requiring the repository to be cloned as "libnostr-c".
get_filename_component(nostr_dir "${COMPONENT_DIR}/../../.." ABSOLUTE)
get_filename_component(nostr_component "${nostr_dir}" NAME)

# The BIP-340 vector and known-event tests are the Mac's own test files, so both
# platforms run the same checks; TEST_RUNNER_INCLUDED leaves out their main().
idf_component_register(
    SRCS "test_main.c"
         "${nostr_dir}/tests/test_bip340.c"
         "${nostr_dir}/tests/test_known_event.c"
    INCLUDE_DIRS "."
    REQUIRES ${nostr_component} unity secp256k1-frost
)
target_compile_definitions(${COMPONENT_LIB} PRIVATE TEST_RUNNER_INCLUDED)
