#include "tree_types.h"

#include <string.h>

enum { ALIAS_MAX = 4096 };

typedef struct {
    const char *word;
    int value;
} word_value_t;

typedef struct {
    char name[PROMISE_NAME_MAX];
    tree_type_t type;
} alias_t;

static alias_t g_aliases[ALIAS_MAX];
static uint32_t g_alias_count;

bool tree_text_is(tree_text_t text, const char *word)
{
    size_t length = strlen(word);
    return text.length == length && memcmp(text.text, word, length) == 0;
}

static int find_word(tree_text_t text, const word_value_t *words, int fallback)
{
    for (size_t idx = 0U; words[idx].word != NULL; idx++) {
        if (tree_text_is(text, words[idx].word)) {
            return words[idx].value;
        }
    }
    return fallback;
}

static bool starts_with(tree_text_t text, const char *word)
{
    size_t length = strlen(word);
    return text.length >= length && memcmp(text.text, word, length) == 0;
}

static bool ends_with(tree_text_t text, const char *word)
{
    size_t length = strlen(word);
    return text.length >= length && memcmp(text.text + text.length - length, word, length) == 0;
}

static tree_text_t cut_front(tree_text_t text, size_t count)
{
    tree_text_t rest = {text.text + count, text.length - count};
    return rest;
}

static tree_text_t trim_end(tree_text_t text)
{
    static const char *const words[] = {" ", "const", "volatile", "restrict"};
    for (size_t idx = 0U; idx < sizeof words / sizeof words[0]; idx++) {
        while (ends_with(text, words[idx])) {
            text.length -= strlen(words[idx]);
            idx = 0U;
        }
    }
    return text;
}

static size_t find_text(tree_text_t text, const char *word)
{
    size_t length = strlen(word);
    for (size_t pos = 0U; pos + length <= text.length; pos++) {
        if (memcmp(text.text + pos, word, length) == 0) {
            return pos;
        }
    }
    return SIZE_MAX;
}

void tree_types_reset(void)
{
    g_alias_count = 0U;
}

static alias_t *find_alias(tree_text_t name)
{
    for (uint32_t idx = 0U; idx < g_alias_count; idx++) {
        if (tree_text_is(name, g_aliases[idx].name)) {
            return &g_aliases[idx];
        }
    }
    return NULL;
}

bool tree_types_alias(tree_text_t name, tree_type_t type)
{
    alias_t *known = find_alias(name);
    if (known != NULL) {
        known->type = known->type == type ? type : TYPE_UNKNOWN;
        return true;
    }
    if (g_alias_count >= (uint32_t)ALIAS_MAX || name.length >= PROMISE_NAME_MAX) {
        return false;
    }
    alias_t *alias = &g_aliases[g_alias_count++];
    memcpy(alias->name, name.text, name.length);
    alias->name[name.length] = '\0';
    alias->type = type;
    return true;
}

static tree_text_t skip_qualifiers(tree_text_t text)
{
    static const char *const words[] = {"const ", "volatile "};
    for (size_t idx = 0U; idx < sizeof words / sizeof words[0]; idx++) {
        if (starts_with(text, words[idx])) {
            text = cut_front(text, strlen(words[idx]));
            idx = SIZE_MAX;
        }
    }
    return text;
}

static tree_type_t simple_class(tree_text_t name)
{
    static const word_value_t words[] = {
        {"void", TYPE_VOID}, {"_Bool", TYPE_SMALL}, {"char", TYPE_SMALL}, {"signed char", TYPE_SMALL},
        {"unsigned char", TYPE_SMALL}, {"short", TYPE_SMALL}, {"unsigned short", TYPE_SMALL}, {"int", TYPE_INT},
        {"unsigned int", TYPE_UNSIGNED}, {"long", TYPE_WIDE}, {"unsigned long", TYPE_WIDE}, {"long long", TYPE_WIDE},
        {"unsigned long long", TYPE_WIDE}, {"__int128", TYPE_WIDE}, {"unsigned __int128", TYPE_WIDE}, {"long double", TYPE_FLOATING}, {"float", TYPE_FLOATING}, {"double", TYPE_FLOATING}, {NULL, 0}
    };
    int known = find_word(name, words, TYPE_UNKNOWN);
    if (known != TYPE_UNKNOWN) {
        return (tree_type_t)known;
    }
    const alias_t *alias = find_alias(name);
    return alias != NULL ? alias->type : TYPE_UNKNOWN;
}

