// SPDX-License-Identifier: Apache-2.0
/* Agora AccessToken2 wire format, matching agora-token 2.0.5. */
#include "pip_token.h"
#include "psa/crypto.h"
#include "mbedtls/base64.h"
#include "zlib.h"
#include <string.h>

static void u16(uint8_t **p, uint16_t n) { *(*p)++ = n; *(*p)++ = n >> 8; }
static void u32(uint8_t **p, uint32_t n) { u16(p,n); u16(p,n>>16); }
static void field(uint8_t **p, const char *s)
{
    size_t n = strlen(s);
    u16(p,n);
    memcpy(*p,s,n);
    *p += n;
}
static bool mac(const uint8_t *key, size_t len, const void *data, size_t n, uint8_t out[32])
{
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t id;
    size_t written;
    psa_set_key_type(&attr,PSA_KEY_TYPE_HMAC);
    psa_set_key_usage_flags(&attr,PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attr,PSA_ALG_HMAC(PSA_ALG_SHA_256));
    if (psa_import_key(&attr,key,len,&id)!=PSA_SUCCESS) return false;
    psa_status_t status=psa_mac_compute(id,PSA_ALG_HMAC(PSA_ALG_SHA_256),data,n,out,32,&written);
    psa_destroy_key(id);
    return status==PSA_SUCCESS && written==32;
}
bool pip_token(const char *app,const char *cert,const char *channel,const char *uid,
               bool with_rtm,uint32_t issued,uint32_t salt,char *out,size_t cap)
{
    if (strlen(app)!=32 || strlen(cert)!=32 || strlen(channel)>63 || strlen(uid)>10 || cap<5) return false;
    enum { TTL=180 };
    uint8_t wire[256], key1[32], key2[32], le[4], zipped[320];
    uint8_t *p=le;
    u32(&p,issued);
    bool ok=mac(le,4,cert,32,key1);
    p=le; u32(&p,salt);
    ok=ok && mac(le,4,key1,32,key2);
    p=wire; u16(&p,32); p+=32;
    field(&p,app); u32(&p,issued); u32(&p,TTL); u32(&p,salt); u16(&p,with_rtm?2:1);
    u16(&p,1); u16(&p,4);
    for (int i=1;i<=4;i++) { u16(&p,i); u32(&p,TTL); }
    field(&p,channel); field(&p,uid);
    if(with_rtm) { u16(&p,2); u16(&p,1); u16(&p,1); u32(&p,TTL); field(&p,uid); }
    ok=ok && mac(key2,32,wire+34,p-wire-34,wire+2);
    explicit_bzero(key1,sizeof(key1)); explicit_bzero(key2,sizeof(key2));
    uLongf size=sizeof(zipped);
    if(!ok || compress2(zipped,&size,wire,p-wire,1)!=Z_OK) return false;
    size_t n=0;
    memcpy(out,"007",3);
    return mbedtls_base64_encode((unsigned char *)out+3,cap-3,&n,zipped,size)==0;
}
