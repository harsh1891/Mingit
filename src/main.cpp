#include "MiniGit.hpp"

#include <iostream>

int main(int argc, char** argv) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }

    minigit::MiniGit app(minigit_fs::current_path());
    const auto result = app.run(args);

    if (!result.message.empty()) {
        if (result.code == 0) {
            std::cout << result.message << '\n';
        } else {
            std::cerr << result.message << '\n';
        }
    }

    return result.code;
}
