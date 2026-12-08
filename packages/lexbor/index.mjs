import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
export const { Document, Element, parse, parseAsync } = require("./index.js");
