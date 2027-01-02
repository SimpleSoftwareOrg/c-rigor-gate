#include "allowed_list.h"

#include <stddef.h>
#include <string.h>

typedef struct {
    const char *word;
    uint32_t places;
} row_t;

static const row_t g_kinds[] = {
    /* declarations */
    {"FunctionDecl", PLACE_ALL}, {"ParmVarDecl", PLACE_ALL}, {"VarDecl", PLACE_ALL}, {"FieldDecl", PLACE_ALL}, {"RecordDecl", PLACE_ALL},
    {"IndirectFieldDecl", PLACE_ALL}, {"TypedefDecl", PLACE_ALL}, {"EnumDecl", PLACE_ALL}, {"EnumConstantDecl", PLACE_ALL},
    {"StaticAssertDecl", PLACE_ALL}, {"EmptyDecl", PLACE_ALL},
    /* statements */
    {"CompoundStmt", PLACE_ALL}, {"DeclStmt", PLACE_ALL}, {"ReturnStmt", PLACE_ALL}, {"IfStmt", PLACE_ALL}, {"ForStmt", PLACE_ALL},
    {"WhileStmt", PLACE_ALL}, {"DoStmt", PLACE_ALL}, {"SwitchStmt", PLACE_ALL}, {"CaseStmt", PLACE_ALL}, {"DefaultStmt", PLACE_ALL},
    {"BreakStmt", PLACE_ALL}, {"ContinueStmt", PLACE_ALL}, {"NullStmt", PLACE_ALL}, {"LabelStmt", PLACE_ALL}, {"GotoStmt", PLACE_ALL},
    {"AttributedStmt", PLACE_ALL},
    /* expressions */
    {"IntegerLiteral", PLACE_ALL}, {"CharacterLiteral", PLACE_ALL}, {"StringLiteral", PLACE_ALL}, {"DeclRefExpr", PLACE_ALL},
    {"ParenExpr", PLACE_ALL}, {"ConstantExpr", PLACE_ALL}, {"ImplicitCastExpr", PLACE_ALL}, {"CStyleCastExpr", PLACE_ALL},
    {"BinaryOperator", PLACE_ALL}, {"CompoundAssignOperator", PLACE_ALONE | PLACE_HEAD}, {"UnaryOperator", PLACE_ALL},
    {"ConditionalOperator", PLACE_ALL}, {"CallExpr", PLACE_ALL}, {"MemberExpr", PLACE_ALL}, {"ArraySubscriptExpr", PLACE_ALL},
    {"CompoundLiteralExpr", PLACE_ALL}, {"InitListExpr", PLACE_WHOLE}, {"ImplicitValueInitExpr", PLACE_WHOLE},
    {"UnaryExprOrTypeTraitExpr", PLACE_ALL},
};

static const row_t g_two[] = {
    {"=", PLACE_ALONE | PLACE_HEAD}, {",", PLACE_HEAD}, {"+", PLACE_ALL}, {"-", PLACE_ALL}, {"*", PLACE_ALL}, {"/", PLACE_ALL},
    {"%", PLACE_ALL}, {"<<", PLACE_ALL}, {">>", PLACE_ALL}, {"&", PLACE_ALL}, {"|", PLACE_ALL}, {"^", PLACE_ALL}, {"&&", PLACE_ALL},
    {"||", PLACE_ALL}, {"==", PLACE_ALL}, {"!=", PLACE_ALL}, {"<", PLACE_ALL}, {"<=", PLACE_ALL}, {">", PLACE_ALL}, {">=", PLACE_ALL},
};

static const row_t g_changes[] = {
    {"+=", PLACE_ALL}, {"-=", PLACE_ALL}, {"*=", PLACE_ALL}, {"/=", PLACE_ALL}, {"%=", PLACE_ALL}, {"<<=", PLACE_ALL}, {">>=", PLACE_ALL},
    {"&=", PLACE_ALL}, {"|=", PLACE_ALL}, {"^=", PLACE_ALL},
};

static const row_t g_one[] = {
    {"++", PLACE_ALONE | PLACE_HEAD}, {"--", PLACE_ALONE | PLACE_HEAD}, {"+", PLACE_ALL}, {"-", PLACE_ALL}, {"~", PLACE_ALL},
    {"!", PLACE_ALL}, {"&", PLACE_ALL}, {"*", PLACE_ALL},
};

static const char *const g_conversions[] = {
    "LValueToRValue", "ArrayToPointerDecay", "FunctionToPointerDecay", "BuiltinFnToFnPtr", "NoOp", "ToVoid", "NullToPointer",
    "IntegralCast", "IntegralToBoolean", "PointerToBoolean", "BitCast",
};

static const char *const g_attributes[] = {"UnusedAttr", "WarnUnusedResultAttr", "AlignedAttr", "FallThroughAttr", "AlwaysInlineAttr", "NoInlineAttr"};

static const char *const g_plain_types[] = {
    "void", "_Bool", "char", "signed char", "unsigned char", "short", "unsigned short", "int", "unsigned int", "long", "unsigned long",
    "long long", "unsigned long long",
};

static const char *const g_questions[] = {"sizeof", "alignof"};

static uint32_t places_of(const row_t *rows, size_t count, const char *word)
{
    for (size_t index = 0U; index < count; index++) {
        if (strcmp(rows[index].word, word) == 0) {
            return rows[index].places;
        }
    }
    return 0U;
}

static bool has_word(const char *const *words, size_t count, const char *word)
{
    for (size_t index = 0U; index < count; index++) {
        if (strcmp(words[index], word) == 0) {
            return true;
        }
    }
    return false;
}

uint32_t allowed_kind(const char *word)
{
    return places_of(g_kinds, sizeof g_kinds / sizeof g_kinds[0], word);
}

uint32_t allowed_operator(const char *word, bool two)
{
    if (!two) {
        return places_of(g_one, sizeof g_one / sizeof g_one[0], word);
    }
    uint32_t places = places_of(g_two, sizeof g_two / sizeof g_two[0], word);
    return places != 0U ? places : places_of(g_changes, sizeof g_changes / sizeof g_changes[0], word);
}

bool allowed_conversion(const char *word)
{
    return has_word(g_conversions, sizeof g_conversions / sizeof g_conversions[0], word);
}

bool allowed_attribute(const char *word)
{
    return has_word(g_attributes, sizeof g_attributes / sizeof g_attributes[0], word);
}

bool allowed_plain_type(const char *word)
{
    return has_word(g_plain_types, sizeof g_plain_types / sizeof g_plain_types[0], word);
}

bool allowed_question(const char *word)
{
    return has_word(g_questions, sizeof g_questions / sizeof g_questions[0], word);
}
