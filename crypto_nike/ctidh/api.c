/*
 * api.c — non-interactive key exchange (NIKE) API for CTIDH.
 *
 *   crypto_nike_keypair(pk, sk)   sk <- random CTIDH key, pk <- [sk] * E_0
 *   crypto_nike(ss, pk, sk)       validate pk, ss <- [sk] * E_pk
 *                                 returns 0, or -1 if pk is not a valid
 *                                 supersingular curve (ss is then random)
 *
 * Encodings match high-ctidh on a little-endian machine:
 *   sk: primes_num signed bytes (the exponent vector e)
 *   pk, ss: the Montgomery coefficient A as 4*UINTBIG_LIMBS little-endian bytes,
 *           in Montgomery form (A * R mod p, R = 2^(32*UINTBIG_LIMBS)), as in high-ctidh.
 */

#include <string.h>

#include "api.h"
#include "csidh.h"
#include "fp.h"

#if CRYPTO_SECRETKEYBYTES != primes_num
#error "CRYPTO_SECRETKEYBYTES must equal primes_num"
#endif
#if CRYPTO_PUBLICKEYBYTES != 4*UINTBIG_LIMBS || CRYPTO_BYTES != 4*UINTBIG_LIMBS
#error "public key / shared secret are one field element"
#endif

int crypto_nike_keypair(unsigned char *pk, unsigned char *sk)
{
  private_key priv;
  public_key pub;

  csidh_private(&priv);
  action(&pub, &base, &priv);
  fp_hw_release();

  memcpy(sk, priv.e, CRYPTO_SECRETKEYBYTES);
  memcpy(pk, &pub.A, CRYPTO_PUBLICKEYBYTES);
  return 0;
}

int crypto_nike(unsigned char *ss, const unsigned char *pk, const unsigned char *sk)
{
  private_key priv;
  public_key in, out;

  memcpy(priv.e, sk, CRYPTO_SECRETKEYBYTES);
  memcpy(&in.A, pk, CRYPTO_PUBLICKEYBYTES);

  int ok = csidh(&out, &in, &priv);
  fp_hw_release();
  memcpy(ss, &out.A, CRYPTO_BYTES);
  return ok ? 0 : -1;
}
