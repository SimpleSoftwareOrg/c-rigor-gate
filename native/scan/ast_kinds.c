#include "ast_kinds.h"

static const char *const node_spellings[NODE_KIND_COUNT] = {
    [KIND_OTHER] = "",
    [KIND_ALIAS_ATTRIBUTE] = "AliasAttr",
    [KIND_ALIGNED_ATTRIBUTE] = "AlignedAttr",
    [KIND_ATOMIC_TYPE] = "AtomicType",
    [KIND_ATTRIBUTED] = "AttributedStmt",
    [KIND_ATTRIBUTED_TYPE] = "AttributedType",
    [KIND_BINARY] = "BinaryOperator",
    [KIND_BINARY_CONDITIONAL] = "BinaryConditionalOperator",
    [KIND_BREAK] = "BreakStmt",
    [KIND_CALL] = "CallExpr",
    [KIND_CASE] = "CaseStmt",
    [KIND_CHARACTER_LITERAL] = "CharacterLiteral",
    [KIND_CLEANUP_ATTRIBUTE] = "CleanupAttr",
    [KIND_COMPOUND] = "CompoundStmt",
    [KIND_COMPOUND_ASSIGN] = "CompoundAssignOperator",
    [KIND_COMPOUND_LITERAL] = "CompoundLiteralExpr",
    [KIND_CONDITIONAL] = "ConditionalOperator",
    [KIND_CONSTANT_ARRAY_TYPE] = "ConstantArrayType",
    [KIND_CONTINUE] = "ContinueStmt",
    [KIND_DECLARATION_REFERENCE] = "DeclRefExpr",
    [KIND_DEFAULT] = "DefaultStmt",
    [KIND_DO] = "DoStmt",
    [KIND_ELABORATED_TYPE] = "ElaboratedType",
    [KIND_ENUM] = "EnumDecl",
    [KIND_ENUMERATOR] = "EnumConstantDecl",
    [KIND_ENUM_TYPE] = "EnumType",
    [KIND_EXPLICIT_CAST] = "CStyleCastExpr",
    [KIND_FIELD] = "FieldDecl",
    [KIND_FLOATING_LITERAL] = "FloatingLiteral",
    [KIND_FOR] = "ForStmt",
    [KIND_FUNCTION] = "FunctionDecl",
    [KIND_FUNCTION_NO_PROTO_TYPE] = "FunctionNoProtoType",
    [KIND_FUNCTION_PROTO_TYPE] = "FunctionProtoType",
    [KIND_GOTO] = "GotoStmt",
    [KIND_IF] = "IfStmt",
    [KIND_IMPLICIT_CAST] = "ImplicitCastExpr",
    [KIND_IMPLICIT_VALUE] = "ImplicitValueInitExpr",
    [KIND_INCOMPLETE_ARRAY_TYPE] = "IncompleteArrayType",
    [KIND_INDIRECT_GOTO] = "IndirectGotoStmt",
    [KIND_INIT_LIST] = "InitListExpr",
    [KIND_INTEGER_LITERAL] = "IntegerLiteral",
    [KIND_LABEL] = "LabelStmt",
    [KIND_MEMBER] = "MemberExpr",
    [KIND_OFFSET_OF] = "OffsetOfExpr",
    [KIND_PACKED_ATTRIBUTE] = "PackedAttr",
    [KIND_PACK_ATTRIBUTE] = "MaxFieldAlignmentAttr",
    [KIND_PARAMETER] = "ParmVarDecl",
    [KIND_PARENTHESES] = "ParenExpr",
    [KIND_PAREN_TYPE] = "ParenType",
    [KIND_POINTER_TYPE] = "PointerType",
    [KIND_QUAL_TYPE] = "QualType",
    [KIND_RECORD] = "RecordDecl",
    [KIND_RECORD_TYPE] = "RecordType",
    [KIND_RETURN] = "ReturnStmt",
    [KIND_STATEMENT_EXPRESSION] = "StmtExpr",
    [KIND_STATIC_ASSERT] = "StaticAssertDecl",
    [KIND_SUBSCRIPT] = "ArraySubscriptExpr",
    [KIND_SWITCH] = "SwitchStmt",
    [KIND_TRANSLATION_UNIT] = "TranslationUnitDecl",
    [KIND_TYPEDEF] = "TypedefDecl",
    [KIND_TYPEDEF_TYPE] = "TypedefType",
    [KIND_TYPE_OF_EXPR_TYPE] = "TypeOfExprType",
    [KIND_TYPE_OF_TYPE] = "TypeOfType",
    [KIND_TYPE_TRAIT] = "UnaryExprOrTypeTraitExpr",
    [KIND_UNARY] = "UnaryOperator",
    [KIND_VARIABLE] = "VarDecl",
    [KIND_VARIABLE_ARRAY_TYPE] = "VariableArrayType",
    [KIND_VARIADIC_ARGUMENT] = "VAArgExpr",
    [KIND_WARN_UNUSED_RESULT_ATTRIBUTE] = "WarnUnusedResultAttr",
    [KIND_WHILE] = "WhileStmt",
};

static const char *const cast_spellings[CAST_KIND_COUNT] = {
    [CAST_OTHER] = "",
    [CAST_FUNCTION_TO_POINTER] = "FunctionToPointerDecay",
    [CAST_LVALUE_TO_RVALUE] = "LValueToRValue",
    [CAST_ARRAY_TO_POINTER] = "ArrayToPointerDecay",
    [CAST_NULL_TO_POINTER] = "NullToPointer",
    [CAST_TO_VOID] = "ToVoid",
    [CAST_BUILTIN_TO_POINTER] = "BuiltinFnToFnPtr",
    [CAST_BITS] = "BitCast",
    [CAST_INTEGER_TO_POINTER] = "IntegralToPointer",
    [CAST_POINTER_TO_INTEGER] = "PointerToIntegral",
    [CAST_INTEGER] = "IntegralCast",
    [CAST_FLOAT_TO_INTEGER] = "FloatingToIntegral",
    [CAST_INTEGER_TO_BOOLEAN] = "IntegralToBoolean",
    [CAST_FLOAT_TO_BOOLEAN] = "FloatingToBoolean",
};

static unsigned place_of(struct text spelling, const char *const *spellings, unsigned count)
{
    for (unsigned i = 1; i < count; i++) {
        if (text_is(spelling, spellings[i])) {
            return i;
        }
    }
    return 0;
}

enum node_kind node_kind_of(struct text spelling)
{
    return (enum node_kind)place_of(spelling, node_spellings, NODE_KIND_COUNT);
}

enum cast_kind cast_kind_of(struct text spelling)
{
    return (enum cast_kind)place_of(spelling, cast_spellings, CAST_KIND_COUNT);
}
