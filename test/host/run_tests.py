import pathlib, subprocess, sys, tempfile, shutil

here = pathlib.Path(__file__).resolve().parent
root = here.parent.parent
if not shutil.which("gcc"):
    print("gcc not found for host tests"); sys.exit(2)

sources = {
    "test_battery.c": ["components/battery/battery.c"],
    "test_camview.c": ["components/camview/camview.c"],
    "test_rtspc.c": ["components/rtspc/rtspc.c"],
}
incs = ["-I" + str(root / c / "include") for c in ("components/battery", "components/camview", "components/rtspc")]
failed = 0
with tempfile.TemporaryDirectory() as tmp:
    for test, deps in sources.items():
        exe = pathlib.Path(tmp) / (test[:-2] + (".exe" if sys.platform == "win32" else ""))
        cmd = ["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", *incs, "-o", str(exe),
               str(here / test), *[str(root / d) for d in deps], "-lm"]
        if subprocess.run(cmd).returncode or subprocess.run([str(exe)]).returncode:
            failed += 1
sys.exit(1 if failed else 0)
