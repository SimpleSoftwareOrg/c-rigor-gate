#include "constant_value.h"

#include <limits.h>

enum { DECIMAL = 10, LAST_SHIFT = 62 };

static struct constant signed_constant(long long value)
{
    bool negative = value < 0;
    return (struct constant){true, negative, negative ? 0ULL - (unsigned long long)value : (unsigned long long)value};
}

static bool as_signed(struct constant value, long long *number)
{
    if (!value.known || value.magnitude > LLONG_MAX) {
        return false;
    }
    *number = value.negative ? -(long long)value.magnitude : (long long)value.magnitude;
    return true;
}

struct constant constant_read(struct text digits)
{
    struct constant value = {.known = digits.length > 0, .negative = text_starts_with(digits, text_of("-"))};
    for (size_t i = value.negative ? 1 : 0; value.known && i < digits.length; i++) {
        bool digit = digits.bytes[i] >= '0' && digits.bytes[i] <= '9';
        unsigned long long last = digit ? (unsigned long long)(digits.bytes[i] - '0') : 0;
        value.known = digit && !__builtin_mul_overflow(value.magnitude, DECIMAL, &value.magnitude) &&
                      !__builtin_add_overflow(value.magnitude, last, &value.magnitude);
    }
    value.negative = value.negative && value.magnitude > 0;
    return value;
}

static struct constant from_unary(struct text opcode, struct constant operand)
{
    long long number = 0;
    if (text_is(opcode, "-") && operand.known) {
        return (struct constant){true, !operand.negative && operand.magnitude > 0, operand.magnitude};
    }
    if (text_is(opcode, "+")) {
        return operand;
    }
    return text_is(opcode, "~") && as_signed(operand, &number) ? signed_constant(~number) : (struct constant){.known = false};
}

static bool shifted(bool left, long long value, long long places, long long *result)
{
    if (places < 0 || places > LAST_SHIFT || value < 0) {
        return false;
    }
    *result = left ? 0 : value >> places;
    return !left || !__builtin_mul_overflow(value, 1LL << places, result);
}

static bool divided(bool remainder, long long value, long long divisor, long long *result)
{
    if (divisor == 0 || divisor == -1) {
        return false;
    }
    *result = remainder ? value % divisor : value / divisor;
    return true;
}

static bool added(char opcode, long long left, long long right, long long *result)
{
    switch (opcode) {
    case '+': return !__builtin_add_overflow(left, right, result);
    case '-': return !__builtin_sub_overflow(left, right, result);
    case '*': return !__builtin_mul_overflow(left, right, result);
    default: return false;
    }
}

static bool masked(char opcode, long long left, long long right, long long *result)
{
    *result = opcode == '&' ? left & right : opcode == '|' ? left | right : left ^ right;
    return opcode == '&' || opcode == '|' || opcode == '^';
}

static bool combined(struct text opcode, long long left, long long right, long long *result)
{
    if (opcode.length == 2) {
        bool shifts = text_is(opcode, "<<") || text_is(opcode, ">>");
        return shifts && shifted(text_is(opcode, "<<"), left, right, result);
    }
    char sign = opcode.length == 1 ? opcode.bytes[0] : '\0';
    if (sign == '/' || sign == '%') {
        return divided(sign == '%', left, right, result);
    }
    return added(sign, left, right, result) || masked(sign, left, right, result);
}

static struct constant from_binary(struct text opcode, const struct constant *operands)
{
    long long left = 0;
    long long right = 0;
    long long result = 0;
    bool known = as_signed(operands[0], &left) && as_signed(operands[1], &right) && combined(opcode, left, right, &result);
    return known ? signed_constant(result) : (struct constant){.known = false};
}

static struct text text_member(const struct ast_node *node, const char *key)
{
    const struct json_value *value = ast_member(node->json, key);
    return value != NULL && value->kind == JSON_STRING ? value->string : text_of("");
}

static bool is_wrapper(const struct ast_node *node)
{
    return ast_is(node, "ParenExpr") || ast_is(node, "ImplicitCastExpr") || ast_is(node, "CStyleCastExpr") || ast_is(node, "ConstantExpr");
}

static struct constant written_value(const struct ast_node *node)
{
    const struct json_value *value = ast_member(node->json, "value");
    if (ast_is(node, "CharacterLiteral") && json_is_integer(value) && value->digits.length == 0) {
        return signed_constant(value->integer);
    }
    bool literal = ast_is(node, "IntegerLiteral") || ast_is(node, "ConstantExpr");
    return literal ? constant_read(text_member(node, "value")) : (struct constant){.known = false};
}

struct constant constant_of(const struct ast_node *node, const struct constant *operands)
{
    struct constant value = written_value(node);
    if (value.known) {
        return value;
    }
    if (is_wrapper(node) && node->child_count == 1) {
        return operands[0];
    }
    if (ast_is(node, "UnaryOperator") && node->child_count == 1) {
        return from_unary(text_member(node, "opcode"), operands[0]);
    }
    return ast_is(node, "BinaryOperator") && node->child_count == 2 ? from_binary(text_member(node, "opcode"), operands) : value;
}

struct constant constant_beside(struct constant value, int distance)
{
    long long number = 0;
    bool known = as_signed(value, &number) && !__builtin_add_overflow(number, distance, &number);
    return known ? signed_constant(number) : (struct constant){.known = false};
}

void constant_write(struct buffer *out, struct constant value)
{
    buffer_add_string(out, value.negative ? "-" : "");
    buffer_add_unsigned(out, value.magnitude);
}
