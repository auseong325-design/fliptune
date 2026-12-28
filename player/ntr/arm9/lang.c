#include <stdlib.h>
#include <string.h>
#include "lang.h"
#include "resource.h"
#include "../../arm9/source/keycaps.h"

static const char *const ko[T_COUNT] = {
    [T_FAVORITES] = "즐겨찾기",
    [T_DRAWER] = "서랍",
    [T_SETTINGS] = "설정",
    [T_EMPTY] = "음악 파일이 없습니다",
    [T_NO_CARD] = "카드를 읽을 수 없습니다 (DLDI)",
    [T_TRUNCATED] = "목록의 일부만 읽었습니다",
    [T_CANNOT_PLAY] = "재생할 수 없는 파일입니다",
    [T_DECODE_ERROR] = "손상된 부분을 건너뛰었습니다",
    [T_FAV_ADDED] = "즐겨찾기에 추가했습니다",
    [T_FAV_REMOVED] = "즐겨찾기에서 뺐습니다",
    [T_FAV_FULL] = "즐겨찾기가 가득 찼습니다",
    [T_SAVE_FAILED] = "카드에 저장하지 못했습니다",
    [T_SHUFFLE_ON] = "셔플 켬",
    [T_SHUFFLE_OFF] = "셔플 끔",
    [T_REPEAT_OFF] = "반복 끔",
    [T_REPEAT_ALL] = "전체 반복",
    [T_REPEAT_ONE] = "한 곡 반복",
    [T_RESUMED] = "이어 듣기",
    [T_NOTHING] = "재생 중인 곡이 없습니다",
    [T_LOW_MEMORY] = "메모리가 부족합니다",
    [T_SET_LANGUAGE] = "언어",
    [T_SET_RESUME] = "이어 듣기",
    [T_SET_LID] = "덮개를 닫으면",
    [T_SET_SOUND] = "출력",
    [T_SET_SCREEN] = "화면 자동 끄기",
    [T_SET_PALETTE] = "테마",
    [T_SET_SHUFFLE] = "셔플",
    [T_SET_REPEAT] = "반복",
    [T_V_LANGUAGE] = "한국어",
    [T_V_OFF] = "끔",
    [T_V_ON] = "켬",
    [T_V_RESUME_PAUSED] = "일시정지로 시작",
    [T_V_RESUME_PLAY] = "바로 재생",
    [T_V_LID_KEEP] = "계속 재생",
    [T_V_LID_SLEEP] = "일시정지 후 절전",
    [T_V_SOUND_SRC] = "32 kHz 고음질",
    [T_V_SOUND_DIRECT] = "원본 속도 (저전력)",
    [T_V_NEVER] = "안 함",
    [T_V_30S] = "30초",
    [T_V_1M] = "1분",
    [T_V_3M] = "3분",
    [T_V_REPEAT_ALL] = "전체",
    [T_V_REPEAT_ONE] = "한 곡",
    [T_INFO_CPU] = "CPU",
    [T_INFO_MEMORY] = "메모리",
    [T_INFO_VERSION] = "버전",
    [T_BUFFERING_SLOW] = "카드 읽기가 느립니다",
    [T_SEEKING] = "위치를 찾는 중 · 버튼을 누르면 멈춤",
};

static const char *const en[T_COUNT] = {
    [T_FAVORITES] = "Favorites",
    [T_DRAWER] = "Drawer",
    [T_SETTINGS] = "Settings",
    [T_EMPTY] = "No music files",
    [T_NO_CARD] = "Cannot read the card (DLDI)",
    [T_TRUNCATED] = "Only part of the list loaded",
    [T_CANNOT_PLAY] = "Cannot play this file",
    [T_DECODE_ERROR] = "Skipped a damaged part",
    [T_FAV_ADDED] = "Added to favorites",
    [T_FAV_REMOVED] = "Removed from favorites",
    [T_FAV_FULL] = "Favorites are full",
    [T_SAVE_FAILED] = "Could not save to the card",
    [T_SHUFFLE_ON] = "Shuffle on",
    [T_SHUFFLE_OFF] = "Shuffle off",
    [T_REPEAT_OFF] = "Repeat off",
    [T_REPEAT_ALL] = "Repeat all",
    [T_REPEAT_ONE] = "Repeat one",
    [T_RESUMED] = "Resumed",
    [T_NOTHING] = "Nothing is playing",
    [T_LOW_MEMORY] = "Out of memory",
    [T_SET_LANGUAGE] = "Language",
    [T_SET_RESUME] = "Resume",
    [T_SET_LID] = "Lid closed",
    [T_SET_SOUND] = "Output",
    [T_SET_SCREEN] = "Screens off after",
    [T_SET_PALETTE] = "Theme",
    [T_SET_SHUFFLE] = "Shuffle",
    [T_SET_REPEAT] = "Repeat",
    [T_V_LANGUAGE] = "English",
    [T_V_OFF] = "Off",
    [T_V_ON] = "On",
    [T_V_RESUME_PAUSED] = "Start paused",
    [T_V_RESUME_PLAY] = "Play at once",
    [T_V_LID_KEEP] = "Keep playing",
    [T_V_LID_SLEEP] = "Pause and sleep",
    [T_V_SOUND_SRC] = "32 kHz high quality",
    [T_V_SOUND_DIRECT] = "Native rate (low power)",
    [T_V_NEVER] = "Never",
    [T_V_30S] = "30 s",
    [T_V_1M] = "1 min",
    [T_V_3M] = "3 min",
    [T_V_REPEAT_ALL] = "All",
    [T_V_REPEAT_ONE] = "One",
    [T_INFO_CPU] = "CPU",
    [T_INFO_MEMORY] = "Memory",
    [T_INFO_VERSION] = "Version",
    [T_BUFFERING_SLOW] = "The card is reading slowly",
    [T_SEEKING] = "Finding the position. A button stops it",
};

