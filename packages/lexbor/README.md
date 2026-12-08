# @anybind/lexbor

Fast C99 HTML5 parser and CSS selector engine built on
[Lexbor](https://github.com/lexbor/lexbor) for Node.js, Bun, Deno, and Electron, powered by
[anybind](https://github.com/sentomk/anybind).

## Install

```sh
npm install @anybind/lexbor
```

## Usage

```js
import { parse, parseAsync } from "@anybind/lexbor";

const doc = parse(`
  <html>
    <head><title>News</title></head>
    <body>
      <script>ignored()</script>
      <article class="post" data-id="42">
        <h1>Hello Lexbor</h1>
        <p>Fast native HTML5 parsing.</p>
      </article>
    </body>
  </html>
`);

// Strip unwanted nodes before extracting text.
for (const el of doc.querySelectorAll("script, style")) {
  el.remove();
}

const title = doc.title; // "News"
const post = doc.querySelector("article.post");
const id = post?.getAttribute("data-id"); // "42"
const heading = post?.querySelector("h1")?.text; // "Hello Lexbor"
const cleanText = doc.body?.text;

// Large pages can be parsed off the event loop (accepts strings or UTF-8 buffers).
const asyncDoc = await parseAsync(new TextEncoder().encode("<p>Async</p>"));
```

## License

[MIT](LICENSE)
