/*
 * Processing options/toggles.
 *
 *
 */
#include "prelude.h"
#include "storage.h"
#include "connect.h"
#include "errors.h"
#include "machdep.h"
#include "strutil.h"
#include "opts.h"
#include "char.h"

/* --------------------------------------------------------------------------
 * Flags and options:
 * ------------------------------------------------------------------------*/
bool preludeLoaded = false;

bool showStats = false;   /* true => print stats after eval  */
bool addType = false;     /* true => print type with value   */
bool useShow = true;      /* true => use Text/show printer   */
bool displayIO = false;   /* true => use printer for IO result*/
bool useDots = false;     /* true => use dots in progress    */
bool listScripts = false; /* true => list scripts after loading*/
bool quiet = true;        /* true => don't show progress     */
bool printing = false;    /* true => currently printing value*/
char *cupidEdit = 0;      /* String for editor command       */
char *prompt = 0;         /* Prompt string                   */

bool showInstRes = false;

bool printTypeUseDefaults = false;

/* --------------------------------------------------------------------------
 * Keeping track of current file:
 * ------------------------------------------------------------------------*/
static char *lastEdit = 0; /* Name of script to edit (if any) */
static int lastLine = 0;   /* Editor line number (if possible)*/

/* Keep name of last file to edit */
void setLastEdit(char *fname, int line) {
    if (lastEdit) {
        free(lastEdit);
    }
    lastEdit = strCopy(fname);
    lastLine = line;
}

char *getLastEdit(int *pLastLine) {
    if (pLastLine)
        *pLastLine = lastLine;
    return lastEdit;
}

/* --------------------------------------------------------------------------
 * Setting of command line options:
 * ------------------------------------------------------------------------*/

static bool toggleSet(Char, bool);
static void togglesIn(bool);
static void readOptionsIn(char *, bool);

struct options toggle[] =
    {/* List of command line toggles    */
     {'s', "Print no. reductions/cells after eval", &showStats},
     {'t', "Print type after evaluation", &addType},
     {'g', "Print no. cells free after gc", &gcMessages},
     {'.', "Print dots to show progress", &useDots},
     {'q', "Print nothing to show progress", &quiet},
     {'Q', "Qualify names when printing", &useQualifiedNames},
     {'w', "Always show which modules are loaded", &listScripts},
     {'k', "Show kind errors in full", &kindExpert},
     {'o', "Allow overlapping instances", &allowOverlap},
     {'O', "Allow unsafe overlapping instances", &allowUnsafeOverlap},
     {'u', "Use \"show\" to display results", &useShow},
     {'I', "Display results of IO programs", &displayIO},
     {'T', "Apply 'defaulting' when printing types", &printTypeUseDefaults},
     {'x', "Explain instance resolution", &showInstRes},
/* Conditional toggles: */
#if DEBUG_CODE
     {'D', "Debug: show generated G code", &debugCode},
#endif
     {0, 0, 0}};

/* Change command line options from Cupid command line */
void setOptions(void) {
    char *s;
    if ((s = readFilename()) != 0) {
        do {
            if (!processOption(s)) {
                errHead(0);
                errPrintf("Option string must begin with `+' or `-'");
                errFail();
            }
        } while ((s = readFilename()) != 0);
    } else {
        optionInfo();
    }
}

/* Set command line toggle; false if there is no toggle c */
static bool toggleSet(Char c, bool state) {
    int i;
    for (i = 0; toggle[i].c; ++i)
        if (toggle[i].c == c) {
            *toggle[i].flag = state;
            return true;
        }
    return false;
}

/* Print current list of toggles in given state */
static void togglesIn(bool state) {
    int count = 0;
    int i;
    for (i = 0; toggle[i].c; ++i)
        if (*toggle[i].flag == state) {
            if (count == 0)
                Putchar((char)(state ? '+' : '-'));
            Putchar(toggle[i].c);
            count++;
        }
    if (count > 0)
        Putchar(' ');
}