typedef struct {
    const char *code, *name, *english;
    uint32_t location, crc;
    uint16_t packed, bytes;
} language_t;

#include "locale_data.inc"

_Static_assert(sizeof(languages) / sizeof(*languages) == LANGUAGE_COUNT, "language IDs");
enum { WORDS = sizeof(word_keys) / sizeof(*word_keys) };
bool language_en;
unsigned language_id;
static bool low_memory;
// Permanent storage keeps outstanding UI references in bounds. Only the
// selected language is resident. Scratch space is returned before drawing.
static uint8_t data[LANGUAGE_BYTES] __attribute__((aligned(32)));

#include "../../arm9/source/key_layout.inc"

static unsigned offset(const uint8_t *table, unsigned index)
{
    uint16_t pos;
    memcpy(&pos, table + 2 * index, sizeof(pos));
    return pos;
}

#include "../../arm9/source/language_lookup.inc"

const char *language_name(unsigned id) { return languages[id < LANGUAGE_COUNT ? id : LANG_EN].name; }
const char *language_description(unsigned id) { return languages[id < LANGUAGE_COUNT ? id : LANG_EN].english; }
const char *language_code(unsigned id) { return languages[id < LANGUAGE_COUNT ? id : LANG_EN].code; }
bool language_low_memory(void) { return low_memory; }

// LZ10 flags and references, without the four-byte header. Sizes and CRC
// come from the ROM, never the SD card. Check both ends of every copy.
static bool expand(const uint8_t *src, unsigned length, uint8_t *out, unsigned size)
{
    unsigned at = 0, n = 0;
    while (at < length && n < size)
    {
        unsigned flags = src[at++];
        for (unsigned bit = 128; bit && n < size; bit >>= 1)
        {
            if (at == length) return false;
            unsigned b = src[at++];
            if (!(flags & bit)) { out[n++] = b; continue; }
            if (at == length) return false;
            unsigned count = 3 + (b >> 4), distance = 1 + ((b & 15) << 8) + src[at++];
            if (distance > n || count > size - n) return false;
            for (unsigned j = 0; j < count; j++, n++) out[n] = out[n - distance];
        }
    }
    if (at != length || n != size || size <= 2 * WORDS || out[size - 1]) return false;
    for (unsigned i = 0; i < WORDS; i++)
    {
        unsigned pos = offset(out, i);
        if (pos && (pos < 2 * WORDS || pos >= size || !out[pos] ||
                    (pos > 2 * WORDS && out[pos - 1]))) return false;
    }
    return true;
}

static bool load_table(const language_t *lang, void (*pump)(void))
{
    if (!lang->packed || !lang->bytes || lang->bytes > sizeof(data)) return false;
    // Keep the current language until a whole replacement passes all checks.
    uint8_t *raw = malloc(lang->packed + lang->bytes);
    if (!raw) { low_memory = true; return false; }
    uint8_t *next = raw + lang->packed;
    bool ok = false;
    for (int source = 0; source < 2 && !ok; source++)
    {
        if (pump) pump();
        FILE *file = resource_open("languages", source);
        if (!file) continue;
        setvbuf(file, NULL, _IONBF, 0);
        unsigned at = 0;
        if (!fseek(file, lang->location, SEEK_SET))
            while (at < lang->packed)
            {
                unsigned part = lang->packed - at;
                if (part > 4096) part = 4096;
                if (fread(raw + at, 1, part, file) != part) break;
                at += part;
                if (pump) pump();
            }
        fclose(file);
        ok = at == lang->packed && expand(raw, at, next, lang->bytes) &&
             ~resource_crc(~0u, next, lang->bytes) == lang->crc;
    }
    if (ok) memcpy(data, next, lang->bytes);
    free(raw);
    return ok;
}

bool lang_set(unsigned id, void (*pump)(void))
{
    low_memory = false;
    if (id >= LANGUAGE_COUNT) return false;
    if (language_id != id && id > LANG_EN && !load_table(&languages[id], pump)) return false;
    language_id = id;
    language_en = id != LANG_KO;
    return true;
}

const char *T(text_id_t id)
{
    if ((unsigned)id >= T_COUNT) return "";
    if (id == T_V_LANGUAGE) return language_name(language_id);
    return TX(ko[id], en[id]);
}

const char *lang_saver(unsigned index)
{
    switch (index)
    {
    case 1: return TX("벽시계", "Station clock");
    case 2: return TX("레코드", "Vinyl");
    case 3: return TX("별밤", "Starlight");
    default: return T(T_V_OFF);
    }
}
