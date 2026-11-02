/* GB/T 32907-2016 example 1; IETF draft A.1.4 and A.2.1 ECB examples.
 * https://datatracker.ietf.org/doc/html/draft-ribose-cfrg-sm4-10#appendix-A
 * The IETF document is an Internet-Draft, not an RFC.
 */
static const struct {
    const char *name;
    const char *key;
    const char *plain;
    const char *cipher;
} vectors[] = {
    {"gbt1", "0123456789abcdeffedcba9876543210",
        "0123456789abcdeffedcba9876543210", "681edf34d206965e86b3e94f536e4246"},
    {"draft4", "fedcba98765432100123456789abcdef",
        "000102030405060708090a0b0c0d0e0f", "f766678f13f01adeac1b3ea955adb594"},
    {"ecb1b1", "0123456789abcdeffedcba9876543210",
        "aaaaaaaabbbbbbbbccccccccdddddddd", "5ec8143de509cff7b5179f8f474b8619"},
    {"ecb1b2", "0123456789abcdeffedcba9876543210",
        "eeeeeeeeffffffffaaaaaaaabbbbbbbb", "2f1d305a7fb17df985f81c8482192304"},
    {"ecb2b1", "fedcba98765432100123456789abcdef",
        "aaaaaaaabbbbbbbbccccccccdddddddd", "c5876897e4a59bbba72a10c83872245b"},
    {"ecb2b2", "fedcba98765432100123456789abcdef",
        "eeeeeeeeffffffffaaaaaaaabbbbbbbb", "12dd90bc2d200692b529a4155ac9e600"},
};
