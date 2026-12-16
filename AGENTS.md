# AGENTS.md

## Project Context
This is a university course lab for network programming in modern C++ (C++23) on Linux/POSIX sockets. Prioritize clarity, conciseness, and idiomatic C++ over production hardening.

## Anti-Defensive Coding Rules (Strict)
- **No speculative hardening:** Do not add input sanitization, rate limiting, DoS protection, authentication, or edge-case guards that are not required by the lab spec.
- **No unsolicited tests:** Do not generate unit test suites, mock socket layers, or test frameworks unless explicitly asked.
- **No retry/fallback bloat:** Do not wrap syscalls in elaborate retry loops (except handling `EINTR` where strictly necessary) or silent fallback paths.
- **Fail fast:** On fatal syscall errors, throw `std::system_error(errno, std::generic_category(), "context")` or exit immediately. Do not swallow errors or return ambiguous sentinel values.
- **Keep it minimal:** Solve the exact problem in the fewest clean lines possible. Do not introduce abstract base classes, factory patterns, or unnecessary layers of indirection.
