/* --------------------------------------------------------------------------
 * Syntax highlighting of the line being edited at the prompt.
 *
 * isocline calls the highlighter on every change to the line, with the
 * whole line, and keeps the styles it is given by byte position.  This
 * is a tokenizer of its own, not the lexer in input.c, which works on
 * the interpreter's reader state and reports errors; here an unfinished
 * string or comment is simply coloured to the end of the line.
 *
 * Each kind of token has a named style, defined in defineHighlightStyles
 * from the terminal's own palette, so that it suits light and dark
 * themes.  isocline shows no colour when NO_COLOR is set.
 * ------------------------------------------------------------------------*/
#include "prelude.h"
#include "highlight.h"
#include <ctype.h>
#include <string.h>

#define STYLE_KEYWORD "cupid-keyword"
#define STYLE_CONSTRUCTOR "cupid-constructor"
#define STYLE_NUMBER "cupid-number"
#define STYLE_STRING "cupid-string"
#define STYLE_COMMENT "cupid-comment"
#define STYLE_COMMAND "cupid-command"

void defineHighlightStyles(void) {
    ic_style_def(STYLE_KEYWORD, "ansi-magenta");
    ic_style_def(STYLE_CONSTRUCTOR, "ansi-yellow");
    ic_style_def(STYLE_NUMBER, "ansi-cyan");
    ic_style_def(STYLE_STRING, "ansi-green");
    ic_style_def(STYLE_COMMENT, "ansi-darkgray italic");
    ic_style_def(STYLE_COMMAND, "ansi-blue bold");
}

void highlightCommand(ic_highlight_env_t *henv, long from, long count) {
    ic_highlight(henv, from, count, STYLE_COMMAND);
}

static const char *keywords[] = {
    "case",   "class",  "data",     "default", "deriving", "do",      "else",
    "forall", "family", "foreign",  "if",      "import",   "in",      "infix",
    "infixl", "infixr", "instance", "let",     "module",   "newtype", "of",
    "then",   "type",   "where",    0};

/* Symbols that are syntax rather than operators */
static const char *reservedOps[] = {"..", ":",  "::", "=", "\\", "|",
                                    "<-", "->", "@",  "~", "=>", 0};

static bool isSymbol(unsigned char c) {
    return c != '\0' && strchr("!#$%&*+./<=>?@\\^|-~:", c) != NULL;
}

/* A byte of an identifier; any byte of a UTF-8 sequence counts, so that
 * Unicode letters stay inside the identifier they belong to */
static bool isIdChar(unsigned char c) {
    return isalnum(c) || c == '_' || c == '\'' || c >= 0x80;
}

static bool inList(const char **words, const char *s, long len) {
    for (; *words; ++words)
        if ((long)strlen(*words) == len && strncmp(*words, s, len) == 0)
            return true;
    return false;
}

/* The end of a string or character literal that starts at s[i] with
 * quote, or of the line if it is not closed */
static long skipLiteral(const char *s, long i, char quote) {
    for (i++; s[i] && s[i] != quote; i++)
        if (s[i] == '\\' && s[i + 1])
            i++;
    return s[i] ? i + 1 : i;
}

/* The end of a block comment that starts at s[i], counting nested ones */
static long skipBlockComment(const char *s, long i) {
    int depth = 0;
    while (s[i]) {
        if (s[i] == '{' && s[i + 1] == '-') {
            depth++;
            i += 2;
        } else if (s[i] == '-' && s[i + 1] == '}') {
            i += 2;
            if (--depth == 0)
                return i;
        } else
            i++;
    }
    return i;
}

/* The end of a number that starts at s[i] */
static long skipNumber(const char *s, long i) {
    if (s[i] == '0' && strchr("xXoObB", s[i + 1]) &&
        isxdigit((unsigned char)s[i + 2])) {
        for (i += 2; isxdigit((unsigned char)s[i]) || s[i] == '_'; i++)
            ;
        return i;
    }
    while (isdigit((unsigned char)s[i]) || s[i] == '_')
        i++;
    if (s[i] == '.' && isdigit((unsigned char)s[i + 1]))
        for (i++; isdigit((unsigned char)s[i]); i++)
            ;
    if ((s[i] == 'e' || s[i] == 'E') &&
        (isdigit((unsigned char)s[i + 1]) ||
         ((s[i + 1] == '+' || s[i + 1] == '-') &&
          isdigit((unsigned char)s[i + 2]))))
        for (i += 2; isdigit((unsigned char)s[i]); i++)
            ;
    return i;
}

void highlightHaskell(ic_highlight_env_t *henv, const char *s, long i) {
    while (s[i]) {
        unsigned char c = (unsigned char)s[i];
        long start = i;

        if (c == '{' && s[i + 1] == '-') {
            i = skipBlockComment(s, i);
            ic_highlight(henv, start, i - start, STYLE_COMMENT);
        } else if (c == '"') {
            i = skipLiteral(s, i, '"');
            ic_highlight(henv, start, i - start, STYLE_STRING);
        } else if (c == '\'') {
            /* a character literal; a quote after an identifier is part
             * of it and never gets here */
            long end = skipLiteral(s, i, '\'');
            if (end - i <= 8 && s[end - 1] == '\'' && end - i > 2) {
                ic_highlight(henv, start, end - start, STYLE_STRING);
                i = end;
            } else
                i++;
        } else if (isdigit(c)) {
            i = skipNumber(s, i);
            ic_highlight(henv, start, i - start, STYLE_NUMBER);
        } else if (isupper(c)) {
            /* a constructor or type, or a qualified name: Data.List.map
             * is a variable, Data.Map.Map a type */
            long last = i;
            for (;;) {
                while (isIdChar((unsigned char)s[i]))
                    i++;
                if (s[i] == '.' && isupper((unsigned char)s[i + 1])) {
                    last = ++i;
                    continue;
                }
                if (s[i] == '.' &&
                    (islower((unsigned char)s[i + 1]) || s[i + 1] == '_')) {
                    last = ++i;
                    while (isIdChar((unsigned char)s[i]))
                        i++;
                }
                break;
            }
            if (isupper((unsigned char)s[last]))
                ic_highlight(henv, start, i - start, STYLE_CONSTRUCTOR);
        } else if (isIdChar(c)) {
            while (isIdChar((unsigned char)s[i]))
                i++;
            if (inList(keywords, s + start, i - start))
                ic_highlight(henv, start, i - start, STYLE_KEYWORD);
        } else if (isSymbol(c)) {
            bool dashes = true;
            while (isSymbol((unsigned char)s[i])) {
                dashes = dashes && s[i] == '-';
                i++;
            }
            if (dashes && i - start >= 2) { /* a line comment */
                i = start + (long)strlen(s + start);
                ic_highlight(henv, start, i - start, STYLE_COMMENT);
            } else if (inList(reservedOps, s + start, i - start))
                ic_highlight(henv, start, i - start, STYLE_KEYWORD);
        } else
            i++;
    }
}
