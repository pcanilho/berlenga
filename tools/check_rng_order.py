#!/usr/bin/env python3
"""Finds random draws whose order C++ leaves to the compiler.

    Vector3(rng.randf(), rng.randf(), rng.randf())
    rng.randf() - rng.randf()

The arguments of a call and the operands of most operators are evaluated in an unspecified order. GCC on x86-64 takes
a call's arguments last to first, Clang first to last, MSVC as it likes, so the same seed grows another plant on another
compiler (found 23 Dec 2026: four checks of the vegetation bench passed on GCC and failed on Clang). Draw into named
locals first. Braces, `Vector3{ a(), b() }`, and `&&`, `||`, `?:`, `,` and `=` have an order and pass.

A draw is a call of a random generator (RandomPCG, RandomNumberGenerator, Math::rand and friends), of a small function
that steps a seed of its own class or scope, or of any function or lambda in the scanned files that draws from a generator
it does not own.

    tools/check_rng_order.py [--list-functions] [PATH ...]     default: modules, scene/resources/3d

A line with the comment `rng-order: ok <why>` is skipped.
"""

import argparse
import os
import re
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SKIP = ("thirdparty", "/tests/")

TOKEN = re.compile(
    r"[A-Za-z_]\w*|\d[\w.']*(?:(?<=[eE])[+-]\d+)?|\.\d[\w']*|->|::|&&|\|\||<<=|>>=|<<|[+\-*/%&|^=!<>]=|\+\+|--|\S"
)
GENERATOR_CALLS = {"randf", "rand", "randi", "randfn", "randd", "randf_range", "randi_range", "random", "rand_weighted"}
KEYWORDS = {"if", "for", "while", "switch", "return", "sizeof", "catch", "else", "do", "case", "decltype", "alignof"}
SEQUENCED = {"&&", "||", "?", ":", ",", ";", "=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", "<<", "return"}
UNSEQUENCED = {"+", "-", "*", "/", "%", "<", ">", "==", "!=", "<=", ">=", "&", "|", "^"}
OPEN = {"(": ")", "[": "]", "{": "}"}


def blank(text):
    """The source without comments, literals and preprocessor lines, every newline kept."""

    def repl(m):
        s = m.group(0)
        if s.startswith('"') or s.startswith("R") or s.startswith("'"):
            return "0" + "\n" * s.count("\n")
        return " " + "\n" * s.count("\n")

    text = re.sub(
        r'R"(\w*)\((?:.|\n)*?\)\1"|//[^\n]*|/\*(?:.|\n)*?\*/|"(?:\\.|[^"\\\n])*"|(?<!\w)\'(?:\\.|[^\'\\\n])+\'', repl, text
    )
    return re.sub(r"^[ \t]*#(?:[^\n]*\\\n)*[^\n]*", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.M)


class Source:
    def __init__(self, path):
        self.path = path
        with open(path, encoding="utf-8", errors="replace") as f:
            raw = f.read()
        self.raw_lines = raw.split("\n")
        text = blank(raw)
        self.tok = []
        self.line = []
        line = 1
        at = 0
        for m in TOKEN.finditer(text):
            line += text.count("\n", at, m.start())
            at = m.start()
            self.tok.append(m.group(0))
            self.line.append(line)
        self.match = {}
        stack = []
        for i, t in enumerate(self.tok):
            if t in OPEN:
                stack.append(i)
            elif t in (")", "]", "}"):
                while stack and OPEN[self.tok[stack[-1]]] != t:
                    stack.pop()
                if stack:
                    j = stack.pop()
                    self.match[j] = i
                    self.match[i] = j
        self.bodies = list(self._functions())

    def _functions(self):
        """(name, class or None, first token of the body, last token, is a lambda)."""
        tok = self.tok
        for i, t in enumerate(tok):
            if t != "{" or i not in self.match:
                continue
            j = i - 1
            while j > 0 and tok[j] in ("const", "override", "final", "noexcept", "mutable"):
                j -= 1
            # A lambda's trailing return type.
            k = j
            while k > 0 and (re.match(r"\w", tok[k]) or tok[k] in ("::", "<", ">", "&", "*")):
                k -= 1
            if tok[k] == "->":
                j = k - 1
            if tok[j] != ")" or j not in self.match:
                continue
            p = self.match[j] - 1
            if p < 0:
                continue
            if tok[p] == "]" and p in self.match:  # auto name = [..](..) {
                b = self.match[p]
                if b >= 2 and tok[b - 1] == "=" and re.match(r"[A-Za-z_]", tok[b - 2]):
                    yield tok[b - 2], None, i, self.match[i], True
            elif re.match(r"[A-Za-z_]", tok[p]) and tok[p] not in KEYWORDS:
                cls = tok[p - 2] if p >= 2 and tok[p - 1] == "::" else None
                if p >= 1 and tok[p - 1] in (".", "->", "=", "(", ",", "return", ":", "~"):
                    continue
                if cls == tok[p] or tok[max(p - (3 if cls else 1), 0)] == "void":
                    continue  # No value: never an argument or an operand.
                yield tok[p], cls, i, self.match[i], False

    def steps_state(self, a, b):
        """A hand-written generator: a few lines without parameters that move a seed on and return. (With parameters it is
        a hash of them, which has no order.)"""
        t = self.tok
        k = a - 1
        while k > 0 and t[k] != ")":
            k -= 1
        return b - a < 70 and self.match.get(k) == k - 1 and "return" in t[a:b] and any(
            not re.match(r"\w", t[i - 1])
            and (
                (re.search(r"(?:rng|seed|state|rand)$", t[i]) and t[i + 1] in ("=", "^=", "*=", "+="))
                or (t[i + 1] == "^=" and t[i + 2] == t[i])
                or (t[i + 1] == "=" and t[i + 2].startswith("hash") and t[i + 4] == t[i])
            )
            for i in range(a + 1, b - 4)
        )

    def generator_draw(self, i):
        """The generator's name when token i calls one, else None."""
        tok = self.tok
        if tok[i] not in GENERATOR_CALLS or i + 1 >= len(tok) or tok[i + 1] != "(" or i == 0:
            return None
        if tok[i - 1] in (".", "->"):
            return tok[i - 2]
        if tok[i - 1] == "::" and tok[i - 2] == "Math":
            return "Math"
        return None


