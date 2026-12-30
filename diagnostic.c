#include "M051Series.h"

// Lecture passive, aucune ecriture GPIO. Les commandes SWD lisent ce bloc en RAM.
// [0] compteur, [1..5] P0..P4, [6] demande de mesure, [7..11] fronts descendants.
volatile uint32_t diag[12];

int main(void) {
    uint32_t reference[5] = {0};
    uint32_t previous[5] = {0};
    for (;;) {
        uint32_t pins[] = {P0->PIN, P1->PIN, P2->PIN, P3->PIN, P4->PIN & 0x3f};
        int arm = diag[6] == 1;
        for (unsigned i = 0; i < 5; i++) {
            uint32_t value = pins[i] & 255;
            diag[1+i] = value;
            if (arm) {
                reference[i] = value;
                diag[7+i] = 0;
            } else if (diag[6] == 2) {
                // Ignorer les impulsions qui ne durent qu'un echantillon.
                diag[7+i] |= reference[i] & ~previous[i] & ~value;
            }
            previous[i] = value;
        }
        if (arm) diag[6] = 2;
        ++diag[0];
        for (volatile unsigned i = 0; i < 1000; ++i) {}
    }
}
