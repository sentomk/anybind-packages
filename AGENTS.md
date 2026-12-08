# anybind-packages Project Rules

## C++ Style & Conventions

- **C++ standard:** Keep C++17 as the baseline unless an upstream library requires C++20 (e.g., `zxing-cpp` v3+), in which case set `CMAKE_CXX_STANDARD 20` on that package only.
- **Integer and size types:** Include `<stdint.h>` and `<stddef.h>`, and write unqualified `size_t`, `int*_t`, `uint*_t`, `uintptr_t`, `intmax_t`, and `uintmax_t` (do not use `<cstdint>`, `<cstddef>`, or `std::`-qualified integer/size types).
- **Comments:**
  - Public API documentation comments: `/** ... */`
  - Outer / section / block comments: `/* ... */`
  - Inside-block comments and namespace closing comments: `// ...`
- **Compiler warnings:** All binding code must compile cleanly with zero warnings under `-Wall -Wextra -Wpedantic -Werror` (GCC/Clang) and `/W4 /WX` (MSVC). Upstream libraries must be included as `SYSTEM` targets and built with hidden symbol visibility (`C_VISIBILITY_PRESET hidden` / `CXX_VISIBILITY_PRESET hidden`) where possible.

## Package Structure

- Each package lives under `packages/<name>/` and publishes as `@anybind/<name>`.
- Every package must ship build-time generated `.d.ts` declarations (`anybind_generate_dts`) and compile against Node-API only (no V8 internals).
- Verify `npm run build`, `npm test`, and `npx biome ci .` before committing.
