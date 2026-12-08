import {
  copyFileSync,
  existsSync,
  mkdirSync,
  readFileSync,
  writeFileSync,
} from "node:fs";
import { join, resolve } from "node:path";

/*
 * Generates a platform prebuild npm package directory:
 *   node scripts/pack-platform.mjs <pkg> <target> <binaryPath> [outDir]
 *
 * Example:
 *   node scripts/pack-platform.mjs quickjs darwin-arm64 packages/quickjs/build/quickjs.node dist/quickjs-darwin-arm64
 */
const TARGETS = {
  "darwin-arm64": { os: ["darwin"], cpu: ["arm64"] },
  "darwin-x64": { os: ["darwin"], cpu: ["x64"] },
  "linux-x64-gnu": { os: ["linux"], cpu: ["x64"], libc: ["glibc"] },
  "linux-arm64-gnu": { os: ["linux"], cpu: ["arm64"], libc: ["glibc"] },
  "linux-x64-musl": { os: ["linux"], cpu: ["x64"], libc: ["musl"] },
  "linux-arm64-musl": { os: ["linux"], cpu: ["arm64"], libc: ["musl"] },
  "win32-x64-msvc": { os: ["win32"], cpu: ["x64"] },
  "win32-arm64-msvc": { os: ["win32"], cpu: ["arm64"] },
};

const [pkgName, target, binaryPath, outDirArg] = process.argv.slice(2);

if (!pkgName || !target || !binaryPath) {
  console.error(
    "Usage: node scripts/pack-platform.mjs <pkg> <target> <binaryPath> [outDir]",
  );
  process.exit(1);
}

const platformMeta = TARGETS[target];
if (!platformMeta) {
  console.error(
    `Unknown target "${target}". Expected one of: ${Object.keys(TARGETS).join(", ")}`,
  );
  process.exit(1);
}

const rootDir = resolve(import.meta.dirname, "..");
const pkgDir = join(rootDir, "packages", pkgName);
const mainPkg = JSON.parse(readFileSync(join(pkgDir, "package.json"), "utf8"));
const resolvedBin = resolve(binaryPath);

if (!existsSync(resolvedBin)) {
  console.error(`Built addon binary not found: ${resolvedBin}`);
  process.exit(1);
}

const outDir = resolve(
  outDirArg ?? join(rootDir, "dist", `${pkgName}-${target}`),
);
mkdirSync(outDir, { recursive: true });

const addonFile = `${pkgName}.node`;
copyFileSync(resolvedBin, join(outDir, addonFile));

const licenseSrc = existsSync(join(pkgDir, "LICENSE"))
  ? join(pkgDir, "LICENSE")
  : join(rootDir, "LICENSE");
if (existsSync(licenseSrc)) {
  copyFileSync(licenseSrc, join(outDir, "LICENSE"));
}

const platformPkg = {
  name: `@anybind/${pkgName}-${target}`,
  version: mainPkg.version,
  description: `Prebuilt ${target} binary for ${mainPkg.name}.`,
  license: mainPkg.license ?? "MIT",
  repository: {
    type: "git",
    url: "git+https://github.com/sentomk/anybind-packages.git",
    directory: `packages/${pkgName}`,
  },
  main: addonFile,
  files: [addonFile, "LICENSE"],
  os: platformMeta.os,
  cpu: platformMeta.cpu,
  ...(platformMeta.libc ? { libc: platformMeta.libc } : {}),
  publishConfig: {
    access: "public",
    registry: "https://registry.npmjs.org/",
  },
};

writeFileSync(
  join(outDir, "package.json"),
  `${JSON.stringify(platformPkg, null, 2)}\n`,
);

console.log(`Staged ${platformPkg.name}@${platformPkg.version} -> ${outDir}`);