static tree_text_t skip_nameless(tree_text_t type)
{
    static const char *const words[] = {"(anonymous", "(unnamed"};
    for (size_t idx = 0U; idx < sizeof words / sizeof words[0]; idx++) {
        size_t start = find_text(type, words[idx]);
        size_t end = start == SIZE_MAX ? SIZE_MAX : find_text(cut_front(type, start), ")");
        if (end != SIZE_MAX) {
            return cut_front(type, start + end + 1U);
        }
    }
    return type;
}

/* The place of the first round bracket that a star follows at once, when no other round bracket stands before it. */
static size_t find_star(tree_text_t type)
{
    size_t open = find_text(type, "(");
    size_t star = find_text(type, "(*");
    return open == star ? star : SIZE_MAX;
}

char tree_type_inner_sign(tree_text_t type)
{
    char sign = '\0';
    type = skip_nameless(type);
    for (size_t star = find_star(type); star != SIZE_MAX; star = sign == '(' ? find_star(type) : SIZE_MAX) {
        type = cut_front(type, star + 2U);
        size_t pos = 0U;
        while (pos < type.length && strchr("()[", type.text[pos]) == NULL) {
            pos++;
        }
        sign = pos < type.length ? type.text[pos] : '\0';
        type = cut_front(type, pos);
        if (sign == '(' && find_text(type, "(*") != 0U) {
            return sign;
        }
    }
    return sign;
}

static tree_type_t derived_class(tree_text_t type)
{
    char sign = tree_type_inner_sign(type);
    if (sign != '\0') {
        return sign == '(' ? TYPE_FUNCTION : sign == '[' ? TYPE_ARRAY : TYPE_POINTER;
    }
    if (ends_with(type, "]")) {
        return TYPE_ARRAY;
    }
    if (ends_with(type, "*")) {
        return TYPE_POINTER;
    }
    return ends_with(type, ")") ? TYPE_FUNCTION : TYPE_UNKNOWN;
}

static tree_type_t tag_class(tree_text_t type)
{
    if (starts_with(type, "enum ")) {
        return TYPE_ENUM;
    }
    if (starts_with(type, "struct ") || starts_with(type, "union ")) {
        return TYPE_RECORD;
    }
    return simple_class(type);
}

tree_type_t tree_type_class(tree_text_t type)
{
    type = trim_end(skip_qualifiers(type));
    tree_type_t derived = derived_class(skip_nameless(type));
    return derived != TYPE_UNKNOWN ? derived : tag_class(type);
}

static bool pointee_const(tree_text_t type)
{
    type = trim_end(type);
    if (!ends_with(type, "*") || find_text(type, "(*") != SIZE_MAX) {
        return false;
    }
    type.length--;
    while (ends_with(type, " ")) {
        type.length--;
    }
    return ends_with(type, "const") || (starts_with(type, "const ") && find_text(type, "*") == SIZE_MAX);
}

static bool itself_const(tree_text_t type)
{
    tree_type_t type_class = tree_type_class(type);
    if (type_class == TYPE_POINTER) {
        return ends_with(type, "const");
    }
    if (type_class == TYPE_ARRAY && find_text(type, "*") != SIZE_MAX) {
        return find_text(type, "*const") != SIZE_MAX;
    }
    return starts_with(type, "const ");
}

uint32_t tree_type_flags(tree_text_t type)
{
    uint32_t flags = 0U;
    if (pointee_const(type)) {
        flags |= TREE_POINTEE_CONST;
    }
    if (itself_const(type)) {
        flags |= TREE_CONST;
    }
    return flags;
}

static tree_kind_t declaration_kind(tree_text_t kind)
{
    static const word_value_t words[] = {
        {"FunctionDecl", TREE_FUNCTION}, {"ParmVarDecl", TREE_PARAMETER}, {"VarDecl", TREE_VARIABLE},
        {"FieldDecl", TREE_FIELD}, {"RecordDecl", TREE_RECORD}, {"TypedefDecl", TREE_TYPE_NAME},
        {"EnumDecl", TREE_TYPE_NAME}, {"EnumConstantDecl", TREE_TYPE_NAME}, {"TranslationUnitDecl", TREE_STATEMENT}, {NULL, 0}
    };
    return (tree_kind_t)find_word(kind, words, TREE_IGNORED);
}

