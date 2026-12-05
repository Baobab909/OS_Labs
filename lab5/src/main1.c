#include <stdio.h>
#include "contracts.h"

int main() {
    int command;
    while (scanf("%d", &command) == 1) {
        if (command == 1) {
            int A, B;
            if (scanf("%d %d", &A, &B) != 2)
                break;
            if (A <= 0 || B <= 0) {
                printf("Invalid arguments\n");
                continue;
            }
            printf("%d\n", GCF(A, B));
        }
        else if (command == 2) {
            float A, B;
            if (scanf("%f %f", &A, &B) != 2)
                break;
            if (!(A > 0 && B > 0)) {
                printf("Invalid arguments\n");
                continue;
            }
            printf("%f\n", Square(A, B));
        }
        else {
            printf("Unknown command\n");
        }
    }
    return 0;
}