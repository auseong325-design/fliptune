// The main thread owns the preview and input. A cooperative decoder only
// sees a private, frozen grey buffer. Only the Wi-Fi worker uses sockets.
static void start(void);
static bool joining, confirmed, refused;
static uint32_t expected_code;
static link_enrollment invite;
static link_strokes *stroke;

typedef struct {
    void *room;
    uint8_t grey[CAMERA_W*CAMERA_H];
    uint16_t preview[CAMERA_W*CAMERA_H];
    qr_code_t result;
    qr_state_t state;
    uint32_t slice, last, seen;
    volatile bool quit, ready;
} finder;
static finder *finder_now;

static bool qr_pause(void)
{
    finder *f=finder_now;
    if (!f->quit && cpuGetTiming()-f->slice >= BUS_CLOCK/200)
    {
        cothread_yield_irq(IRQ_VBLANK);
        f->slice=cpuGetTiming();
    }
    return !f->quit;
}

static int decode_qr(void *unused)
{
    (void)unused;
    finder *f=finder_now;
    f->slice=cpuGetTiming();
    f->state=qr_read(f->room,f->grey,CAMERA_W,CAMERA_H,&f->result,qr_pause);
    f->ready=true;
    decoding=false;
    return 0;
}

static void stop_camera(void)
{
    if (!finder_now) return;
    finder_now->quit=true;
    while (decoding) cothread_yield_irq(IRQ_VBLANK);
    camera_stop();
    view.preview=NULL;
    if (finder_now->room)
    {
        mbedtls_platform_zeroize(finder_now->room,qr_read_room(CAMERA_W,CAMERA_H));
        free(finder_now->room);
    }
    mbedtls_platform_zeroize(finder_now,sizeof(*finder_now));
    free(finder_now);
    finder_now=NULL;
    ui_repaint();
}

static void camera_problem(void)
{
    stop_camera();
    view.camera_failed=true;
    view.revision++;
}

static void show_camera(bool inner)
{
    stop_camera();
    view.inner=inner;
    view.no_qr=view.camera_failed=false;
    phase(PC_CAMERA);
    finder_now=calloc(1,sizeof(*finder_now));
    if (finder_now)
    {
        finder_now->room=malloc(qr_read_room(CAMERA_W,CAMERA_H));
        finder_now->seen=cpuGetTiming();
        if (finder_now->room && camera_start_one(inner?0:1)) return;
    }
    camera_problem();
}

static void cancel_setup(void)
{
    stop_camera();
    view.trace=NULL;
    if (stroke)
    {
        mbedtls_platform_zeroize(stroke,sizeof(*stroke));
        free(stroke);
        stroke=NULL;
    }
    joining=false;
    expected_code=0;
    mbedtls_platform_zeroize(&invite,sizeof(invite));
    mbedtls_platform_zeroize(&view.pad,sizeof(view.pad));
    view.code=0;
}

static bool confirm_pc(uint32_t code, bool scanned)
{
    uint32_t until=cpuGetTiming();
    expected_code=code;
    confirmed=scanned;
    if (!scanned)
    {
        view.seconds=45;
        phase(PC_PIN);
        while (!confirmed && !refused && !stopping && !elapsed(until,45))
        {
            unsigned left=45-(cpuGetTiming()-until)/BUS_CLOCK;
            if (left!=view.seconds) { view.seconds=(uint8_t)left; view.revision++; }
            cothread_yield_irq(IRQ_VBLANK);
        }
    }
    expected_code=0;
    if (!confirmed || stopping || refused) return false;
    view.code=code;
    phase(PC_APPROVE);
    io_time=cpuGetTiming();
    return true;
}

static void begin_setup(void)
{
    cancel_setup();
    if (!link_new_card(&session,config_root())) { phase(PC_KEEP); return; }
    stroke=calloc(1,sizeof(*stroke));
    if (!stroke || !link_stroke_begin(stroke))
    {
        cancel_setup();
        phase(PC_NO_RAM);
        return;
    }
    view.moves=0;
    view.trace=stroke->trace;
    view.pen=false;
    phase(PC_DRAW);
}

static void enroll_now(void)
{
    stop_camera();
    joining=true;
    confirmed=refused=false;
    invite.confirm=confirm_pc;
    start();
}

