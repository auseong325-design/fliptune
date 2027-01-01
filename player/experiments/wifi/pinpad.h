#ifndef MUSIC_WIFI_PINPAD_H
#define MUSIC_WIFI_PINPAD_H
#include <stdint.h>
#include <string.h>
// Three rows of digits followed by <, 0, OK. Keep the count separate so
// leading zeroes and an unfilled field can never be confused.
typedef struct { uint8_t digit[6], n, selected, errors; } link_pad;
enum link_edit { LINK_EDIT, LINK_MATCH, LINK_MISS, LINK_REJECT };
static inline enum link_edit link_digit(link_pad *pad, unsigned index, uint32_t expected)
{
    if (index>11) return LINK_EDIT;
    if (index==11 && pad->n!=6) return LINK_EDIT;
    pad->selected=(uint8_t)index;
    if (index==9)
    {
        if (pad->n) pad->digit[--pad->n]=0;
    }
    else if (index==11)
    {
        uint32_t value=0;
        for (int i=0;i<6;i++) value=value*10+pad->digit[i];
        memset(pad->digit,0,6);
        pad->selected=pad->n=0;
        if (value==expected) return LINK_MATCH;
        return ++pad->errors>=3 ? LINK_REJECT : LINK_MISS;
    }
    else if (pad->n<6)
    {
        pad->digit[pad->n++]=(uint8_t)(index==10?0:index+1);
        if (pad->n==6) pad->selected=11;
    }
    return LINK_EDIT;
}

#endif
