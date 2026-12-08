/*
 * anybind binding for Lexbor (HTML5 parser and CSS selector engine).
 * SPDX-License-Identifier: MIT
 */
#include <anybind/anybind.h>
#include <lexbor/css/css.h>
#include <lexbor/dom/interfaces/attr.h>
#include <lexbor/dom/interfaces/document.h>
#include <lexbor/dom/interfaces/element.h>
#include <lexbor/dom/interfaces/node.h>
#include <lexbor/html/html.h>
#include <lexbor/html/interfaces/document.h>
#include <lexbor/html/serialize.h>
#include <lexbor/selectors/selectors.h>
#include <stddef.h>
#include <stdint.h>

#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

inline const lxb_char_t* as_lxb(const char* p) noexcept {
  return reinterpret_cast<const lxb_char_t*>(p);
}

inline const lxb_char_t* as_lxb(const uint8_t* p) noexcept {
  return reinterpret_cast<const lxb_char_t*>(p);
}

lxb_status_t append_serialized(const lxb_char_t* data, size_t len, void* ctx) {
  static_cast<std::string*>(ctx)->append(reinterpret_cast<const char*>(data), len);
  return LXB_STATUS_OK;
}

std::string serialize_tree(lxb_dom_node_t* node) {
  std::string out;
  const lxb_status_t status = lxb_html_serialize_tree_cb(node, &append_serialized, &out);
  if (status != LXB_STATUS_OK) {
    throw std::runtime_error("lexbor: failed to serialize HTML tree");
  }
  return out;
}

std::string serialize_deep(lxb_dom_node_t* node) {
  std::string out;
  const lxb_status_t status = lxb_html_serialize_deep_cb(node, &append_serialized, &out);
  if (status != LXB_STATUS_OK) {
    throw std::runtime_error("lexbor: failed to serialize inner HTML");
  }
  return out;
}

std::string node_text_content(lxb_dom_node_t* node) {
  size_t len = 0;
  lxb_char_t* text = lxb_dom_node_text_content(node, &len);
  if (!text) return {};
  std::string out(reinterpret_cast<const char*>(text), len);
  lxb_dom_document_destroy_text(node->owner_document, text);
  return out;
}

/*
 * Owns the parsed HTML document along with lazily initialized CSS parser and
 * selector engine. Shared by Document and every Element wrapper derived from it
 * so detached or long-lived Element handles never outlive the underlying pool.
 */
struct DocState {
  lxb_html_document_t* doc = nullptr;
  lxb_css_parser_t* css_parser = nullptr;
  lxb_selectors_t* selectors = nullptr;

  explicit DocState(lxb_html_document_t* d) noexcept : doc(d) {}

  ~DocState() {
    if (selectors) lxb_selectors_destroy(selectors, true);
    if (css_parser) lxb_css_parser_destroy(css_parser, true);
    if (doc) lxb_html_document_destroy(doc);
  }

  DocState(const DocState&) = delete;
  DocState& operator=(const DocState&) = delete;

  void ensure_selectors() {
    if (!css_parser) {
      css_parser = lxb_css_parser_create();
      if (!css_parser || lxb_css_parser_init(css_parser, nullptr) != LXB_STATUS_OK) {
        if (css_parser) {
          lxb_css_parser_destroy(css_parser, true);
          css_parser = nullptr;
        }
        throw std::runtime_error("lexbor: failed to initialize CSS parser");
      }
    }
    if (!selectors) {
      selectors = lxb_selectors_create();
      if (!selectors || lxb_selectors_init(selectors) != LXB_STATUS_OK) {
        if (selectors) {
          lxb_selectors_destroy(selectors, true);
          selectors = nullptr;
        }
        throw std::runtime_error("lexbor: failed to initialize selectors engine");
      }
      // Deduplicate elements matched by multiple comma-separated selectors.
      lxb_selectors_opt_set(selectors, LXB_SELECTORS_OPT_MATCH_FIRST);
    }
  }

