# Locales

The C library knows the locale names of macOS 26, such as `en_US.UTF-8` or `ja_JP.SJIS`.  
The data does not come from macOS. It is generated from public sources and compiled into the C library.

[Differences from macOS](../differences.md#locales-and-text) lists what differs.

## Generated tables

| Table in `libc/locale/` | Content | Generator | Source |
|---|---|---|---|
| `locale-data.h` | number, money and date formats, month names | `gen-locale-data.py` | FreeBSD, CLDR |
| `collation-data.h` | sort order | `gen-collation-data.py` | Unicode (DUCET), CLDR |
| `unicode-data.h` | classes, case and width of Unicode characters | `gen-unicode-data.c` | glibc |
| `cjk-data.h` | the same for Chinese, Japanese and Korean encodings | `gen-cjk-data.py` | FreeBSD, Unicode |
| `iconv-tables.h` | conversion tables of `iconv` | `gen-iconv-tables.py` | FreeBSD, Unicode, musl, WHATWG |

`gen-cjk-data.py` and `gen-iconv-tables.py` are in [tools](../../../tools), the others in  
[src/macho-runtime/tools](../../../src/macho-runtime/tools).  
Do not edit the tables. Change the generator, run it again and commit both files.

The larger tables are only linked into static programs that call `setlocale`, `newlocale` or `uselocale`.

## Encodings

`wchar_t` contains the Unicode value in UTF-8 locales.  
In the Asian encodings it contains the bytes of the character as one number, as on macOS.  
Code that expects Unicode in `wchar_t` is therefore wrong for these locales.

A program starts in the C locale, where every byte is one character.  
It gets the locale of the user only when it calls `setlocale(LC_ALL, "")`.  
The variables `LANG` and `LC_*` come from the host, so set them with `--env` for a test that depends on them.