/* Print the options and what they do: for :set and for cupid --help */
void optionList(void) {
    static char *fmts = "%-5s%s\n";
    static char *fmtc = "%-5c%s\n";
    int i;

    Printf("TOGGLES: groups begin with +/- to turn options on/off resp.\n");
    for (i = 0; toggle[i].c; ++i) {
        Printf(fmtc, toggle[i].c, toggle[i].description);
    }

    Printf("\nOTHER OPTIONS: (leading + or - makes no difference)\n");
    Printf(fmts, "hnum", "Set heap size (cannot be changed within Cupid)");
    Printf(fmts, "pstr", "Set prompt string to str");
    Printf(fmts, "rstr", "Set repeat last expression string to str");
    Printf(fmts, "Pstr", "Set search path for modules to str");
    Printf(fmts, "Sstr", "Set list of source file suffixes to str");
    Printf(fmts, "Estr", "Use editor setting given by str");
    Printf(fmts, "cnum", "Set constraint cutoff limit");
    Printf(fmts, "Fstr", "Set preprocessor filter to str");
    Printf(fmts, "Xstr", "Read str as more options (for #! lines)");
#if PROFILING
    Printf(fmts, "dnum",
           "Gather profiling statistics every <num> reductions\n");
#endif
}

/* Print information about command line settings */
void optionInfo(void) {
    optionList();
    Printf("\nCurrent settings: ");
    togglesIn(true);
    togglesIn(false);
    Printf("-h%d", heapSize);
    Printf(" -p");
    printString(prompt);
    Printf(" -r");
    printString(repeatStr);
    Printf(" -c%d", cutoff);
    Printf("\nSearch path     : -P");
    printString(cupidPath);
    Printf("\nSource suffixes : -S");
    printString(cupidSuffixes);
    Printf("\nEditor setting  : -E");
    printString(cupidEdit);
    Printf("\nPreprocessor    : -F");
    printString(preprocessor);
#if PROFILING
    Printf("\nProfile interval: -d%d", profiling ? profInterval : 0);
#endif
    Putchar('\n');
}

/* --------------------------------------------------------------------------
 * Reading and processing option strings:
 * ------------------------------------------------------------------------*/

/* Read options from string */
void readOptions(char *options, bool freeUp) {
    readOptionsIn(options, false);
    if (options && freeUp) {
        free(options);
    }
}

/* --------------------------------------------------------------------------
 * Tokenising option strings:
 *
 * Option strings come from the command line, from CUPIDFLAGS and from
 * the argument of -X, and they are split into words here.
 * They do not go through the global input stream: there is only one, and a -X
 * nested inside an option string would reset it, losing everything after that
 * -X.
 *
 * Words are separated
 * by white space.  A double quote begins a quoted section, which ends at the
 * next quote and may contain spaces; inside it \", \\ and "\ " stand for a
 * quote, a backslash and a space, and a backslash before anything else is an
 * ordinary backslash.  Outside quotes "\ " also stands for a space.  No
 * other escape is recognised, so that a backslash in a Windows path name
 * means itself.
 * ------------------------------------------------------------------------*/

#define MAX_OPTION_WORD 4000 /* longest word an option string may hold */

struct optScan {         /* the state of a scan over an option string */
    char *at;            /* where the character at the scan position  */
                         /* starts                                    */
    char *rest;          /* the part of the string not read yet       */
    Char c;              /* the character at the scan position, or 0  */
                         /* at the end of the string                  */
    char *out;           /* where the next character of the word goes */
    char *word;          /* the buffer the word is built in           */
    char *start;         /* where the word being read starts          */
    const char *problem; /* why the string cannot be read, or 0       */
};

/* Advance one character */
static void optSkip(struct optScan *sc) {
    char *at = sc->rest;
    sc->at = at;
    if (*at == '\0') { /* ExtractChar would step past the NUL */
        sc->c = '\0';
        return;
    }
    sc->c = ExtractChar(sc->rest);
    if (sc->rest == at) /* a malformed encoding decodes to nothing */
        sc->rest = at + 1;
}

/* Add a character to the word, unless it is full */
static void optSave(struct optScan *sc, Char c) {
    if (sc->out > sc->word + MAX_OPTION_WORD - MAX_CHAR_ENCODING) {
        sc->problem = "a word is longer than the 4000 characters allowed";
        return;
    }
    AddChar(c, sc->out);
}

