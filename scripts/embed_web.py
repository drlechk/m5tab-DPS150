"""Bundle the self-contained page without requiring npm on the build host."""
from pathlib import Path
import re


def bundle(folder):
    page = (folder / "index.html").read_text(encoding="utf-8")
    page = re.sub(
        r'<link rel="stylesheet" href="([\w.-]+)"\s*/?>',
        lambda m: "<style>" + (folder / m[1]).read_text(encoding="utf-8") + "</style>",
        page,
    )
    return re.sub(
        r'<script src="([\w.-]+)"></script>',
        lambda m: "<script>" + (folder / m[1]).read_text(encoding="utf-8") + "</script>",
        page,
    )


if "Import" in globals():
    Import("env")
    root = Path(env.subst("$PROJECT_DIR"))
    page = bundle(root / "web")
    target = root / ".pio" / "generated"
    target.mkdir(exist_ok=True, parents=True)
    header = target / "page.h"
    content = 'static constexpr char page[] = R"DPSHTML(' + page + ')DPSHTML";\n'
    if not header.exists() or header.read_text(encoding="utf-8") != content:
        header.write_text(content, encoding="utf-8")
    env.Append(CPPPATH=[str(target)])
elif __name__ == "__main__":
    print(bundle(Path(__file__).resolve().parents[1] / "web"))
