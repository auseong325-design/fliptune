// First (DC) scan of a progressive JPEG, for album thumbnails.
// One sample per 8 x 8 block. No coefficient plane, progressive scan history
// or framebuffer proportional to the original photo. The stripe goes through
// the same resampler and cancellation points as the baseline reader.
typedef struct {
    uint8_t n[16], code[16];
    unsigned count;
} dc_tree_t;
typedef struct {
    uint8_t bytes[512];
    unsigned next, used, bits, bit_count;
    dc_tree_t tables[4];
    struct dc_plane {
        int predictor;
        unsigned id, h, v, quant, table, step;
        int value[16];
    } plane[3];
    unsigned planes, scan[3], wide, high, col;
    unsigned interval, until, restart;
    bool rgb;
} dc_t;

static int dc_byte(reader_t *r,dc_t *p)
{
    if (p->next==p->used) {
        p->used=(unsigned)get_bytes(r,p->bytes,sizeof(p->bytes));
        p->next=0;
        if (!p->used) return -1;
    }
    return p->bytes[p->next++];
}

static int dc_word(reader_t *r,dc_t *p)
{
    int a=dc_byte(r,p), b=dc_byte(r,p);
    return a<0 || b<0 ? -1 : (a<<8)|b;
}

static bool dc_skip(reader_t *r,dc_t *p,unsigned n)
{
    unsigned avail=p->used-p->next;
    if (avail>=n) { p->next+=n; return true; }
    p->next=p->used;
    return get_bytes(r,NULL,n-avail)==n-avail;
}

static bool dc_tables(reader_t *r,dc_t *p,int n)
{
    while (n>0) {
        if (n<17) return false;
        int which=dc_byte(r,p);
        if (which<0 || (which&~0x13)) return false;
        dc_tree_t tmp={0};
        int space=1;
        for (int i=0;i<16;i++) {
            int k=dc_byte(r,p);
            space=2*space-k;
            if (k<0 || space<0) return false;
            tmp.n[i]=(uint8_t)k;
            tmp.count+=(unsigned)k;
        }
        n-=17;
        if (tmp.count>(unsigned)n) return false;
        n-=(int)tmp.count;
        if (which&16) {
            if (!dc_skip(r,p,tmp.count)) return false;
        } else {
            if (!tmp.count || tmp.count>sizeof(tmp.code)) return false;
            for (unsigned i=0;i<tmp.count;i++) {
                int k=dc_byte(r,p);
                if (k<0 || k>11) return false;
                tmp.code[i]=(uint8_t)k;
            }
            p->tables[which]=tmp;
        }
    }
    return true;
}

static bool dc_begin(art_job_t *job)
{
    _Static_assert(sizeof(dc_t)<=16384,"JPEG reader pool");
    reader_t *r=&job->r;
    dc_t *p=job->pool;
    memset(p,0,sizeof(*p));
    if (dc_word(r,p)!=0xffd8) return false;
    unsigned w=0,h=0,q[4]={0};
    for (unsigned markers=0;markers<512;markers++) {
        if (dc_byte(r,p)!=255) return false;
        int m=dc_byte(r,p);
        for (int i=0;m==255 && i<64;i++) m=dc_byte(r,p);
        if (m<0 || m==255 || m==0xd9 || m==0xd8) return false;
        int n=dc_word(r,p)-2;
        if (n<0) return false;
        if (m==0xdb) {
            while (n>0) {
                int k=dc_byte(r,p);
                if (k<0 || (k&~0x13)) return false;
                int bytes=(k&16) ? 2 : 1;
                if (n<1+64*bytes) return false;
                int step=bytes==1 ? dc_byte(r,p) : dc_word(r,p);
                if (step<=0 || !dc_skip(r,p,63*bytes)) return false;
                q[k&3]=(unsigned)step;
                n-=1+64*bytes;
            }
        } else if (m==0xc4) {
            if (!dc_tables(r,p,n)) return false;
        } else if (m==0xdd) {
            int count=dc_word(r,p);
            if (n!=2 || count<0) return false;
            p->interval=p->until=(unsigned)count;
        } else if (m==0xc2) {
            if (p->planes || n<9 || dc_byte(r,p)!=8) return false;
            h=(unsigned)dc_word(r,p);
            w=(unsigned)dc_word(r,p);
            p->planes=(unsigned)dc_byte(r,p);
            if ((p->planes!=3 && p->planes!=1) || n!=6+(int)p->planes*3 ||
                !h || h>8192 || !w || w>8192) return false;
            unsigned blocks=0;
            for (unsigned i=0;i<p->planes;i++) {
                struct dc_plane *c=&p->plane[i];
                c->id=(unsigned)dc_byte(r,p);
                int sample=dc_byte(r,p);
                c->quant=(unsigned)dc_byte(r,p);
                if (c->id>255 || c->quant>3 || sample<0) return false;
                c->h=(unsigned)sample>>4;
                c->v=sample&15;
                if (!c->h || !c->v || c->h>4 || c->v>4) return false;
                if (p->planes==1) c->h=c->v=1;
                if (c->h>p->wide) p->wide=c->h;
                if (c->v>p->high) p->high=c->v;
                blocks+=c->h*c->v;
            }
            if (blocks>10) return false;
            p->rgb=p->plane[0].id=='R' && p->plane[1].id=='G' && p->plane[2].id=='B';
        } else if (m==0xda) {
            if (!p->planes || n!=4+(int)p->planes*2 || dc_byte(r,p)!=(int)p->planes) return false;
            unsigned seen=0;
            for (unsigned i=0;i<p->planes;i++) {
                int id=dc_byte(r,p), table=dc_byte(r,p);
                unsigned j=0;
                while (j<p->planes && (int)p->plane[j].id!=id) j++;
                if (j==p->planes || (seen&(1u<<j)) || table<0 || table>=64 || !p->tables[table>>4].count) return false;
                seen|=1u<<j;
                p->scan[i]=j;
                p->plane[j].table=(unsigned)table>>4;
            }
            if (dc_word(r,p)!=0) return false;
            int low=dc_byte(r,p);
            if (low<0 || low>13) return false;
            for (unsigned i=0;i<p->planes;i++) {
                struct dc_plane *c=&p->plane[i];
                if (!q[c->quant] || p->wide%c->h || p->high%c->v) return false;
                c->step=q[c->quant]<<low;
            }
            if (!begin(r,w,h)) return false;
            r->iw=(w+7)/8;
            r->ih=(h+7)/8;
            for (unsigned x=0;x<=r->dw;x++) r->cells[x].x=x*r->iw/r->dw;
            r->stripe=malloc(r->iw*p->high*3);
            job->dc=r->stripe!=NULL;
            return job->dc;
        } else if ((m>=0xe0 && m<=0xef) || m==0xfe) {
            if (!dc_skip(r,p,(unsigned)n)) return false;
        } else return false;
    }
    return false;
}

