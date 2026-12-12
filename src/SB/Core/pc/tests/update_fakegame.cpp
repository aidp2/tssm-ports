// Stands in for the game in tools/desktop/test_update_install.py: leaves a
// file beside itself that says it was started.
#include <filesystem>
#include <fstream>

#ifdef _WIN32
int wmain(int, wchar_t** argv)
#else
int main(int, char** argv)
#endif
{
    std::ofstream(std::filesystem::path(argv[0]).parent_path() / "started").close();
    return 0;
}
