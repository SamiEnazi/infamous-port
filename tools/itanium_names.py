"""A C++ function's name as Microsoft's compiler writes it, in the spelling of clang on Linux (the Itanium C++ ABI).

    ?draw@game@@YA_NPEAUppu_context@@@Z   ->   _ZN4game4drawEP11ppu_context

The counts of a training run (tools/counts.py) name every function the way of the system the training ran on, which is Windows. For a build on
Linux counts.py has the names written anew here. Only what the names of our own functions are made of is known: functions, members,
constructors, templates over numbers; plain types, structures, vectors, arrays, pointers to functions. Anything else is a ValueError and its
function goes without counts, as before. So do lambdas: Linux numbers them within their function, Windows within the file, and the name does
not say how many came before.

A name that comes out wrong does no harm to the program: the compiler takes counts only where the name AND the checksum of the control flow
fit, and counts never change what code does. tools/tests/test_linux.py compares the names with those of clang itself.

What Microsoft's spelling does not say, and what is taken for it:
- the type of a number in a template: int
- an array's length that is the template's number (`const T (&)[N]`): when they are the same number and it is a function's template
"""
PLAIN = {"X": "v", "H": "i", "I": "j", "M": "f", "N": "d", "D": "c", "C": "a", "E": "h", "F": "s", "G": "t", "J": "i", "K": "j",
         "_N": "b", "_J": "l", "_K": "m", "_W": "w"}      # (J, K: long, 32 bits on Windows; _J, _K: int64_t and uint64_t, a long on Linux)
VECTOR = {"__m128": "Dv4_f", "__m128d": "Dv2_d", "__m128i": "Dv2_x", "__m256": "Dv8_f", "__m256d": "Dv4_d", "__m256i": "Dv4_x"}
ANON = ("anonymous",)
# a scope is a tuple of parts, the outermost first: "name", ANON, ("template", name, numbers and types)
# a type: ("plain", letter), ("named", scope), ("const"|"pointer"|"reference", type), ("array", length, type), ("function", result, types)


class Reader:
    """Microsoft's spelling taken apart. Names and arguments that came before are written as a digit there."""
    def __init__(self, text):
        self.s, self.i, self.names, self.types = text, 0, [], []

    def eat(self, what):
        if self.s.startswith(what, self.i):
            self.i += len(what)
            return True
        return False

    def need(self, what):
        if not self.eat(what):
            raise ValueError(f"{what!r} expected at {self.i} in {self.s}")

    def upto(self, end):
        k = self.s.index(end, self.i)
        out, self.i = self.s[self.i:k], k + len(end)
        return out

    def number(self):
        minus = self.eat("?")
        c = self.s[self.i]
        if c.isdigit():
            self.i += 1
            n = int(c) + 1
        else:
            n = 0
            for c in self.upto("@"):
                n = n * 16 + "ABCDEFGHIJKLMNOP".index(c)
        return -n if minus else n

    def keep(self, name):
        if name not in self.names and len(self.names) < 10:
            self.names.append(name)
        return name

    def template(self):
        """behind ?$: the name and its arguments, which count their digits on their own"""
        outer = self.names, self.types
        self.names, self.types = [], []
        name, args = self.keep(self.upto("@")), []
        while not self.eat("@"):
            args.append(self.number() if self.eat("$0") else self.type())
        self.names, self.types = outer
        return "template", name, tuple(args)

    def part(self):
        s, c = self.s, self.s[self.i]
        if c.isdigit():
            self.i += 1
            return self.names[int(c)]
        if self.eat("?A0x"):
            self.upto("@")
            return ANON
        if self.eat("?$"):
            return self.keep(self.template())
        if c == "?":                                            # (what lies inside of a function, too)
            raise ValueError("a name of a kind not known here: " + s)
        return self.keep(self.upto("@"))

    def scope(self):
        out = []
        while not self.eat("@"):
            out.append(self.part())
        return tuple(reversed(out))

    def type(self):
        if self.eat("$$CB"):
            return "const", self.type()
        if self.eat("P6A"):
            result = self.result()
            args = self.arguments()
            return "pointer", ("function", result, args)
        for mark, kind in (("PE", "pointer"), ("QE", "pointer"), ("AE", "reference")):
            if self.eat(mark):
                const = {"A": False, "B": True}[self.s[self.i]]
                self.i += 1
                if self.eat("Y"):
                    n = self.number()
                    if n != 1:
                        raise ValueError("an array of arrays: " + self.s)
                    n = self.number()
                    t = "array", n, self.type()
                else:
                    t = self.type()
                return kind, ("const", t) if const else t
        for mark in ("W4", "U", "V", "T"):
            if self.eat(mark):
                scope = self.scope()
                return ("plain", VECTOR[scope[0]]) if len(scope) == 1 and scope[0] in VECTOR else ("named", scope)
        for n in (2, 1):
            c = self.s[self.i:self.i + n]
            if c in PLAIN:
                self.i += n
                return "plain", PLAIN[c]
        raise ValueError(f"a type not known here, at {self.i} in {self.s}")

    def result(self):
        if self.eat("@"):                                       # a constructor's
            return None
        self.eat("?A") or self.eat("?B")
        return self.type()

    def arguments(self):
        """up to the Z at the end"""
        out = []
        if not self.eat("X"):
            while not self.eat("@"):
                c = self.s[self.i]
                if c.isdigit():
                    self.i += 1
                    out.append(self.types[int(c)])
                    continue
                at = self.i
                out.append(self.type())
                if self.i - at > 1 and len(self.types) < 10:
                    self.types.append(out[-1])
        self.need("Z")
        return tuple(out)

    def function(self):
        """("function", scope with the name last, const, result, arguments); the name: a part or ("constructor",)"""
        self.need("?")
        if self.eat("?0"):
            name = ("constructor",)
        elif self.eat("?$"):
            name = self.template()                              # (a function's template is not counted among the names)
        else:
            name = self.part()
        scope = self.scope()
        kind = self.s[self.i:self.i + 2]
        self.i += 2
        const = False
        if kind in ("QE", "AE", "IE"):                          # a member; SA: a static one
            const = {"A": False, "B": True}[self.s[self.i]]
            self.need("BA" if const else "AA")
        elif kind not in ("YA", "SA", "CA", "KA"):
            raise ValueError("a function of a kind not known here: " + self.s)
        result = self.result()
        return "function", scope + (name,), const, result, self.arguments()