static bool setup_tick(void)
{
    if (view.phase!=PC_DRAW && view.phase!=PC_METHOD && view.phase!=PC_CAMERA) return false;
    if (keysHeld()&KEY_LID)
    {
        cancel_setup();
        phase(PC_READY);
        return true;
    }
    app_activity();
    if (view.phase==PC_DRAW && stroke)
    {
        if (keysHeld()&KEY_TOUCH)
        {
            touchPosition at;
            touchRead(&at);
            if (at.px>=11 && at.px<245 && at.py>=56 && at.py<128 &&
                link_stroke(stroke,at.px,at.py,(uint32_t)at.rawx<<16|at.rawy,
                            (uint32_t)at.z1<<16|at.z2,cpuGetTiming(),REG_VCOUNT))
            {
                view.pen=true;
                view.moves=stroke->count;
                view.revision++;
                if (stroke->count==LINK_MOVES)
                {
                    bool ok=link_stroke_end(stroke,&invite);
                    view.trace=NULL;
                    free(stroke);
                    stroke=NULL;
                    phase(ok?PC_METHOD:PC_NO_SEED);
                }
            }
        }
        else if (view.pen) { view.pen=false; view.revision++; }
    }
    if (view.phase!=PC_CAMERA || !finder_now) return true;
    finder *f=finder_now;
    if (f->ready)
    {
        f->ready=false;
        if (f->state==QR_READ && !f->result.binary && !f->result.parts &&
            link_ticket(&invite,f->result.text,f->result.size))
        {
            enroll_now();
            return true;
        }
        if (f->state==QR_READ || f->state==QR_SEEN)
        {
            view.no_qr=true;
            view.revision++;
        }
    }
    int state=camera_tick();
    if (state==CAMERA_FAILED || elapsed(f->seen,7))
    {
        camera_problem();
        return true;
    }
    const uint16_t *pixels=state==CAMERA_LIVE?camera_view():NULL;
    if (!pixels) return true;
    f->seen=cpuGetTiming();
    bool scan=!decoding && !f->ready && (!f->last || f->seen-f->last>=BUS_CLOCK/5);
    for (int y=0;y<CAMERA_H;y++)
        for (int x=0;x<CAMERA_W;x++)
        {
            int pos=y*CAMERA_W+x;
            unsigned c=pixels[pos];
            f->preview[y*CAMERA_W+(view.inner?CAMERA_W-1-x:x)]=(uint16_t)c|0x8000;
            if (scan) f->grey[pos]=(uint8_t)(2*(c&31)+5*((c>>5)&31)+((c>>10)&31));
        }
    view.preview=f->preview;
    if (scan)
    {
        f->last=f->seen;
        decoding=true;
        if (cothread_create(decode_qr,NULL,12*1024,COTHREAD_DETACHED)<0)
        {
            decoding=false;
            camera_problem();
        }
    }
    return true;
}

// Explicit invitation mode only. The normal HMAC beacon is unchanged.
// A QR directs unicast offers to one IP and pins its fingerprint. The
// no-camera path accepts a chosen address only, not the first responder.
static bool find_invitation(void)
{
    if (invite.scanned && !media_lan(view.ip,mask,invite.target)) return false;
    int fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if (fd<0) return false;
    int on=1;
    struct sockaddr_in addr={0};
    addr.sin_family=AF_INET;
    addr.sin_port=htons(LINK_PORT);
    if (ioctl(fd,FIONBIO,&on) || bind(fd,(struct sockaddr *)&addr,sizeof(addr)))
    {
        closesocket(fd);
        return false;
    }
    direct=manual=false;
    view.peer=invite.target?invite.target:(view.ip&mask)|1u;
    view.search_target=invite.target!=0;
    view.octet=3;
    phase(PC_OFFER);
    uint32_t began=cpuGetTiming(), sent=0, trying=0, seen[6]={0};
    bool selected=false;
    while (!stopping && !elapsed(began,95))
    {
        uint32_t now=cpuGetTiming();
        if (direct && !invite.target && media_lan(view.ip,mask,view.peer))
        {
            invite.target=view.peer;
            view.search_target=true;
            manual=false;
            phase(PC_OFFER);
        }
        if (invite.target && !trying) trying=now;
        if (invite.target && elapsed(trying,10))
        {
            if (invite.scanned) break; // never silently fall back to an unpinned PC
            invite.target=trying=sent=0;
            view.search_target=direct=false;
            view.offered=view.picked=0;
            view.revision++;
        }
        if (invite.target && (!sent || now-sent>=BUS_CLOCK))
        {
            addr.sin_addr.s_addr=htonl(invite.target);
            sendto(fd,"DII1",4,0,(struct sockaddr *)&addr,sizeof(addr));
            sent=now;
        }
        struct sockaddr_in from={0};
        socklen_t length=sizeof(from);
        uint8_t *packet=session.data;
        int n=recvfrom(fd,packet,1309,0,(struct sockaddr *)&from,&length);
        uint32_t ip=ntohl(from.sin_addr.s_addr);
        if (n>8 && n<=1308 && ntohs(from.sin_port)==LINK_PORT && media_lan(view.ip,mask,ip)
            && !memcmp(packet,"DIP1",4) && !memcmp(packet+4,&from.sin_addr.s_addr,4))
        {
            if (invite.target)
            {
                if (link_offer(&session,packet,(size_t)n,ip))
                {
                    view.peer=ip;
                    selected=true;
                    break;
                }
            }
            else
            {
                unsigned i=0;
                while (i<view.offered && view.candidates[i]!=ip) i++;
                if (i<6)
                {
                    if (i==view.offered)
                    {
                        view.candidates[i]=ip;
                        view.offered++;
                        view.revision++;
                    }
                    seen[i]=now;
                }
            }
        }
        // Never move a pending selection to a different host.
        for (unsigned j=0; !invite.target && j<view.offered; )
        {
            if (now-seen[j]<5*BUS_CLOCK) { j++; continue; }
            --view.offered;
            for (unsigned k=j;k<view.offered;k++)
            {
                view.candidates[k]=view.candidates[k+1];
                seen[k]=seen[k+1];
            }
            if (view.picked>j || (view.picked && view.picked>=view.offered)) --view.picked;
            view.revision++;
        }
        cothread_yield_irq(IRQ_VBLANK);
    }
    closesocket(fd);
    return selected && !stopping;
}

