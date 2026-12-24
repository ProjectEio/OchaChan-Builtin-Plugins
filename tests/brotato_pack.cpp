#include "plugins/brotato/src/player.hpp"

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    FILE *file = ocha::runtime::openBinary(argv[1], "rb");
    if (!file) return 2;
    const bool valid = ocha::brotato::project(file);
    fclose(file);
    return valid ? 0 : 1;
}
