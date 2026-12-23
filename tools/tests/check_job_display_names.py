"""Exercise the session lookup in isolated processes so caches never cross fixtures."""
from pathlib import Path
import subprocess
import sys
import tempfile


def write_table(path, entries):
    rows = ["#"] * (max(entries) + 1)
    for index, value in entries.items():
        rows[index] = value + "#"
    path.write_text("\n".join(rows), encoding="ascii")


def check(root, expected):
    result = subprocess.run([sys.argv[1], "--job-names"], cwd=root, check=True,
                            stdout=subprocess.PIPE, text=True)
    actual = dict(line.split("=", 1) for line in result.stdout.splitlines()
                  if line.partition("=")[0].isdigit())
    for job, name in expected.items():
        if actual.get(str(job)) != name:
            raise RuntimeError(f"Job {job}: expected {name}, received {actual.get(str(job))}")


with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    check(root, {4009: "High Priest", 4014: "Lord Knight", 1002: "PORING"})
    data = root / "data"
    data.mkdir()
    write_table(data / "msgstringtable.txt", {985: "Classic Priest", 998: "Scholar"})
    check(root, {4009: "Classic Priest", 4017: "Scholar"})
    write_table(data / "msgstringtable_.txt", {1567: "first#second", 1668: "Alternate Priest"})
    check(root, {4009: "Alternate Priest", 4017: "Scholar"})
    write_table(data / "msgstringtable.txt", {985: "Classic Priest", 1668: "Modern Priest",
                                             1669: " ", 1670: "Invalid %s"})
    check(root, {4009: "Modern Priest", 4010: "High Wizard", 4011: "White Smith"})
    lua = data / "luafiles514" / "lua files" / "admin"
    lua.mkdir(parents=True)
    (lua / "pcjobname.lub").write_text('PCJobNameTable = { [4009] = "Lua Priest" }', encoding="ascii")
    check(root, {4009: "Lua Priest"})
