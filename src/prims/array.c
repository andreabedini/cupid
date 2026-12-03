/* --------------------------------------------------------------------------
 * Haskell array primitives.
 *
 * The Hugs 98 system is Copyright (c) Mark P Jones, Alastair Reid, the
 * Yale Haskell Group, and the OGI School of Science & Engineering at OHSU,
 * 1994-2003, All rights reserved.  It is distributed as free software under
 * the license in the file "LICENSE", which is included in the distribution.
 * ------------------------------------------------------------------------*/

#include "prelude.h"
#include "storage.h"
#include "connect.h"
#include "builtin.h"

static Name nameEltUndef; /* undefined element in array    */

PROTO_PRIM(primArray);
PROTO_PRIM(primUpdate);
PROTO_PRIM(primAccum);
PROTO_PRIM(primAccumArray);
PROTO_PRIM(primAmap);
PROTO_PRIM(primSubscript);
PROTO_PRIM(primBounds);
PROTO_PRIM(primElems);
PROTO_PRIM(primEltUndef);
PROTO_PRIM(primIONewArr);
PROTO_PRIM(primIOReadArr);
PROTO_PRIM(primIOWriteArr);
PROTO_PRIM(primIOFreeze);
PROTO_PRIM(primIOArrEq);

static struct cupid_primitive arrayPrimTable[] = {
    {"primArray", 3, primArray},
    {"primUpdate", 2, primUpdate},
    {"primAccum", 3, primAccum},
    {"primAccumArray", 5, primAccumArray},
    {"primAmap", 2, primAmap},
    {"primSubscript", 2, primSubscript},
    {"primBounds", 1, primBounds},
    {"primElems", 1, primElems},
    {"eltUndef", 0, primEltUndef},
    {"IONewArr", 3 + IOArity, primIONewArr},
    {"IOReadArr", 2 + IOArity, primIOReadArr},
    {"IOWriteArr", 3 + IOArity, primIOWriteArr},
    {"IOFreeze", 1 + IOArity, primIOFreeze},
    {"IOBounds", 1, primBounds},
    {"IOArrEq", 2, primIOArrEq},
    {0, 0, 0}};

static void outOfBounds(void);
static void outOfBounds(void) {
    throwException(ap(nameArrayException, ap(nameIndexOutOfBounds, nameNil)));
}

/* --------------------------------------------------------------------------
 * Array control:
 * ------------------------------------------------------------------------*/

/* Predefine the name that stands for an undefined array element. */
static void installArray(void) {
    setCurrModule(modulePrelude);
    nameEltUndef = predefPrim("_undefined_array_element", "eltUndef");
}

static const Subsystem arraySubsystem = {
    "array", installArray, NULL, NULL, NULL, NULL,
};

struct cupid_primInfo arrayPrims = {&arraySubsystem, arrayPrimTable, 0};

/*-------------------------------------------------------------------------*/

/* The implementation of arrays is heavily parameterized to allow the
 * use of different implementations.  Non-conservative GC is also an
 * important goal, which is why so much of this uses macros rather than
 * procedures.
 *
 * A description of the various `parameters' follows:
 *
 * Primitives that build a new array use the macro:
 * declArr;             Allocate slot on stack to hold a freshly created
 *                      array that will be seen by the garbage collector.
 *                      The value of the array can subsequently be referred
 *                      to using the `arr' macro.  The declArr macro also
 *                      declares a local Int variable, alen, to hold the
 *                      length of the array.
 *
 * There are four methods for creating a new array, all of which return
 * the intermediate array in arr and its length in alen:
 *
 * aNewSet(b,s,v);      Allocate new array with bounds b and size s.
 *                      Data elements set to v.
 * aNewNil(b,s);        Equivalent to aNewSet(b,s,NIL), treated separately
 *                      because it is possible to use more efficient code
 *                      for this special case in some implementations.
 * aNewCopy(a);         Builds an exact copy of array a, which can then be
 *                      modified destructively, without changing a.
 *                      Note that this forces evaluation of a.
 * aNewLike(a,v);       Builds an array of the same size and bounds as a
 *                      with each element initialized to v.
 *                      Note that this forces evaluation of a.
 *
 * All four of these methods are implemented using macros; the b, s, a
 * parameters are integers, identifying particular primArg(x) slots.
 * The v parameters should be constants, unmovable by GC, or primArg(x)
 * references that can be safely modified during GC.
 *
 * Other functions are:
 *
 * aEvalModel(a);       Evaluate model array primArg(a), and overwrite it
 *                      on stack with an indirection free pointer to the
 *                      resulting array.
 * aAssocs(as,p);       Move list of assocs -- (offset,value) pairs -- from
 *                      primArg(as) (which is NIL'd to prevent space leak)
 *                      to top of stack and evaluate, in sequence, until all
 *                      assocs have been processed.  For each pair, we
 *                      run procedure p with the offset in whnfInt and the
 *                      associated value in top(), to be popped before p is
 *                      done.
 * aSetElt;             To be used with aAssocs: if arr[whnfInt] is NIL,
 *                      set it to top(), otherwise set to undefined.
 * aAddElt(f);          To be used with aAssocs: replace whnfInt element e
 *                      of arr with ap(ap(primArg(f),e),top())
 * aNullElts;           Set any null elements in arr to nameEltUndef.
 * aCopyNull(a);        Replace any null elements in arr with corresponding
 *                      values in array primArg(a).
 * aMapElts(f);         Replace every element e in arr with ap(primArg(f),e).
 * aGetElt(a);          Push value of whnfInt'th element of primArg(a).
 * aPutElt(a,v);        Put v into whnfInt'th slot of primArg(a).
 * aElems(a);           Evaluate array at primArg(a), and return its list of
 *                      elements on top of stack in reverse order, backed onto
 *                      NIL (ready for revOnto(top(),nameNil)).
 * aBounds()            Extract bounds from arr.
 * aGetBounds(a)        Extract bounds from primArg(a).
 *
 * There is no guarantee that the representation used for arr will be the
 * same as for any other array.  The following methods do however ensure
 * that the standard representation is used when a value is finally returned:
 *
 * updarrRoot();        Updates root of redex with array represented by arr.
 *                      (Should also reset arr to avoid space leaks.)
 * aRetForIO();         Update root to return an array from IO monad;
 *                      i.e. pass arr to the continuation.
 */

