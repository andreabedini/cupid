#ifndef __HSFFI_H__
#define __HSFFI_H__

/* The C types of the Haskell types a foreign declaration may use, and
 * the macros for their ranges, as section 8.7 of the Haskell 2010 Report
 * gives them.  HsInt is int, as Cupid's Int is 32 bits; HsWord, HsAddr
 * and the HS_FLOAT_ROUNDS spelling are not in the Report. */
#include <float.h>
#include <limits.h>
#include <stdint.h>

typedef int HsInt;
typedef int8_t HsInt8;
typedef int16_t HsInt16;
typedef int32_t HsInt32;
typedef int64_t HsInt64;
typedef unsigned int HsWord;
typedef uint8_t HsWord8;
typedef uint16_t HsWord16;
typedef uint32_t HsWord32;
typedef uint64_t HsWord64;
typedef float HsFloat;
typedef double HsDouble;
typedef int HsChar;
typedef int HsBool;
typedef void *HsAddr;
typedef void *HsPtr;
typedef void (*HsFunPtr)(void);
typedef void *HsStablePtr;

#define HS_CHAR_MIN 0
#define HS_CHAR_MAX 0x10FFFF
#define HS_BOOL_FALSE 0
#define HS_BOOL_TRUE 1
#define HS_BOOL_MIN HS_BOOL_FALSE
#define HS_BOOL_MAX HS_BOOL_TRUE
#define HS_INT_MIN INT_MIN
#define HS_INT_MAX INT_MAX
#define HS_INT8_MIN INT8_MIN
#define HS_INT8_MAX INT8_MAX
#define HS_INT16_MIN INT16_MIN
#define HS_INT16_MAX INT16_MAX
#define HS_INT32_MIN INT32_MIN
#define HS_INT32_MAX INT32_MAX
#define HS_INT64_MIN INT64_MIN
#define HS_INT64_MAX INT64_MAX
#define HS_WORD8_MAX UINT8_MAX
#define HS_WORD16_MAX UINT16_MAX
#define HS_WORD32_MAX UINT32_MAX
#define HS_WORD64_MAX UINT64_MAX

/* C has one radix and one rounding mode for all its floating types, so
 * there are no HS_DOUBLE_ ones */
#define HS_FLOAT_RADIX FLT_RADIX
#define HS_FLOAT_ROUND FLT_ROUNDS
#define HS_FLOAT_ROUNDS FLT_ROUNDS
#define HS_FLOAT_EPSILON FLT_EPSILON
#define HS_FLOAT_DIG FLT_DIG
#define HS_FLOAT_MANT_DIG FLT_MANT_DIG
#define HS_FLOAT_MIN FLT_MIN
#define HS_FLOAT_MIN_EXP FLT_MIN_EXP
#define HS_FLOAT_MIN_10_EXP FLT_MIN_10_EXP
#define HS_FLOAT_MAX FLT_MAX
#define HS_FLOAT_MAX_EXP FLT_MAX_EXP
#define HS_FLOAT_MAX_10_EXP FLT_MAX_10_EXP

#define HS_DOUBLE_EPSILON DBL_EPSILON
#define HS_DOUBLE_DIG DBL_DIG
#define HS_DOUBLE_MANT_DIG DBL_MANT_DIG
#define HS_DOUBLE_MIN DBL_MIN
#define HS_DOUBLE_MIN_EXP DBL_MIN_EXP
#define HS_DOUBLE_MIN_10_EXP DBL_MIN_10_EXP
#define HS_DOUBLE_MAX DBL_MAX
#define HS_DOUBLE_MAX_EXP DBL_MAX_EXP
#define HS_DOUBLE_MAX_10_EXP DBL_MAX_10_EXP

/* Cupid's own StackPtr and Prim are these types (storage.h), so the
 * interpreter and the stubs cannot disagree about them. */
typedef long CupidStackPtr;
typedef int CupidStablePtr;

typedef void (*CupidPrim)(CupidStackPtr); /* primitive function          */

/* The hooks a module offers the interpreter's lifecycle: the stubs of a
 * script's foreign imports, and the interpreter's own subsystems, which
 * call this Subsystem (connect.h).  A null hook means the module has
 * nothing to do in that phase.  The mark hook is named gcMark, not mark:
 * storage.h's `mark(v)` macro expands any token sequence "mark(" it
 * sees, plain struct-member access included, so a field literally called
 * `mark` could not be called. */
