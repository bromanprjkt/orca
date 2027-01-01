#ifndef ORCA_CALCULATOR_ENGINE_H
#define ORCA_CALCULATOR_ENGINE_H

struct calculator {
    char display[32];
    double accumulator;
    char operation;
    int replace;
    int error;
};

void calculator_init(struct calculator *calculator);
int calculator_key(struct calculator *calculator, const char *key);

#endif
