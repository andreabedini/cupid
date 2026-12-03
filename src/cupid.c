/* --------------------------------------------------------------------------
 * Command interpreter
 *
 * The Hugs 98 system is Copyright (c) Mark P Jones, Alastair Reid, the
 * Yale Haskell Group, and the OGI School of Science & Engineering at OHSU,
 * 1994-2005, All rights reserved.  It is distributed as free software under
 * the license in the file "LICENSE", which is included in the distribution.
 * ------------------------------------------------------------------------*/

#include "prelude.h"
#include "storage.h"
#include "command.h"
#include "connect.h"
#include "errors.h"
#include "script.h"
#include "input.h"
#include "opts.h"
#include "strutil.h"
#include "evaluator.h"
#include "machdep.h"
#include "output.h"
#include "module.h"
#include "run.h"
#include <setjmp.h>
#if USE_ISOCLINE
# include <isocline.h>
# include "highlight.h"
# include "char.h"
#endif
#include <ctype.h>

#include <stdio.h>

static void interpreter(int, char *[], int);
static void initInterpreter(void);
static void menu(void);
static void guidance(void);
static void forHelp(void);
static void changeDir(void);
static void load(void);
static void editor(void);
static void find(void);
static void setModule(void);
static void show(void);
static void showUsage(void);
static void showtype(void);
static char *objToStr(Module, Cell);
static void info(void);
static void showCode(void);
static void trace(void);
static void printSyntax(Name);
static void showInst(Inst);
static void describe(Text);
static void listNames(void);
static void expandPath(char *, char *, unsigned int);
static void browse(void);
static void initialize(int, char *[], int);
static void printBanner(void);
static void clearEvalModule(void);
#if USE_ISOCLINE
static void completeInput(ic_completion_env_t *, const char *);
static void highlightInput(ic_highlight_env_t *, const char *, void *);
#endif

/* --------------------------------------------------------------------------
 * Local data areas:
 * ------------------------------------------------------------------------*/
static Text evalModule = 0;             /* Name of module we eval exprs in */
static bool commandFailed = false;      /* a command at the prompt failed  */
static char *defaultArgv[] = {"Cupid"}; /* program name */

/* --------------------------------------------------------------------------
 * UI interpreter initialization:
 * ------------------------------------------------------------------------*/
/* argv holds the options, then from plain on the files to load; see
 * chooseMode() */
static void initialize(int argc, char *argv[], int plain) {
    int i;

    startEvaluator();

    setLastEdit((char *)0, 0);

    cupidEdit = strCopy(fromEnv("EDITOR", NULL));

    readOptions("-p\"%s> \" -r$$", false);
    readOptionSettings();
    processOptionVector(plain, argv); /* ends cupid on an unknown option */
    printBanner();

    /* Figure out what Prelude module we're using + hoist it in. */
    if (!loadPrelude())
        fatal("Unable to load Prelude");

    /* Add an empty module as the default, to avoid being inside the Prelude */
    addScriptName(STD_EMPTY_MODULE, true);

    setScriptStableMark();

    for (i = plain; i < argc; ++i)
        addScriptName(argv[i], true);
    setCupidArgs(1, defaultArgv);

    clearEvalModule(); /* evaluate wrt last module by default */
#if USE_ISOCLINE
    ic_set_default_completer(completeInput, NULL);
    defineHighlightStyles();
    ic_set_default_highlighter(highlightInput, NULL);
#endif
    readScripts(0);
}

/* --------------------------------------------------------------------------
 * Printing the banner
 * ------------------------------------------------------------------------*/
static void printBanner(void) {
    Printf("Cupid %s, a Haskell interpreter based on Hugs 98\n", versionString);

    FlushStdout();
}

/* --------------------------------------------------------------------------
 * Choosing what to do:
 *
 * As python does, cupid runs the program in the file it is given, and
 * gives the prompt when it is given no file.  -i loads the files at the
 * prompt instead, and --ffi compiles the stubs for the foreign imports of
 * the file.  They count only among the options before the first file, and
 * they are taken out of argv here, so nothing else sees them: they are not
 * options that CUPIDFLAGS or :set could hold, where they would apply to
 * every file.
 *
 * --help (or -h on its own, as -h with a number is the heap size) and
 * --version print and exit, whatever else is on the command line.  When
 * a file is run they too count only before it, since the words after it
 * are the program's; at the prompt they count anywhere.
 * ------------------------------------------------------------------------*/
typedef enum { PROMPT_MODE, RUN_MODE, FFI_MODE, HELP_MODE, VERSION_MODE } Mode;

static void chooseMode(int *, char *[], Mode *, int *);
static void printUsage(void);

static bool isHelp(const char *arg) {
    return strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0;
}

/* Put the options of argv, from its second word, before the other words,
 * keeping the order within each group, and return where the others
 * start.  Only the words before end can be options. */
static int optionsFirst(int argc, char *argv[], int end) {
    char **others = malloc(sizeof(char *) * (size_t)argc);
    int i, nopts = 1, nothers = 0;

    if (!others)
        fatal("Out of memory reading the command line");
    for (i = 1; i < argc; ++i)
        if (i < end && isOption(argv[i]))
            argv[nopts++] = argv[i];
        else
            others[nothers++] = argv[i];
    memcpy(argv + nopts, others, sizeof(char *) * (size_t)nothers);
    free(others);
    return nopts;
}

/* Choose the mode, and arrange argv as the rest of cupid reads it: its
 * own name, the options, then from *plain on the files to load, or the
 * file to run and the program's arguments.  -- ends the options, so that
 * a file whose name begins with - or + can be given; it is taken out of
 * argv with -i and --ffi.  - on its own is refused rather than read as
 * standard input, as cupid does not read a program from there. */