  struct SelectorList {
    lxb_css_selector_list_t* list = nullptr;
    explicit SelectorList(lxb_css_selector_list_t* l) noexcept : list(l) {}
    ~SelectorList() {
      if (list) lxb_css_selector_list_destroy_memory(list);
    }
    SelectorList(const SelectorList&) = delete;
    SelectorList& operator=(const SelectorList&) = delete;
  };

  SelectorList parse_selector(std::string_view selector) {
    ensure_selectors();
    lxb_css_selector_list_t* list =
        lxb_css_selectors_parse(css_parser, as_lxb(selector.data()), selector.size());
    // Detach the per-query memory pool from the parser so SelectorList owns and frees it cleanly.
    lxb_css_parser_memory_set(css_parser, nullptr);
    if (css_parser->status != LXB_STATUS_OK || !list) {
      if (list) lxb_css_selector_list_destroy_memory(list);
      throw std::invalid_argument("lexbor: invalid CSS selector: " + std::string(selector));
    }
    return SelectorList(list);
  }
};

std::shared_ptr<DocState> parse_html_bytes(const lxb_char_t* data, size_t size) {
  lxb_html_document_t* doc = lxb_html_document_create();
  if (!doc) throw std::bad_alloc();
  auto state = std::make_shared<DocState>(doc);
  if (lxb_html_document_parse(doc, data, size) != LXB_STATUS_OK) {
    throw std::runtime_error("lexbor: failed to parse HTML document");
  }
  return state;
}

lxb_dom_element_t* first_element_from(lxb_dom_node_t* start, bool forward) noexcept {
  for (lxb_dom_node_t* cur = start; cur != nullptr; cur = forward ? cur->next : cur->prev) {
    if (cur->type == LXB_DOM_NODE_TYPE_ELEMENT) {
      return lxb_dom_interface_element(cur);
    }
  }
  return nullptr;
}

class Element {
 public:
  Element(std::shared_ptr<DocState> state, lxb_dom_element_t* elem) noexcept
      : state_(std::move(state)), elem_(elem) {}

  std::string tag_name() const {
    size_t len = 0;
    const lxb_char_t* name = lxb_dom_element_local_name(elem_, &len);
    if (!name) return {};
    return std::string(reinterpret_cast<const char*>(name), len);
  }

  std::string id() const { return get_attribute("id").value_or(std::string{}); }

  std::string class_name() const { return get_attribute("class").value_or(std::string{}); }

  std::string text() const { return node_text_content(lxb_dom_interface_node(elem_)); }

  std::string inner_html() const { return serialize_deep(lxb_dom_interface_node(elem_)); }

  std::string outer_html() const { return serialize_tree(lxb_dom_interface_node(elem_)); }

  std::optional<std::string> get_attribute(std::string_view name) const {
    size_t len = 0;
    const lxb_char_t* val =
        lxb_dom_element_get_attribute(elem_, as_lxb(name.data()), name.size(), &len);
    if (!val) {
      if (lxb_dom_element_has_attribute(elem_, as_lxb(name.data()), name.size())) {
        return std::string{};
      }
      return std::nullopt;
    }
    return std::string(reinterpret_cast<const char*>(val), len);
  }

  void set_attribute(std::string_view name, std::string_view value) {
    lxb_dom_attr_t* attr = lxb_dom_element_set_attribute(elem_, as_lxb(name.data()), name.size(),
                                                         as_lxb(value.data()), value.size());
    if (!attr) throw std::runtime_error("lexbor: failed to set attribute");
  }

  void remove_attribute(std::string_view name) {
    if (lxb_dom_element_remove_attribute(elem_, as_lxb(name.data()), name.size()) !=
        LXB_STATUS_OK) {
      throw std::runtime_error("lexbor: failed to remove attribute");
    }
  }

  bool has_attribute(std::string_view name) const {
    return lxb_dom_element_has_attribute(elem_, as_lxb(name.data()), name.size());
  }

