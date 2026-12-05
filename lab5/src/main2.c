#include <stdio.h>
#include <dlfcn.h>

typedef int (*GCF_func)(int, int);
typedef float (*Square_func)(float, float);

int main() {
    int current = 0;
    const char *libraries[] = {"./libimpl1.so", "./libimpl2.so"};
    void *handle = dlopen(libraries[current], RTLD_NOW);
    if (handle == NULL) {
        fprintf(stderr, "%s\n", dlerror());
        return 1;
    }
    GCF_func gcf = (GCF_func)dlsym(handle, "GCF");
    Square_func square = (Square_func)dlsym(handle, "Square");
    if (gcf == NULL || square == NULL) {
        fprintf(stderr, "Function loading error\n");
        dlclose(handle);
        return 1;
    }
    int command;
    while (scanf("%d", &command) == 1) {
        if (command == 0) {
            int next = 1 - current;
            void *new_handle = dlopen(libraries[next], RTLD_NOW);
            if (new_handle == NULL) {
                fprintf(stderr, "%s\n", dlerror());
                continue;
            }
            GCF_func new_gcf =
                (GCF_func)dlsym(new_handle, "GCF");
            Square_func new_square =
                (Square_func)dlsym(new_handle, "Square");
            if (new_gcf == NULL || new_square == NULL) {
                fprintf(stderr, "Function loading error\n");
                dlclose(new_handle);
                continue;
            }
            dlclose(handle);
            handle = new_handle;
            gcf = new_gcf;
            square = new_square;
            current = next;
            printf("Switched to library %d\n", current + 1);
        }
        else if (command == 1) {
            int A, B;
            if (scanf("%d %d", &A, &B) != 2)
                break;
            if (A <= 0 || B <= 0) {
                printf("Invalid arguments\n");
                continue;
            }
            printf("%d\n", gcf(A, B));
        }
        else if (command == 2) {
            float A, B;
            if (scanf("%f %f", &A, &B) != 2)
                break;
            if (!(A > 0 && B > 0)) {
                printf("Invalid arguments\n");
                continue;
            }
            printf("%f\n", square(A, B));
        }
        else {
            printf("Unknown command\n");
        }
    }
    dlclose(handle);
    return 0;
}