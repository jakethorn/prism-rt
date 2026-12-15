"""The public C++ API of include/prism/ as data: every namespace-scope and
public class-scope declaration (types, fields with their default member
initializers, functions with their parameters and defaults, enumerators with
their values, constants, aliases, macros).

A small declaration parser over the headers' tokens, not the compiler's AST:
the result must be the same on every platform and compiler (a clang AST spells
types as the platform's library defines them, size_t as unsigned long or
unsigned long long), and must not need clang where the build uses MSVC or GCC.
The headers are plain declarations; anything the parser cannot read is an
error, so a new construct is noticed instead of skipped. What the parser reads
is checked by the compiler too: tests/contract/api_usage.cpp, generated from
the same data, is built with the library.
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path

# Words that decorate a declaration without changing what it declares.
_DECORATIONS = {"PRISM_API", "PRISM_USD_API", "PRISM_INTERNAL_API", "inline", "virtual", "extern"}
_QUALIFIER_WORDS = {"const", "volatile", "noexcept", "override", "final", "&", "&&"}
_TYPE_WORDS = {"const", "volatile", "unsigned", "signed", "int", "long", "short", "char", "float", "double",
               "bool", "void", "auto", "size_t"}
# Macros defined by the headers that are part of the build set-up, not the API.
_INTERNAL_MACROS = {"PRISM_EXPORT_SYMBOL", "PRISM_IMPORT_SYMBOL"}

_TOKEN = re.compile(r"""
    (?P<ws>\s+)
  | (?P<str>"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*')
  | (?P<num>(?:0[xX][0-9a-fA-F']+|\d[\d']*\.?[\d']*(?:[eE][+-]?\d+)?|\.\d+(?:[eE][+-]?\d+)?)[uUlLfF]*)
  | (?P<id>[A-Za-z_]\w*)
  | (?P<punct><=>|::|->|\.\.\.|<<=|>>=|==|!=|<=|>=|&&|\|\||\+\+|--|\+=|-=|\*=|/=|%=|&=|\|=|\^=|<<|[{}()\[\];,<>=+\-*/%&|^!~?:.\#])
""", re.VERBOSE)


class ParseError(Exception):
    pass


def _strip_comments(text: str) -> str:
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c == '/' and i + 1 < n and text[i + 1] == '/':
            j = text.find('\n', i)
            i = n if j < 0 else j
        elif c == '/' and i + 1 < n and text[i + 1] == '*':
            j = text.find('*/', i + 2)
            out.append(' ')
            i = n if j < 0 else j + 2
        elif c in '"\'':
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == '\\' else 1
            out.append(text[i:j + 1])
            i = j + 1
        else:
            out.append(c)
            i += 1
    return ''.join(out)


def _split_preprocessor(text: str) -> tuple[str, list[str]]:
    """Removes the directives (both branches of a conditional stay: the
    headers only switch attributes there); returns the code and the directives."""
    code, directives = [], []
    lines = text.split('\n')
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.lstrip().startswith('#'):
            directive = line
            while directive.endswith('\\') and i + 1 < len(lines):
                i += 1
                directive = directive[:-1] + ' ' + lines[i]
            directives.append(directive.strip())
            code.append('')
        else:
            code.append(line)
        i += 1
    return '\n'.join(code), directives


def tokenize(text: str) -> list[str]:
    tokens, pos = [], 0
    while pos < len(text):
        m = _TOKEN.match(text, pos)
        if not m:
            raise ParseError(f"cannot tokenize at {text[pos:pos + 40]!r}")
        if m.lastgroup != 'ws':
            tokens.append(m.group())
        pos = m.end()
    return tokens


def join(tokens: list[str]) -> str:
    """Canonical text of a token run: the same for any spacing of the source."""
    out = ''
    prev = before = ''
    unary = False
    for t in tokens:
        if not out:
            out = t
        elif t in (',', ';', ')', ']', '>', '::', '.', '->', '&', '&&', '*', '...') or prev in ('(', '[', '<', '::', '.', '->', '~', '!') \
                or (prev == '{' and t == '}') or (prev in ('-', '+') and unary):
            out += t
        elif t in ('(', '[', '<') and (prev[-1:].isalnum() or prev[-1:] in ('_', '>', ']', ')')):
            out += t
        else:
            out += ' ' + t
        # A sign after an operator or an opening bracket is unary: -1.0.
        unary = t in ('-', '+') and (not before or before in ('=', '(', ',', '[', '{', 'return', '?', ':'))
        before = prev = t
    return out


def _match(tokens: list[str], i: int) -> int:
    """Index just past the bracket group that starts at tokens[i]."""
    pairs = {'(': ')', '[': ']', '{': '}'}
    stack = [pairs[tokens[i]]]
    i += 1
    while stack:
        if i >= len(tokens):
            raise ParseError("unbalanced brackets")
        t = tokens[i]
        if t in pairs:
            stack.append(pairs[t])
        elif t in (')', ']', '}'):
            if t != stack.pop():
                raise ParseError("mismatched brackets")
        i += 1
    return i


def _match_angle(tokens: list[str], i: int) -> int:
    """Index just past the template argument list that starts at tokens[i] ('<')."""
    depth = 0
    while i < len(tokens):
        t = tokens[i]
        if t in ('(', '[', '{'):
            i = _match(tokens, i)
            continue
        if t == '<':
            depth += 1
        elif t == '>':
            depth -= 1
        elif t == '>>':
            depth -= 2
        i += 1
        if depth <= 0:
            return i
    raise ParseError("unbalanced template arguments")


def _split_top(tokens: list[str], sep: str = ',', angles: bool = True) -> list[list[str]]:
    """Splits at `sep` outside brackets (and, before an '=', outside template
    argument lists)."""
    parts, cur, i, seen_eq = [], [], 0, False
    while i < len(tokens):
        t = tokens[i]
        if t in ('(', '[', '{'):
            j = _match(tokens, i)
            cur.extend(tokens[i:j])
            i = j
            continue
        if angles and not seen_eq and t == '<' and cur and (re.match(r'\w', cur[-1]) or cur[-1] == '>'):
            j = _match_angle(tokens, i)
            cur.extend(tokens[i:j])
            i = j
            continue
        if t == '=':
            seen_eq = True
        if t == sep:
            parts.append(cur)
            cur, seen_eq = [], False
        else:
            cur.append(t)
        i += 1
    if cur or parts:
        parts.append(cur)
    return parts


@dataclass
class Scope:
    name: str          # qualified, '' for the global namespace
    kind: str          # namespace, struct, class
    nested_types: set


class Extractor:
    def __init__(self):
        self.entities: dict[str, dict] = {}
        self.order: dict[str, int] = {}

    # Records ---------------------------------------------------------------
    def _add(self, key: str, value: dict, header: str):
        value = dict(value, header=header)
        if key in self.entities:
            old = self.entities[key]
            if old['kind'] == 'function' and value['kind'] == 'function':
                for overload in value['overloads']:
                    if overload not in old['overloads']:
                        old['overloads'].append(overload)
                return
            if old == value:
                return
            raise ParseError(f"{key} is declared twice differently")
        self.entities[key] = value

    # Parsing ---------------------------------------------------------------
    def parse_header(self, path: Path, header: str):
        text = _strip_comments(path.read_text(encoding='utf-8'))
        code, directives = _split_preprocessor(text)
        for d in directives:
            m = re.match(r'#\s*define\s+(\w+)(\(.*?\))?', d)
            if m and m.group(1) not in _INTERNAL_MACROS:
                self._add(f"macro:{m.group(1)}", {'kind': 'macro', 'function_like': bool(m.group(2))}, header)
        self.header = header
        tokens = tokenize(code)
        self._scope(tokens, 0, len(tokens), Scope('', 'namespace', set()), public=True)

    def _q(self, scope: Scope, name: str) -> str:
        return f"{scope.name}::{name}" if scope.name else name

    def _scope(self, tokens, i, end, scope: Scope, public: bool):
        field_index = 0
        template = None
        while i < end:
            t = tokens[i]
            if t == ';':
                i += 1
                continue
            if t in ('public', 'private', 'protected') and i + 1 < end and tokens[i + 1] == ':':
                public = t == 'public'
                i += 2
                continue
            if t == 'namespace':
                j = i + 1
                name_tokens = []
                while tokens[j] != '{':
                    name_tokens.append(tokens[j])
                    j += 1
                close = _match(tokens, j)
                name = ''.join(name_tokens)
                if name and name != 'detail' and public:
                    self._scope(tokens, j + 1, close - 1, Scope(self._q(scope, name), 'namespace', set()), True)
                i = close
                continue
            if t == 'template':
                j = _match_angle(tokens, i + 1)
                template = join(tokens[i + 1:j])
                i = j
                continue
            if t == 'static_assert':
                i = _match(tokens, i + 1)
                continue
            if t == 'friend':
                if tokens[i + 1] in ('class', 'struct'):
                    i = self._skip_statement(tokens, i, end)
                else:
                    # A friend function (an operator defined in the class) is
                    # a function of the namespace, found through its arguments.
                    j, body = self._declaration_end(tokens, i + 1, end)
                    outer = Scope(scope.name.rsplit('::', 1)[0] if '::' in scope.name else '', 'namespace', set())
                    self._declaration(tokens[i + 1:j], outer, template, 0)
                    i = body
                template = None
                continue
            if t in ('struct', 'class', 'union', 'enum'):
                self.trailing = None
                handled, j = self._type(tokens, i, end, scope, public, template)
                if handled:
                    if self.trailing and public:
                        field_index = self._declaration(self.trailing, scope, None, field_index)
                    i, template = j, None
                    continue
            if t == 'using' or t == 'typedef':
                j = self._statement_end(tokens, i, end)
                if public:
                    self._alias(tokens[i:j], scope, template)
                i, template = j + 1, None
                continue
            j, body = self._declaration_end(tokens, i, end)
            if public:
                field_index = self._declaration(tokens[i:j], scope, template, field_index)
            i, template = body, None

    def _skip_statement(self, tokens, i, end):
        while i < end:
            if tokens[i] == ';':
                return i + 1
            if tokens[i] in ('(', '['):
                i = _match(tokens, i)
                continue
            if tokens[i] == '{':
                i = _match(tokens, i)
                if i < end and tokens[i] == ';':
                    i += 1
                return i
            i += 1
        return i

    def _statement_end(self, tokens, i, end):
        while i < end and tokens[i] != ';':
            i = _match(tokens, i) if tokens[i] in ('(', '[', '{') else i + 1
        return i

    def _type(self, tokens, i, end, scope, public, template):
        kind = tokens[i]
        j = i + 1
        if kind == 'enum':
            scoped = tokens[j] in ('class', 'struct')
            if scoped:
                j += 1
            name = tokens[j]
            j += 1
            underlying = None
            if tokens[j] == ':':
                k = j + 1
                while tokens[k] not in ('{', ';'):
                    k += 1
                underlying = join(tokens[j + 1:k])
                j = k
            if tokens[j] == ';':
                return True, j + 1  # opaque declaration
            close = _match(tokens, j)
            enumerators, value, offset = [], None, 0
            for part in _split_top(tokens[j + 1:close - 1], angles=False):
                if not part:
                    continue
                if len(part) > 1 and part[1] == '=':
                    value, offset = join(part[2:]), 0
                text = value if value is not None else '0'
                if offset:
                    text = str(int(text, 0) + offset) if re.fullmatch(r'-?\d+', text) else f"({text}) + {offset}"
                enumerators.append([part[0], text])
                offset += 1
            scope.nested_types.add(name)
            if public:
                self._add(self._q(scope, name), {'kind': 'enum', 'scoped': scoped, 'underlying': underlying,
                                                 'enumerators': enumerators}, self.header)
                for e_name, e_value in enumerators:
                    if not scoped:
                        self.order.setdefault(self._q(scope, e_name), 0)
            return True, self._after_type(tokens, close, end, name)
        # struct/class/union
        if j < end and tokens[j] == 'alignas':
            j = _match(tokens, j + 1)
        decorations = []
        while tokens[j] in _DECORATIONS:
            decorations.append(tokens[j])
            j += 1
        if not re.match(r'[A-Za-z_]', tokens[j]):
            return False, i
        name = tokens[j]
        j += 1
        if tokens[j] == ';':
            return True, j + 1  # a forward declaration
        if tokens[j] not in ('{', ':', 'final', '<'):
            return False, i  # an elaborated type in a declaration
        if tokens[j] == '<':
            return False, i  # a specialization; not in the headers
        final = False
        if tokens[j] == 'final':
            final, j = True, j + 1
        bases = []
        if tokens[j] == ':':
            k = j + 1
            while tokens[k] != '{':
                k += 1
            bases = [join(p) for p in _split_top(tokens[j + 1:k])]
            j = k
        close = _match(tokens, j)
        scope.nested_types.add(name)
        qualified = self._q(scope, name)
        inner = Scope(qualified, kind, set())
        if public:
            body = tokens[j + 1:close - 1]
            self._add(qualified, {'kind': kind, 'bases': bases, 'final': final,
                                  'template': template}, self.header)
            self._scope(tokens, j + 1, close - 1, inner, kind != 'class')
            self.entities[qualified]['aggregate'] = self._is_aggregate(body, name, kind, bases)
            self.entities[qualified]['nested_types'] = sorted(inner.nested_types)
        return True, self._after_type(tokens, close, end, name)

    @staticmethod
    def _is_aggregate(body, name, kind, bases):
        if kind == 'class' or bases or 'virtual' in body or 'private' in body or 'protected' in body:
            return False
        depth = 0
        for k, t in enumerate(body):
            if t in ('(', '[', '{'):
                depth += 1
            elif t in (')', ']', '}'):
                depth -= 1
            elif depth == 0 and t == name and k + 1 < len(body) and body[k + 1] == '(' and (k == 0 or body[k - 1] != '~'):
                return False
        return True

    def _after_type(self, tokens, close, end, name):
        # Declarators after the definition (enum class E { ... } e = E::A;)
        # are declarations of that type; _scope reads them.
        j = close
        while j < end and tokens[j] != ';':
            j = _match(tokens, j) if tokens[j] in ('(', '[', '{') else j + 1
        self.trailing = [name] + tokens[close:j] if j > close else None
        return j + 1

    def _alias(self, statement, scope, template):
        if statement[0] == 'typedef':
            name = statement[-1]
            target = join(statement[1:-1])
        elif statement[1] == 'namespace':
            return
        elif '=' in statement:
            eq = statement.index('=')
            name = statement[1]
            target = join(statement[eq + 1:])
        else:  # using-declaration: using ::Float3;
            name = statement[-1]
            target = join(statement[1:])
            self._add(self._q(scope, name), {'kind': 'using', 'target': target}, self.header)
            return
        scope.nested_types.add(name)
        self._add(self._q(scope, name), {'kind': 'alias', 'target': target, 'template': template}, self.header)

    def _declaration_end(self, tokens, i, end):
        """(end of the declaration's tokens, index after it): a ';' ends it, as
        does a function body."""
        j = i
        seen_eq = False
        params_closed = False
        while j < end:
            t = tokens[j]
            if t == ';':
                return j, j + 1
            if t == '=':
                seen_eq = True
            if t == '(' :
                k = _match(tokens, j)
                if not seen_eq and not params_closed and j > i:
                    params_closed = True
                j = k
                continue
            if t == '[':
                j = _match(tokens, j)
                continue
            if t == '<' and not seen_eq and j > i and re.match(r'\w', tokens[j - 1]) and tokens[j - 1] != 'operator':
                j = _match_angle(tokens, j)
                continue
            if t == '{':
                k = _match(tokens, j)
                if params_closed and not seen_eq:
                    # A function body (after any constructor initializers).
                    if k < end and tokens[k] == ';':
                        k += 1
                    return j, k
                j = k
                continue
            if t == ':' and params_closed and not seen_eq:
                # Constructor initializers: name(...) or name{...}, then the body.
                k = j + 1
                while True:
                    while tokens[k] not in ('(', '{'):
                        k += 1
                    k = _match(tokens, k)
                    if tokens[k] == ',':
                        k += 1
                        continue
                    break
                if tokens[k] != '{':
                    raise ParseError("constructor initializers without a body")
                body_end = _match(tokens, k)
                return j, body_end
            j += 1
        raise ParseError(f"unterminated declaration: {join(tokens[i:i + 20])}")

    def _declaration(self, decl, scope, template, field_index):
        if not decl:
            return field_index
        attributes = []
        while decl and decl[0] == '[' and len(decl) > 1 and decl[1] == '[':
            k = _match(decl, 0)
            attributes.append(join(decl[:k]))
            decl = decl[k:]
        specifiers = set()
        while decl and decl[0] in _DECORATIONS | {'static', 'constexpr', 'explicit', 'consteval', 'constinit'}:
            if decl[0] not in _DECORATIONS:
                specifiers.add(decl[0])
            decl = decl[1:]
        # A function: a parameter list before any '='.
        paren = self._parameter_paren(decl)
        if paren is not None:
            self._function(decl, paren, scope, template, specifiers)
            return field_index
        if template:
            raise ParseError(f"template variable not supported: {join(decl)}")
        declarators = _split_top(decl)
        first = declarators[0]
        name_at = self._declarator_name(first)
        base_type = first[:name_at]
        for n, d in enumerate(declarators):
            at = name_at if n == 0 else self._declarator_name(d)
            prefix = [] if n == 0 else d[:at]
            name = d[at]
            rest = d[at + 1:]
            array = ''
            while rest and rest[0] == '[':
                k = _match(rest, 0)
                array += join(rest[:k])
                rest = rest[k:]
            default = None
            if rest and rest[0] == '=':
                default = join(rest[1:])
            elif rest and rest[0] == '{':
                default = join(rest)
            elif rest:
                raise ParseError(f"unexpected declarator: {join(d)}")
            type_text = join(base_type + prefix) + array
            if scope.kind == 'namespace' or 'static' in specifiers:
                value = {'kind': 'variable', 'type': type_text, 'value': default,
                         'constexpr': 'constexpr' in specifiers}
            else:
                value = {'kind': 'field', 'type': type_text, 'default': default, 'index': field_index}
                field_index += 1
            self._add(self._q(scope, name), value, self.header)
        return field_index

    @staticmethod
    def _declarator_name(d):
        k = 0
        name_at = None
        while k < len(d):
            t = d[k]
            if t in ('=', '{', '['):
                break
            if t == '<':
                k = _match_angle(d, k)
                continue
            if re.match(r'[A-Za-z_]', t) and t not in _TYPE_WORDS:
                name_at = k
            k += 1
        if name_at is None:
            raise ParseError(f"no name in declaration: {join(d)}")
        return name_at

    @staticmethod
    def _parameter_paren(decl):
        k = 0
        while k < len(decl):
            t = decl[k]
            if t == '=':
                return None
            if t == '<' and k > 0 and re.match(r'\w', decl[k - 1]) and decl[k - 1] != 'operator':
                k = _match_angle(decl, k)
                continue
            if t == 'operator':
                # operator() / operator== / operator bool: the list follows the name.
                k += 1
                if decl[k] == '(':
                    k += 2
                while decl[k] != '(':
                    k += 1
                return k
            if t == '(':
                return k if k > 0 else None
            if t in ('[', '{'):
                k = _match(decl, k)
                continue
            k += 1
        return None

    def _function(self, decl, paren, scope, template, specifiers):
        close = _match(decl, paren)
        # The name: `operator...` or the identifier before the list (~X too).
        name_start = paren - 1
        if 'operator' in decl[:paren]:
            name_start = decl.index('operator')
        elif name_start > 0 and decl[name_start - 1] == '~':
            name_start -= 1
        rest = decl[name_start + 1:paren]
        if decl[name_start] == 'operator':
            # operator==, operator(), operator bool: symbols joined, words spaced.
            name = 'operator' + (' ' + join(rest) if rest and re.match(r'[A-Za-z_]', rest[0]) else ''.join(rest))
        else:
            name = join(decl[name_start:paren])
        ret_tokens = decl[:name_start]
        if name.startswith('operator') and ret_tokens == [] and len(decl[name_start:paren]) > 1:
            pass  # conversion operator: operator bool()
        params = []
        for p in _split_top(decl[paren + 1:close - 1]):
            if not p or p == ['void']:
                continue
            params.append(self._parameter(p))
        trailing = decl[close:]
        qualifiers, k = [], 0
        deleted = defaulted = pure = False
        trailing_return = None
        while k < len(trailing):
            t = trailing[k]
            if t == 'noexcept' and k + 1 < len(trailing) and trailing[k + 1] == '(':
                qualifiers.append('noexcept')
                k = _match(trailing, k + 1)
                continue
            if t in _QUALIFIER_WORDS:
                if t not in ('override', 'final'):
                    qualifiers.append(t)
                k += 1
                continue
            if t == '->':
                m = k + 1
                while m < len(trailing) and trailing[m] != '=':
                    m += 1
                trailing_return = join(trailing[k + 1:m])
                k = m
                continue
            if t == '=':
                what = trailing[k + 1]
                deleted, defaulted, pure = what == 'delete', what == 'default', what == '0'
                k += 2
                continue
            raise ParseError(f"unexpected tokens after the parameters of {name}: {join(trailing)}")
        if deleted or name.startswith('~'):
            return
        class_name = scope.name.rsplit('::', 1)[-1]
        constructor = scope.kind != 'namespace' and name == class_name
        overload = {
            'params': params,
            'returns': trailing_return or join(ret_tokens) or (None if constructor or name.startswith('operator') else ''),
            'qualifiers': qualifiers,
            'static': 'static' in specifiers,
            'explicit': 'explicit' in specifiers,
            'constexpr': 'constexpr' in specifiers,
            'template': template,
        }
        if overload['returns'] == '' and not constructor:
            raise ParseError(f"no return type for {name}")
        key = self._q(scope, name)
        self._add(key, {'kind': 'constructor' if constructor else 'function', 'overloads': [overload]}, self.header) \
            if not constructor else self._add_constructor(key, overload)

    def _add_constructor(self, key, overload):
        self._add(key, {'kind': 'function', 'overloads': [dict(overload, constructor=True)]}, self.header)

    @staticmethod
    def _parameter(p):
        default = None
        tokens = p
        parts = _split_top(p, sep='=')
        if len(parts) > 1:
            tokens = parts[0]
            default = join(p[len(parts[0]) + 1:])
        name = None
        if len(tokens) >= 2 and re.match(r'[A-Za-z_]\w*$', tokens[-1]) and tokens[-1] not in _TYPE_WORDS \
                and tokens[-2] != '::':
            name = tokens[-1]
            tokens = tokens[:-1]
        return {'type': join(tokens), 'name': name, 'default': default}


def extract(include_dir: Path) -> dict[str, dict]:
    """The API of every header under include_dir (keys: qualified names)."""
    extractor = Extractor()
    for path in sorted(include_dir.rglob('*.h')):
        header = path.relative_to(include_dir.parent).as_posix()
        try:
            extractor.parse_header(path, header)
        except ParseError as error:
            raise ParseError(f"{header}: {error}") from None
    return dict(sorted(extractor.entities.items()))
