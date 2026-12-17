"""Extract explicit TITAN_API prototypes, not arbitrary C declarations."""

import re
from dataclasses import dataclass


@dataclass(frozen=True)
class Function:
    result: str
    name: str
    params: tuple[tuple[str, str], ...]


# Keep literals and directives whole: a marker inside either is not an export.
TOKEN = re.compile(r'''
    (?P<skip>\s+|//[^\n]*|/\*.*?\*/)
  | \#(?:\\\n|/\*.*?\*/|[^\n])*
  | "(?:\\.|[^"\\])*" | '(?:\\.|[^'\\])*'
  | [A-Za-z_]\w* | \.\.\. | .
''', re.VERBOSE | re.DOTALL | re.ASCII)


def tokenize(source):
    line = 1
    for match in TOKEN.finditer(source):
        text = match.group()
        if not match.lastgroup:
            yield text, line
        line += text.count("\n")


QUALIFIERS = {"const", "volatile", "restrict"}
BUILTINS = set("void char short int long float double signed unsigned _Bool".split())
TAGS = {"struct", "union", "enum"}
RESERVED = QUALIFIERS | BUILTINS | TAGS | {"static", "inline", "extern", "typedef", "TITAN_API"}


def is_name(word):
    return word.isidentifier() and word not in RESERVED


def type_name(words):
    # The compiler checks the actual type. Here we only need an unambiguous
    # split between a type and the final identifier in a named parameter.
    base = [w for w in words if w not in QUALIFIERS and w != "*"]
    if not base or not (set(base) <= BUILTINS or
                        (len(base) == 1 and is_name(base[0])) or
                        (len(base) == 2 and base[0] in TAGS and is_name(base[1]))):
        raise ValueError(f"unsupported type: {' '.join(words)}")
    return " ".join(words)


def prototype(stream):
    words = []
    for word, _ in stream:
        if word == ";":
            break
        if word in ("TITAN_API", "{") or word.startswith("#"):
            raise ValueError("expected an unconditional prototype ending in ';'")
        words.append(word)
    else:
        raise ValueError("missing ';' after export")

    if "..." in words:
        raise ValueError("variadic exports are not supported")
    if "[" in words or words.count("(") > 1:
        raise ValueError("use a pointer or typedef for arrays and callbacks")
    if words.count("(") != 1 or words.count(")") != 1 or words[-1] != ")":
        raise ValueError("expected a function prototype")
    start = words.index("(")
    if start < 2 or not is_name(words[start - 1]):
        raise ValueError("expected a named function with a return type")
    result = type_name(words[:start - 1])
    params = []
    args = words[start + 1:-1]
    if not args:
        raise ValueError("use (void) for no parameters")
    if args != ["void"]:
        param = []
        for word in [*args, ","]:
            if word != ",":
                param.append(word)
                continue
            if len(param) < 2 or not is_name(param[-1]):
                raise ValueError("each parameter must have a name")
            params.append((type_name(param[:-1]), param[-1]))
            param = []
    return Function(result, words[start - 1], tuple(params))


def parse(source, filename="<header>"):
    tokens = list(tokenize(source))
    # Permit the conventional outer include guard, but never guess which
    # branch of an arbitrary #if the C compiler will see.
    if len(tokens) >= 3:
        guard = re.match(r"#\s*ifndef\s+(\w+)", tokens[0][0])
        if (guard and re.match(rf"#\s*define\s+{guard[1]}\b", tokens[1][0])
                and re.match(r"#\s*endif\b", tokens[-1][0])):
            tokens = tokens[2:-1]

    functions = {}
    depth = 0
    stream = iter(tokens)
    for token, line in stream:
        if re.match(r"#\s*if(?:n?def)?\b", token):
            depth += 1
        elif re.match(r"#\s*endif\b", token):
            depth -= 1
        elif not depth and re.match(r"#\s*(else|elif)\b", token):
            raise ValueError(f"{filename}:{line}: conditional include guard")
        elif token == "TITAN_API":
            try:
                if depth:
                    raise ValueError("conditional exports are not supported")
                fn = prototype(stream)
                if fn.name in functions:
                    raise ValueError(f"duplicate export: {fn.name}")
                functions[fn.name] = fn
            except ValueError as exc:
                raise ValueError(f"{filename}:{line}: TITAN_API: {exc}") from None
    if not functions:
        raise ValueError(f"{filename}: no TITAN_API exports found")
    return list(functions.values())
