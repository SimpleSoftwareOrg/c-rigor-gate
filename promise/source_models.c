#include "source_models.h"
#include <stddef.h>
#include <string.h>
static const char *const prover_model_functions[] = {
    "abort", "abs", "acos", "acosh", "asin", "asinh", "atan", "atan2", "atanh", "atexit",
    "atof", "atoi", "atol", "atoll", "bcmp", "bcopy", "bzero", "cbrt", "calloc", "ceil",
    "ceilf", "ceill", "clearerr", "clock", "cos", "cosh", "ctime", "difftime", "div", "exit",
    "exp", "exp2", "expm1", "fabs", "fclose", "feof", "ferror", "fflush", "fgetc", "fgetpos",
    "fgets", "floor", "floorf", "floorl", "fmod", "fopen", "fprintf", "fputc", "fputs", "fread",
    "free", "frexp", "fscanf", "fseek", "fsetpos", "ftell", "fwrite", "getc", "getchar", "getenv",
    "gets", "hypot", "index", "isalnum", "isalpha", "isblank", "iscntrl", "isdigit", "isgraph",
    "islower", "isprint", "ispunct", "isspace", "isupper", "isxdigit", "labs", "ldexp", "ldiv",
    "llabs", "lldiv", "llrint", "llround", "log", "log10", "log1p", "log2", "logb", "longjmp",
    "lrint", "lround", "malloc", "mblen", "mbstowcs", "mbtowc", "memchr", "memcmp", "memcpy",
    "memmove", "memset", "modf", "nan", "nearbyint", "nextafter", "nexttoward", "perror", "pow",
    "printf", "putc", "putchar", "puts", "qsort", "raise", "rand", "realloc", "remainder", "remove",
    "rename", "rewind", "rindex", "rint", "round", "scalbln", "scalbn", "scanf", "setbuf", "setjmp",
    "setlocale", "setvbuf", "signal", "sin", "sinh", "snprintf", "sprintf", "sqrt", "srand",
    "sscanf", "stpcpy", "stpncpy", "strcat", "strchr", "strcmp", "strcoll", "strcpy", "strcspn",
    "strdup", "strerror", "strftime", "strlen", "strncat", "strncmp", "strncpy", "strndup", "strpbrk",
    "strrchr", "strspn", "strstr", "strtod", "strtof", "strtok", "strtol", "strtold", "strtoll",
    "strtoul", "strtoull", "strxfrm", "system", "tan", "tanh", "time", "tmpfile", "tmpnam", "tolower",
    "toupper", "trunc", "ungetc", "vfprintf", "vprintf", "vsnprintf", "vsprintf", "wcstombs", "wctomb",
    "_Exit", "__assert_fail", "__errno_location"
};
bool promise_is_modeled_function(const char *name)
{
    for (size_t idx = 0U; idx < sizeof prover_model_functions / sizeof prover_model_functions[0]; idx++) {
        if (strcmp(name, prover_model_functions[idx]) == 0) {
            return true;
        }
    }
    return false;
}