static void chooseMode(int *argc, char *argv[], Mode *mode, int *plain) {
    bool interactive = false, ffi = false, help = false, version = false;
    bool stdinDash = false;
    int fileAt = 0;  /* where the first file is in the new argv, or 0 */
    int endOpts = 0; /* where the words after -- start, or 0 */
    int i, j;

    for (i = j = 1; i < *argc; ++i) {
        char *arg = argv[i];
        /* With -i, options may follow files, and so may -- */
        if (endOpts == 0 && (fileAt == 0 || interactive) &&
            strcmp(arg, "--") == 0) {
            endOpts = j;
            continue;
        }
        if (fileAt == 0 && endOpts == 0) {
            if (strcmp(arg, "-i") == 0) {
                interactive = true;
                continue;
            }
            if (strcmp(arg, "--ffi") == 0) {
                ffi = true;
                continue;
            }
            stdinDash = stdinDash || strcmp(arg, "-") == 0;
            help = help || isHelp(arg);
            version = version || strcmp(arg, "--version") == 0;
            if (!isOption(arg))
                fileAt = j;
        } else if (fileAt == 0) /* the first word after -- */
            fileAt = j;
        else if (endOpts == 0 && interactive && strcmp(arg, "-") == 0)
            stdinDash = true; /* among the options after a file */
        argv[j++] = arg;
    }
    argv[j] = NULL;
    *argc = j;
    if (endOpts == 0)
        endOpts = j;

    if (ffi || (fileAt != 0 && !interactive)) /* run, or compile stubs */
        *plain = fileAt != 0 ? fileAt : j;
    else { /* the prompt: the words after a file are not a program's */
        for (i = fileAt; i != 0 && i < endOpts; ++i) {
            help = help || isHelp(argv[i]);
            version = version || strcmp(argv[i], "--version") == 0;
        }
        *plain = optionsFirst(j, argv, endOpts);
    }

    if (help)
        *mode = HELP_MODE;
    else if (version)
        *mode = VERSION_MODE;
    else if (stdinDash)
        commandLineError(
            "reading a program from standard input (-) is not supported; give a file");
    else if (interactive && ffi)
        commandLineError("-i and --ffi cannot be used together");
    else if (ffi && fileAt == 0)
        commandLineError("--ffi needs a file");
    else
        *mode = ffi                          ? FFI_MODE
                : interactive || fileAt == 0 ? PROMPT_MODE
                                             : RUN_MODE;
}

/* --------------------------------------------------------------------------
 * cupid --help: what the command line can hold.  The options are listed
 * by optionList(), which :set also uses, so the two cannot disagree.
 * ------------------------------------------------------------------------*/
static void printUsage(void) {
    Printf(
        "Usage: cupid [option ...]                        start the prompt\n"
        "       cupid [option ...] file [argument ...]    run main in file\n"
        "       cupid [option ...] -i file-or-module ...  load them at the prompt\n"
        "       cupid [option ...] --ffi file [compiler-argument ...]\n"
        "                          compile the C stubs for the foreign imports of file\n"
        "\n"
        "Examples:\n"
        "  cupid hello.hs         run main in hello.hs\n"
        "  cupid -i hello.hs      load hello.hs and give the prompt\n"
        "  cupid +t -h4M          give the prompt, showing types, with a bigger heap\n"
        "\n"
        "MODES: before the file, and only on the command line\n"
        "-i          Load the files at the prompt instead of running main\n"
        "--ffi       Compile the stubs for the foreign imports of the file\n"
        "-h, --help  Show this help and exit\n"
        "--version   Show the version and exit\n"
        "\n");
    optionList();
    Printf(
        "\n"
        "Options are read from CUPIDFLAGS first, then from the command line.\n"
        "When a file is run, the words after it are the program's arguments.\n"
        "\n"
        "Documentation: man cupid, or https://cupid-haskell.org/docs/reference/cupid/\n"
        "Report bugs at " CUPID_ISSUES "\n");
    FlushStdout();
}

/* --------------------------------------------------------------------------
 * Cupid entry point:
 * ------------------------------------------------------------------------*/

int main(int, char *[]);

int main(int argc, char *argv[]) {
    Mode mode;
    int plain; /* where the files, or the program's arguments, start */

    CStackBase = &argc; /* Save stack base for use in gc   */

    chooseMode(&argc, argv, &mode, &plain); /* exits over a mistake */
    if (mode == HELP_MODE) {
        printUsage();
        return 0;
    }
    if (mode == VERSION_MODE) {
        Printf("cupid %s\n", versionString);
        FlushStdout();
        return 0;
    }

    if (!initSystem()) {
        Printf("%0: failed to initialize, exiting\n", (argv ? argv[0] : ""));
        return 1;
    }
    installSignalHandlers();

    if (mode != PROMPT_MODE)
        exit(runFile(argc, argv, plain, mode == FFI_MODE));

    interpreter(argc, argv, plain); /* prints the banner after the options */
    Printf("[Leaving Cupid]\n");
    exitSubsystems();
    shutdownCupid();

    /* Commands read from a file or a pipe are a script, whose caller needs
     * to know whether every command worked; a person at the terminal has
     * seen the errors already, so leaving the prompt is not a failure. */
    return commandFailed && !isatty(fileno(stdin)) ? 1 : 0;
}

/* --------------------------------------------------------------------------
 * Shutdown interpreter.
 * ------------------------------------------------------------------------*/
void shutdownCupid(void) {
    /* Let go of dynamic storage */
    if (cupidEdit) {
        free(cupidEdit);
        cupidEdit = 0;
    }
    /* empties lastEdit state (and frees it up.) */
    setLastEdit((char *)0, 0);
    stopEvaluator();
}

/* --------------------------------------------------------------------------
 * Print Menu of list of commands:
 * ------------------------------------------------------------------------*/

static struct cmd cmds[] = {
    {":help", HELP},
    {":?", HELP}, /* Hugs's name for :help */
    {":cd", CHGDIR},
    {":add", ADD},
    {":also", ADD}, /* Hugs's name for :add */
    {":type", TYPEOF},
    {":trace", TRACE},
    {":!", SYSTEM},
    {":load", LOAD},
    {":reload", RELOAD},
    {":gc", COLLECT},
    {":edit", EDIT},
    {":quit", QUIT},
    {":set", SET},
    {":find", FIND},
    {":names", NAMES},
    {":info", INFO},
    {":code", CODE},
    {":module", SETMODULE},
    {":browse", BROWSE},
    {":main", MAIN},
    {":xplain", XPLAIN},
    {":version", PNTVER},
    {":show", SHOW},
    {"", EVAL},
    {0, 0},
};

