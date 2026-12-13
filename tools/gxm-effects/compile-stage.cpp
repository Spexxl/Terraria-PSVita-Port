#include <openshacccg/compiler.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

int main(int argc, char **argv)
{
    if (argc != 5 || (std::strcmp(argv[1], "vertex") && std::strcmp(argv[1], "fragment"))) {
        std::fprintf(stderr, "usage: compile-stage vertex|fragment entry input.spv output.gxp\n");
        return 2;
    }
    std::ifstream input(argv[3], std::ios::binary | std::ios::ate);
    const auto bytes = input.tellg();
    if (bytes < 20 || bytes > 64 * 1024 * 1024 || bytes % sizeof(uint32_t)) return 2;
    std::vector<uint32_t> words(static_cast<size_t>(bytes) / sizeof(uint32_t));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char *>(words.data()), bytes)) return 2;

    VscSpirvRequest request{};
    request.words = words.data();
    request.word_count = words.size();
    request.entrypoint = argv[2];
    request.stage = argv[1][0] == 'v' ? VSC_STAGE_VERTEX : VSC_STAGE_FRAGMENT;
    request.optimization_level = 3;
    VscCompileResult output{};
    int result = vsc_compile_spirv(&request, &output);
    for (size_t i = 0; i < output.diagnostic_count; ++i) {
        std::fprintf(stderr, "%s\n", output.diagnostics[i].message);
    }
    if (result == 0 && output.gxp_size >= 4 && output.gxp_data && !std::memcmp(output.gxp_data, "GXP\0", 4)) {
        std::ofstream file(argv[4], std::ios::binary);
        file.write(reinterpret_cast<char *>(output.gxp_data), output.gxp_size);
        file.close();
        result = file ? 0 : 2;
    } else {
        result = 1;
    }
    vsc_destroy_result(&request.allocator, &output);
    return result;
}