/* The next word of the option string, or 0 when there are none left. The word
 * is in the scan's buffer until the next call.  If the word cannot be read,
 * the scan's problem says why. */
static char *optWord(struct optScan *sc) {
    while (sc->c != '\0' && isIn(sc->c, SPACE))
        optSkip(sc);
    if (sc->c == '\0')
        return 0;

    sc->start = sc->at;
    sc->out = sc->word;
    while (sc->c != '\0' && !isIn(sc->c, SPACE)) {
        if (sc->c == '"') {
            optSkip(sc);
            while (sc->c != '\0' && sc->c != '"') {
                if (sc->c == '\\') {
                    optSkip(sc);
                    if (sc->c == '"' || sc->c == ' ' || sc->c == '\\') {
                        optSave(sc, sc->c);
                        optSkip(sc);
                    } else {
                        optSave(sc, '\\');
                    }
                } else {
                    optSave(sc, sc->c);
                    optSkip(sc);
                }
            }
            if (sc->c != '"') {
                sc->problem = "a closing quote, '\"', was expected";
                break;
            }
            optSkip(sc);
        } else {
            Char saved = sc->c;
            optSkip(sc);
            if (saved == '\\' && sc->c == ' ') {
                optSave(sc, ' ');
                optSkip(sc);
            } else {
                optSave(sc, saved);
            }
        }
    }
    *sc->out = '\0';
    return sc->word;
}

static void unknownOption(const char *, char, bool);
static void badOption(const char *, const char *, bool);
static bool processOptionIn(char *, bool);

/* Read options from string.  A word that is not an option, or one the
 * tokenizer cannot read, is a mistake like an unknown option: it ends
 * cupid if strict is true, and otherwise gives a warning, after which
 * the other words still apply. */
static void readOptionsIn(char *options, bool strict) {
    struct optScan sc;
    char *s;

    if (options) {
        if (!charTabBuilt) /* optWord classifies with isIn() */
            initCharTab();
        sc.word = (char *)malloc(MAX_OPTION_WORD + 1);
        if (!sc.word) {
            errHead(0);
            errPrintf("Out of memory reading options");
            errFail();
        }
        sc.rest = options;
        sc.problem = 0;
        optSkip(&sc); /* prime the scan with the first character */
        while ((s = optWord(&sc)) != 0)
            if (sc.problem) {
                badOption(sc.start, sc.problem, strict);
                break;
            } else if (*s && !processOptionIn(s, strict))
                unknownOption(s, 0, strict);
        free(sc.word);
    }
}

/* --------------------------------------------------------------------------
 * Options that cannot be used:
 *
 * A word on cupid's command line that looks like an option but names none
 * is an error, and cupid stops before it does anything else.  Otherwise a
 * mistyped option would be taken apart into toggles: --bogus would warn
 * about - and b, then turn off o, g, u and s.  In CUPIDFLAGS or after :set
 * the same word gives a warning, and the other options still apply.
 *
 * These messages, like the other complaints about options below, go to
 * the standard error.  The standard output is flushed first, so that a
 * message comes after the prompt it answers when both go to one pipe.
 * ------------------------------------------------------------------------*/

/* End cupid over a mistake on its command line: say what it is, point to
 * cupid --help, and exit with status 2, which tells it apart from a
 * program that failed to load (1).  A program's own exitWith can still
 * give 2.  The message goes straight to the standard error, past any
 * output sink, as it is about how cupid was started. */