static void menu(void) {
#if USE_ISOCLINE
    Printf("LIST OF COMMANDS:  Write each name in full; Tab completes it.\n\n");
#else
    Printf("LIST OF COMMANDS:  Write each name in full.\n\n");
#endif
    Printf(":load <filenames>   load modules from specified files\n");
    Printf(":load               clear all files except prelude\n");
    Printf(":add <filenames>    read additional modules\n");
    Printf(":reload             repeat last load command\n");
    Printf(":edit <filename>    edit file\n");
    Printf(":edit               edit last module\n");
    Printf(":module <module>    set module for evaluating expressions\n");
    Printf("<expr>              evaluate expression\n");
    Printf(
        "<definitions>       define names for the expressions that follow\n");
    Printf(":{ ... :}           input over several lines\n");
    Printf(":type <expr>        print type of expression\n");
    Printf(
        ":trace <expr>       evaluate expression, printing each name entered\n");
    Printf("                    and each instruction run\n");
    Printf(":help               display this list of commands\n");
    Printf(":set <options>      set command line options\n");
    Printf(":set                help on command line options\n");
    showUsage();
    Printf(":names [pat]        list names currently in scope\n");
    Printf(":info <names>       describe named objects\n");
    Printf(":browse <modules>   browse names exported by <modules>\n");
    Printf(
        ":main <arguments>   run the main function with the given arguments\n");
    Printf(":xplain <context>   explain instance resolution for <context>\n");
    Printf(":find <name>        edit module containing definition of name\n");
    Printf(":cd dir             change directory\n");
    Printf(":code <names>       list the code compiled for named functions\n");
    Printf(":gc                 force garbage collection\n");
    Printf(":version            print Cupid version\n");
    Printf(":quit               exit Cupid interpreter\n");
}

/* Whether command c starts with the len characters of word, and no
 * entry before it for the same command does: an alias such as :also is
 * offered only when :add is not */
static bool firstStartingWith(const struct cmd *c, const char *word,
                              size_t len) {
    const struct cmd *d;
    if (c->cmdString[0] == '\0' || strlen(c->cmdString) <= len ||
        strncmp(c->cmdString, word, len) != 0)
        return false;
    for (d = cmds; d != c; ++d)
        if (d->cmdCode == c->cmdCode && d->cmdString[0] != '\0' &&
            strncmp(d->cmdString, word, len) == 0)
            return false;
    return true;
}

/* An unknown command: name the commands it is the start of, as commands
 * are not abbreviated */
static void guidance(void) {
    const char *word = commandWord();
    size_t len = strlen(word);
    const struct cmd *c;
    int found = 0;

    Printf("Unknown command %s", word);
    for (c = cmds; c->cmdString; ++c)
        if (firstStartingWith(c, word, len))
            Printf("%s %s", found++ == 0 ? "; did you mean" : " or",
                   c->cmdString);
    if (found > 0)
        Printf("?\n");
    else {
        Printf(".  ");
        forHelp();
    }
}

static void forHelp(void) {
    Printf("Type :help for help.\n");
}

/* --------------------------------------------------------------------------
 * Change directory command:
 * ------------------------------------------------------------------------*/

/*
 * Poor man's path expansion: expand out a bare ~ or a leading ~/
 * expandedPath must have room for maxLen bytes, including the terminating
 * NUL; a path (or its expansion) that does not fit is a clean error, not
 * a truncated copy.
 */
static void expandPath(char *origPath, char *expandedPath,
                       unsigned int maxLen) {

    if (!origPath) {
        return;
    }

    /* If the original path is "~" or starts with "~/", expand it. */
    if (*origPath == '~' && (origPath[1] == '/' || origPath[1] == '\0')) {
        char *home = getenv("HOME");
        if (!home) {
            errHead(0);
            errPrintf(
                "Cannot expand \"~\": the HOME environment variable is not set");
            errFail();
        }
        if ((unsigned)snprintf(expandedPath, maxLen, "%s%s", home,
                               origPath + 1) >= maxLen) {
            errHead(0);
            errPrintf("Path \"%s\" is too long", origPath);
            errFail();
        }
        return;
    }
    if ((unsigned)snprintf(expandedPath, maxLen, "%s", origPath) >= maxLen) {
        errHead(0);
        errPrintf("Path \"%s\" is too long", origPath);
        errFail();
    }
}

/* Change directory */
static void changeDir(void) {
    char *path = readFilename();
    char expandedPath[FILENAME_MAX + 1];
    expandPath(path, expandedPath, sizeof(expandedPath));
    if (path && chdir(expandedPath)) {
        errHead(0);
        errPrintf("Unable to change to directory \"%s\"", path);
        errFail();
    }
}

/* --------------------------------------------------------------------------
 * Commands for loading and removing script files:
 * ------------------------------------------------------------------------*/

/* Read filenames from command line and add to list of scripts waiting to be
 * read */
static void load(void) {
    char *s;

    clearEvalModule();
    while ((s = readFilename()) != 0) {
        char expandedPath[FILENAME_MAX + 1];
        expandPath(s, expandedPath, sizeof(expandedPath));
        addScriptName(expandedPath, true);
    }
    readScripts(1);
}

/* --------------------------------------------------------------------------
 * Access to external editor:
 * ------------------------------------------------------------------------*/

/* Interpreter-editor interface */
static void editor(void) {
    char *newFile = readFilename();
    if (newFile) {
        char expandedPath[FILENAME_MAX + 1];
        expandPath(newFile, expandedPath, sizeof(expandedPath));
        setLastEdit(expandedPath, 0);
        if (readFilename()) {
            errHead(0);
            errPrintf("Multiple filenames not permitted");
            errFail();
        }
    }
    runEditor();
}