class Writer:
    """The Itanium spelling: what came before is S_, S0_, S1_ ..."""
    def __init__(self):
        self.had = {}

    def again(self, key, write):
        """write() the first time, its number from then on"""
        if key in self.had:
            n, digits = self.had[key], ""
            if n:
                n -= 1
                while True:
                    digits = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"[n % 36] + digits
                    n //= 36
                    if not n:
                        break
            return f"S{digits}_"
        out = write()
        self.had.setdefault(key, len(self.had))
        return out

    @staticmethod
    def word(part):
        name = "_GLOBAL__N_1" if part == ANON else part
        return f"{len(name)}{name}"

    def template_arguments(self, args):
        return "I" + "".join(f"Li{'n' if a < 0 else ''}{abs(a)}E" if isinstance(a, int) else self.type(a) for a in args) + "E"

    def prefix(self, scope):
        """a namespace or a structure with all that is around it"""
        if not scope:
            return ""
        last = scope[-1]
        if last[0] == "template":
            return self.again(("scope", scope), lambda: self.again(("template", scope[:-1], last[1]), lambda: self.prefix(scope[:-1]) + self.word(last[1]))
                              + self.template_arguments(last[2]))
        return self.again(("scope", scope), lambda: self.prefix(scope[:-1]) + self.word(last))

    def type(self, t):
        kind = t[0]
        if kind == "plain":
            return t[1] if len(t[1]) == 1 else self.again(t, lambda: t[1])
        if kind == "named":
            # (the same thing as a scope: a structure that a function is a member of counts as the type, too)
            if len(t[1]) == 1 or ("scope", t[1]) in self.had:
                return self.prefix(t[1])
            return "N" + self.prefix(t[1]) + "E"
        if kind == "array":
            n = "T_" if t[1] == "number of the template" else t[1]
            return self.again(t, lambda: f"A{n}_{self.type(t[2])}")
        if kind == "function":
            return self.again(t, lambda: "F" + self.type(t[1]) + self.types(t[2]) + "E")
        return self.again(t, lambda: {"const": "K", "pointer": "P", "reference": "R"}[kind] + self.type(t[1]))

    def types(self, args):
        return "".join(map(self.type, args)) or "v"

    def function(self, f, file_only=False):
        """without the _Z in front"""
        _, path, const, result, args = f
        scope, name, tail, k = path[:-1], path[-1], "", "K" if const else ""
        # static in a namespace that has a name: an L; in one without a name, nobody else sees it anyway
        local = "L" if file_only and ANON not in scope and not const and name[0] != "constructor" else ""
        if name[0] == "template":
            before = self.again(("template", scope, name[1]), lambda: self.prefix(scope) + local + self.word(name[1]))
            numbers = [a for a in name[2] if isinstance(a, int)]
            args = tuple(self.dependent(a, numbers) for a in args)
            tail = before + self.template_arguments(name[2])
            if not scope:
                return tail + self.type(result) + self.types(args)
            return "N" + k + tail + "E" + self.type(result) + self.types(args)
        word = "C2" if name[0] == "constructor" else local + self.word(name)
        return ("N" + k + self.prefix(scope) + word + "E" if scope else word) + self.types(args)

    def dependent(self, t, numbers):
        if t[0] == "array" and numbers[:1] == [t[1]]:
            return "array", "number of the template", t[2]
        return t[:1] + tuple(self.dependent(x, numbers) if isinstance(x, tuple) and x and isinstance(x[0], str) else x for x in t[1:]) \
            if t[0] in ("pointer", "reference", "const") else t


def read(name):
    """(the file of a function that only its file sees, or ""; the function taken apart)"""
    file, _, fn = name.rpartition(";")
    r = Reader(fn)
    f = r.function()
    if r.i != len(fn):
        raise ValueError("something is left behind the name: " + name)
    return file, f


def linux(name):
    """The name as clang on Linux writes it, with the file in front as it was. One without C++ in it stays"""
    if "?" not in name:
        return name
    try:
        file, f = read(name)
        out = "_Z" + Writer().function(f, bool(file))
    except (IndexError, KeyError, RecursionError) as e:
        raise ValueError(f"a name that cannot be read: {name}") from e
    return (file + ";" if file else "") + out
