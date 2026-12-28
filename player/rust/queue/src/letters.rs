//! Compare text without changing tags, displayed names or paths. Keep the
//! common ASCII and Hangul cases cheap and never allocate per library entry.
use crate::library::CHO;

fn plain(c: char) -> char {
    match c {
        'à' | 'á' | 'â' | 'ã' | 'ä' | 'å' | 'ā' | 'ă' | 'ą' | 'ǎ' | 'ạ'..='ặ' => 'a',
        'ç' | 'ć' | 'ĉ' | 'ċ' | 'č' => 'c',
        'ď' | 'đ' | 'ð' => 'd',
        'è' | 'é' | 'ê' | 'ë' | 'ē' | 'ĕ' | 'ė' | 'ę' | 'ě' | 'ẹ'..='ệ' => 'e',
        'ĝ' | 'ğ' | 'ġ' | 'ģ' => 'g',
        'ĥ' | 'ħ' => 'h',
        'ì' | 'í' | 'î' | 'ï' | 'ĩ' | 'ī' | 'ĭ' | 'į' | 'ı' | 'ǐ' | 'ỉ' | 'ị' => 'i',
        'ĵ' => 'j',
        'ķ' => 'k',
        'ĺ' | 'ļ' | 'ľ' | 'ł' => 'l',
        'ñ' | 'ń' | 'ņ' | 'ň' => 'n',
        'ò' | 'ó' | 'ô' | 'õ' | 'ö' | 'ø' | 'ō' | 'ŏ' | 'ő' | 'ǒ' | 'ơ' | 'ọ'..='ợ' => {
            'o'
        }
        'ŕ' | 'ŗ' | 'ř' => 'r',
        'ś' | 'ŝ' | 'ş' | 'š' | 'ș' => 's',
        'ţ' | 'ť' | 'ț' => 't',
        'ù' | 'ú' | 'û' | 'ü' | 'ũ' | 'ū' | 'ŭ' | 'ů' | 'ű' | 'ų' | 'ǔ' | 'ư' | 'ụ'..='ự' => {
            'u'
        }
        'ŵ' | 'ẁ' | 'ẃ' | 'ẅ' => 'w',
        'ý' | 'ÿ' | 'ŷ' | 'ỳ'..='ỹ' => 'y',
        'ź' | 'ż' | 'ž' => 'z',
        'ά' => 'α',
        'έ' => 'ε',
        'ή' => 'η',
        'ί' | 'ϊ' | 'ΐ' => 'ι',
        'ό' => 'ο',
        'ύ' | 'ϋ' | 'ΰ' => 'υ',
        'ώ' => 'ω',
        'ς' => 'σ',
        'أ' | 'إ' | 'آ' | 'ٱ' => 'ا',
        'ک' => 'ك',
        'ی' | 'ى' => 'ي',
        '’' | 'ʻ' | 'ʼ' => '\'',
        _ => c,
    }
}

fn kana(c: char) -> u32 {
    const NARROW: [char; 56] = [
        'を', 'ぁ', 'ぃ', 'ぅ', 'ぇ', 'ぉ', 'ゃ', 'ゅ', 'ょ', 'っ', 'ー', 'あ', 'い', 'う', 'え',
        'お', 'か', 'き', 'く', 'け', 'こ', 'さ', 'し', 'す', 'せ', 'そ', 'た', 'ち', 'つ', 'て',
        'と', 'な', 'に', 'ぬ', 'ね', 'の', 'は', 'ひ', 'ふ', 'へ', 'ほ', 'ま', 'み', 'む', 'め',
        'も', 'や', 'ゆ', 'よ', 'ら', 'り', 'る', 'れ', 'ろ', 'わ', 'ん',
    ];
    match c {
        'ァ'..='ヶ' => c as u32 - 0x60,
        'ｦ'..='ﾝ' => NARROW[c as usize - 0xff66] as u32,
        _ => c as u32,
    }
}

pub(crate) fn letters(text: &str) -> impl Iterator<Item = u32> + '_ {
    let mut chars = text.chars();
    let mut tail = None;
    core::iter::from_fn(move || {
        if let Some(next) = tail.take() {
            return Some(next);
        }
        loop {
            let c = chars.next()?;
            let n = c as u32;
            return Some(match c {
                ' '
                | '\t'
                | '-'
                | '_'
                | '.'
                | '/'
                | '·'
                | '\u{3000}'
                | '\u{a0}'
                | '\u{0300}'..='\u{036f}'
                | '\u{0640}'
                | '\u{064b}'..='\u{065f}'
                | '\u{0591}'..='\u{05bd}'
                | '\u{05bf}'
                | '\u{05c1}'
                | '\u{05c2}' => continue,
                '\0'..='\x7f' => c.to_ascii_lowercase() as u32,
                '\u{1100}'..='\u{1112}' => CHO[(n - 0x1100) as usize] as u32,
                'Ａ'..='Ｚ' | 'ａ'..='ｚ' | '０'..='９' => {
                    ((n - 0xfee0) as u8).to_ascii_lowercase() as u32
                }
                '가'..='힣' | '一'..='鿿' | '\u{3105}'..='\u{318e}' => n,
                'ぁ'..='ヶ' | 'ｦ'..='ﾝ' => {
                    let u = kana(c);
                    let mut rest = chars.clone();
                    let voiced = match rest.next() {
                        Some('\u{3099}' | 'ﾞ') => match char::from_u32(u)? {
                            'う' => 'ゔ' as u32,
                            'か' | 'き' | 'く' | 'け' | 'こ' | 'さ' | 'し' | 'す' | 'せ' | 'そ'
                            | 'た' | 'ち' | 'つ' | 'て' | 'と' | 'は' | 'ひ' | 'ふ' | 'へ'
                            | 'ほ' => u + 1,
                            _ => u,
                        },
                        Some('\u{309a}' | 'ﾟ')
                            if matches!(char::from_u32(u)?, 'は' | 'ひ' | 'ふ' | 'へ' | 'ほ') =>
                        {
                            u + 2
                        }
                        _ => u,
                    };
                    if voiced != u {
                        chars = rest;
                    }
                    voiced
                }
                'ß' | 'ẞ' => {
                    tail = Some('s' as u32);
                    's' as u32
                }
                'Æ' | 'æ' | 'Œ' | 'œ' => {
                    tail = Some('e' as u32);
                    (if matches!(c, 'Æ' | 'æ') { 'a' } else { 'o' }) as u32
                }
                _ => plain(c.to_lowercase().next().unwrap_or(c)) as u32,
            });
        }
    })
}