/* Edit file containing definition of specified name */
static void find(void) {
    char *nm = readFilename();
    if (!nm) {
        errHead(0);
        errPrintf("No name specified");
        errFail();
    } else if (readFilename()) {
        errHead(0);
        errPrintf("Multiple names not permitted");
        errFail();
    } else {
        Text t;
        Cell c;
        setCurrModule(findEvalModule());
        startNewScript(0);
        if (nonNull(c = findTycon(t = findText(nm)))) {
            if (startEdit(tyconRec(c)->line,
                          getScriptName(scriptThisTycon(c)))) {
                readScripts(1);
            }
        } else if (nonNull(c = findName(t))) {
            if (startEdit(nameRec(c)->line, getScriptName(scriptThisName(c)))) {
                readScripts(1);
            }
        } else {
            errHead(0);
            errPrintf("No current definition for name \"%s\"", nm);
            errFail();
        }
    }
}

/* Run editor on script lastEdit */
void runEditor(void) {
    char *fileToEdit;
    int lastLine;
    char *lastEdit = getLastEdit(&lastLine);

    if (lastEdit == NULL) {
        fileToEdit = fileOfModule(lastModule());
    } else {
        fileToEdit = lastEdit;
    }
    if (startEdit(lastLine, fileToEdit)) { /* at line lastLine              */
        /* reload entire module stack bar the Prelude. */
        readScripts(1);
    }
}

/* --------------------------------------------------------------------------
 * Read and evaluate an expression:
 * ------------------------------------------------------------------------*/

/* Set module in which to evaluate expressions */
static void setModule(void) {
    char *s = readFilename();
    if (s != 0) { /* Locate named module                           */
        Text t = findText(s);
        Module m = findModule(t);
        if (isNull(m)) {
            bool onPath = findMPathname(s) != NULL;
            errHead(0);
            if (onPath)
                errPrintf("Module \"%s\" is not loaded; :add %s loads it", s,
                          s);
            else
                errPrintf("Module \"%s\" is not loaded, and the search path "
                          "has no file for it",
                          s);
            errFail();
        } else {
            evalModule = t;
            forgetPromptDefns();
            setLastEdit(fileOfModule(m), 0);
        }
    } else { /* :m clears the current module selection */
        clearEvalModule();
        forgetPromptDefns();
        setLastEdit(fileOfModule(lastModule()), 0);
    }
}

/* --------------------------------------------------------------------------
 * Show the interpreter's state:
 * ------------------------------------------------------------------------*/

static void showUsage(void) {
    Printf(":show bindings      list the definitions made at the prompt\n");
    Printf(":show modules       list the loaded modules and their files\n");
    Printf(":show paths         show the working directory and search path\n");
}

static void showBindings(void) {
    int i;
    for (i = 0; i < numPromptDefns(); i++)
        Printf("%s\n", promptDefn(i));
}

static void showPaths(void) {
    char cwd[FILENAME_MAX + 1];

    Printf("current working directory:\n");
    if (getcwd(cwd, sizeof(cwd)))
        Printf("  %s\n", cwd);
    else
        Printf("  (unknown)\n");
    Printf("module search path:\n");
    printSearchPath();
}

/* :show item, where item names what to show */
static void show(void) {
    enum { BINDINGS, MODULES, PATHS } item;
    char *s = readFilename();

    if (!s) {
        showUsage();
        return;
    }
    if (strcmp(s, "bindings") == 0) {
        item = BINDINGS;
    } else if (strcmp(s, "modules") == 0) {
        item = MODULES;
    } else if (strcmp(s, "paths") == 0) {
        item = PATHS;
    } else {
        errHead(0);
        errPrintf("Cannot show \"%s\"; try bindings, modules or paths", s);
        errFail();
    }
    if (readFilename()) {
        errHead(0);
        errPrintf(":show takes one argument");
        errFail();
    }
    switch (item) {
    case BINDINGS:
        showBindings();
        break;
    case MODULES:
        listModules(findEvalModule());
        break;
    case PATHS:
        showPaths();
        break;
    }
}

#if USE_ISOCLINE
/* --------------------------------------------------------------------------
 * Tab completion at the prompt.
 *
 * isocline calls completeInput with the line up to the cursor.  Tab at
 * the start of a line lists the commands.  The first word of a line that starts
 * with ':' is completed as a command; after
 * it, what a word is completed as depends on the command.  Anything else
 * is an expression, whose words are completed as names in scope in the
 * current module.  This runs while the interpreter waits for a line, so
 * it only reads the tables: it must not allocate cells or fail.
 * ------------------------------------------------------------------------*/

/* The command that the first word of line, of length len, names, by the
 * rule readCommand uses: the whole name only */
static Command commandNamed(const char *word, size_t len) {
    struct cmd *c;
    for (c = cmds; c->cmdString; ++c) {
        if (c->cmdString[0] == '\0')
            continue;
        if (strlen(c->cmdString) == len &&
            strncmp(c->cmdString, word, len) == 0)
            return c->cmdCode;
    }
    return BADCMD;
}

/* Offer word if it starts with prefix, followed by a space, as GHCi
 * does, so that what comes next can be typed at once; false if isocline
 * wants no more */
static bool offer(ic_completion_env_t *cenv, const char *prefix,
                  const char *word) {
    char completion[256];
    if (!ic_starts_with(word, prefix))
        return true;
    if ((size_t)snprintf(completion, sizeof(completion), "%s ", word) >=
        sizeof(completion))
        return true;
    return ic_add_completion_ex(cenv, completion, word, NULL);
}

static bool offerText(ic_completion_env_t *cenv, const char *prefix, Text t) {
    return offer(cenv, prefix, textToStr(t));
}

/* Offer each of the strings that starts with prefix */
static void completeFrom(ic_completion_env_t *cenv, const char *prefix,
                         const char **words) {
    for (; *words; ++words)
        if (!offer(cenv, prefix, *words))
            return;
}

static void completeCommand(ic_completion_env_t *cenv, const char *prefix) {
    struct cmd *c;
    for (c = cmds; c->cmdString; ++c)
        if (c->cmdString[0] != '\0' && !offer(cenv, prefix, c->cmdString))
            return;
}

