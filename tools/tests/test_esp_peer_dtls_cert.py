#!/usr/bin/env python3

import pathlib
import subprocess
import tempfile
import unittest


REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
PEER_SRC = REPO_ROOT / "third_party" / "esp_peer" / "src"


class EspPeerDtlsCertTest(unittest.TestCase):

    def test_both_dtls_sources_use_unique_cert_configuration(self) -> None:
        for filename in ("dtls_srtp_v6.c", "dtls_srtp.c"):
            source = (PEER_SRC / filename).read_text()
            body = source[
                source.index("static int dtls_srtp_selfsign_cert("):
                source.index("return ret;\n}")
            ]
            self.assertIn(
                "ret = dtls_srtp_configure_cert(&crt, mbedtls_ctr_drbg_random, &dtls_srtp->ctr_drbg);",
                body,
            )
            self.assertNotIn('"CN=dtls_srtp"', body)
            self.assertNotIn('"1"', body)

    def test_generated_certificates_have_unique_positive_serials_and_issuers(self) -> None:
        common = (PEER_SRC / "dtls_common.h").read_text()
        start = common.index("#define DTLS_CERT_SERIAL_BYTES")
        end = common.index("static void dtls_srtp_conf_force_dtls12(", start)
        configure_fn = common[start:end]
        header = (PEER_SRC / "dtls_srtp.h").read_text()
        pem_cap_line = next(
            line for line in header.splitlines() if "DTLS_CERT_PEM_BUF_SIZE" in line
        )

        harness = r'''
#include <assert.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <openssl/asn1.h>
#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>

#define MBEDTLS_VERSION_MAJOR 4
#define MBEDTLS_VERSION_MINOR 1
#define MBEDTLS_X509_CRT_VERSION_3 2
#define MBEDTLS_MD_SHA256 1
''' + pem_cap_line + "\n" + r'''
typedef struct {
    int version;
    int md_alg;
    char subject[64];
    char issuer[64];
    unsigned char serial[20];
    size_t serial_len;
    char not_before[16];
    char not_after[16];
    int fail_step;
    int step;
} mbedtls_x509write_cert;

static void mbedtls_x509write_crt_set_version(mbedtls_x509write_cert *c, int v)
{
    c->version = v;
}

static void mbedtls_x509write_crt_set_md_alg(mbedtls_x509write_cert *c, int md)
{
    c->md_alg = md;
}

static int check_fail(mbedtls_x509write_cert *c)
{
    c->step++;
    return c->fail_step == c->step ? -1 : 0;
}

static int mbedtls_x509write_crt_set_subject_name(mbedtls_x509write_cert *c, const char *name)
{
    if (check_fail(c) != 0) return -0x2100;
    assert(strlen(name) < sizeof(c->subject));
    strcpy(c->subject, name);
    return 0;
}

static int mbedtls_x509write_crt_set_issuer_name(mbedtls_x509write_cert *c, const char *name)
{
    if (check_fail(c) != 0) return -0x2100;
    assert(strlen(name) < sizeof(c->issuer));
    strcpy(c->issuer, name);
    return 0;
}

static int mbedtls_x509write_crt_set_serial_raw(mbedtls_x509write_cert *c,
                                                const unsigned char *serial,
                                                size_t serial_len)
{
    if (check_fail(c) != 0) return -0x2100;
    assert(serial_len > 0 && serial_len <= sizeof(c->serial));
    memcpy(c->serial, serial, serial_len);
    c->serial_len = serial_len;
    return 0;
}

static int mbedtls_x509write_crt_set_validity(mbedtls_x509write_cert *c,
                                              const char *not_before,
                                              const char *not_after)
{
    if (check_fail(c) != 0) return -0x2100;
    assert(strlen(not_before) == 14 && strlen(not_after) == 14);
    strcpy(c->not_before, not_before);
    strcpy(c->not_after, not_after);
    return 0;
}

''' + configure_fn + r'''

typedef struct {
    int mode;
    int fail;
} rng_state_t;

static int test_rng(void *ctx, unsigned char *buf, size_t len)
{
    rng_state_t *s = (rng_state_t *)ctx;
    if (s->fail) return -0x0034;
    if (s->mode == 0) {
        memset(buf, 0x00, len);
        return 0;
    }
    if (s->mode == 1) {
        memset(buf, 0xff, len);
        return 0;
    }
    assert(RAND_bytes(buf, (int)len) == 1);
    return 0;
}

static X509 *build_x509_and_check_pem(const mbedtls_x509write_cert *c)
{
    assert(c->version == MBEDTLS_X509_CRT_VERSION_3);
    assert(c->md_alg == MBEDTLS_MD_SHA256);
    assert(strcmp(c->subject, c->issuer) == 0);
    assert(strncmp(c->subject, "CN=dtls_srtp-", 13) == 0);
    assert(strlen(c->subject) == 13 + DTLS_CERT_CN_RANDOM_BYTES * 2);
    for (size_t i = 13; c->subject[i] != '\0'; ++i) {
        assert(isxdigit((unsigned char)c->subject[i]));
    }
    assert(c->serial_len == DTLS_CERT_SERIAL_BYTES);
    assert((c->serial[0] & 0x80U) == 0U);
    assert(c->serial[0] != 0U);
    assert(strcmp(c->not_after, "20491231235959") == 0);

    EVP_PKEY_CTX *pctx = EVP_PKEY_CTX_new_id(EVP_PKEY_EC, NULL);
    assert(pctx != NULL);
    EVP_PKEY *pkey = NULL;
    assert(EVP_PKEY_keygen_init(pctx) == 1);
    assert(EVP_PKEY_CTX_set_ec_paramgen_curve_nid(pctx, NID_X9_62_prime256v1) == 1);
    assert(EVP_PKEY_keygen(pctx, &pkey) == 1);
    EVP_PKEY_CTX_free(pctx);

    X509 *x = X509_new();
    assert(x != NULL);
    assert(X509_set_version(x, 2) == 1);

    BIGNUM *bn = BN_bin2bn(c->serial, (int)c->serial_len, NULL);
    assert(bn != NULL && !BN_is_negative(bn) && !BN_is_zero(bn));
    assert(BN_num_bytes(bn) == (int)DTLS_CERT_SERIAL_BYTES);
    ASN1_INTEGER *serial_asn1 = BN_to_ASN1_INTEGER(bn, NULL);
    assert(serial_asn1 != NULL);
    assert(X509_set_serialNumber(x, serial_asn1) == 1);
    ASN1_INTEGER_free(serial_asn1);
    BN_free(bn);

    X509_NAME *name = X509_NAME_new();
    assert(name != NULL);
    assert(X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
                                      (const unsigned char *)(c->subject + 3), -1, -1, 0) == 1);
    assert(X509_set_subject_name(x, name) == 1);
    assert(X509_set_issuer_name(x, name) == 1);
    X509_NAME_free(name);

    char nb_z[20];
    char na_z[20];
    snprintf(nb_z, sizeof(nb_z), "%sZ", c->not_before);
    snprintf(na_z, sizeof(na_z), "%sZ", c->not_after);
    ASN1_TIME *nb = ASN1_TIME_new();
    ASN1_TIME *na = ASN1_TIME_new();
    assert(ASN1_TIME_set_string_X509(nb, nb_z) == 1);
    assert(ASN1_TIME_set_string_X509(na, na_z) == 1);
    assert(X509_set1_notBefore(x, nb) == 1);
    assert(X509_set1_notAfter(x, na) == 1);
    ASN1_TIME_free(nb);
    ASN1_TIME_free(na);

    assert(X509_set_pubkey(x, pkey) == 1);
    assert(X509_sign(x, pkey, EVP_sha256()) > 0);
    assert(X509_verify(x, pkey) == 1);
    EVP_PKEY_free(pkey);

    BIO *bio = BIO_new(BIO_s_mem());
    assert(bio != NULL);
    assert(PEM_write_bio_X509(bio, x) == 1);
    char *pem_data = NULL;
    long pem_len = BIO_get_mem_data(bio, &pem_data);
    assert(pem_len > 0 && (size_t)pem_len + 1U < DTLS_CERT_PEM_BUF_SIZE);
    BIO_free(bio);
    return x;
}

int main(void)
{
    /* Boundary RNG outputs still yield a positive 16-octet serial. */
    for (int mode = 0; mode <= 1; ++mode) {
        mbedtls_x509write_cert crt = {0};
        rng_state_t rng = {.mode = mode};
        assert(dtls_srtp_configure_cert(&crt, test_rng, &rng) == 0);
        X509 *x = build_x509_and_check_pem(&crt);
        X509_free(x);
    }

    /* Failures in RNG or any X.509 setter propagate non-zero. */
    {
        mbedtls_x509write_cert crt = {0};
        rng_state_t rng = {.fail = 1};
        assert(dtls_srtp_configure_cert(&crt, test_rng, &rng) != 0);
    }
    for (int step = 1; step <= 4; ++step) {
        mbedtls_x509write_cert crt = {.fail_step = step};
        rng_state_t rng = {.mode = 2};
        assert(dtls_srtp_configure_cert(&crt, test_rng, &rng) != 0);
    }

    /* Distinct Minis get distinct issuer names and distinct serial numbers. */
    enum { COUNT = 16 };
    X509 *certs[COUNT] = {0};
    for (int i = 0; i < COUNT; ++i) {
        mbedtls_x509write_cert crt = {0};
        rng_state_t rng = {.mode = 2};
        assert(dtls_srtp_configure_cert(&crt, test_rng, &rng) == 0);
        certs[i] = build_x509_and_check_pem(&crt);
        for (int j = 0; j < i; ++j) {
            assert(X509_issuer_and_serial_cmp(certs[i], certs[j]) != 0);
            assert(X509_NAME_cmp(X509_get_issuer_name(certs[i]),
                                 X509_get_issuer_name(certs[j])) != 0);
            assert(ASN1_INTEGER_cmp(X509_get0_serialNumber(certs[i]),
                                    X509_get0_serialNumber(certs[j])) != 0);
        }
    }
    for (int i = 0; i < COUNT; ++i) {
        X509_free(certs[i]);
    }
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "harness.c"
            binary = root / "harness"
            source.write_text(harness)
            build = subprocess.run(
                [
                    "cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined",
                    str(source), "-lcrypto", "-o", str(binary),
                ],
                capture_output=True,
                text=True,
            )
            self.assertEqual(build.returncode, 0, build.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
