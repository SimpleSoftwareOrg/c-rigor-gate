#include "refusal.h"

#include <stdio.h>
#include <string.h>

typedef struct {
    const char *rule;
    const char *what;
    const char *instead;
} refusal_text_t;

static const refusal_text_t g_texts[] = {
    [REFUSE_GENERIC] = {"generic-selection", "_Generic chooses by a type that the prover and the compiler do not always agree on",
                        "call a function for each type, or a macro without _Generic"},
    [REFUSE_BIT_FIELD] = {"bit-field", "a bit-field: the prover and the compiler place it at different bytes",
                          "use a whole integer member, and masks and shifts"},
    [REFUSE_SIZEOF] = {"size-of-expression", "sizeof of an expression: the prover may give it another type than the compiler",
                       "take sizeof of a type, a name, a member, an element or what a pointer points to"},
    [REFUSE_ALIGNOF] = {"size-of-expression", "_Alignof of an expression: the prover may give it another type than the compiler",
                        "take _Alignof of a type"},
    [REFUSE_DIGRAPH] = {"digraph", "a digraph: the checks of the gate read the ordinary signs only", "write { } [ ] or #"},
    [REFUSE_LITERAL_PREFIX] = {"literal-prefix",
                               "a literal with the prefix u8, or a character with the prefix U: the prover gives it another sign than the compiler",
                               "write the literal without the prefix, or its number"},
    [REFUSE_SELF_ASSIGNMENT] = {"self-assignment",
                                "a struct is assigned from a list of values that may read the same struct: the prover stores member by member",
                                "put the new value into a variable of its own first, then assign that variable"},
    [REFUSE_ORDER] = {"evaluation-order",
                      "one part of an expression may change what another part reads or changes, and C leaves their order open",
                      "write two statements: keep the first value in a variable of its own"},
    [REFUSE_ENUM] = {"enum-arithmetic",
                     "an enum is used as a number where its sign counts: the prover takes it as signed, the compiler as unsigned",
                     "cast the enum to a fixed integer type first"},
    [REFUSE_ENUM_CONSTANT] = {"enum-constant",
                              "an enum constant that is not an int: the prover and the compiler give it different types",
                              "keep every enum constant between INT_MIN and INT_MAX and give the enum no type of its own"},
    [REFUSE_BODY] = {"promised-body", "the promised function has a body in the text of the promise, so the proof is not about the library",
                     "define the function in a source of the module, and only declare it in the header"},
    [REFUSE_ATTRIBUTE] = {"attribute", "an attribute in double brackets: the compiler follows it, the prover does not read it",
                          "leave it out, or write one of the attributes that the gate allows with __attribute__"},
    [REFUSE_LIBRARY] = {"library-function",
                        "a function of the C library whose result was not compared between the prover and the machine, or its address is taken",
                        "call one of the functions that docs/promise.md lists, or prove the part of the code that does not need it"},
    [REFUSE_PROTOTYPE] = {"no-prototype", "a function is called without the types of its parameters: the argument is not converted",
                          "declare the function with its parameters, or with (void)"},
    [REFUSE_FLOAT_STEP] = {"float-step", "++ or -- of a floating number: the gate has no check for its result", "count with an integer"},
    [REFUSE_ADDRESS] = {"address-as-number", "a pointer becomes a number or a number a pointer: the prover gives objects other addresses than the machine",
                        "keep the pointer, and count places with an index"},
    [REFUSE_CONST] = {"const-removed", "a pointer to const, or a text in quotes, goes on as a pointer that may write: the compiler takes the object as fixed",
                      "keep const in the type, or copy the object into a variable of its own"},
    [REFUSE_VIEW] = {"memory-as-other-type",
                     "memory that holds a pointer, a bool, a gap between members or a type with a strict address is used as another type: its bytes differ between the prover and the machine",
                     "use the memory with one type only, and copy the members one by one"},
    [REFUSE_UNION] = {"union-as-other-type",
                      "a union that holds a pointer, a bool or a gap between members is used with two of its members: their bytes differ between the prover and the machine",
                      "use a struct with a member for each kind of value"},
    [REFUSE_OVERRUN] = {"member-overrun",
                        "the address of a member goes on as a pointer, and the program moves pointers of that type: the prover does not see a step past "
                        "the member, into a pointer, a bool or a gap of the same struct",
                        "hand on the struct itself, or copy the member into a variable of its own first"},
    [REFUSE_LINK] = {"two-declarations",
                     "two files declare this name in different ways: another type, const, _Alignas or _Noreturn in one of them",
                     "declare it once, in a header that both files include"},
    [REFUSE_ARRAY_PARAMETER] = {"array-parameter", "static in the brackets of a parameter: the compiler takes the elements as given, the prover does not check them",
                                "leave static out, and check the pointer"},
    [REFUSE_FIXED_FLOAT] = {"fixed-float", "a value that the program starts with is computed to infinity or to no number, or cannot be followed: its bits are open",
                            "use an integer"},
    [REFUSE_FROZEN] = {"const-member",
                       "an object that lasts for the whole program may change and has a const member: the prover keeps all its members at their first values",
                       "leave const off the member, or make the whole object const"},
    [REFUSE_LASTING_LITERAL] = {"lasting-literal",
                                "a compound literal outside of every function that may change: the prover keeps it at its first value",
                                "declare a variable with a name, or make the literal const"},
    [REFUSE_LITERAL_LIFE] = {"literal-in-loop",
                             "a compound literal whose address is kept, in the head of a loop or in a function with goto: the compiler has one object, "
                             "the prover a new one each time",
                             "declare a variable before the loop or the label, and take its address"},
    [REFUSE_JUMPED_OVER] = {"jumped-over", "a goto or a switch jumps past a declaration into the block where its variable lives: nothing gives the variable a value",
                            "declare the variable before the jump, or in a block of its own"},
    [REFUSE_ESCAPE] = {"escape", "an escape in a literal that the prover and the compiler do not read in the same way",
                       "end the literal after the escape and begin a new one, or write the character with \\x and two digits"},
    [REFUSE_RANGE] = {"range", "three dots between two numbers: the prover does not read the range", "write one line for each value"},
    [REFUSE_HEADER_BODY] = {"header-body", "an object of the C library, or a function whose body or second declaration is in a header of it: the gate does not check those",
                            "call one of the functions that docs/promise.md lists, or write the code in the module under a name of its own"},
    [REFUSE_STRANGE_TYPE] = {"strange-type", "a calculation or a size with a type that the gate does not know, such as a complex number",
                             "use integers, bool, enums, structs and pointers"},
    [REFUSE_COPY_CHAIN] = {"copy-chain", "a struct is assigned from another assignment: the gate checks only one of the two copies for an overlap",
                           "write one statement for each copy"},
    [REFUSE_TWO_ALIGNMENTS] = {"two-alignments", "two _Alignas for one name: the prover follows the last one, the compiler the strictest",
                               "write the strictest one only"},
    [REFUSE_LOST_ALIGNMENT] = {"lost-alignment", "_Alignas for a pointer, or for a struct or a union that is defined in the same declaration: the prover leaves it out",
                               "give the type a name of its own first"},
    [REFUSE_VALUE_TWICE] = {"value-twice", "a list of values gives one place two values: in a union the compiler keeps the last one, the prover mixes them",
                            "give each place one value, and a union one of its members"},
    [REFUSE_VALUE_AFTER_NAME] = {"value-after-name",
                                 "a list of values goes on without a name after a value with one: the prover may put it into another place than the compiler",
                                 "name every value after the first name"},
    [REFUSE_NO_BRACES] = {"no-braces", "a list of values leaves out the braces of a struct, a union or an array in it: the prover may put the values into other places",
                          "write braces around the values of each struct, union and array"},
    [REFUSE_ONE_CHOICE] = {"one-choice", "a union with one member, and that is a struct or an array: the prover may read a list of values for it in another way",
                           "use the member alone, without the union"},
    [REFUSE_UNEVEN_UNION] = {"uneven-union", "a union with _Alignas or with a type that the gate cannot measure, or whose largest member does not fill it: the prover may give it "
                                            "another alignment than the compiler",
                             "make the largest member as long as a multiple of the strictest alignment, and leave _Alignas out"},
    [REFUSE_UNION_TAIL] = {"union-tail", "a list of values starts a union with a member that does not fill it: the bytes behind that member have no value",
                           "give the value to the largest member, or use a struct"},
    [REFUSE_ATOMIC] = {"atomic", "_Atomic: it can change the size and the alignment of a type, and the prover does not follow it",
                       "leave _Atomic out, or prove the part of the code that does not need it"},
    [REFUSE_STRUCT_NAME] = {"struct-name", "the name of a promise with _given or _got is kept for its two structs, each defined once and outside of every bracket",
                            "give everything else another name"},
    [REFUSE_FUNCTION_NAME] = {"function-name", "the name of the function as a text: the compiler and the prover each make up their own",
                              "write the text in quotes"},
    [REFUSE_BUILD_TIME] = {"build-time", "a text with a date or a time as __DATE__, __TIME__ and __TIMESTAMP__ give it: the library may be built at another one than the prover reads",
                           "hand the time in as a value, or write the text in another form"},
    [REFUSE_TWO_TEXTS] = {"two-texts", "here the compiler gets one text for a program and another one for a shared object: a proof would be about one of them only",
                          "write the same code for both, without a macro that tells them apart, such as __PIE__ or __PIC__"},
    [REFUSE_TWO_READINGS] = {"two-readings", "the text depends on the place where it is read, so the release build may have had another one",
                             "write a text that does not ask which files there are, and include each header by its path from the root"},
    [REFUSE_OTHER_KIND] = {"other-construct", "a construct of C that is not on the list of those that the prover and the compiler read alike",
                           "write it with the statements and expressions that docs/promise.md lists"},
    [REFUSE_OTHER_TYPE] = {"other-type", "a type that is not on the list: a floating, complex or vector type, a whole number of more than 64 bits, or an array without a known size",
                           "use integers, bool, enums, structs, pointers and arrays of a known size, or prove the part of the code that does not need it"},
    [REFUSE_OTHER_WORD] = {"other-attribute", "an attribute or a word of a declaration that is not on the list: the compiler may follow it, and the prover does not check it",
                           "leave it out"},
    [REFUSE_OTHER_CAST] = {"other-conversion", "a conversion that is not on the list", "convert between integers only, and keep a pointer as a pointer"},
    [REFUSE_VALUE_OF_CHANGE] = {"change-as-value", "the value of an assignment, or of ++ or --, is used",
                                "write the change as a statement of its own, and then use the variable"},
    [REFUSE_COMMA] = {"comma", "the comma operator outside the first and the third part of a for", "write one statement for each part"},
    [REFUSE_STRUCT_VALUE] = {"struct-value", "a part is taken out of a struct that is a value and no object, such as the result of a call",
                             "store the result in a variable first"},
    [REFUSE_CHOICE] = {"choice-of-two", "?: with parts that are neither integers nor pointers of one type, or with a struct whose parts are taken at once", "write an if with two statements"},
    [REFUSE_OWN_WORDS] = {"own-words", "requires or ensures takes this from outside of the file of the promise, so the module would judge itself",
                          "write the function or the constant in the file of the promise, or give the value a name with #define or enum in the header"},
    [REFUSE_WORDS_CHANGE] = {"words-change", "requires or ensures changes something that lives on after it: memory that a parameter leads to, static data, or a volatile",
                             "copy the value into a variable of their own and change that one"},
    [REFUSE_UNSEEN_NUMBER] = {"unseen-number", "a constant that the compiler works out and does not show, so it was not compared with the one of the prover",
                              "give the number a name in an enum outside of every function, and write that name; give a struct a tag"},
    [REFUSE_OBJECT_NUMBER] = {"object-number", "an object in the size of an array: that is no constant expression in C",
                              "write the number, or give it a name in an enum or with #define"},
    [REFUSE_UNKNOWN] = {"unknown-construct", "a construct of C that the order check of the gate does not know",
                        "write it with ordinary expressions and statements"},
};