static void completeModule(ic_completion_env_t *cenv, const char *prefix) {
    Module m;
    for (m = MODMIN; isValidModule(m); ++m)
        if (!offerText(cenv, prefix, moduleRec(m)->text))
            return;
}

/* The names, types and classes in scope in the current module: its own
 * and those it imports */
static void completeName(ic_completion_env_t *cenv, const char *prefix) {
    Module m = findEvalModule();
    List xs;
    if (prefix[0] == '\0') /* too many to be useful */
        return;
    for (xs = moduleRec(m)->names; nonNull(xs); xs = tl(xs))
        if (isName(hd(xs)) && !inventedText(nameRec(hd(xs))->text) &&
            !offerText(cenv, prefix, nameRec(hd(xs))->text))
            return;
    for (xs = moduleRec(m)->tycons; nonNull(xs); xs = tl(xs))
        if (isTycon(hd(xs)) && !offerText(cenv, prefix, tyconRec(hd(xs))->text))
            return;
    for (xs = moduleRec(m)->classes; nonNull(xs); xs = tl(xs))
        if (isClass(hd(xs)) &&
            !offerText(cenv, prefix, cclassRec(hd(xs))->text))
            return;
}

static void completeShowItem(ic_completion_env_t *cenv, const char *prefix) {
    static const char *items[] = {"bindings", "modules", "paths", 0};
    completeFrom(cenv, prefix, items);
}

/* Whether the character at s, of len bytes, can be part of a name.  It is
 * decoded and classified as the lexer does, so that a name such as αβγ or
 * naïve is completed whole. */
static bool isNameChar(const char *s, [[maybe_unused]] long len) {
    char *p = (char *)s;
    Char c = ExtractChar(p);
    return c != '\0' && isIdCont(c);
}

/* Whether the character at s can be part of a module name, which is
 * names joined by dots */
static bool isModuleChar(const char *s, long len) {
    return (len == 1 && *s == '.') || isNameChar(s, len);
}

static bool isCommandChar(const char *s, long len) {
    return len == 1 &&
           (*s == ':' || isalpha((unsigned char)*s) || *s == '?' || *s == '!');
}

# if DOS_FILENAMES
#  define DIR_SEP '\\'
# else
#  define DIR_SEP '/'
# endif

/* Whether the character at s can stand unescaped in a file name as
 * readFilename reads it: a space must be escaped, as "\ ", or the name
 * quoted, and a quote starts a quoted name.  The shell's other special
 * characters are ordinary there. */
static bool isFileNameChar(const char *s, long len) {
    return len != 1 || (*s != ' ' && *s != '\t' && *s != '"');
}

static void completeInput(ic_completion_env_t *cenv, const char *prefix) {
    const char *line = prefix;
    const char *end;

    while (*line == ' ' || *line == '\t')
        line++;
    /* Nothing before the cursor: the commands.  (isocline 1.1.0 declares
     * ic_completion_input, which would show the rest of the line, but
     * does not define it.) */
    if (*line == '\0') {
        ic_complete_word(cenv, prefix, completeCommand, isCommandChar);
        return;
    }
    if (*line != ':') {
        ic_complete_word(cenv, prefix, completeName, isNameChar);
        return;
    }
    for (end = line; *end && *end != ' ' && *end != '\t'; end++)
        ;
    if (*end == '\0') { /* still in the command's name */
        ic_complete_word(cenv, prefix, completeCommand, isCommandChar);
        return;
    }
    switch (commandNamed(line, (size_t)(end - line))) {
    case LOAD:
    case ADD:
    case EDIT:
    case CHGDIR:
        ic_complete_filename_ex(cenv, prefix, DIR_SEP, NULL, NULL,
                                isFileNameChar, "\"");
        break;
    case SYSTEM: /* the shell reads the line */
        ic_complete_filename(cenv, prefix, DIR_SEP, NULL, NULL);
        break;
    case SETMODULE:
    case BROWSE:
        ic_complete_word(cenv, prefix, completeModule, isModuleChar);
        break;
    case SHOW:
        ic_complete_word(cenv, prefix, completeShowItem, NULL);
        break;
    case TYPEOF:
    case TRACE:
    case INFO:
    case CODE:
    case FIND:
    case NAMES:
    case MAIN:
        ic_complete_word(cenv, prefix, completeName, isNameChar);
        break;
    default:
        break;
    }
}

/* Colour the line as it is typed: a command's name, and the Haskell in
 * an expression or in the arguments of the commands that take names */
static void highlightInput(ic_highlight_env_t *henv, const char *input,
                           void *arg) {
    long start = 0, end;
    (void)arg;
    while (input[start] == ' ' || input[start] == '\t')
        start++;
    if (input[start] != ':') {
        highlightHaskell(henv, input, start);
        return;
    }
    for (end = start; input[end] && input[end] != ' ' && input[end] != '\t';
         end++)
        ;
    highlightCommand(henv, start, end - start);
    switch (commandNamed(input + start, (size_t)(end - start))) {
    case TYPEOF:
    case TRACE:
    case INFO:
    case CODE:
    case FIND:
    case SETMODULE:
    case BROWSE:
        highlightHaskell(henv, input, end);
        break;
    default:
        break;
    }
}
#endif

/* Module in which to eval expressions */
Module findEvalModule(void) {
    Module m = findModule(evalModule);
    if (isNull(m))
        m = lastModule();
    return m;
}

static void clearEvalModule(void) {
    evalModule = findText("");
}

/* Evaluate the input expression as the prompt does, printing each name
 * eval() enters and leaves and each instruction run() executes.  An error
 * or an interrupt resets the machine, which ends the trace too. */
static void trace(void) {
    traceEval = true;
    if (evaluator(findEvalModule()) != 0) /* as for EVAL */
        commandFailed = true;
    traceEval = false;
}

/* --------------------------------------------------------------------------
 * Print type of input expression:
 * ------------------------------------------------------------------------*/

