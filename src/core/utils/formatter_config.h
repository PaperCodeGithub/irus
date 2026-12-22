#ifndef IRUS_FORMATTER_CONFIG_H
#define IRUS_FORMATTER_CONFIG_H

/* ============ ALL SETTINGS AND THEIR DEFAULTS ============ */

/* true/false switches */
#define IRUS_FORMAT_BOOLS(X) \
    X(ansi, 1)              /* master switch for all colors and styles */ \
    X(streaming, 1)         /* word by word; 0 = line by line */ \
    X(code_highlighting, 1) /* syntax colors inside code blocks */ \
    X(line_highlight, 1)    /* background behind code block lines */ \
    X(inline_code_style, 1) \
    X(bold, 1) \
    X(italic, 1) \
    X(underline, 1) \
    X(strikethrough, 1) \
    X(headings_bold, 1) \
    X(headings_underline, 1) \
    X(tables, 1) \
    X(links, 1) \
    X(math, 1)              /* LaTeX to Unicode */

#define IRUS_FORMAT_INTS(X) \
    X(code_indent, 4) \
    X(rule_width, 20)

/* Colors are ANSI SGR parameters ("38;5;N" text, "48;5;N" background,
 * "38;2;R;G;B" true color). "" means no color. The rest are symbols. */
#define IRUS_FORMAT_STRINGS(X) \
    X(code_bg, "48;5;236") \
    X(inline_bg, "48;5;237") \
    X(inline_fg, "38;5;215") \
    X(keyword_color, "38;5;176") \
    X(string_color, "38;5;114") \
    X(number_color, "38;5;215") \
    X(comment_color, "38;5;245") \
    X(function_color, "38;5;75") \
    X(heading_color, "") \
    X(link_color, "") \
    X(bullet, "•") \
    X(task_open, "☐") \
    X(task_done, "☑") \
    X(quote_bar, "│") \
    X(rule_char, "─") \
    X(table_vertical, "│") \
    X(table_horizontal, "─") \
    X(table_cross, "┼")

#define IRUS_FORMAT_VALUE_SIZE 32

typedef struct
{
#define X(name, def) int name;
    IRUS_FORMAT_BOOLS(X)
    IRUS_FORMAT_INTS(X)
#undef X
#define X(name, def) char name[IRUS_FORMAT_VALUE_SIZE];
    IRUS_FORMAT_STRINGS(X)
#undef X
} IRUSFormatterConfig;

/* The live settings. Change them before formatting, from any C file. */
extern IRUSFormatterConfig irus_format_config;

/* 0 on success, -1 for an unknown key or invalid value. */
int formatter_config_set(const char *key, const char *value);

/* Applies the "formatter" object of a JSON config file.
 * Returns the number of rejected settings, or -1 if the file cannot be
 * read or is not valid JSON (settings are then left unchanged). */
int formatter_config_load(const char *path);

#endif