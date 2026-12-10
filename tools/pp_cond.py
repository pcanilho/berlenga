# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Three-valued evaluation of C/GLSL preprocessor conditions, for the precheck scripts.

known maps macro names to True (defined, non-zero) or False (undefined / zero); any other name is unknown (None).
Branches tracks an #if/#elif/#else/#endif chain and says whether the current branch is known to be skipped.
"""

import re

TOKEN = re.compile(r"\s*(defined|&&|\|\||==|!=|<=|>=|<|>|!|\(|\)|[A-Za-z_]\w*|\d+\w*|\S)")


def _not(a):
    return None if a is None else not a


def _and(a, b):
    if a is False or b is False:
        return False
    return None if a is None or b is None else True


def _or(a, b):
    if a is True or b is True:
        return True
    return None if a is None or b is None else False


def evaluate(expr, known):
    """True, False or None (cannot tell) for a #if expression."""
    toks = TOKEN.findall(expr.split("//")[0].split("/*")[0])
    pos = [0]

    def peek():
        return toks[pos[0]] if pos[0] < len(toks) else None

    def take():
        pos[0] += 1
        return toks[pos[0] - 1]

    def unary():
        t = take() if peek() is not None else None
        if t == "!":
            return _not(unary())
        if t == "(":
            v = or_expr()
            if peek() == ")":
                take()
            return v
        if t == "defined":
            paren = peek() == "("
            if paren:
                take()
            name = take() if peek() is not None else ""
            if paren and peek() == ")":
                take()
            return known.get(name)
        if t is None:
            return None
        if t[0].isdigit():
            return int(re.match(r"\d+", t).group()) != 0
        return known.get(t)

    def cmp_expr():
        v = unary()
        if peek() in ("==", "!=", "<", ">", "<=", ">="):
            take()
            unary()
            return None
        return v

    def and_expr():
        v = cmp_expr()
        while peek() == "&&":
            take()
            v = _and(v, cmp_expr())
        return v

    def or_expr():
        v = and_expr()
        while peek() == "||":
            take()
            v = _or(v, and_expr())
        return v

    v = or_expr()
    return v if peek() in (None, ")") else None


class Branches:
    """Feed preprocessor lines; skipped() is True while the current code is known not to be compiled."""

    def __init__(self, known):
        self.known = known
        self.stack = []  # per level: [value of current branch, OR of earlier branch conditions]

    def directive(self, s):
        """s: a stripped line. Returns True when it was an #if-family directive."""
        m = re.match(r"#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)", s)
        if not m:
            return False
        kind, rest = m.group(1), m.group(2).strip()
        if kind in ("if", "ifdef", "ifndef"):
            if kind == "if":
                v = evaluate(rest, self.known)
            else:
                name = rest.split()[0] if rest else ""
                v = self.known.get(name)
                v = _not(v) if kind == "ifndef" else v
            self.stack.append([v, v])
        elif self.stack:
            level = self.stack[-1]
            v = True if kind == "else" else evaluate(rest, self.known) if kind == "elif" else None
            if kind == "endif":
                self.stack.pop()
            else:
                level[0] = _and(_not(level[1]), v)
                level[1] = _or(level[1], v)
        return True

    def skipped(self):
        return any(level[0] is False for level in self.stack)
