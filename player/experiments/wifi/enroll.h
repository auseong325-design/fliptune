// First registration only. All addresses here are in host order.
// Neither a scanned ticket nor an entered number is a saved credential.
#ifndef MUSIC_WIFI_ENROLL_H
#define MUSIC_WIFI_ENROLL_H
#include "link.h"
#include "pinpad.h"
#include <string.h>
#include <mbedtls/platform_util.h>

typedef struct link_enrollment {
    uint8_t seed[32], fingerprint[32], ticket[16];
    uint32_t target;
    bool scanned;
    bool (*confirm)(uint32_t code, bool scanned);
} link_enrollment;

static inline bool link_any(const uint8_t *p, size_t len)
{
    uint8_t n=0;
    for (size_t i=0;i<len;i++) n |= p[i];
    return n!=0;
}

static inline int link_nibble(unsigned char c)
{
    if (c>='0' && c<='9') return c-'0';
    if (c>='A' && c<='F') return c-'A'+10;
    return -1;
}

static inline bool link_hex(const char *p, uint8_t *out, size_t n)
{
    for (size_t i=0;i<n;i++)
    {
        int hi=link_nibble(p[2*i]), lo=link_nibble(p[2*i+1]);
        if (hi<0 || lo<0) return false;
        out[i]=(uint8_t)(hi*16+lo);
    }
    return link_any(out,n);
}

// Parse exactly one FTD symbol. Never accept a router QR, a URL, an FT3
// symbol, a multicast address or an empty ticket as the manual PIN route.
static inline bool link_ticket(link_enrollment *e, const char *text, size_t n)
{
    if (!text || n<6+7+1+64+1+32 || n>6+15+1+64+1+32 || memcmp(text,"FTD:1:",6)) return false;
    const char *end=text+n-98, *p=text+6;
    uint32_t ip=0;
    for (unsigned i=0;i<4;i++)
    {
        unsigned count=0,value=0;
        while (p<end && *p>='0' && *p<='9')
        {
            if (count++==3 || (!value && count>1)) return false;
            value=value*10+(unsigned)(*p++-'0');
        }
        if (!count || value>255 || (i!=3 && (p>=end || *p++!='.'))) return false;
        ip=(ip<<8)|value;
    }
    if (p!=end || *p!=':' || p[65]!=':' ||
        !((ip>>24)==10 || (ip>>20)==0xac1 || (ip>>16)==0xc0a8)) return false;
    uint8_t tmp[48];
    bool ok=link_hex(p+1,tmp,32) && link_hex(p+66,tmp+32,16);
    if (ok)
    {
        memcpy(e->fingerprint,tmp,32);
        memcpy(e->ticket,tmp+32,16);
        e->target=ip;
        e->scanned=true;
    }
    mbedtls_platform_zeroize(tmp,sizeof(tmp));
    return ok;
}

// First-time bootstrap. Collect actual moving stylus samples and fine
// timing, never a clock-only seed or the displayed six digits. Repeated
// positions and stationary input do not advance the progress indicator.
enum { LINK_MOVES=256 };
typedef struct {
    mbedtls_sha256_context hash;
    uint8_t seen[256*192/8];
    uint8_t trace[LINK_MOVES][2];
    unsigned count;
    uint32_t previous;
} link_strokes;

static inline bool link_stroke_begin(link_strokes *s)
{
    memset(s,0,sizeof(*s));
    mbedtls_sha256_init(&s->hash);
    return !mbedtls_sha256_starts(&s->hash,0);
}
static inline bool link_stroke(link_strokes *s, unsigned x, unsigned y,
                              uint32_t raw, uint32_t pressure, uint32_t timing, uint32_t vcount)
{
    if (x>=256 || y>=192 || s->count==LINK_MOVES) return false;
    uint32_t pos=y*256+x;
    if ((s->seen[pos/8] & (1u<<(pos%8))) || (raw && s->count && raw==s->previous)) return false;
    const uint32_t samples[]={pos,raw,pressure,timing,vcount};
    if (mbedtls_sha256_update(&s->hash,(const uint8_t *)samples,sizeof(samples))) return false;
    s->previous=raw;
    s->seen[pos/8]|=1u<<(pos%8);
    s->trace[s->count][0]=(uint8_t)x;
    s->trace[s->count][1]=(uint8_t)y;
    s->count++;
    return true;
}
static inline bool link_stroke_end(link_strokes *s, link_enrollment *e)
{
    bool ok=s->count==LINK_MOVES && !mbedtls_sha256_finish(&s->hash,e->seed) && link_any(e->seed,32);
    mbedtls_sha256_free(&s->hash);
    mbedtls_platform_zeroize(s,sizeof(*s));
    return ok;
}

bool link_new_card(link_client *c, const char *root);
bool link_offer(link_client *c, const uint8_t *packet, size_t n, uint32_t peer);
#endif
