# anybind-packages

Prebuilt native C/C++ packages for Node.js, Bun, Deno, and Electron, powered by
[anybind](https://github.com/sentomk/anybind).

## Packages

| Package            | Upstream library                                    | Status    |
| ------------------ | --------------------------------------------------- | --------- |
| `@anybind/quickjs` | [quickjs-ng](https://github.com/quickjs-ng/quickjs) | Published |
| `@anybind/lexbor`  | [lexbor](https://github.com/lexbor/lexbor)          | Ready     |
| `@anybind/zxing`   | [zxing-cpp](https://github.com/zxing-cpp/zxing-cpp) | Planned   |

## Layout

```text
anybind-packages/
├── packages/
│   ├── quickjs/        # @anybind/quickjs
│   ├── lexbor/         # @anybind/lexbor
│   └── zxing/          # @anybind/zxing
├── scripts/
│   ├── build.mjs       # Build one or all native packages via CMake
│   ├── test.mjs        # Run tests for one or all packages
│   └── pack-platform.mjs # Stage a platform prebuild package (@anybind/<pkg>-<target>)
└── .github/workflows/
    ├── ci.yml          # Cross-platform build & multi-runtime verification
    └── release.yml     # Tag-driven prebuild & npm publish (e.g. quickjs@0.1.0)
```

## Development

Requires Node.js >= 18, CMake >= 3.21, and a C++17 (or C++20 for `zxing-cpp` v3+) compiler.

```sh
npm install
npm run build -- quickjs   # build a single package (omit name to build all)
npm test -- quickjs        # run tests for a single package (omit name to test all)
npm run lint               # check JS/TS/JSON formatting and lint rules with Biome
```

During pre-0.1.0 development, `devDependencies.anybind` points to `github:sentomk/anybind#main`.
Once `anybind` is published to npm, switch it to a semver range (e.g. `^0.1.0`).

## Releasing a package

Push a package-scoped tag in the form `<name>@<version>` (for example `quickjs@0.1.0`) to
trigger `.github/workflows/release.yml`, which builds prebuilt `.node` binaries across
supported platforms, publishes `@anybind/<name>-<target>` platform packages, and then
publishes `@anybind/<name>`.

## License

[MIT](LICENSE)
