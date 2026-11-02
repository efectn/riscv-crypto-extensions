/* Official examples: https://datatracker.ietf.org/doc/html/draft-sca-cfrg-sm3-02#appendix-A
 * Boundary cases use repeated a (expected digests from OpenSSL/hashlib).
 * Binary SM2 inputs: draft Appendix B.8/B.9; this is an Internet-Draft, not an RFC.
 */
static const char gbt_abcd_message[] =
    "abcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcdabcd";

static const char gbt_b8_message[] =
    "\x02\x2a\xf8\x6e\xfe\x73\x2c\xf1\x2a\xd0\xe0\x9a\x1f\x25\x56\xcc"
    "\x65\x0d\x9c\xcc\xe3\xe2\x49\x86\x6b\xbb\x5c\x68\x46\xa4\xc4\xa2"
    "\x95\xff\x49\xd9\x5b\xd4\x5f\xce\x99\xed\x54\xa8\xad\x7a\x70\x91"
    "\x10\x9f\x51\x39\x44\x42\x91\x6b\xd1\x54\xd1\xde\x43\x79\xd9\x76"
    "\x47";

static const char gbt_b9_message[] =
    "\x03\x2a\xf8\x6e\xfe\x73\x2c\xf1\x2a\xd0\xe0\x9a\x1f\x25\x56\xcc"
    "\x65\x0d\x9c\xcc\xe3\xe2\x49\x86\x6b\xbb\x5c\x68\x46\xa4\xc4\xa2"
    "\x95\xff\x49\xd9\x5b\xd4\x5f\xce\x99\xed\x54\xa8\xad\x7a\x70\x91"
    "\x10\x9f\x51\x39\x44\x42\x91\x6b\xd1\x54\xd1\xde\x43\x79\xd9\x76"
    "\x47";

static const struct {
    const char *name;
    size_t bytes;
    const char *message;
    const char *hex;
} vectors[] = {
    {"boundary",    0, NULL, "1ab21d8355cfa17f8e61194831e81a8f22bec8c728fefb747ed035eb5082aa2b"},
    {"abc",    3, "abc", "66c7f0f462eeedd9d1f2d46bdc10e4e24167c4875cf2f7a2297da02b8f4ba8e0"},
    {"boundary",   55, NULL, "288337eef51eec62e7544d7270424c8dbe656254c99852870a73b2453a6a7fb1"},
    {"boundary",   56, NULL, "ba00ebedaab54065a5fd4f9f56326016203166bcee3eed44ea868d59d67aa3c8"},
    {"boundary",   63, NULL, "587308543551881ebd70d27ad358ff5dcdf24ac54822e2f7b7c3edce0985d21b"},
    {"boundary",   64, NULL, "616ec433c359e7c2b19f360e2b8f2a1b6e9ed76b8dc1a7d207b31a5341c611e9"},
    {"boundary",  111, NULL, "2eaae5f88efcf99fb1ffce683f60ce0cbf3d2124ddf3dccdaf5f7fe63e937fd0"},
    {"boundary",  112, NULL, "41df1dc71afa3f78082cbf47cf8a7f6835741323bc36e8f7b7ca395ffeb75332"},
    {"boundary",  119, NULL, "53282a90724e9eb79b18d06b5b8f7f02d046e18b29247dcdb064a136d5c4459a"},
    {"boundary",  120, NULL, "4c9f0fe9f36ffe0191af73560c4afb1b671be02ba2d0e0c161b1e03488c2a45c"},
    {"boundary",  121, NULL, "fe990a5a4e9f6063a7d9b7e6ba5178a31aed6f87b869cbe3f7dca9cbcf901958"},
    {"boundary",  126, NULL, "1d0c765594974103a629cf299d8984115c683a18458a8d565964ce662088ce8d"},
    {"boundary",  127, NULL, "91f822ca6491e266e606d4cf35519acce24c5ca30106e019d96b9678fa538960"},
    {"boundary",  128, NULL, "5fd947effbe82a5925faaee9123d43cea200cc257b28ed797505694b4bb020f6"},
    {"boundary",  184, NULL, "36f03741dc1664eedd096970b278124b6325c7bc0eb4be837e87d37a651e9f98"},
    {"boundary", 1024, NULL, "6aff6cad5c72b86cf9745150e119851fde962aff9fab45f517470ce7de2a43fa"},
    {"gbt-abcd",   64, gbt_abcd_message, "debe9ff92275b8a138604889c18e5a4d6fdb70e5387e5765293dcba39c0c5732"},
    {"gbt-b8",   65, gbt_b8_message, "284c8f198f141b502e81250f1581c7e9eeb4ca6990f9e02df388b45471f5bc5c"},
    {"gbt-b9",   65, gbt_b9_message, "23444daf8ed7534366cb901c84b3bdbb63504f4065c1116c91a4c00697e6cf7a"},
};
