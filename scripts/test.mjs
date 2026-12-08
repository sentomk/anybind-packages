import { spawnSync } from "node:child_process";
import { existsSync, readdirSync } from "node:fs";
import { join, resolve } from "node:path";

const rootDir = resolve(import.meta.dirname, "..");
const packagesDir = join(rootDir, "packages");

function listTestablePackages() {
  if (!existsSync(packagesDir)) return [];
  return readdirSync(packagesDir, { withFileTypes: true })
    .filter(
      (d) =>
        d.isDirectory() && existsSync(join(packagesDir, d.name, "test.mjs")),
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
let runtime = "node";
const requested = [];

for (let i = 0; i < args.length; i++) {
  if (args[i] === "--runtime" && i + 1 < args.length) {
    runtime = args[++i];
  } else if (!args[i].startsWith("-")) {
    requested.push(args[i]);
  }
}

const targets = requested.length > 0 ? requested : listTestablePackages();

if (targets.length === 0) {
  console.log("No packages with test.mjs found under packages/.");
  process.exit(0);
}

for (const name of targets) {
  const pkgDir = join(packagesDir, name);
  if (!existsSync(join(pkgDir, "test.mjs"))) {
    console.error(`Package "${name}" has no test.mjs at ${pkgDir}`);
    process.exit(1);
  }
  console.log(`\n==> Testing @anybind/${name} (${runtime})`);
  if (runtime === "deno") {
    run(
      "deno",
      ["run", "--allow-read", "--allow-ffi", "--allow-env", "test.mjs"],
      pkgDir,
    );
  } else {
    run(runtime, ["test.mjs"], pkgDir);
  }
}
