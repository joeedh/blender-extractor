# Debugging guide

Running notes on how to diagnose problems in this project. Add an entry whenever a bug
took real effort to find, or when you learn a diagnostic technique worth reusing.

## Entry format

- **Symptom:** what you saw
- **Cause:** what was actually wrong
- **Fix:** what changed (commit hash if useful)
- **How to spot it next time:** the check, log, or tool that reveals it

## Entries

### clang-cl floods the build with C++98-compat warnings

- **Symptom:** thousands of `-Wc++98-compat` warnings, which hide the real error.
- **Cause:** under clang-cl, `-Wall` means `-Weverything`.
- **Fix:** use `/W4` when `CMAKE_CXX_COMPILER_FRONTEND_VARIANT` is `MSVC`, and keep
  `-Wall -Wextra` for clang and gcc (`src/CMakeLists.txt`).
- **How to spot it next time:** if a clang-cl build shows "incompatible with C++98"
  warnings, a gcc-style warning flag has reached clang-cl.
