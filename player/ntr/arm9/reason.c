// Never use a file name or a decoder's free-form explanation as a key.
#include <string.h>
#include "decoder.h"
#include "lang.h"

const char *lang_reason(const char *error)
{
    if (language_id <= LANG_EN) return decoder_reason(error, language_en);
    if (!error || !*error) return T(T_CANNOT_PLAY);
    if (strstr(error, "_dsmusic")) return TX("코덱 파일 확인", "Check _dsmusic/codecs");
    if (strstr(error, "needs a DSi")) return TX("DSi 전용", "DSi only");
    if (strstr(error, "memory") || strstr(error, "too large")) return T(T_LOW_MEMORY);
    if (strstr(error, "issing")) return TX("파일 없음", "Its file is missing");
    if (strstr(error, "amaged") || strstr(error, "nvalid") || strstr(error, "Bad "))
        return TX("손상된 파일", "Its file is damaged");
    if (strstr(error, "Read error") || strstr(error, "Cannot open") || strstr(error, "Cannot reopen"))
        return TX("파일 읽기 실패", "Cannot read the file");
    if (strstr(error, "unsupported") || strstr(error, "Unsupported") || strstr(error, "not supported"))
        return TX("형식을 확인하세요", "Check format or encoding.");
    return T(T_CANNOT_PLAY);
}
