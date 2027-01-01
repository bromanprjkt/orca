#include "calculator_engine.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void calculator_init(struct calculator *calculator)
{
    if (calculator != NULL) {
        memset(calculator, 0, sizeof(*calculator));
        memcpy(calculator->display, "0", 2);
    }
}

static int show(struct calculator *calculator, double value)
{
    if (!isfinite(value)) {
        memcpy(calculator->display, "ERROR", 6);
        calculator->error = 1;
        return -ERANGE;
    }
    if (value == 0)
        value = 0; /* Avoid displaying negative zero after sign changes. */
    snprintf(calculator->display, sizeof(calculator->display), "%.12g", value);
    return 0;
}

static int calculate(struct calculator *calculator, double value)
{
    double result;
    switch (calculator->operation) {
    case '+': result = calculator->accumulator + value; break;
    case '-': result = calculator->accumulator - value; break;
    case '*': result = calculator->accumulator * value; break;
    case '/': result = value == 0 ? INFINITY : calculator->accumulator / value; break;
    default: result = value; break;
    }
    if (show(calculator, result) != 0)
        return -ERANGE;
    calculator->accumulator = result;
    return 0;
}

int calculator_key(struct calculator *calculator, const char *key)
{
    size_t length;
    double value;
    if (calculator == NULL || key == NULL)
        return -EINVAL;
    if (strcmp(key, "AC") == 0) {
        calculator_init(calculator);
        return 0;
    }
    if (calculator->error)
        return -ERANGE;
    length = strlen(calculator->display);
    if ((key[0] >= '0' && key[0] <= '9' && key[1] == 0) || strcmp(key, ".") == 0) {
        if (calculator->replace) {
            memcpy(calculator->display, "0", 2);
            calculator->replace = 0;
            length = 1;
        }
        if (key[0] == '.' && strchr(calculator->display, '.') != NULL)
            return 0;
        if (strchr(calculator->display, 'e') != NULL || length >= 15)
            return -E2BIG;
        if (length == 1 && calculator->display[0] == '0' && key[0] != '.') {
            calculator->display[0] = key[0];
            return 0;
        }
        calculator->display[length] = key[0];
        calculator->display[length + 1] = 0;
        return 0;
    }
    if (strcmp(key, "DEL") == 0) {
        if (calculator->replace)
            return 0;
        if (length <= 1 || (length == 2 && calculator->display[0] == '-'))
            memcpy(calculator->display, "0", 2);
        else
            calculator->display[length - 1] = 0;
        return 0;
    }
    errno = 0;
    value = strtod(calculator->display, NULL);
    if (errno == ERANGE || !isfinite(value))
        return show(calculator, INFINITY);
    if (strcmp(key, "+/-") == 0)
        return show(calculator, -value);
    if (strcmp(key, "%") == 0)
        return show(calculator, value / 100);
    if (strlen(key) != 1 || strchr("+-*/=", key[0]) == NULL)
        return -EINVAL;
    if (!calculator->replace || calculator->operation == 0) {
        if (calculate(calculator, value) != 0)
            return -ERANGE;
    }
    calculator->operation = key[0] == '=' ? 0 : key[0];
    calculator->replace = 1;
    return 0;
}
