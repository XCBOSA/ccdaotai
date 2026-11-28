#include "valley.h"
#include <stdio.h>

int main(int argc,char **argv) {
    if(argc!=2 || !mesh_bake_plant_library(argv[1]) || !mesh_load_plant_library(argv[1])) {
        fputs("Could not bake and reload plant templates\n",stderr);
        return 1;
    }
    mesh_free_plant_library();
    return 0;
}
