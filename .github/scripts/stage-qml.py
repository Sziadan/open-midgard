# Stage the client's QML import closure without sibling modules like Controls.
import json
from pathlib import Path
import shutil
import subprocess
import sys


def stage(scanner, qt_qml, output):
    result = subprocess.check_output([
        scanner, "-rootPath", "src/qtui/qml", "-importPath", qt_qml
    ])
    modules = {item["name"] for item in json.loads(result) if item.get("type") == "module"}
    # Older scanners may omit implicit QtQuick imports.
    modules.update(("QtQuick", "QtQuick.Shapes", "QtQml", "QtQml.Models", "QtQml.WorkerScript"))
    for optional in ("QML", "QtQuick.Window"):
        if (qt_qml / optional.replace(".", "/") / "qmldir").is_file():
            modules.add(optional)

    def nested_modules(folder, names):
        return [name for name in names if (Path(folder) / name / "qmldir").is_file()]

    for name in sorted(modules):
        relative = Path(*name.split("."))
        source = qt_qml / relative
        if not (source / "qmldir").is_file():
            raise SystemExit(f"Missing QML module {name} in {qt_qml}")
        print(f"Staging {name}")
        shutil.copytree(source, output / relative, ignore=nested_modules, dirs_exist_ok=True)


if __name__ == "__main__":
    stage(*map(Path, sys.argv[1:]))
