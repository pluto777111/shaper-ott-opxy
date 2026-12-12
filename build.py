#!/usr/bin/env python3
"""Build the track insert from a local copy of stock OP–XY OS 1.2.1."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


PROJECT = Path(__file__).resolve().parent
SDK_URL = "https://github.com/etcetc000/open-xy.git"
SDK_REVISION = "1059d7ae510f6615bb988b99433f5817a9c36d83"
MASTER_FX_URL = "https://github.com/pluto777111/master-fx.git"
MASTER_FX_REVISION = "f8c96cd23de3a78823c66396f7aaa8c083f10c66"


def run(*arguments, cwd=None):
    subprocess.run(arguments, cwd=cwd, check=True)


def checkout(url, revision, destination):
    run("git", "init", "--quiet", destination)
    run("git", "fetch", "--quiet", "--depth", "1", url, revision, cwd=destination)
    run("git", "-c", "advice.detachedHead=false", "checkout", "--quiet", "FETCH_HEAD",
        cwd=destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stock-os", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path, help="new folder outside source checkouts")
    parser.add_argument("--toolchain", type=Path, help="existing Open-XY local/toolchain directory")
    parser.add_argument("--sdk-source", default=SDK_URL, help="Open-XY Git URL or absolute checkout path")
    parser.add_argument("--master-fx-source", default=MASTER_FX_URL,
                        help="Master FX Git URL or absolute checkout path")
    args = parser.parse_args()
    if sys.version_info < (3, 11):
        parser.error("Use Python 3.11 or newer.")
    stock = args.stock_os.resolve()
    out = args.out.resolve()
    if not stock.is_file():
        parser.error(f"Stock OS file does not exist: {stock}")
    if out.exists():
        parser.error(f"Choose a new output directory: {out}")
    try:
        with tempfile.TemporaryDirectory(prefix="shaper-ott-") as directory:
            work = Path(directory)
            sdk, master_fx = work / "open-xy", work / "master-fx"
            checkout(args.sdk_source, SDK_REVISION, sdk)
            checkout(args.master_fx_source, MASTER_FX_REVISION, master_fx)
            run("git", "apply", master_fx / "patches/q31-multiply-rounded.patch",
                master_fx / "patches/ott-insert.patch", cwd=sdk)
            run(sys.executable, PROJECT / "prepare_sdk.py", sdk, master_fx)
            if args.toolchain:
                shutil.copytree(args.toolchain.resolve(), sdk / "local/toolchain")
            else:
                run(sys.executable, "sdk.py", "toolchain", "fetch", cwd=sdk)
            run(sys.executable, "sdk.py", "build", "--extension", PROJECT / "extension",
                "--stock-os", stock, "--profiling", "off", "--out", out, cwd=sdk)
    except (OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Build failed: {error}\n")


if __name__ == "__main__":
    main()