void commandLineError(const char *fmt, ...) {
    va_list ap;

    FlushStdout();
    fflush(stdout);
    fputs("cupid: ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputs("\nRun cupid --help for the usage and options.\n", stderr);
    fflush(stderr);
    exit(2);
}

/* word names no option: c is the toggle in it that does not exist, or 0
 * if word is not an option at all */
static void unknownOption(const char *word, char c, bool strict) {
    FlushStdout();
    if (strict) {
        if (c)
            commandLineError("unknown toggle `%c' in %s", c, word);
        commandLineError("unknown option %s", word);
    }
    if (c)
        FPrintf(stderr, "Warning: unknown toggle `%c'; ignoring.\n", c);
    else
        FPrintf(stderr, "Warning: unknown option %s; ignoring.\n", word);
    FFlush(stderr);
}

/* The option word cannot be used, for the reason why: an error that ends
 * cupid if strict is true, and otherwise a warning, after which the word
 * has no effect */
static void badOption(const char *word, const char *why, bool strict) {
    if (strict)
        commandLineError("%s: %s", word, why);
    FlushStdout();
    FPrintf(stderr, "Warning: %s: %s; ignoring it.\n", word, why);
    FFlush(stderr);
}

static bool optionNumber(const char *, const char *, bool, int *);

/* Process string s for options, return false if none found. */
bool processOption(char *s) {
    return processOptionIn(s, false);
}

/* Process s, a word of cupid's command line, as processOption() does, but
 * end cupid with a message if s looks like an option and is not one. */
bool processCommandLineOption(char *s) {
    return processOptionIn(s, true);
}

/* Process string s for options, return false if none found.  An unknown
 * option ends cupid if strict is true, and gives a warning if not. */
static bool processOptionIn(char *s, bool strict) {
    char *word = s;
    bool state;

    if (s[0] == '-')
        state = false;
    else if (s[0] == '+')
        state = true;
    else
        return false;

    /* There are no long options here, and a sign alone sets nothing */
    if ((s[0] == '-' && s[1] == '-') || s[1] == '\0') {
        unknownOption(word, 0, strict);
        return true;
    }

    while (*++s)
        switch (*s) {
        case 'p':
            if (s[1]) {
                if (prompt)
                    free(prompt);
                prompt = strCopy(s + 1);
            }
            return true;

        case 'r':
            if (s[1]) {
                if (repeatStr)
                    free(repeatStr);
                repeatStr = strCopy(s + 1);
            }
            return true;

#if PROFILING
        case 'd': { /* random choice of letter - ADR   */
            int i;
            if (!optionNumber(word, s + 1, strict, &i))
                return true;
            if (i > 0) {
                profiling = true;
                profInterval = i;
            } else {
                profiling = false;
                /* To keep the profiling test efficient(?)
                                * we dont actually disable the gathering
                                * of profiling statistics - we just gather
                                * them very infrequently. ADR
                                */
                profInterval = MAXPOSINT;
            }
        }
            return true;
#endif

        case 'P': {
            char *prelLoc;
            char *savedPath;

            savedPath = cupidPath;
            if (*(s + 1) == '\0') {
                cupidPath = uniqPath(strCopy(CUPIDPATH));
            } else {
                cupidPath = substPath(s + 1, cupidPath ? cupidPath : "");
            }
            prelLoc = findMPathname(STD_PRELUDE);
            /* prelLoc points to static storage, don't free. */
            if (!prelLoc) {
                if (cupidPath)
                    free(cupidPath);
                cupidPath = savedPath;
                badOption(word, "the Prelude is not on this search path",
                          strict);
            } else {
                if (savedPath)
                    free(savedPath);
            }
            return true;
        }

        case 'S': {
            char *saveSuffixes = cupidSuffixes;
            if (*(s + 1) == '\0')
                cupidSuffixes = strCopy(CUPIDSUFFIXES);
            else
                cupidSuffixes = substPath(s + 1, cupidSuffixes);
            if (!findMPathname(STD_PRELUDE)) {
                free(cupidSuffixes);
                cupidSuffixes = saveSuffixes;
                badOption(word, "no Prelude file has these suffixes", strict);
            } else {
                free(saveSuffixes);
            }
            return true;
        }

        case 'E':
            if (cupidEdit)
                free(cupidEdit);
            cupidEdit = strCopy(s + 1);
            return true;

        case 'F':
            if (preprocessor)
                free(preprocessor);
            preprocessor = strCopy(s + 1);
            if (preprocessor && strlen(preprocessor) == 0) {
                free(preprocessor);
                preprocessor = NULL;
            }
            return true;

            /* re-parse options (useful with #!) */
        case 'X':
            readOptionsIn(s + 1, strict);
            return true;

        case 'h': {
            int n;
            if (optionNumber(word, s + 1, strict, &n))
                setHeapSize(n);
        }
            return true;

        case 'c': {
            int cutcand;
            if (!optionNumber(word, s + 1, strict, &cutcand))
                return true;
            if (cutcand >= 1 && cutcand <= 1024)
                cutoff = cutcand;
            else
                badOption(word, "the cutoff must be from 1 to 1024", strict);
        }
            return true;

            /* warnings about obsolete options */

        case 'e':
        case 'f':
        case 'N':
        case 'W':
        case 'G':
            FlushStdout();
            FPrintf(stderr, "Warning: ignoring obsolete %c%c option.\n",
                    state ? '+' : '-', *s);
            return true;

        case 'L':
            FlushStdout();
            FPrintf(
                stderr,
                "Warning: +L is no longer supported for cupid --ffi - put the argument (without +L) *after* the module - ignoring it.\n");
            return true;

        default:
            if (strcmp("98", s) == 0) {
                /* the extensions are always enabled */
                FlushStdout();
                FPrintf(stderr, "Warning: ignoring obsolete %c98 option.\n",
                        state ? '+' : '-');
                return true;
            }
            if (!toggleSet(*s, state))
                unknownOption(word, *s, strict);
            break;
        }
    return true;
}

/* Return true if 's' looks like an option */
bool isOption(char *s) {
    return (s && (s[0] == '-' || s[0] == '+'));
}

void setHeapSize(int n) {
    hpSize = n;
    if (hpSize < MINIMUMHEAP)
        hpSize = MINIMUMHEAP;
    else if (MAXIMUMHEAP && hpSize > MAXIMUMHEAP)
        hpSize = MAXIMUMHEAP;
    if (heapBuilt() && hpSize != heapSize) {
        FPrintf(stderr, "Cannot change heap size\n");
        FFlush(stderr);
    } else {
        heapSize = hpSize;
    }
}

/* Read the number s, the value in the option word, into *n.  It may end
 * in one of the multipliers k, M and G, in either case.  If it is not a
 * number, report that with badOption() and return false. */
static bool optionNumber(const char *word, const char *s, bool strict, int *n) {
    int value = 0, scale = 1;

    if (!isascii(*s) || !isdigit((unsigned char)*s)) {
        badOption(word, "a number was expected", strict);
        return false;
    }
    do {
        int d = *s++ - '0';
        if (value > (MAXPOSINT - d) / 10) {
            badOption(word, "the number is too large", strict);
            return false;
        }
        value = 10 * value + d;
    } while (isascii(*s) && isdigit((unsigned char)*s));

    switch (*s) {
    case 'k':
    case 'K':
        scale = 1000;
        ++s;
        break;
#if MAXPOSINT > 1000000 /* waste of time on 16 bit systems */
    case 'm':
    case 'M':
        scale = 1000000;
        ++s;
        break;
#endif
#if MAXPOSINT > 1000000000
    case 'g':
    case 'G':
        scale = 1000000000;
        ++s;
        break;
#endif
    default: /* no multiplier */
        break;
    }
    if (*s != '\0') {
        badOption(word, "the number is followed by something else", strict);
        return false;
    }
    if (value > MAXPOSINT / scale) {
        badOption(word, "the number is too large", strict);
        return false;
    }
    *n = value * scale;
    return true;
}

/* --------------------------------------------------------------------------
 * Process the options entries in an argv-vector:
 * ------------------------------------------------------------------------*/
void processOptionVector(int argc, char *argv[]) {
    int i;

    for (i = 1; i < argc; ++i) { /* process command line arguments  */
        /* optionsFirst() has put only options here */
        if (argv[i] && argv[i][0] && !processCommandLineOption(argv[i]))
            commandLineError("unknown option %s", argv[i]);
    }
}

/*
 * Read option settings from sources other than the command line: the
 * CUPIDFLAGS environment variable.
 */
void readOptionSettings(void) {

    readOptions(fromEnv("CUPIDFLAGS", ""), false);
}
