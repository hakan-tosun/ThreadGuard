#include "config.h"
#include <stdio.h>

int main(int argc,char **argv) {
    Config c;
    if (argc!=2 || !load_config(argv[1],&c)) return 1;
    printf("%u %u %u %zu\n",c.capacity[A],c.capacity[B],c.seconds,c.count);
    for (size_t i=0;i<c.count;i++) {
        Worker w=c.workers[i];
        printf("%s %d %d %u\n",w.id,w.input,w.output,w.ms);
    }
    return 0;
}