#define declArr                                                                \
    StackPtr arrPos = sp + 1;                                                  \
    [[maybe_unused]] int alen;                                                 \
    push(NIL)
#define arr stack(arrPos)

#define aNewNil(b, s) aNewSet(b, s, NIL)
#define aNewSet(b, s, v)                                                       \
    {                                                                          \
        int i;                                                                 \
        eval(primArg(s));                                                      \
        alen = (whnfInt > 0) ? whnfInt : 0;                                    \
        for (arr = NIL, i = alen; i > 0; i--)                                  \
            arr = ap(v, arr);                                                  \
        arr = ap(primArg(b), arr);                                             \
    }
#define aNewCopy(a)                                                            \
    {                                                                          \
        Cell es = snd(primArg(a));                                             \
        for (arr = ap(hd(es), NIL), alen = 0; nonNull(es = tl(es)); ++alen)    \
            arr = ap(hd(es), arr);                                             \
        arr = rev(arr);                                                        \
    }
#define aNewLike(a, v)                                                         \
    {                                                                          \
        Cell es = snd(primArg(a));                                             \
        for (arr = ap(hd(es), NIL), alen = 0; nonNull(es = tl(es)); ++alen)    \
            arr = ap(v, arr);                                                  \
        arr = rev(arr);                                                        \
    }
#define aEvalModel(a)                                                          \
    eval(primArg(a));                                                          \
    primArg(a) = whnfHead
#define aSetElt                                                                \
    {                                                                          \
        List us = snd(arr);                                                    \
        for (; 0 < whnfInt--; us = tl(us))                                     \
            ;                                                                  \
        hd(us) = isNull(hd(us)) ? top() : nameEltUndef;                        \
        drop();                                                                \
    }
#define aAddElt(f)                                                             \
    {                                                                          \
        List us = snd(arr);                                                    \
        for (; 0 < whnfInt--; us = tl(us))                                     \
            ;                                                                  \
        hd(us) = ap(primArg(f), hd(us));                                       \
        hd(us) = ap(hd(us), pop());                                            \
    }
#define aNullElts                                                              \
    {                                                                          \
        List us = snd(arr);                                                    \
        for (; nonNull(us); us = tl(us))                                       \
            if (isNull(hd(us)))                                                \
                hd(us) = nameEltUndef;                                         \
    }
#define aCopyNull(a)                                                           \
    {                                                                          \
        List us = snd(snd(primArg(a)));                                        \
        List vs = snd(arr);                                                    \
        for (; nonNull(vs); vs = tl(vs), us = tl(us))                          \
            if (isNull(hd(vs)))                                                \
                hd(vs) = hd(us);                                               \
    }
#define aMapElts(f)                                                            \
    {                                                                          \
        List us = snd(arr);                                                    \
        for (; nonNull(us); us = tl(us))                                       \
            hd(us) = ap(primArg(f), hd(us));                                   \
    }
#define aGetElt(a)                                                             \
    {                                                                          \
        List es = snd(snd(primArg(a)));                                        \
        while (0 < whnfInt--)                                                  \
            es = tl(es);                                                       \
        push(hd(es));                                                          \
    }
#define aPutElt(a, v)                                                          \
    {                                                                          \
        List es = snd(snd(primArg(a)));                                        \
        while (0 < whnfInt--)                                                  \
            es = tl(es);                                                       \
        hd(es) = v;                                                            \
    }