typedef struct cupid_subsystem {
    const char *name;
    void (*install)(void); /* once, before the Prelude is read */
    void (*reset)(void);   /* before each script load or evaluation */
    void (*gcMark)(void);  /* garbage collection: mark structured data */
    void (*atExit)(void);  /* before exit() */
    void (*onBreak)(void); /* after an interrupt */
} cupid_subsystem;

struct cupid_primitive { /* entry in a table of primitives */
    char *ref;           /* primitive reference string */
    int arity;           /* primitive function arity */
    CupidPrim imp;       /* primitive implementation */
};

/* What a module registers: its hooks, or a null pointer if it has none,
 * and its table of primitives, which ends with an entry whose ref is
 * null.  The interpreter keeps the registered ones in a list through
 * nextPrimInfo. */
struct cupid_primInfo {
    const cupid_subsystem *hooks;
    struct cupid_primitive *primFuns;
    struct cupid_primInfo *nextPrimInfo;
};

/* The version of the interface between the interpreter and the stubs:
 * the CupidAPI table below, the types it and a primitive pass, and
 * struct cupid_primInfo.  A stub records the version it was built for,
 * and the interpreter loads it only if that is its own (needPrims in
 * machdep.c), since a stub built for another layout would be called
 * wrongly with nothing else to show it.  So any change to them changes
 * this number. */
#define CUPID_API_VERSION 8

typedef struct {

    /* evaluate next argument */
    HsBool (*getBool)(void);
    HsInt (*getInt)(void);
    HsWord (*getWord)(void);
    HsFloat (*getFloat)(void);
    HsDouble (*getDouble)(void);
    HsChar (*getChar)(void);
    HsStablePtr (*getStablePtr)(void);
    HsInt8 (*getInt8)(void);
    HsInt16 (*getInt16)(void);
    HsInt32 (*getInt32)(void);
    HsInt64 (*getInt64)(void);
    HsWord8 (*getWord8)(void);
    HsWord16 (*getWord16)(void);
    HsWord32 (*getWord32)(void);
    HsWord64 (*getWord64)(void);
    HsPtr (*getPtr)(void);
    HsFunPtr (*getFunPtr)(void);

    /* push result   */
    void (*putBool)(HsBool);
    void (*putInt)(HsInt);
    void (*putWord)(HsWord);
    void (*putFloat)(HsFloat);
    void (*putDouble)(HsDouble);
    void (*putChar)(HsChar);
    void (*putInt8)(HsInt8);
    void (*putInt16)(HsInt16);
    void (*putInt32)(HsInt32);
    void (*putInt64)(HsInt64);
    void (*putWord8)(HsWord8);
    void (*putWord16)(HsWord16);
    void (*putWord32)(HsWord32);
    void (*putWord64)(HsWord64);
    void (*putPtr)(HsPtr);
    void (*putFunPtr)(HsFunPtr);
    void (*putStablePtr)(HsStablePtr);

    /* return in IO monad or Id monad */
    void (*returnIO)(CupidStackPtr, int);
    int (*runIO)(int);
    void (*returnId)(CupidStackPtr, int);
    int (*runId)(int);

    /* register the prim table */
    void (*registerPrims)(struct cupid_primInfo *);

    CupidStablePtr (*lookupName)(char *, char *);
    void (*ap)(int);
    void (*getUnit)(void);
    void *(*mkThunk)(HsFunPtr, CupidStablePtr);
    void (*freeThunk)(void *);

    CupidStablePtr (*makeStablePtr)(void);
    void (*derefStablePtr)(CupidStablePtr);
    void (*freeStablePtr)(HsStablePtr);
} CupidAPI;

extern CupidAPI *cupidAPI(void);
typedef void (*InitModuleFun)(CupidAPI *);
typedef int (*APIVersionFun)(void);

extern void hs_perform_gc(void);
extern void hs_free_stable_ptr(HsStablePtr sp);
extern void hs_free_fun_ptr(HsFunPtr fp);

/* What a stub's exported functions are declared with */
#if defined(_WIN32)
# define DLLEXPORT(rty) __declspec(dllexport) rty
#else
# define DLLEXPORT(rty) rty
#endif

#endif /* __HSFFI_H__ */
