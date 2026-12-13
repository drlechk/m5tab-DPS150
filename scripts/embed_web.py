"""Bundle the self-contained page without requiring npm on the build host."""
from pathlib import Path
Import("env")
root = Path(env.subst("$PROJECT_DIR"))
page = (root / "web/index.html").read_text(encoding="utf-8")
target = root / ".pio" / "generated"
target.mkdir(exist_ok=True, parents=True)
header = target / "page.h"
content = 'static constexpr char page[] = R"DPSHTML(' + page + ')DPSHTML";\n'
if not header.exists() or header.read_text(encoding="utf-8") != content:
    header.write_text(content, encoding="utf-8")
env.Append(CPPPATH=[str(target)])