#define aElems(a)                                                              \
    {                                                                          \
        List us;                                                               \
        eval(primArg(a));                                                      \
        us = snd(snd(primArg(a)));                                             \
        chkStack(2);                                                           \
        onto(NIL);                                                             \
        onto(NIL);                                                             \
        for (; nonNull(us); us = tl(us)) {                                     \
            top() = ap(nameCons, hd(us));                                      \
            pushed(1) = ap(top(), pushed(1));                                  \
        }                                                                      \
        drop();                                                                \
    }
#define aBounds() fst(arr)
#define aGetBounds(a) fst(snd(primArg(a)))
#define updarrRoot()                                                           \
    updapRoot(ARRAY, arr);                                                     \
    arr = NIL
#define aRetForIO()                                                            \
    arr = ap(ARRAY, arr);                                                      \
    updapRoot(primArg(1), arr);                                                \
    arr = NIL;

/* The implementation of aAssocs(as,p) should be independent of the
 * representation for arrays:
 */
#define aAssocs(as, p)                                                         \
    push(primArg(as));                                                         \
    primArg(as) = NIL;                                                         \
    eval(pop());                                                               \
    while (whnfHead == nameCons) {                                             \
        eval(pop());                                                           \
        eval(top());                                                           \
        if (whnfInt < 0 || whnfInt >= alen)                                    \
            outOfBounds();                                                     \
        drop();                                                                \
        p;                                                                     \
        eval(pop());                                                           \
    }

/* Finally, we come to the implementation of the Haskell array primitives: */

/* :: (a,a) -> Int -> [(Int,b)] -> Array a b */
primFun(primArray) {
    declArr;
    aNewNil(3, 2);
    aAssocs(1, aSetElt);
    aNullElts;
    updarrRoot();
}

/* :: [(Int,b)] -> Array a b -> Array a b */
primFun(primUpdate) {
    declArr;
    aEvalModel(1);
    aNewLike(1, NIL);
    aAssocs(2, aSetElt);
    aCopyNull(1);
    updarrRoot();
}

/* :: [(Int,c)] -> Array a b -> (b -> c -> b) -> Array a b */
primFun(primAccum) {
    declArr;
    aEvalModel(2);
    aNewCopy(2);
    aAssocs(3, aAddElt(1));
    updarrRoot();
}

/* :: (a,a) -> Int -> (b -> c -> b) -> b -> [(Int,c)] -> Array a b */
primFun(primAccumArray) {
    declArr;
    aNewSet(5, 4, primArg(2));
    aAssocs(1, aAddElt(3));
    updarrRoot();
}

/* :: (a -> b) -> Array c a -> Array c b */
primFun(primAmap) {
    declArr;
    aEvalModel(1);
    aNewCopy(1);
    aMapElts(2);
    updarrRoot();
}

/* :: Array a b -> Int -> b */
primFun(primSubscript) {
    aEvalModel(2);
    eval(primArg(1));
    aGetElt(2);
    updateRoot(top());
}

/* :: Array a b -> (a,a) */
primFun(primBounds) {
    aEvalModel(1);
    updateRoot(aGetBounds(1));
}

/* :: Array a b -> [b] */
primFun(primElems) {
    aEvalModel(1);
    aElems(1);
    updateRoot(revOnto(top(), nameNil));
}

primFun(primEltUndef) {
    throwException(ap(nameArrayException, ap(nameUndefinedElement, nameNil)));
}

/* :: (a,a) -> Int -> b -> IO (IOArray a b) */
primFun(primIONewArr) {
    declArr;
    aNewSet(3 + IOArity, 2 + IOArity,
            IOArg(1)); /* IOArg(1) initialises every element */
    aRetForIO();
}

/* :: IOArray a b -> Int -> IO b */
primFun(primIOReadArr) {
    aEvalModel(2 + IOArity);
    eval(primArg(1 + IOArity));
    aGetElt(2 + IOArity);
    IOReturn(top());
}

/* :: IOArray a b -> Int -> b -> IO () */
primFun(primIOWriteArr) {
    aEvalModel(3 + IOArity);
    eval(primArg(2 + IOArity));
    aPutElt(3 + IOArity, IOArg(1));
    IOReturn(nameUnit);
}

/* :: IOArray a b -> IO (Array a b) */
primFun(primIOFreeze) {
    declArr;
    aEvalModel(1 + IOArity);
    aNewCopy(1 + IOArity);
    aRetForIO();
}

/* :: IOArray a b -> IOArray a b -> Bool */
primFun(primIOArrEq) {
    aEvalModel(1);
    aEvalModel(2);
    BoolResult(primArg(1) == primArg(2));
}

/* Retire macros used in the implementation of arrays -------------------- */

#undef aNewSet
#undef aNewNil
#undef aNewCopy
#undef aNewLike
#undef aEvalModel
#undef aAssocs
#undef aSetElt
#undef aAddElt
#undef aNullElts
#undef aCopyNull
#undef aMapElts
#undef aGetElt
#undef aPutElt
#undef aElems
#undef aBounds
#undef aGetBounds
#undef updarrRoot
#undef aRetForIO

/*-------------------------------------------------------------------------*/
