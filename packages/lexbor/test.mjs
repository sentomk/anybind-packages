import assert from "node:assert/strict";
import { Document, Element, parse, parseAsync } from "./index.mjs";

const sample = `
<!DOCTYPE html>
<html>
  <head>
    <title>Lexbor Demo</title>
  </head>
  <body>
    <script>console.log("strip me");</script>
    <main id="app" class="container wide">
      <article class="post" data-id="1" disabled>
        <h1>First Post</h1>
        <p class="lead">Hello <strong>Lexbor</strong></p>
      </article>
      <article class="post" data-id="2">
        <h1>Second Post</h1>
        <p>Fast C99 HTML5 parsing.</p>
      </article>
    </main>
  </body>
</html>
`;

// Parse from string and inspect document metadata and root elements.
const doc = parse(sample);
assert.ok(doc instanceof Document);
assert.equal(doc.title, "Lexbor Demo");
doc.title = "Updated Title";
assert.equal(doc.title, "Updated Title");
assert.equal(doc.root?.tagName, "html");
assert.equal(doc.head?.tagName, "head");
assert.equal(doc.body?.tagName, "body");

// CSS selector queries, deduplication across comma-separated lists, and matches().
const main = doc.querySelector("#app");
assert.ok(main instanceof Element);
assert.equal(main.tagName, "main");
assert.equal(main.id, "app");
assert.equal(main.className, "container wide");
assert.equal(main.matches("main#app.container"), true);
assert.equal(main.matches("section"), false);

const posts = doc.querySelectorAll("article.post, article[data-id]");
assert.equal(posts.length, 2);
assert.equal(posts[0].querySelector("h1")?.text, "First Post");
assert.equal(posts[1].querySelector("h1")?.text, "Second Post");

// Attributes: read, boolean attributes, mutate, remove, and full map export.
assert.equal(posts[0].getAttribute("data-id"), "1");
assert.equal(posts[0].hasAttribute("disabled"), true);
assert.equal(posts[0].getAttribute("disabled"), "");
assert.equal(posts[0].getAttribute("missing"), undefined);
posts[0].setAttribute("data-role", "featured");
assert.equal(posts[0].getAttribute("data-role"), "featured");
posts[0].removeAttribute("disabled");
assert.equal(posts[0].hasAttribute("disabled"), false);
assert.deepEqual(posts[0].attributes(), {
  class: "post",
  "data-id": "1",
  "data-role": "featured",
});

// Tree traversal across children, parents, and element siblings.
const children = main.children;
assert.equal(children.length, 2);
assert.equal(main.firstElementChild?.getAttribute("data-id"), "1");
assert.equal(main.lastElementChild?.getAttribute("data-id"), "2");
assert.equal(
  main.firstElementChild?.nextElementSibling?.getAttribute("data-id"),
  "2",
);
assert.equal(
  main.lastElementChild?.previousElementSibling?.getAttribute("data-id"),
  "1",
);
assert.equal(posts[0].parent?.id, "app");

// Serialization and DOM cleanup via remove().
const lead = posts[0].querySelector("p.lead");
assert.equal(lead?.innerHTML, "Hello <strong>Lexbor</strong>");
assert.equal(
  lead?.outerHTML,
  '<p class="lead">Hello <strong>Lexbor</strong></p>',
);
assert.equal(lead?.text, "Hello Lexbor");

for (const s of doc.querySelectorAll("script")) {
  s.remove();
}
assert.equal(doc.querySelector("script"), null);
assert.ok(!doc.html().includes("strip me"));

// Invalid CSS selector raises an Error.
assert.throws(() => doc.querySelector("div[[["), /invalid CSS selector/i);

// Zero-copy UTF-8 buffer parsing and thread-pool async parsing.
const encoded = new TextEncoder().encode(
  "<div><span data-ok='yes'>buf</span></div>",
);
const fromBuf = parse(encoded);
assert.equal(fromBuf.querySelector("span[data-ok='yes']")?.text, "buf");

const asyncFromStr = await parseAsync("<section><p>async string</p></section>");
assert.equal(asyncFromStr.querySelector("p")?.text, "async string");

const asyncFromBuf = await parseAsync(encoded);
assert.equal(asyncFromBuf.querySelector("span")?.text, "buf");

console.log("all lexbor tests passed");