  std::map<std::string, std::string> attributes() const {
    std::map<std::string, std::string> out;
    for (lxb_dom_attr_t* attr = lxb_dom_element_first_attribute(elem_); attr != nullptr;
         attr = lxb_dom_element_next_attribute(attr)) {
      size_t klen = 0;
      const lxb_char_t* k = lxb_dom_attr_qualified_name(attr, &klen);
      if (!k) continue;
      size_t vlen = 0;
      const lxb_char_t* v = lxb_dom_attr_value(attr, &vlen);
      out.emplace(std::string(reinterpret_cast<const char*>(k), klen),
                  v ? std::string(reinterpret_cast<const char*>(v), vlen) : std::string{});
    }
    return out;
  }

  std::unique_ptr<Element> query_selector(std::string_view selector) const {
    return find_first(state_, lxb_dom_interface_node(elem_), selector);
  }

  std::vector<Element> query_selector_all(std::string_view selector) const {
    return find_all(state_, lxb_dom_interface_node(elem_), selector);
  }

  bool matches(std::string_view selector) const {
    auto list = state_->parse_selector(selector);
    bool matched = false;
    auto cb = [](lxb_dom_node_t*, lxb_css_selector_specificity_t, void* ctx) -> lxb_status_t {
      *static_cast<bool*>(ctx) = true;
      return LXB_STATUS_STOP;
    };
    const lxb_status_t status = lxb_selectors_match_node(
        state_->selectors, lxb_dom_interface_node(elem_), list.list, cb, &matched);
    if (status != LXB_STATUS_OK && status != LXB_STATUS_STOP) {
      throw std::runtime_error("lexbor: selector match failed");
    }
    return matched;
  }

  std::unique_ptr<Element> parent() const {
    lxb_dom_node_t* p = lxb_dom_interface_node(elem_)->parent;
    if (!p || p->type != LXB_DOM_NODE_TYPE_ELEMENT) return nullptr;
    return std::make_unique<Element>(state_, lxb_dom_interface_element(p));
  }

  std::vector<Element> children() const {
    std::vector<Element> out;
    for (lxb_dom_node_t* cur = lxb_dom_interface_node(elem_)->first_child; cur != nullptr;
         cur = cur->next) {
      if (cur->type == LXB_DOM_NODE_TYPE_ELEMENT) {
        out.emplace_back(state_, lxb_dom_interface_element(cur));
      }
    }
    return out;
  }

  std::unique_ptr<Element> first_element_child() const {
    lxb_dom_element_t* el = first_element_from(lxb_dom_interface_node(elem_)->first_child, true);
    return el ? std::make_unique<Element>(state_, el) : nullptr;
  }

  std::unique_ptr<Element> last_element_child() const {
    lxb_dom_element_t* el = first_element_from(lxb_dom_interface_node(elem_)->last_child, false);
    return el ? std::make_unique<Element>(state_, el) : nullptr;
  }

  std::unique_ptr<Element> next_element_sibling() const {
    lxb_dom_element_t* el = first_element_from(lxb_dom_interface_node(elem_)->next, true);
    return el ? std::make_unique<Element>(state_, el) : nullptr;
  }

  std::unique_ptr<Element> previous_element_sibling() const {
    lxb_dom_element_t* el = first_element_from(lxb_dom_interface_node(elem_)->prev, false);
    return el ? std::make_unique<Element>(state_, el) : nullptr;
  }

  void remove() { lxb_dom_node_remove(lxb_dom_interface_node(elem_)); }

  static std::unique_ptr<Element> find_first(const std::shared_ptr<DocState>& state,
                                             lxb_dom_node_t* root, std::string_view selector) {
    auto list = state->parse_selector(selector);
    lxb_dom_element_t* found = nullptr;
    auto cb = [](lxb_dom_node_t* node, lxb_css_selector_specificity_t, void* ctx) -> lxb_status_t {
      if (node->type == LXB_DOM_NODE_TYPE_ELEMENT) {
        *static_cast<lxb_dom_element_t**>(ctx) = lxb_dom_interface_element(node);
        return LXB_STATUS_STOP;
      }
      return LXB_STATUS_OK;
    };
    const lxb_status_t status = lxb_selectors_find(state->selectors, root, list.list, cb, &found);
    if (status != LXB_STATUS_OK && status != LXB_STATUS_STOP) {
      throw std::runtime_error("lexbor: selector query failed");
    }
    return found ? std::make_unique<Element>(state, found) : nullptr;
  }

