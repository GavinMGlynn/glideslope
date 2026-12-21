// command_line.hpp - argv[first..argc) as one Windows command line, each
// argument quoted so that CommandLineToArgvW and the C runtime read back
// exactly the arguments given (glideslope_leash, glideslope_orphan).
#pragma once

#include <cstddef>
#include <string>

namespace glideslope::test_tools {

inline void append_quoted(std::wstring& line, const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        line += arg;
        return;
    }
    line += L'"';
    for (auto it = arg.begin();; ++it) {
        std::size_t backslashes = 0;
        while (it != arg.end() && *it == L'\\') {
            ++it;
            ++backslashes;
        }
        if (it == arg.end()) {
            line.append(backslashes * 2, L'\\');
            break;
        }
        if (*it == L'"') {
            line.append(backslashes * 2 + 1, L'\\');
        } else {
            line.append(backslashes, L'\\');
        }
        line += *it;
    }
    line += L'"';
}

inline std::wstring command_line(int first, int argc, wchar_t** argv) {
    std::wstring line;
    for (int i = first; i < argc; ++i) {
        if (i != first) {
            line += L' ';
        }
        append_quoted(line, argv[i]);
    }
    return line;
}

}  // namespace glideslope::test_tools
