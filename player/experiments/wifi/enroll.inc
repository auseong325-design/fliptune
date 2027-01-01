// Included by tls.twl.c so discovery and normal playback have exactly
// the same TLS verification, partial IO and close behaviour.
static bool absent(const char *path)
{
    struct stat st;
    return stat(path,&st)!=0 && errno==ENOENT;
}

bool link_new_card(link_client *c, const char *root)
{
    size_t n=strlen(root);
    if (!n || n>=sizeof(c->root) || root[n-1]!='/') return false;
    c->fd=-1;
    c->der_size=0;
    strcpy(c->root,root);
    char path[128];
    snprintf(path,sizeof(path),"%s_dsimusic/wifi/pairing.dat",root);
    if (!absent(path)) return false;
    snprintf(path,sizeof(path),"%s_dsimusic/wifi/random.dat",root);
    return absent(path);
}

bool link_offer(link_client *c, const uint8_t *packet, size_t n, uint32_t peer)
{
    link_enrollment *e=c->enroll;
    if (!e || n<9 || n>8+1300 || n>8+LINK_DER || memcmp(packet,"DIP1",4) ||
        packet[4]!=(peer>>24) || packet[5]!=((peer>>16)&255) ||
        packet[6]!=((peer>>8)&255) || packet[7]!=(peer&255) ||
        (e->target && e->target!=peer)) return false;
    uint8_t fingerprint[32];
    if (mbedtls_sha256(packet+8,n-8,fingerprint,0) ||
        (e->scanned && mbedtls_ct_memcmp(fingerprint,e->fingerprint,32))) return false;
    if (!e->scanned) memcpy(e->fingerprint,fingerprint,32);
    c->der_size=n-8;
    memcpy(c->pairing+36,packet+8,c->der_size);
    return true;
}

static bool card_dir(const char *path)
{
    struct stat st;
    if (!mkdir(path,0777)) return true;
    return !stat(path,&st) && S_ISDIR(st.st_mode);
}

static bool equal_file(const char *path,const uint8_t *expected,size_t n,uint8_t *scratch)
{
    size_t have=0;
    return read_file(path,scratch,n,&have) && n==have && !mbedtls_ct_memcmp(scratch,expected,n);
}
static bool new_file(const char *path,const uint8_t *p,size_t n,uint8_t *scratch)
{
    // FatFs FA_CREATE_NEW needs both flags in this SDK. Never truncate
    // somebody else's pair or a partial save from a previous boot.
    if (!absent(path)) return false;
    int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC|O_EXCL,0600);
    if (fd<0) return false;
    bool ok=write(fd,p,n)==(ssize_t)n;
    ok=!close(fd) && ok && equal_file(path,p,n,scratch);
    if (!ok) unlink(path);
    return ok;
}

static bool save_card(link_client *c, const uint8_t *random)
{
    char dir[128],seed_name[128],pair_name[128],tmp[128];
    size_t n=c->der_size+68;
    uint8_t *scratch=c->data+256;
    snprintf(dir,sizeof(dir),"%s_dsimusic",c->root);
    if (!card_dir(dir)) return false;
    snprintf(dir,sizeof(dir),"%s_dsimusic/wifi",c->root);
    if (!card_dir(dir)) return false;
    snprintf(seed_name,sizeof(seed_name),"%s_dsimusic/wifi/random.dat",c->root);
    snprintf(pair_name,sizeof(pair_name),"%s_dsimusic/wifi/pairing.dat",c->root);
    snprintf(tmp,sizeof(tmp),"%s_dsimusic/wifi/pairing.tmp",c->root);
    if (!absent(pair_name) || !absent(seed_name) ||
        mbedtls_sha256(c->pairing,n-32,c->pairing+n-32,0) ||
        !new_file(tmp,c->pairing,n,scratch)) return false;
    if (!new_file(seed_name,random,32,scratch))
    {
        unlink(tmp);
        return false;
    }
    if (!absent(pair_name) || rename(tmp,pair_name))
    {
        unlink(tmp);
        unlink(seed_name);
        return false;
    }
    return equal_file(pair_name,c->pairing,n,scratch) && equal_file(seed_name,random,32,scratch);
}

static enum link_failure register_pc(link_client *c,link_tls *t)
{
    link_enrollment *e=c->enroll;
    uint8_t *p=c->data;
    memcpy(p,"DIP1",4);
    if (e->scanned) memcpy(p+4,e->ticket,16);
    else memset(p+4,0,16);
    if (!e->confirm || (e->scanned && !link_any(e->ticket,16)) ||
        mbedtls_hmac_drbg_random(&t->rng,p+20,16)) return LINK_RANDOM;
    // PC sends a fresh nonce within the pinned TLS connection.
    if (!exchange(c,t,p,36,true) || !exchange(c,t,p+68,20,false) ||
        memcmp(p+68,"DIC1",4) || !link_any(p+72,16)) return LINK_AUTH;
    memcpy(p+36,p+20,16);
    memcpy(p+4,e->fingerprint,32);
    memcpy(p+52,p+72,16);
    if (mbedtls_sha256(p,68,p+96,0)) return LINK_TLS;
    uint32_t code=((uint32_t)p[96]<<24)|((uint32_t)p[97]<<16)|((uint32_t)p[98]<<8)|p[99];
    if (!e->confirm(code%1000000,e->scanned)) return LINK_AUTH;
    if (!e->scanned)
    {
        memcpy(p,"DIY1",4);
        if (!exchange(c,t,p,4,true)) return LINK_AUTH;
    }
    if (!exchange(c,t,p,68,false) || memcmp(p,"DMW1",4) ||
        !link_any(p+4,32) || !link_any(p+36,32)) return LINK_AUTH;
    memcpy(c->pairing,p,36);
    // Only the PC contribution was in transit. Mix independent local
    // DRBG output before persisting the ordinary evolving random.dat.
    if (mbedtls_hmac_drbg_random(&t->rng,p+68,32)) return LINK_RANDOM;
    for (unsigned j=0;j<32;j++) p[36+j]^=p[68+j];
    if (!link_any(p+36,32) || !save_card(c,p+36)) return LINK_WRITE;
    memcpy(p,"DIA1",4);
    return exchange(c,t,p,4,true)?LINK_PAIRED:LINK_SAVED;
}