  static std::vector<Element> find_all(const std::shared_ptr<DocState>& state, lxb_dom_node_t* root,
                                       std::string_view selector) {
    auto list = state->parse_selector(selector);
    struct CollectCtx {
      const std::shared_ptr<DocState>& state;
      std::vector<Element> out;
    } collect{state, {}};

    auto cb = [](lxb_dom_node_t* node, lxb_css_selector_specificity_t, void* ctx) -> lxb_status_t {
      if (node->type == LXB_DOM_NODE_TYPE_ELEMENT) {
        auto* c = static_cast<CollectCtx*>(ctx);
        c->out.emplace_back(c->state, lxb_dom_interface_element(node));
      }
      return LXB_STATUS_OK;
    };
    const lxb_status_t status = lxb_selectors_find(state->selectors, root, list.list, cb, &collect);
    if (status != LXB_STATUS_OK) {
      throw std::runtime_error("lexbor: selector query failed");
    }
    return collect.out;
  }

 private:
  std::shared_ptr<DocState> state_;
  lxb_dom_element_t* elem_;
};

class Document {
 public:
  explicit Document(std::shared_ptr<DocState> state) noexcept : state_(std::move(state)) {}

  std::string title() const {
    size_t len = 0;
    const lxb_char_t* t = lxb_html_document_title(state_->doc, &len);
    if (!t) return {};
    return std::string(reinterpret_cast<const char*>(t), len);
  }

  void set_title(std::string_view title) {
    if (lxb_html_document_title_set(state_->doc, as_lxb(title.data()), title.size()) !=
        LXB_STATUS_OK) {
      throw std::runtime_error("lexbor: failed to set document title");
    }
  }

  std::unique_ptr<Element> head() const {
    lxb_html_head_element_t* h = lxb_html_document_head_element(state_->doc);
    return h ? std::make_unique<Element>(state_, lxb_dom_interface_element(h)) : nullptr;
  }

  std::unique_ptr<Element> body() const {
    lxb_html_body_element_t* b = lxb_html_document_body_element(state_->doc);
    return b ? std::make_unique<Element>(state_, lxb_dom_interface_element(b)) : nullptr;
  }

  std::unique_ptr<Element> root() const {
    lxb_dom_element_t* el = lxb_dom_document_element(lxb_dom_interface_document(state_->doc));
    return el ? std::make_unique<Element>(state_, el) : nullptr;
  }

  std::unique_ptr<Element> query_selector(std::string_view selector) const {
    return Element::find_first(state_, lxb_dom_interface_node(state_->doc), selector);
  }

  std::vector<Element> query_selector_all(std::string_view selector) const {
    return Element::find_all(state_, lxb_dom_interface_node(state_->doc), selector);
  }

  std::string html() const { return serialize_tree(lxb_dom_interface_node(state_->doc)); }

  std::string text() const { return node_text_content(lxb_dom_interface_node(state_->doc)); }

 private:
  std::shared_ptr<DocState> state_;
};

}  // namespace