_Static_assert(sizeof g_texts / sizeof g_texts[0] == REFUSE_KINDS, "every kind has a text");

static promise_refusal_t g_refusal;
static promise_refusal_visit_fn g_visit;
static void *g_visit_ctx;
static bool g_refused[REFUSE_KINDS];
static uint32_t g_count;

void promise_refusal_reset(void)
{
    memset(&g_refusal, 0, sizeof g_refusal);
}

const promise_refusal_t *promise_refusal(void)
{
    return &g_refusal;
}

void promise_refusal_visit(promise_refusal_visit_fn visit, void *ctx)
{
    g_visit = visit;
    g_visit_ctx = ctx;
}

bool promise_refusal_visited(void)
{
    return g_visit != NULL;
}

uint32_t promise_refusal_count(void)
{
    return g_count;
}

void promise_refusal_print_rules(void)
{
    const char *before = "promise: constructs: ";
    for (uint32_t kind = 0U; kind < (uint32_t)REFUSE_KINDS; kind++) {
        if (g_refused[kind]) {
            (void)fprintf(stderr, "%s%s", before, g_texts[kind].rule);
            before = ", ";
        }
    }
    if (before[0] == ',') {
        (void)fputc('\n', stderr);
    }
}

void promise_refuse(promise_refusal_kind_t kind, const promise_refusal_place_t *place, const char *file, uint32_t line, const char *name)
{
    g_refused[kind] = true;
    g_count++;
    if (g_visit != NULL) {
        g_visit(g_visit_ctx, place, kind);
        return;
    }
    if (g_refusal.active) {
        return;
    }
    const refusal_text_t *text = &g_texts[kind];
    g_refusal.active = true;
    g_refusal.line = line;
    g_refusal.rule = text->rule;
    g_refusal.instead = text->instead;
    (void)snprintf(g_refusal.file, sizeof g_refusal.file, "%s", file);
    if (name != NULL && name[0] != '\0') {
        (void)snprintf(g_refusal.what, sizeof g_refusal.what, "%s (%s)", text->what, name);
    } else {
        (void)snprintf(g_refusal.what, sizeof g_refusal.what, "%s", text->what);
    }
}
