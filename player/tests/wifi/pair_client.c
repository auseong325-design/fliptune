// A simulated DSi on raw pipes. No real SD card, network device or identity.
#include <stdbool.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include "enroll.h"
#include "../../studio.twl/qr_read.h"

static link_client c;
static link_enrollment enroll;
static bool online, scan, refused, wrong;
static int send_bytes(void *ctx,const unsigned char *p,size_t n)
{
    (void)ctx;
    return (int)write(1,p,n>331?331:n);
}
static int receive_bytes(void *ctx,unsigned char *p,size_t n)
{
    (void)ctx;
    return (int)read(0,p,n>247?247:n);
}
static bool wait_io(link_client *p,bool w) { (void)p; (void)w; return true; }
static void phase(link_client *p,enum link_phase n) { (void)p; online=n==LINK_CONNECTED; }
static void activity(link_client *p) { (void)p; }
static void read_exact(void *buf,size_t n)
{
    uint8_t *p=buf;
    while (n) { ssize_t got=read(0,p,n); assert(got>0); p+=got; n-=got; }
}
static bool confirm(uint32_t code, bool scanned)
{
    assert(scan==scanned);
    // Test pipe only. The harness compares both independently computed
    // values and never records live pairing material in its results.
    fprintf(stderr,"TEST %06u\n",code);
    if (scanned) return true;
    link_pad pad={0};
    for (int i=0; i<3; i++)
    {
        char text[8];
        snprintf(text,sizeof(text),"%06u",wrong?(code+1)%1000000:code);
        for (int j=0;j<6;j++) assert(link_digit(&pad,text[j]=='0'?10:(unsigned)(text[j]-'1'),code)==LINK_EDIT);
        enum link_edit r=link_digit(&pad,11,code);
        if (!wrong) return r==LINK_MATCH;
        assert(r==(i==2?LINK_REJECT:LINK_MISS));
    }
    refused=true;
    return false;
}

static void inputs(void)
{
    link_strokes s;
    assert(link_stroke_begin(&s));
    for (int i=0;i<1000;i++) link_stroke(&s,27,41,42,0,1024*i,3);
    assert(s.count==1 && !link_stroke_end(&s,&enroll));
    assert(link_stroke_begin(&s));
    for (unsigned i=0;i<LINK_MOVES;i++)
        assert(link_stroke(&s,i,27,i<128?0:i*997+1,0,1047*i,3));
    assert(link_stroke_end(&s,&enroll));
    // A fresh, test-only host random seed for this transport.
    FILE *f=fopen("/dev/urandom","rb");
    assert(f && fread(enroll.seed,1,32,f)==32 && !fclose(f));
    link_pad pad={0};
    assert(link_digit(&pad,11,0)==LINK_EDIT);
    for (int i=0;i<5;i++) link_digit(&pad,10,0);
    assert(link_digit(&pad,11,0)==LINK_EDIT);
    assert(link_digit(&pad,0,0)==LINK_EDIT);
    assert(link_digit(&pad,9,0)==LINK_EDIT && pad.n==5);
    assert(link_digit(&pad,10,0)==LINK_EDIT && link_digit(&pad,11,0)==LINK_MATCH);
}

static void camera(void)
{
    uint8_t pixels[256*192];
    read_exact(pixels,sizeof(pixels));
    void *room=malloc(qr_read_room(256,192));
    qr_code_t out={0};
    assert(room && qr_read(room,pixels,256,192,&out,NULL)==QR_READ);
    assert(!out.binary && !out.parts && link_ticket(&enroll,out.text,out.size));
    assert(!link_ticket(&enroll,out.text,out.size-1));
    assert(!link_ticket(&enroll,out.text+1,out.size-1));
    char temp[160]={0};
    memcpy(temp,out.text,out.size);
    temp[2]='3';
    assert(!link_ticket(&enroll,temp,out.size));
    temp[2]='D';
    memset(temp+out.size-32,'0',32);
    assert(!link_ticket(&enroll,temp,out.size));
    free(room);
}

int main(int argc,char **argv)
{
    assert(argc==3);
    signal(SIGPIPE,SIG_IGN);
    assert(chdir(argv[2])==0);
    argv[2]="./";
    const char *mode=argv[1];
    bool reconnect=!strcmp(mode,"reconnect");
    scan=!strcmp(mode,"qr") || !strcmp(mode,"inner");
    wrong=!strcmp(mode,"wrong");
    c.send=send_bytes;
    c.recv=receive_bytes;
    c.wait=wait_io;
    c.phase=phase;
    c.activity=activity;
    if (reconnect)
    {
        assert(!link_new_card(&c,argv[2]));
        assert(link_pair(&c,argv[2]));
    }
    else
    {
        inputs();
        c.enroll=&enroll;
        enroll.confirm=confirm;
        assert(link_new_card(&c,argv[2]));
        if (scan) camera();
        uint8_t size[4], offer[1310];
        read_exact(size,4);
        unsigned n=link_u32(size);
        assert(n>8 && n<=1308);
        read_exact(offer,n);
        uint32_t ip=0xc0a81406;
        assert(!link_offer(&c,offer,n,ip+1));
        assert(!link_offer(&c,offer,8,ip));
        if (scan)
        {
            offer[22]^=1;
            assert(!link_offer(&c,offer,n,ip));
            offer[22]^=1;
        }
        assert(link_offer(&c,offer,n,ip));
    }
    enum link_failure result=link_session(&c,(uint32_t)clock(),(uint32_t)time(NULL));
    if (reconnect) return online && result==LINK_LOST?0:3;
    if (wrong) return refused && result==LINK_AUTH?0:4;
    if (!strcmp(mode,"blocked")) return result==LINK_WRITE?0:5;
    if (!strcmp(mode,"cancel")) return result==LINK_AUTH?0:6;
    return result==LINK_PAIRED && link_pair(&c,argv[2])?0:7;
}