static tree_kind_t statement_kind(tree_text_t kind)
{
    static const word_value_t words[] = {
        {"CompoundStmt", TREE_BLOCK}, {"ReturnStmt", TREE_RETURN}, {"IfStmt", TREE_STATEMENT}, {"ForStmt", TREE_STATEMENT},
        {"WhileStmt", TREE_STATEMENT}, {"DoStmt", TREE_STATEMENT}, {"SwitchStmt", TREE_STATEMENT}, {"CaseStmt", TREE_STATEMENT},
        {"DefaultStmt", TREE_STATEMENT}, {"LabelStmt", TREE_STATEMENT}, {"GotoStmt", TREE_STATEMENT}, {"BreakStmt", TREE_STATEMENT},
        {"ContinueStmt", TREE_STATEMENT}, {"NullStmt", TREE_STATEMENT}, {"DeclStmt", TREE_STATEMENT},
        {"AttributedStmt", TREE_STATEMENT}, {NULL, 0}
    };
    return (tree_kind_t)find_word(kind, words, TREE_UNKNOWN);
}

static tree_kind_t expression_kind(tree_text_t kind)
{
    static const word_value_t words[] = {
        {"BinaryOperator", TREE_BINARY}, {"CompoundAssignOperator", TREE_COMPOUND_ASSIGN}, {"UnaryOperator", TREE_UNARY},
        {"ConditionalOperator", TREE_CONDITIONAL}, {"CallExpr", TREE_CALL}, {"MemberExpr", TREE_MEMBER},
        {"ArraySubscriptExpr", TREE_SUBSCRIPT}, {"DeclRefExpr", TREE_NAME}, {"ImplicitCastExpr", TREE_CAST},
        {"CStyleCastExpr", TREE_CAST}, {"ParenExpr", TREE_PAREN}, {"ConstantExpr", TREE_PAREN},
        {"CompoundLiteralExpr", TREE_COMPOUND_LITERAL}, {"InitListExpr", TREE_INIT_LIST}, {"IntegerLiteral", TREE_LITERAL},
        {"CharacterLiteral", TREE_LITERAL}, {"FloatingLiteral", TREE_LITERAL}, {"StringLiteral", TREE_LITERAL},
        {"PredefinedExpr", TREE_LITERAL}, {"ImplicitValueInitExpr", TREE_LITERAL}, {"UnaryExprOrTypeTraitExpr", TREE_LITERAL},
        {"OffsetOfExpr", TREE_LITERAL}, {NULL, 0}
    };
    return (tree_kind_t)find_word(kind, words, TREE_UNKNOWN);
}

tree_kind_t tree_kind_of(tree_text_t kind)
{
    if (ends_with(kind, "Expr") || ends_with(kind, "Operator") || ends_with(kind, "Literal")) {
        return expression_kind(kind);
    }
    return ends_with(kind, "Stmt") ? statement_kind(kind) : declaration_kind(kind);
}

char tree_loop_sign(tree_text_t kind)
{
    static const word_value_t words[] = {{"ForStmt", 'f'}, {"WhileStmt", 'w'}, {"DoStmt", 'd'}, {NULL, 0}};
    return (char)find_word(kind, words, '\0');
}

tree_op_t tree_op_of(tree_text_t opcode, tree_kind_t kind)
{
    static const word_value_t twos[] = {
        {"=", OP_ASSIGN}, {",", OP_COMMA}, {"&&", OP_LOGICAL}, {"||", OP_LOGICAL}, {"==", OP_EQUALITY}, {"!=", OP_EQUALITY},
        {"<", OP_ORDERING}, {">", OP_ORDERING}, {"<=", OP_ORDERING}, {">=", OP_ORDERING}, {"<<", OP_SHIFT}, {">>", OP_SHIFT},
        {NULL, 0}
    };
    static const word_value_t ones[] = {
        {"&", OP_ADDRESS}, {"*", OP_DEREFERENCE}, {"!", OP_NOT}, {"++", OP_STEP}, {"--", OP_STEP}, {"__extension__", OP_NONE}, {NULL, 0}
    };
    if (kind == TREE_COMPOUND_ASSIGN && opcode.length > 1U) {
        opcode.length--;
    }
    return (tree_op_t)find_word(opcode, kind == TREE_UNARY ? ones : twos, OP_ARITHMETIC);
}

tree_cast_t tree_cast_of(tree_text_t cast)
{
    static const word_value_t words[] = {
        {"LValueToRValue", CAST_READ}, {"ArrayToPointerDecay", CAST_DECAY}, {"IntegralCast", CAST_INTEGRAL},
        {"IntegralToPointer", CAST_FROM_INTEGER}, {"NullToPointer", CAST_NULL}, {"PointerToIntegral", CAST_TO_INTEGER},
        {"FloatingCast", CAST_FLOATING}, {NULL, 0}
    };
    return (tree_cast_t)find_word(cast, words, CAST_OTHER);
}