/* Print type of expression (if any) */
static void showtype(void) {
    Cell type;

    setCurrModule(findEvalModule());
    startNewScript(0); /* Enables recovery of storage      */
                       /* allocated during evaluation      */
    parseExp();
    withPromptDefns();
    checkExp();
    defaultDefns = evalDefaults;
    type = typeCheckExp(printTypeUseDefaults, numPromptLets());
    printExp(stdout, withoutPromptDefns(inputExpr));
    Printf(" :: ");
    printType(stdout, type);
    Putchar('\n');
}

/* Browse modules or current module */
static void browse(void) {
    int count = 0;
    char *s;
    bool all = false;

    setCurrModule(findEvalModule());
    startNewScript(0); /* for recovery of storage         */
    while ((s = readFilename()) != 0)
        if (strcmp(s, "all") == 0) {
            all = true;
        } else {
            Module mod = findModule(findText(s));
            if (isNull(mod)) {
                Printf("Unknown module %s\n", s);
            } else {
                browseModule(mod, all);
            }
            count++;
        }
    if (count == 0)
        browseModule(findEvalModule(), all);
}

/* Print type of expression (if any) */
static void xplain(void) {
    Cell d;
    bool sir = showInstRes;

    setCurrModule(findEvalModule());
    startNewScript(0); /* Enables recovery of storage      */
                       /* allocated during evaluation      */
    parseContext();
    checkContext();
    showInstRes = true;
    d = provePred(NIL, NIL, hd(inputContext));
    if (isNull(d)) {
        fprintf(stdout, "not Sat\n");
    } else {
        fprintf(stdout, "Sat\n");
    }
    fflush(stdout);
    showInstRes = sir;
}

static void runmain(void) {
    int MaxArgs = 255;
    char *args[256];
    char *s;
    int argPos = 1, i;
    args[0] = "Cupid";

    while (argPos < MaxArgs && (s = readFilename())) {
        args[argPos++] = strCopy(s);
    }

    setCupidArgs(argPos, args);
    for (i = 1; i < argPos; i++)
        free(args[i]);

    stringInput((char *)"main");
    breakInput();
    doCommand();
}

/* --------------------------------------------------------------------------
 * Enhanced help system:  print current list of scripts or give information
 * about an object.
 * ------------------------------------------------------------------------*/

static char *objToStr(Module m, Cell c) {
    /* newVar grows to fit "module.name" for whatever names come up; it is
     * never shrunk, and is reused (and, if necessary, enlarged) on every
     * call, since the result is only ever used before the next call. */
    static char *newVar = 0;
    static size_t newVarLen = 0;
    char *qualifier = 0; /* module part, or 0 if unqualified*/
    char *unqual;        /* name part                       */
    size_t needed;

    switch (whatIs(c)) {
    case NAME:
        if (m != nameRec(c)->mod)
            qualifier = textToStr(moduleRec(nameRec(c)->mod)->text);
        unqual = textToStr(nameRec(c)->text);
        break;

    case TYCON:
        if (m != tyconRec(c)->mod)
            qualifier = textToStr(moduleRec(tyconRec(c)->mod)->text);
        unqual = textToStr(tyconRec(c)->text);
        break;

    case CLASS:
        if (m != cclassRec(c)->mod)
            qualifier = textToStr(moduleRec(cclassRec(c)->mod)->text);
        unqual = textToStr(cclassRec(c)->text);
        break;

    default:
        internal("objToStr");
        unqual = ""; /* not reached; quiets a warning   */
    }

    needed = strlen(unqual) + 1 + (qualifier ? strlen(qualifier) + 1 : 0);
    if (needed > newVarLen) {
        /* Into a temporary: errFail longjmps back to the command loop, so a
         * failure here must leave newVar and newVarLen as they were rather
         * than a null buffer still described by the old length. */
        char *grown = realloc(newVar, needed);
        if (!grown) {
            errHead(0);
            errPrintf("Cannot allocate name buffer");
            errFail();
        }
        newVar = grown;
        newVarLen = needed;
    }
    if (qualifier)
        snprintf(newVar, newVarLen, "%s.%s", qualifier, unqual);
    else
        snprintf(newVar, newVarLen, "%s", unqual);
    return newVar;
}

/* Describe objects or give menu of commands */
static void info(void) {
    int count = 0;
    char *s;
    Module evMod;

    evMod = findEvalModule();

    setCurrModule(evMod);
    startNewScript(0); /* for recovery of storage         */
    for (; (s = readFilename()) != 0; count++) {
        char *mod = NULL;
        char *nm = NULL;

        /* In the event of a qualified name, decompose it. */
        splitQualString(s, &mod, &nm);

        if (mod == NULL) {
            describe(findText(nm));
        } else {
            Module homeMod = findModule(findText(mod));
            if (nonNull(homeMod)) {
                setCurrModule(homeMod);
                describe(findText(nm));
            } else
                Printf("Unknown module `%s'\n", mod);
            /* With the module unknown, don't check the name. */
            free(mod);
            mod = NULL;
        }
    }
    if (count == 0) {
        whatScripts();
    }
    setCurrModule(evMod);
}

/* List the code of each named function, as the documentation quotes it */
static void showCode(void) {
    Module evMod = findEvalModule();
    char *s;
    int count = 0;
    bool listed = false; /* the last name's code was listed */

    setCurrModule(evMod);
    startNewScript(0); /* for recovery of storage         */
    for (; (s = readFilename()) != 0; count++) {
        char *mod = NULL;
        char *nm = NULL;
        const char *gap;
        Name n;

        splitQualString(s, &mod, &nm);
        if (mod != NULL) {
            Module homeMod = findModule(findText(mod));
            if (isNull(homeMod)) {
                Printf("%sUnknown module `%s'\n", listed ? "\n" : "", mod);
                free(mod);
                listed = false;
                continue;
            }
            setCurrModule(homeMod);
            free(mod);
        }
        n = findName(findText(nm));
        setCurrModule(evMod);
        /* a blank line before and after each listing */
        gap = listed ? "\n" : "";
        if (isNull(n)) {
            Printf("%sUnknown reference `%s'\n", gap, nm);
            listed = false;
        } else if (nameRec(n)->codeEnd == 0) {
            Printf("%s`%s' has no compiled code%s\n", gap, nm,
                   nameRec(n)->primDef ? ": it is a primitive"
                   : isCfun(n)         ? ": it is a constructor"
                                       : "");
            listed = false;
        } else {
            if (count > 0)
                Putchar('\n');
            listCode(n);
            listed = true;
        }
    }
    if (count == 0) {
        errHead(0);
        errPrintf("No name specified");
        errFail();
    }
}