def drawing_functions(sources):
    """Functions that draw from a generator they do not own, to a fixed point: {source id: names a call there may mean}."""
    by_class = {}  # Member functions, seen from every file that defines members of the class.
    known = {id(s): set() for s in sources}  # Free functions and lambdas, by file.
    classes = {id(s): {c for _n, c, _a, _b, _l in s.bodies if c} for s in sources}
    for s in sources:  # Inline members in a class's header (TreeGenerator::_rand).
        for i in range(len(s.tok) - 2):
            if s.tok[i] == "class" and re.match(r"[A-Za-z_]", s.tok[i + 1]) and s.tok[i + 2] in (":", "{"):
                classes[id(s)].add(s.tok[i + 1])
    changed = True
    while changed:
        changed = False
        for s in sources:
            names = known[id(s)].union(*(by_class.get(c, set()) for c in classes[id(s)]))
            for name, cls, a, b, _lambda in s.bodies:
                if name in names or name in GENERATOR_CALLS:
                    continue
                own = set()
                for i in range(a, b):
                    if s.tok[i] in ("RandomPCG", "RandomNumberGenerator") and re.match(r"[A-Za-z_]", s.tok[i + 1]):
                        own.add(s.tok[i + 1])
                draws = s.steps_state(a, b)
                for i in range(a, b):
                    g = s.generator_draw(i)
                    # With a generator of its own, what it calls most likely draws from that one.
                    draws = draws or (g is not None and g not in own) or (g is None and not own and is_call(s, i, names))
                if draws:
                    header = [c for c in classes[id(s)] if s.path.endswith(".h")]
                    for c in [cls] if cls else header:
                        by_class.setdefault(c, set()).add(name)
                    if not cls:
                        known[id(s)].add(name)
                    names.add(name)
                    changed = True
    return {id(s): known[id(s)].union(*(by_class.get(c, set()) for c in classes[id(s)])) for s in sources}


def is_call(s, i, names):
    if s.tok[i] not in names or i + 1 >= len(s.tok) or s.tok[i + 1] != "(":
        return False
    # A definition or declaration follows its type's name; a call follows an operator, a bracket or a keyword.
    before = s.tok[i - 1]
    return before not in (".", "->", "::") and not (re.match(r"[A-Za-z_]", before) and before not in KEYWORDS)