static int dc_bit(reader_t *r,dc_t *p)
{
    if (!p->bit_count) {
        int v=dc_byte(r,p);
        if (v<0 || (v==255 && dc_byte(r,p)!=0)) return -1;
        p->bits=(unsigned)v;
        p->bit_count=8;
    }
    return (p->bits>>--p->bit_count)&1;
}

static bool dc_value(reader_t *r,dc_t *p,struct dc_plane *c,int *out)
{
    const dc_tree_t *tree=&p->tables[c->table];
    int code=0;
    unsigned base=0;
    for (int i=0;i<16;i++) {
        int bit=dc_bit(r,p);
        if (bit<0) return false;
        code=2*code+bit;
        if (code>=tree->n[i]) {
            code-=tree->n[i];
            base+=tree->n[i];
            continue;
        }
        int n=tree->code[base+(unsigned)code];
        if (n) {
            int v=0;
            for (int j=0;j<n;j++) {
                int b=dc_bit(r,p);
                if (b<0) return false;
                v=2*v+b;
            }
            if (v<(1<<(n-1))) v+=1-(1<<n);
            c->predictor+=v;
        }
        if (c->predictor < -32768 || c->predictor>32767) return false;
        int64_t m=(int64_t)c->predictor*c->step;
        *out=m<=-1024 ? 0 : m>=1016 ? 255 : (int)(m+1028)>>3;
        return true;
    }
    return false;
}

static uint8_t dc_clip(int v) { return (uint8_t)(v<0 ? 0 : v>255 ? 255 : v); }

static int dc_more(art_job_t *job)
{
    reader_t *r=&job->r;
    dc_t *p=job->pool;
    while (r->y<r->ih) {
        while (p->col<r->iw) {
            if (p->interval) {
                if (!p->until) {
                    if (dc_byte(r,p)!=255) return 0;
                    int tag=dc_byte(r,p);
                    for (int i=0;tag==255 && i<64;i++) tag=dc_byte(r,p);
                    if (tag!=(int)(0xd0+(p->restart++&7))) return 0;
                    for (unsigned i=0;i<p->planes;i++) p->plane[i].predictor=0;
                    p->bit_count=0;
                    p->until=p->interval;
                }
                p->until--;
            }
            for (unsigned i=0;i<p->planes;i++) {
                struct dc_plane *c=&p->plane[p->scan[i]];
                for (unsigned b=0;b<c->h*c->v;b++)
                    if (!dc_value(r,p,c,&c->value[b])) return 0;
            }
            for (unsigned y=0;y<p->high;y++) {
                uint8_t *rgb=r->stripe+(r->iw*y+p->col)*3;
                for (unsigned x=0;x<p->wide && p->col+x<r->iw;x++) {
                    int v[3]={0,128,128};
                    for (unsigned i=0;i<p->planes;i++) {
                        const struct dc_plane *c=&p->plane[i];
                        v[i]=c->value[(y*c->v/p->high)*c->h+x*c->h/p->wide];
                    }
                    int cb=v[1]-128,cr=v[2]-128;
                    *rgb++=p->rgb ? v[0] : dc_clip(v[0]+((359*cr+128)>>8));
                    *rgb++=p->rgb ? v[1] : dc_clip(v[0]-((88*cb+183*cr+128)>>8));
                    *rgb++=p->rgb ? v[2] : dc_clip(v[0]+((454*cb+128)>>8));
                }
            }
            p->col+=p->wide;
            if ((p->col&15)==0 && r->enough && r->enough()) return -1;
        }
        p->col=0;
        for (unsigned y=0;y<p->high && r->y<r->ih;y++) {
            if (!row(r,r->stripe+r->iw*y*3)) return 0;
        }
        if (r->enough && r->enough()) return -1;
    }
    return 1;
}