/* Describe an object */
static void describe(Text t) {
    Tycon tc = findTycon(t);
    Class cl = findClass(t);
    Name nm = findName(t);

    if (nonNull(tc)) { /* as a type constructor           */
        Type t = tc;
        int i;
        Inst in;
        for (i = 0; i < tyconRec(tc)->arity; ++i) {
            t = ap(t, mkOffset(i));
        }
        Printf("-- type constructor");
        if (kindExpert) {
            Printf(" with kind ");
            printKind(stdout, tyconRec(tc)->kind);
        }
        Putchar('\n');
        switch (tyconRec(tc)->what) {
        case SYNONYM:
            Printf("type ");
            printType(stdout, t);
            Printf(" = ");
            printType(stdout, tyconRec(tc)->defn);
            break;

        case POLYSYN: /* its forall, if any, is part of it */
            Printf("type ");
            printType(stdout, t);
            Printf(" = ");
            printTypeFrom(stdout, tyconRec(tc)->defn, tyconRec(tc)->arity);
            break;

        case NEWTYPE:
        case DATATYPE: {
            List cs = tyconRec(tc)->defn;
            if (tyconRec(tc)->what == DATATYPE) {
                Printf("data ");
            } else {
                Printf("newtype ");
            }
            printType(stdout, t);
            Putchar('\n');
            mapProc(printSyntax, cs);
            if (hasCfun(cs)) {
                Printf("\n-- constructors:");
            }
            for (; hasCfun(cs); cs = tl(cs)) {
                Putchar('\n');
                printExp(stdout, hd(cs));
                Printf(" :: ");
                printType(stdout, nameRec(hd(cs))->type);
            }
            if (nonNull(cs)) {
                Printf("\n-- selectors:");
            }
            for (; nonNull(cs); cs = tl(cs)) {
                Putchar('\n');
                printExp(stdout, hd(cs));
                Printf(" :: ");
                printType(stdout, nameRec(hd(cs))->type);
            }
        } break;

        case RESTRICTSYN:
            Printf("type ");
            printType(stdout, t);
            Printf(" = <restricted>");
            break;
        default:
            break;
        }
        Putchar('\n');
        if (nonNull(in = findFirstInst(tc))) {
            Printf("\n-- instances:\n");
            do {
                showInst(in);
                in = findNextInst(tc, in);
            } while (nonNull(in));
        }
        Putchar('\n');
    }

    if (nonNull(cl)) { /* as a class                      */
        List ins = cclassRec(cl)->instances;
        Kinds ks = cclassRec(cl)->kinds;
        if (nonNull(ks) && isNull(tl(ks)) && hd(ks) == STAR) {
            Printf("-- type class");
        } else {
            Printf("-- constructor class");
            if (kindExpert) {
                Printf(" with arity ");
                printKinds(stdout, ks);
            }
        }
        Putchar('\n');
        mapProc(printSyntax, cclassRec(cl)->members);
        Printf("class ");
        if (nonNull(cclassRec(cl)->supers)) {
            printContext(stdout, cclassRec(cl)->supers);
            Printf(" => ");
        }
        printPred(stdout, cclassRec(cl)->head);
        if (nonNull(cclassRec(cl)->fds)) {
            List fds = cclassRec(cl)->fds;
            char *pre = " | ";
            for (; nonNull(fds); fds = tl(fds)) {
                Printf(pre);
                printFD(stdout, hd(fds));
                pre = ", ";
            }
        }
        if (nonNull(cclassRec(cl)->members)) {
            List ms = cclassRec(cl)->members;
            Printf(" where");
            do {
                Type t = nameRec(hd(ms))->type;
                if (isPolyType(t)) {
                    t = monotypeOf(t);
                }
                Printf("\n  ");
                printExp(stdout, hd(ms));
                Printf(" :: ");
                if (isNull(tl(fst(snd(t))))) {
                    t = snd(snd(t));
                } else {
                    t = ap(QUAL, pair(tl(fst(snd(t))), snd(snd(t))));
                }
                printType(stdout, t);
                ms = tl(ms);
            } while (nonNull(ms));
        }
        Putchar('\n');
        if (nonNull(ins)) {
            Printf("\n-- instances:\n");
            do {
                showInst(hd(ins));
                ins = tl(ins);
            } while (nonNull(ins));
        }
        Putchar('\n');
    }

    if (nonNull(nm)) { /* as a function/name              */
        printSyntax(nm);
        printExp(stdout, nm);
        Printf(" :: ");
        if (nonNull(nameRec(nm)->type)) {
            printType(stdout, nameRec(nm)->type);
        } else {
            Printf("<unknown type>");
        }

        if (isCfun(nm)) {
            Printf("  -- data constructor");
        } else if (isMfun(nm)) {
            Printf("  -- class member");
        } else if (isSfun(nm)) {
            Printf("  -- selector function");
        }
        if (nameRec(nm)->primDef) {
            Printf("   -- primitive");
        }
        Printf("\n\n");
    }

    if (isNull(tc) && isNull(cl) && isNull(nm)) {
        Printf("Unknown reference `%s'\n", textToStr(t));
    }
}

static void printSyntax(Name nm) {
    Syntax sy = syntaxOf(nm);
    Text t = nameRec(nm)->text;
    char *s = textToStr(t);
    if (sy != defaultSyntax(t)) {
        Printf("infix");
        switch (assocOf(sy)) {
        case LEFT_ASS:
            Putchar('l');
            break;
        case RIGHT_ASS:
            Putchar('r');
            break;
        case NON_ASS:
            break;
        default:
            break;
        }
        Printf(" %i ", precOf(sy));
        if (isascii(*s) && isalpha(*s)) {
            Printf("`%s`", s);
        } else {
            Printf("%s", s);
        }
        Putchar('\n');
    }
}

