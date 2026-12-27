# Portable setup-protocol code (frames, messages, HPKE, request signing, outcome → feedback). No ESP-IDF APIs here, so
# test/host builds the same sources with plain CMake against the same mbedTLS version.
idf_component_register(
    SRCS "cf_bytes.c" "cf_frame.c" "cf_msg.c" "cf_crypto.c" "cf_outcome.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES mbedtls
)
