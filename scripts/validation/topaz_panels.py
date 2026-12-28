"""Check the two M7 display/touch pairs in the pinned Topaz Git cache, without exporting commands."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
from alpine_sysroot import require, sha256
from topaz_sources import PINS, git


def packets(data):
    # MDSS stores type, last, VC, ACK, wait (ms), then a big-endian payload length.
    pos = count = delay = 0
    while pos < len(data):
        require(len(data) - pos >= 7, "truncated DSI header")
        kind, last, channel, ack, wait = data[pos:pos + 5]
        size = int.from_bytes(data[pos + 5:pos + 7], "big")
        pos += 7
        require(kind in (0x05, 0x39) and last in (0, 1) and not channel and not ack, "unexpected M7 packet")
        require(0 < size <= len(data) - pos, "invalid DSI payload size")
        pos += size
        delay += wait
        count += 1
    require(count and last, "unfinished DSI command group")
    return dict(packets=count, wait_ms=delay, bytes=len(data), sha256=hashlib.sha256(data).hexdigest())


def value(text, key):
    matches = re.findall(r"^\s*" + re.escape(key) + r"\s*=\s*([^;]+);", text, re.M)
    require(len(matches) == 1, f"missing or ambiguous {key}")
    return matches[0].strip()


def cells(text, key):
    data = value(text, key)
    require(data.startswith("<") and data.endswith(">"), f"invalid cells for {key}")
    return [int(word, 0) for word in data[1:-1].split()]


def panel(text, suffix):
    require(f"dsi_m7_38_0c_{suffix}_video:" in text, "panel label mismatch")
    width, = cells(text, "qcom,mdss-dsi-panel-width")
    height, = cells(text, "qcom,mdss-dsi-panel-height")
    rates = cells(text, "qcom,dsi-supported-dfps-list")
    slice_w, = cells(text, "qcom,mdss-dsc-slice-width")
    slice_h, = cells(text, "qcom,mdss-dsc-slice-height")
    slices, = cells(text, "qcom,mdss-dsc-slice-per-pkt")
    require(value(text, "qcom,compression-mode") == '"dsc"' and slice_w * slices == width and
            slice_h > 0 and height % slice_h == 0 and rates == [120, 90, 60], "unexpected M7 geometry")
    require(sorted(re.findall(r"qcom,mdss-dsi-lane-(\d+)-state;", text)) == list("0123"), "M7 lane mismatch")
    require(value(text, "qcom,platform-reset-gpio") == "<&tlmm 82 0>" and
            value(text, "qcom,platform-en-gpio") == "<&pm6125_gpios 9 0>", "unexpected panel pins")
    commands = {}
    for step in ("on", "pre-off" if suffix == "0a" else "off"):
        key = f"qcom,mdss-dsi-{step}-command"
        data = value(text, key)
        require(data.startswith("[") and data.endswith("]"), "bad DSI command array")
        commands[step] = packets(bytes.fromhex(data[1:-1]))
        commands[step]["mode"] = value(text, key + "-state").strip('"')
    return dict(size=[width, height], rates_hz=rates, lanes=4, dsc_slice=[slice_w, slice_h],
                slices_per_packet=slices, dsc_bpp=cells(text, "qcom,mdss-dsc-bit-per-pixel")[0],
                reset_tlmm=82, enable_pm6125=9, commands=commands)


def touch(text, name, suffix, size):
    # Only parse the two known, flat child nodes. Do not interpret arbitrary DTS input.
    prefix, address = name.split("@")
    vendor = prefix.split("-")[0]
    matches = re.findall(r"^\s*" + re.escape(name) + r"\s*\{([^{}]+)\};", text, re.M)
    require(len(matches) == 1, "missing or duplicate touch node")
    node = matches[0]
    require(value(node, "panel") == f"<&dsi_m7_38_0c_{suffix}_video>" and value(node, "status") == '"okay"',
            "incorrect touch pairing")
    require(cells(node, "reg") == [int(address, 16)] and cells(node, "interrupts") == [80, 2] and
            value(node, "interrupt-parent") == "<&tlmm>", "unexpected touch address or IRQ")
    for pin, spec in (("irq", "80 2"), ("reset", "86 1"), ("avdd", "36 0")):
        require(value(node, f"{vendor},{pin}-gpio") == f"<&tlmm {spec}>", "unexpected shared touch pin")
    if vendor == "focaltech":
        require(cells(node, "focaltech,display-coords") == [0, 0, *size], "inconsistent FocalTech geometry")
    else:
        require([cells(node, f"goodix,panel-max-{axis}")[0] for axis in "xy"] == size, "inconsistent Goodix geometry")
    return dict(compatible=value(node, "compatible").strip('"'), address=f"0x{address}",
                irq_tlmm=80, reset_tlmm=86, avdd_tlmm=36)


def inspect(cache):
    pin = PINS["dts"]
    inputs = {}

    def source(name):
        path = "qcom/display/display/" + name + ".dtsi"
        data = git(cache / "dts", "show", pin["commit"] + ":" + path)
        inputs[path] = sha256(data)
        return re.sub(r"/\*.*?\*/|//[^\n]*", "", data.decode(), flags=re.S)

    idp = source("khaje-sde-display-idp")
    common = source("khaje-sde-display-common")
    nopmi = source("khaje-sde-display-idp-nopmi")
    for name in ("synaptics_tcm@20", "novatek@62"):
        require(re.search(re.escape(name) + r'\s*\{\s*status\s*=\s*"disabled";', nopmi), "unexpected overlay")
    result = {}
    for suffix, node in (("0a", "focaltech@38"), ("0b", "goodix-sunrise@5d")):
        info = panel(source(f"dsi-panel-m7-38-0c-{suffix}-fhdp-video"), suffix)
        info["touch"] = touch(idp, node, suffix, info["size"])
        result[suffix] = info
    return dict(project="ORCA", source=pin, files=inputs, pairs=result,
                dts_default=value(common, "qcom,dsi-default-panel"),
                selectors=re.findall(r'qcom,(?:i2c-)?touch-active\s*=\s*"([^"]+)"', idp),
                implementation="IMPLEMENTED", verification="INTEGRATION_TESTED", device="NOT_TESTED",
                active_panel="UNKNOWN", driver_binding="BLOCKED", redistribution="NOT_REVIEWED")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cache", type=Path, help="local Git cache created by topaz.py")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    report = inspect(args.cache)
    with args.output.open("x") as dest:
        json.dump(report, dest, indent=2, sort_keys=True)
        dest.write("\n")
    print("M7 pairings checked. Active panel UNKNOWN.")