/* Display instance decl header */
static void showInst(Inst in) {
    Printf("instance ");
    if (nonNull(instRec(in)->specifics)) {
        printContext(stdout, instRec(in)->specifics);
        Printf(" => ");
    }
    printPred(stdout, instRec(in)->head);
    Putchar('\n');
}

/* --------------------------------------------------------------------------
 * List all names currently in scope:
 * ------------------------------------------------------------------------*/

/* List names matching optional pat */
static void listNames(void) {
    char *pat = readFilename();
    List names = NIL;
    int width = getTerminalWidth() - 1;
    int count = 0;
    int termPos;
    Module mod = findEvalModule();

    if (pat) { /* First gather names to list      */
        do {
            names = addNamesMatching(pat, names);
        } while ((pat = readFilename()) != 0);
    } else {
        names = addNamesMatching((char *)0, names);
    }
    if (isNull(names)) { /* Then print them out             */
        errHead(0);
        errPrintf("No names selected");
        errFail();
    }
    for (termPos = 0; nonNull(names); names = tl(names)) {
        char *s = objToStr(mod, hd(names));
        int l = (int)strlen(s);
        if (termPos + 1 + l > width) {
            Putchar('\n');
            termPos = 0;
        } else if (termPos > 0) {
            Putchar(' ');
            termPos++;
        }
        Printf("%s", s);
        termPos += l;
        count++;
    }
    Printf("\n(%d names listed)\n", count);
}

/* --------------------------------------------------------------------------
 * print a prompt and read a line of input:
 * ------------------------------------------------------------------------*/

/* Size of (expanded) prompt buffer, should be more than enough.... */
#define MAX_PROMPT_SIZE 1000

void promptForInput(char *moduleName) {
    char promptBuffer[MAX_PROMPT_SIZE];
    char *fromPtr;
    char *toPtr;
    int modLen = (int)strlen(moduleName);
    int roomLeft = MAX_PROMPT_SIZE - 1;

    toPtr = promptBuffer;
    fromPtr = prompt;

    /* Carefully substituting occurrences of %s in the
       prompt string with the module name.
    */
    while (*fromPtr != '\0' && roomLeft > 0) {
        if (*fromPtr == '%' && *(fromPtr + 1) == 's') {
            /* Substitute module name */
            if (modLen > roomLeft) {
                /* Running out of room; copy what we can */
                fromPtr = moduleName;
                while (roomLeft-- > 0) {
                    *toPtr++ = *fromPtr++;
                }
                break;
            } else {
                strcpy(toPtr, moduleName);
                toPtr += modLen;
                roomLeft -= modLen;
                fromPtr += 2;
            }
        } else {
            *toPtr++ = *fromPtr++;
            roomLeft--;
        }
    }
    *toPtr = '\0';

    consoleInput(promptBuffer);
}

/* --------------------------------------------------------------------------
 * main read-eval-print loop, with error trapping:
 * ------------------------------------------------------------------------*/

/* Main interpreter loop */
static void interpreter(int argc, char *argv[], int plain) {
    int errorNumber = setjmp(catch_error);

    breakOn(true);                 /* enable break trapping           */
    if (numLoadedScripts() == 0) { /* only succeeds on first time,    */
        if (errorNumber)           /* before Prelude has been loaded  */
            fatal("Unable to load Prelude");
        initialize(argc, argv, plain);
        forHelp();
    }
    if (errorNumber) /* an error, or an interrupt, ended the last command */
        commandFailed = true;

    for (;;) {
        initInterpreter();
        if (doCommand())
            break;
    }

    breakOn(false);
}

static void initInterpreter(void) {
    resetSubsystems(); /* reset to sensible initial state */
    /* remove partially loaded scripts */
    dropScriptsFrom(numLoadedScripts());

    promptForInput(textToStr(moduleRec(findEvalModule())->text));
}

/* Read and execute a command; returns true on QUIT (:quit) */
bool doCommand(void) {
    Command cmd;
    cmd = readCommand(cmds, (Char)':', (Char)'!');
    switch (cmd) {
    case EDIT:
        forgetPromptDefns();
        editor();
        break;
    case FIND:
        forgetPromptDefns();
        find();
        break;
    case LOAD:
        forgetPromptDefns();
        forgetAllScripts();
        load();
        break;
    case ADD:
        forgetPromptDefns();
        forgetScriptsFrom(numLoadedScripts());
        load();
        break;
    case RELOAD:
        forgetPromptDefns();
        readScripts(1);
        break;
    case SETMODULE:
        setModule();
        break;
    case EVAL: /* an uncaught exception or exitWith (ExitFailure n) */
        if (evaluator(findEvalModule()) != 0)
            commandFailed = true;
        break;
    case TYPEOF:
        showtype();
        break;
    case TRACE:
        trace();
        break;
    case BROWSE:
        browse();
        break;
    case XPLAIN:
        xplain();
        break;
    case NAMES:
        listNames();
        break;
    case HELP:
        menu();
        break;
    case BADCMD:
        guidance();
        commandFailed = true;
        break;
    case SET:
        setOptions();
        break;
    case SHOW:
        show();
        break;
    case SYSTEM:
        if (shellEsc(readLine()))
            Printf("Warning: Shell escape terminated abnormally\n");
        break;
    case CHGDIR:
        changeDir();
        break;
    case INFO:
        info();
        break;
    case CODE:
        showCode();
        break;
    case PNTVER:
        Printf("-- Cupid Version %s\n", versionString);
        break;
    case QUIT:
        return true;
    case COLLECT:
        consGC = false;
        garbageCollect();
        consGC = true;
        Printf("%d cells free after garbage collection\n", cellsRecovered);
        break;
    case NOCMD:
        break;
    case MAIN:
        runmain();
        break;
    default:
        break;
    }
    return false;
}

/*-------------------------------------------------------------------------*/
