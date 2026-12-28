"""Compare startup RSS of trusted local previews before opening any application."""

import argparse
import os
from pathlib import Path
from statistics import median
import subprocess
from tempfile import TemporaryDirectory
import time


def sample(build, files, config):
    env = dict(os.environ, QT_QPA_PLATFORMTHEME="generic", QT_QPA_PLATFORM="offscreen",
               QT_QUICK_BACKEND="software", XDG_CONFIG_HOME=str(config), XDG_CACHE_HOME=str(config))
    command = [build / "orca-shell", "--files", files, "--database", build / "installed"]
    with subprocess.Popen(command, env=env) as process:
        try:
            status = Path(f"/proc/{process.pid}/status")
            time.sleep(1)
            previous = None
            for _ in range(60):
                if process.poll() is not None:
                    raise RuntimeError(f"preview exited with {process.returncode}")
                fields = dict(line.split(":", 1) for line in status.read_text().splitlines())
                current = tuple(int(fields[key].split()[0]) for key in ("VmRSS", "RssAnon", "VmHWM"))
                if current == previous and fields["State"].strip().startswith("S"):
                    return current
                previous = current
                time.sleep(0.2)
            raise TimeoutError("RSS did not settle")
        finally:
            if process.poll() is None:
                process.terminate()
                process.wait(timeout=5)


def compare(builds):
    if os.geteuid() == 0:
        raise PermissionError("use an ordinary account")
    if len({(build / "installed").read_bytes() for build in builds}) != 1:
        raise ValueError("previews must use the same Alpine database")
    with TemporaryDirectory(prefix="orca-idle-") as temp:
        files = Path(temp) / "files"
        files.mkdir()
        print("Qt offscreen software, median of 3 new processes, KiB", flush=True)
        print("build files VmRSS RssAnon VmHWM", flush=True)
        for count in (0, 4096):
            for number in range(count):
                (files / str(number)).touch()
            for index, build in enumerate(builds):
                config = Path(temp) / f"config-{index}"
                runs = [sample(build, files, config) for _ in range(3)]
                print(build, count, *map(median, zip(*runs)), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("builds", nargs="+", type=Path)
    compare(parser.parse_args().builds)