static bool setup_input(uint32_t down, uint32_t rep)
{
    uint32_t keys=rep|down;
    int x=-1,y=-1;
    if (down&KEY_TOUCH)
    {
        touchPosition at;
        touchRead(&at);
        x=at.px;
        y=at.py;
    }
    if (!worker && (view.phase==PC_DRAW || view.phase==PC_METHOD || view.phase==PC_CAMERA))
    {
        if (view.phase==PC_DRAW && y>=159 && x<83 && !view.pen) down|=KEY_B;
        if (view.phase!=PC_DRAW && y>=153)
            down |= x<85?KEY_B:x<171?KEY_Y:KEY_A;
        if (down&KEY_B)
        {
            if (view.phase==PC_CAMERA)
            {
                stop_camera();
                phase(PC_METHOD);
            }
            else
            {
                cancel_setup();
                phase(PC_READY);
            }
        }
        else if (view.phase==PC_CAMERA)
        {
            if ((down&KEY_X) || (y>=96 && y<=137 && x>=48 && x<208)) show_camera(!view.inner);
            else if (down&KEY_Y) enroll_now();
            else if (down&KEY_A)
            {
                if (!finder_now) show_camera(view.inner);
                else finder_now->last=0;
            }
        }
        else if (view.phase==PC_METHOD)
        {
            if (down&KEY_Y) enroll_now();
            else if (down&KEY_A) show_camera(false);
        }
        return true;
    }
    if (!worker && view.phase!=PC_USB && view.phase!=PC_REGISTERED && view.phase!=PC_KEEP && y>=123 && y<156 && x>=55 && x<201)
    {
        begin_setup();
        return true;
    }
    if (!worker) return false;
    if (view.phase==PC_PIN)
    {
        if ((down&KEY_B) || (y>=0 && y<31 && x<60))
        {
            stopping=true;
            phase(PC_ENDING);
            return true;
        }
        unsigned i=view.pad.selected;
        if (keys&KEY_LEFT) i=i/3*3+(i+2)%3;
        else if (keys&KEY_RIGHT) i=i/3*3+(i+1)%3;
        else if (keys&KEY_UP) i=(i+9)%12;
        else if (keys&KEY_DOWN) i=(i+3)%12;
        if (view.pad.selected!=i) { view.pad.selected=(uint8_t)i; view.revision++; }
        int key=-1;
        if (down&KEY_A) key=(int)i;
        else if (down&KEY_X) key=9;
        else if (down&KEY_START) key=11;
        else if (x>=6 && x<250 && y>=38 && y<190 &&
                 (x-6)%82<78 && (y-38)%38<34) key=(y-38)/38*3+(x-6)/82;
        if (key>=0 && !confirmed && !refused)
        {
            enum link_edit edited=link_digit(&view.pad,(unsigned)key,expected_code);
            confirmed=edited==LINK_MATCH;
            refused=edited==LINK_REJECT;
            view.revision++;
        }
        return true;
    }
    if (view.phase==PC_OFFER)
    {
        if (down&KEY_B || (y>=157 && x<83)) { stopping=true; phase(PC_ENDING); return true; }
        if (invite.target) return true;
        if (y>=157) down|=x<166?KEY_Y:KEY_A;
        if (down&KEY_Y)
        {
            manual=true;
            direct=false;
            view.invalid_ip=!media_lan(view.ip,mask,view.peer);
            phase(PC_MANUAL);
            return true;
        }
        if (!view.offered) return true;
        unsigned i=view.picked;
        if (keys&(KEY_UP|KEY_LEFT)) i=(i+view.offered-1)%view.offered;
        else if (keys&(KEY_DOWN|KEY_RIGHT)) i=(i+1)%view.offered;
        if (x>=5 && x<251 && y>=44 && y<149)
        {
            unsigned j=(unsigned)(y-44)/35*2+(x>=128);
            if (j<view.offered) i=j;
        }
        if (view.picked!=i) { view.picked=(uint8_t)i; view.revision++; }
        if (down&KEY_A)
        {
            view.peer=invite.target=view.candidates[i];
            view.search_target=true;
            view.revision++;
        }
        return true;
    }
    if (view.phase==PC_MANUAL && joining && ((down&KEY_Y) || (y>=157 && x>=83 && x<166)))
    {
        manual=direct=false;
        phase(PC_OFFER);
        return true;
    }
    return false;
}
