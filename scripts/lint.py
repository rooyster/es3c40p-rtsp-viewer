import pathlib, re, sys

root = pathlib.Path(__file__).resolve().parent.parent
errors = []
LITERAL = re.compile(r"\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'")
for p in list(root.glob("main/**/*.[ch]")) + list(root.glob("components/**/*.[ch]")) + list(root.glob("components/**/*.cpp")) + list(root.glob("test/host/*.c")):
    text = p.read_text(encoding="utf-8")
    if "\t" in text:
        errors.append(f"{p.relative_to(root)}: tabs instead of spaces")
    if re.search(r"(password|passwd|psk)\s*=\s*\"[^\"]+\"", text, re.I):
        errors.append(f"{p.relative_to(root)}: possible hard-coded secret")
    if re.search(r"//|/\*", LITERAL.sub('""', text)):
        errors.append(f"{p.relative_to(root)}: comment in code")
    if p.suffix == ".h" and "#pragma once" not in text:
        errors.append(f"{p.relative_to(root)}: header without #pragma once")
if errors:
    print("\n".join(errors)); sys.exit(1)
print("lint OK")