ANYBIND_MODULE(lexbor, m) {
  using namespace anybind::literals;
  using anybind::doc;

  anybind::class_<Element>(m, "Element", doc("An HTML element node inside a parsed Document."),
                           anybind::no_init)
      .def_property_readonly("tagName", &Element::tag_name,
                             doc("Lowercase tag name of the element."))
      .def_property_readonly("id", &Element::id, doc("Value of the `id` attribute, or empty."))
      .def_property_readonly("className", &Element::class_name,
                             doc("Value of the `class` attribute, or empty."))
      .def_property_readonly("text", &Element::text,
                             doc("Concatenated text content of this element and its descendants."))
      .def_property_readonly("innerHTML", &Element::inner_html,
                             doc("Serialized HTML of the element's children."))
      .def_property_readonly("outerHTML", &Element::outer_html,
                             doc("Serialized HTML of the element including its own tags."))
      .def("getAttribute", &Element::get_attribute,
           doc("Returns the attribute value, or `undefined` if not present."), "name"_a)
      .def("setAttribute", &Element::set_attribute,
           doc("Sets or replaces an attribute on the element."), "name"_a, "value"_a)
      .def("removeAttribute", &Element::remove_attribute,
           doc("Removes an attribute from the element."), "name"_a)
      .def("hasAttribute", &Element::has_attribute,
           doc("Returns whether the element has the named attribute."), "name"_a)
      .def("attributes", &Element::attributes,
           doc("Returns all attributes on the element as a plain key-value object."))
      .def("querySelector", &Element::query_selector,
           doc("Returns the first descendant matching the CSS selector, or `null`."), "selector"_a)
      .def("querySelectorAll", &Element::query_selector_all,
           doc("Returns all descendants matching the CSS selector."), "selector"_a)
      .def("matches", &Element::matches,
           doc("Returns whether this element itself matches the CSS selector."), "selector"_a)
      .def_property_readonly("parent", &Element::parent,
                             doc("Parent element, or `null` if at the root or detached."))
      .def_property_readonly("children", &Element::children, doc("Direct child elements."))
      .def_property_readonly("firstElementChild", &Element::first_element_child)
      .def_property_readonly("lastElementChild", &Element::last_element_child)
      .def_property_readonly("nextElementSibling", &Element::next_element_sibling)
      .def_property_readonly("previousElementSibling", &Element::previous_element_sibling)
      .def("remove", &Element::remove, doc("Detaches this element from its parent in the DOM."));

  anybind::class_<Document>(m, "Document", doc("A parsed HTML5 document."), anybind::no_init)
      .def_property("title", &Document::title, &Document::set_title,
                    doc("Document title from `<title>`."))
      .def_property_readonly("head", &Document::head, doc("The `<head>` element, or `null`."))
      .def_property_readonly("body", &Document::body, doc("The `<body>` element, or `null`."))
      .def_property_readonly("root", &Document::root, doc("The root `<html>` element, or `null`."))
      .def("querySelector", &Document::query_selector,
           doc("Returns the first element matching the CSS selector, or `null`."), "selector"_a)
      .def("querySelectorAll", &Document::query_selector_all,
           doc("Returns all elements matching the CSS selector."), "selector"_a)
      .def("html", &Document::html, doc("Serializes the full document back to HTML."))
      .def("text", &Document::text, doc("Extracts concatenated text content from the document."));

  m.def(
      "parse",
      [](std::string_view html) {
        return Document(parse_html_bytes(as_lxb(html.data()), html.size()));
      },
      doc("Parses an HTML5 string into a Document."), "html"_a);

  m.def(
      "parse",
      [](anybind::bytes_view html) {
        return Document(parse_html_bytes(as_lxb(html.data()), html.size()));
      },
      doc("Parses a UTF-8 HTML5 buffer into a Document without copying the input."), "html"_a);

  m.def(
      "parseAsync",
      [](std::string html) {
        return anybind::async("lexbor::parseAsync", [html = std::move(html)] {
          return Document(parse_html_bytes(as_lxb(html.data()), html.size()));
        });
      },
      doc("Parses an HTML5 string on the thread pool."), "html"_a);

  m.def(
      "parseAsync",
      [](anybind::bytes html) {
        return anybind::async("lexbor::parseAsync", [html = std::move(html)] {
          return Document(parse_html_bytes(as_lxb(html.data()), html.size()));
        });
      },
      doc("Parses a UTF-8 HTML5 buffer on the thread pool."), "html"_a);
}
