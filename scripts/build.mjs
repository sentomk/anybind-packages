import { spawnSync } from "node:child_process";
import { existsSync, readdirSync } from "node:fs";
import { join, resolve } from "node:path";

const rootDir = resolve(import.meta.dirname, "..");
const packagesDir = join(rootDir, "packages");

function listPackages() {
  if (!existsSync(packagesDir)) return [];
  return readdirSync(packagesDir, { withFileTypes: true })
    .filter(
      (d) =>
        d.isDirectory() &&
        existsSync(join(packagesDir, d.name, "CMakeLists.txt")),
    )
    .map((d) => d.name)
    .sort();
}

function run(cmd, args, cwd) {
  const result = spawnSync(cmd, args, { cwd, stdio: "inherit" });
  if (result.error) throw result.error;
  if (result.status !== 0) {
    process.exit(result.status ?? 1);
  }
}

const args = process.argv.slice(2);
let buildType = "Release";
const requested = [];

for (let i = 0; i < args.length; i++) {
  if (args[i] === "--debug") {
    buildType = "Debug";
  } else if (args[i] === "--release") {
    buildType = "Release";
  } else if (!args[i].startsWith("-")) {
    requested.push(args[i]);
  }
}

const all = listPackages();
const targets = requested.length > 0 ? requested : all;

if (targets.length === 0) {
  console.log("No packages with CMakeLists.txt found under packages/.");
  process.exit(0);
}

for (const name of targets) {
  const pkgDir = join(packagesDir, name);
  if (!existsSync(join(pkgDir, "CMakeLists.txt"))) {
    console.error(`Package "${name}" has no CMakeLists.txt at ${pkgDir}`);
    process.exit(1);
  }
  console.log(`\n==> Building @anybind/${name} (${buildType})`);
  run(
    "cmake",
    ["-S", ".", "-B", "build", `-DCMAKE_BUILD_TYPE=${buildType}`],
    pkgDir,
  );
  run(
    "cmake",
    ["--build", "build", "--config", buildType, "--parallel"],
    pkgDir,
  );
}
