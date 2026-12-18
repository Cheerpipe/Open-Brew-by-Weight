// Corpus replay for builds without libFuzzer: runs every file under the
// given paths through the target once, so saved findings stay fixed in the
// ordinary host gates with any compiler.

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int main(int argc, char **argv) {
  size_t inputs = 0;
  for (int index = 1; index < argc; ++index) {
    const std::filesystem::path root(argv[index]);
    if (!std::filesystem::exists(root)) {
      std::fprintf(stderr, "missing corpus path: %s\n", argv[index]);
      return 1;
    }
    std::vector<std::filesystem::path> files;
    if (std::filesystem::is_directory(root)) {
      for (const auto &entry : std::filesystem::recursive_directory_iterator(root))
        if (entry.is_regular_file()) files.push_back(entry.path());
    } else {
      files.push_back(root);
    }
    for (const auto &file : files) {
      std::ifstream stream(file, std::ios::binary);
      const std::vector<char> bytes((std::istreambuf_iterator<char>(stream)),
                                    std::istreambuf_iterator<char>());
      // A heap copy of the exact size lets ASan see reads past the input.
      std::vector<uint8_t> input(bytes.begin(), bytes.end());
      LLVMFuzzerTestOneInput(input.data(), input.size());
      ++inputs;
    }
  }
  if (inputs == 0) {
    std::fprintf(stderr, "no corpus inputs\n");
    return 1;
  }
  std::printf("replayed %zu inputs\n", inputs);
  return 0;
}
