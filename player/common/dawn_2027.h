// SPDX-License-Identifier: GPL-3.0-only
// Dawn 2027. Render into the 132 x 17 detail band that the deck already
// restores. DAWN_SPAN takes x, y, width and an opaque RGB555 colour.
#ifndef DAWN_SPAN
#error Define DAWN_SPAN before including this file.
#endif
static inline void dawn_harbour(DAWN_TARGET target, unsigned tick)
{
    // No wrap through the middle of the water. The skiff enters and leaves
    // behind the printed headlands. No sprite or texture RAM is required.
    const unsigned p = tick % 284u;
    const int x = 108 + (int)(p/2u);
    const int y = 111 + (int)((p/7u)&1u);
    if (x >= 122 && x <= 239)
    {
        for (int i=0;i<10;++i)
        {
            DAWN_SPAN(x-i/3, y-10+i, 1+i/3, 0xfbff);
            if (i>=2) DAWN_SPAN(x+2, y-10+i, 1+(i-2)/3, 0x90bc);
        }
        DAWN_SPAN(x, y-10, 1, 0xa4a2);
        DAWN_SPAN(x-5, y, 12, 0xa4a2);
        DAWN_SPAN(x-4, y+1, 9, 0xa4a2);
        DAWN_SPAN(x-6, y+2, 9, 0xc3be);
    }
    for (unsigned i=0;i<4;++i)
    {
        unsigned phase = (tick+17*i)%31u;
        if (phase<7)
        {
            int k=133+(int)i*29;
            int line=111+(int)(i%3u);
            DAWN_SPAN(k-1,line,3,0xdfff);
            if (phase>1 && phase<5)
            {
                DAWN_SPAN(k,line-1,1,0xf7ff);
                DAWN_SPAN(k,line+1,1,0xf7ff);
            }
        }
    }
}
// A 32-pixel clockwork train. Only the clipped, visible spans are written.
// Stable seed positions keep flakes and track lights in phase after each step.
static inline void snow_village(DAWN_TARGET target, unsigned tick)
{
    const int left = 116;
    const int end = 246;
    const int front = left + (int)(tick % 172u) - 4;
    for (int i=0;i<15;++i)
    {
        int x=left+(i*37+11)%127 + (int)(((tick+7*i)/7u)&1u);
        int y=100+(int)((tick/2u+5u*i)%13u);
        DAWN_SPAN(x,y,1,0xffff);
    }
    for (int car=0;car<3;++car)
    {
        int x=front-9-11*car;
        if (x>=end || x+10<=left) continue;
        int a=x<left ? left : x;
        int b=x+10>end ? end : x+10;
        DAWN_SPAN(a,105,b-a,0xffff);
        for (int y=106;y<111;++y) DAWN_SPAN(a,y,b-a,0x98da);
        DAWN_SPAN(a,111,b-a,0x9022);
        for (int i=1;i<10;i+=3)
        {
            if (x+i<left || x+i>=end-1) continue;
            DAWN_SPAN(x+i,107,2,0xaeff);
            DAWN_SPAN(x+i,108,2,0x9abf);
        }
        if (!car && x+7>=left && x+7<end-1)
        {
            DAWN_SPAN(x+7,103,2,0xa042);
            DAWN_SPAN(x+7,104,2,0xa042);
            DAWN_SPAN(x+7,109,2,0xc3ff);
        }
    }
}
#undef DAWN_SPAN
#undef DAWN_TARGET