def check(s, names):
    tok = s.tok
    draws = [False] * (len(tok) + 1)
    found_any = False
    for i in range(len(tok)):
        if s.generator_draw(i) is not None or is_call(s, i, names):
            draws[i] = found_any = True
    if not found_any:
        return []

    def has(a, b):
        i = a
        while i < b:
            if draws[i]:
                return True
            # What a lambda or a braced block holds is not evaluated here; a braced list is.
            if tok[i] == "{" and i in s.match and tok[i - 1] in (")", "mutable", ">", "const"):
                i = s.match[i]
            i += 1
        return False

    bad = set()

    def scan(a, b, is_args):
        """One level of tokens a..b: a call's arguments against each other, an operator's operands likewise."""
        parts = []  # ranges between commas
        operands = []
        start = a
        op_start = a

        def close_operands(end):
            operands.append((op_start, end))
            if sum(has(x, y) for x, y in operands) > 1:
                bad.add(s.line[next(i for i in range(operands[0][0], end) if draws[i])])
            operands.clear()

        i = a
        while i < b:
            t = tok[i]
            if t in OPEN and i in s.match and s.match[i] <= b:
                i = s.match[i] + 1
                continue
            if t in SEQUENCED:
                close_operands(i)
                op_start = i + 1
                if t == ",":
                    parts.append((start, i))
                    start = i + 1
            elif t in UNSEQUENCED and i > a and (re.match(r"\w", tok[i - 1]) or tok[i - 1] in (")", "]")):
                operands.append((op_start, i))
                op_start = i + 1
            i += 1
        close_operands(b)
        parts.append((start, b))
        if is_args and sum(has(x, y) for x, y in parts) > 1:
            bad.add(s.line[a - 1])

    for i, t in enumerate(tok):
        if t not in OPEN or i not in s.match or not has(i + 1, s.match[i]):
            continue
        before = tok[i - 1] if i else ""
        is_args = t == "(" and (re.match(r"[A-Za-z_]", before) is not None and before not in KEYWORDS or before in (">", "]", ")"))
        scan(i + 1, s.match[i], is_args)
    return sorted(n for n in bad if "rng-order: ok" not in s.raw_lines[n - 1])


SELF_TEST = """
float own(float a, float b) { RandomPCG r(1); return lerp(a, b, r.randf()); }
float Thing::_draw() { return rng.randf() * 2.0f; }
void Thing::bad() {
	add(Vector3(rng.randf(), 0, rng.randf())); // BAD
	float a = rng.randf() - rng.randf(); // BAD
	put(_draw(), 1.0f + _draw()); // BAD
	auto next = [&]() { h = hash_u32(h + 1u); return float(h); };
	float b = next() * next(); // BAD
	Vector3 c = x * (rng.randf() - 0.5f) +
			y * rng.randf(); // BAD-1
}
void Thing::good() {
	const float u = rng.randf();
	const float v = rng.randf();
	add(Vector3(u, rng.randf(), v));
	float pair[2] = { rng.randf(), rng.randf() };
	float a = rng.randf() < 0.5f ? rng.randf() : 0.0f;
	bool b = rng.randf() < 0.5f && rng.randf() < 0.5f;
	float c = own(1, 2) + own(3, 4);
	put(1.0f, [&]() { return rng.randf(); }, rng.randf());
}
"""


def self_test():
    path = os.path.join(tempfile.mkdtemp(), "self_test.cpp")
    with open(path, "w", encoding="utf-8") as f:
        f.write(SELF_TEST)
    s = Source(path)
    want = set()
    for n, text in enumerate(s.raw_lines, 1):
        m = re.search(r"// BAD(-\d)?$", text)
        if m:
            want.add(n + int(m.group(1) or 0))
    got = set(check(s, drawing_functions([s])[id(s)]))
    print("check_rng_order self-test: %s (missed %s, wrong %s)" % ("PASS" if got == want else "FAIL", sorted(want - got), sorted(got - want)))
    return 0 if got == want else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="*")
    ap.add_argument("--list-functions", action="store_true", help="print the functions taken as draws")
    ap.add_argument("--self-test", action="store_true", help="check the checker on a few known lines")
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    files = []
    paths = args.paths
    if not paths or os.path.abspath(paths[0]) == ROOT:
        paths = [os.path.join(ROOT, "modules"), os.path.join(ROOT, "scene/resources/3d")]
    for p in paths:
        if os.path.isfile(p):
            files.append(p)
        for d, _dirs, names in os.walk(p):
            files += [os.path.join(d, n) for n in names if n.endswith((".cpp", ".h"))]
    files = sorted(f for f in files if not any(k in f for k in SKIP))
    wanted = re.compile(r"\brand|\brnd\b|random|RandomPCG|_rand|seed")
    sources = []
    for f in files:
        with open(f, encoding="utf-8", errors="replace") as h:
            if wanted.search(h.read()):
                sources.append(Source(f))
    names = drawing_functions(sources)
    if args.list_functions:
        for s in sources:
            if names[id(s)]:
                print(os.path.relpath(s.path, ROOT) + ":", *sorted(names[id(s)]))
    bad = 0
    for s in sources:
        for n in check(s, names[id(s)]):
            bad += 1
            print("%s:%d: random draws in an order the compiler picks: %s" % (os.path.relpath(s.path, ROOT), n, s.raw_lines[n - 1].strip()[:160]))
    print("check_rng_order: %d files with random draws, %d found" % (len(sources), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
