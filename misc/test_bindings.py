import unittest

from configure import Module, reachable
from .bindings import generate
from .tokenizer import Function, parse


class ModuleGraphTests(unittest.TestCase):
    def test_transitive_imports_in_first_visit_order(self):
        modules = {
            "shared": Module(()),
            "unused": Module((), deps=("missing",)),
            "engine": Module((), deps=("game", "shared")),
            "game": Module((), deps=("renderer",)),
            "renderer": Module((), deps=("shared",)),
        }
        self.assertEqual(list(reachable(modules, ("engine",))), ["engine", "game", "renderer", "shared"])
        self.assertEqual(list(reachable(modules, ("game",))), ["game", "renderer", "shared"])

    def test_invalid_imports(self):
        modules = {"a": Module((), deps=("b",))}
        with self.assertRaisesRegex(ValueError, "unknown module: b"):
            reachable(modules, ("a",))
        modules["b"] = Module((), deps=("a",))
        with self.assertRaisesRegex(ValueError, "cyclic module dependency: a"):
            reachable(modules, ("a",))


class BindingTests(unittest.TestCase):
    def test_only_marked_declarations(self):
        header = r'''
            #ifndef TEST_H
            #define TEST_H
            #define ANNOTATION \
                TITAN_API
            // TITAN_API int ignored(void);
            /* TITAN_API */ void helper(void);
            static inline const char *label(void) { return "TITAN_API"; }
            typedef void (*Callback)(int);
            TITAN_API const struct Body *lookup(
                void *world, unsigned long id, Callback cb);
            TITAN_API void reset(void);
            #endif
        '''
        self.assertEqual(parse(header), [
            Function("const struct Body *", "lookup", (("void *", "world"),
                     ("unsigned long", "id"), ("Callback", "cb"))),
            Function("void", "reset", ()),
        ])

    def test_invalid_export_reports_marker_location(self):
        for declaration in (
            "int f(int);", "int f(const Body *);", "int f();", "void f(int a[2]);",
            "void f(void (*cb)(int));", "void f(int x, ...);", "int f(void)",
            "int var;", "static int f(void);", "int f(void) { return 1; }",
            "int f(void); TITAN_API int f(void);",
        ):
            with self.subTest(declaration=declaration):
                with self.assertRaisesRegex(ValueError, "test.h:3: TITAN_API"):
                    parse("/* comment\n */\nTITAN_API " + declaration, "test.h")

    def test_conditional_exports(self):
        with self.assertRaisesRegex(ValueError, "conditional exports"):
            parse("#pragma once\n#ifdef DEBUG\nTITAN_API void log(void);\n#endif")

    def test_wrappers(self):
        functions = parse("TITAN_API int add(int a, int b); TITAN_API void reset(void);")
        files = dict(generate("math", "math.h", functions))
        self.assertIn("return titan_math_slot->fn_add(a, b);", files["imports.c"])
        self.assertIn("  titan_math_slot->fn_reset();", files["imports.c"])
        self.assertIn("out->fn_add = add;", files["provider.c"])

    def test_fingerprint_tracks_signatures_and_order(self):
        def abi(header, deps=()):
            api = dict(generate("math", "math.h", parse(header), deps))["api.h"]
            return next(line for line in api.splitlines() if "_ABI " in line)

        a = "TITAN_API int count(int n);"
        b = "TITAN_API void reset(void);"
        self.assertEqual(abi(a), abi("TITAN_API int count( int /* value */ x );"))
        self.assertNotEqual(abi(a), abi("TITAN_API int count(float n);"))
        self.assertNotEqual(abi(a + b), abi(b + a))
        self.assertNotEqual(abi(a, ("physics",)), abi(a, ("other",)))
