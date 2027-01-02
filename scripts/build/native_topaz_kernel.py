"""Compile the existing ORCA Topaz port for the source-built native lab session."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import tempfile

import kernel
import topaz_kernel
from source_tools import require
from toolchain import ROOT, digest_files

CONFIG = ROOT / 'build/kernel/topaz-userdebug.config'
SOURCES = {*topaz_kernel.SOURCES, Path(__file__).resolve(), CONFIG,
           ROOT / '.github/workflows/native-platform.yml'}
PROFILE = 'topaz-native'
RELEASE = kernel.SPEC['linux']['version'] + '-orca'
PREREQUISITES = {
    'MEMFD_CREATE': 'y', 'UNIX98_PTYS': 'y', 'FUTEX': 'y', 'EPOLL': 'y',
    'SIGNALFD': 'y', 'EVENTFD': 'y', 'TIMERFD': 'y', 'INOTIFY_USER': 'y',
}
DRIVERS = (
    'SCSI_UFS_QCOM PHY_QCOM_QMP_UFS ARM_SMMU TOUCHSCREEN_TOPAZ_FTS I2C_QCOM_GENI '
    'DRM_SIMPLEDRM SM_GPUCC_6225 QCOM_RPMPD DRM_MSM QCOM_UBWC_CONFIG '
    'DEVFREQ_THERMAL BATTERY_SM5602 XIAOMI_TOPAZ_FINGERPRINT_IRQ ATH10K_SNOC '
    'BT_QCOMSMD BT_HCIUART_QCA QCOM_Q6V5_PAS SPMI_MSM_PMIC_ARB MFD_SPMI_PMIC '
    'POWER_RESET_QCOM_PON PINCTRL_QCOM_SPMI_PMIC INPUT_PM8941_PWRKEY KEYBOARD_GPIO'
    ' SERIAL_QCOM_GENI'
).split()
EXTRA_OBJECTS = (
    'drivers/scsi/sd.o', 'fs/ext4/super.o', 'block/early-lookup.o', 'block/partitions/efi.o',
    'drivers/ufs/core/ufshcd.o', 'drivers/ufs/host/ufshcd-pltfrm.o',
    'drivers/interconnect/qcom/khaje.o', 'drivers/interconnect/qcom/icc-rpm.o',
    'drivers/interconnect/qcom/icc-common.o', 'drivers/interconnect/qcom/smd-rpm.o',
    'drivers/firmware/qcom/topaz-storage.o', 'drivers/firmware/qcom/topaz-ufs.dtbo.o',
    'drivers/firmware/qcom/topaz-usb.o', 'drivers/usb/dwc3/dwc3-qcom-legacy.o',
    'drivers/phy/qualcomm/phy-qcom-snps-femto-v2.o', 'drivers/clk/qcom/clk-smd-rpm.o',
    'drivers/regulator/qcom_smd-regulator.o', 'drivers/rpmsg/qcom_glink_rpm.o',
    'drivers/soc/qcom/smd-rpm.o', 'drivers/iommu/arm/arm-smmu/arm-smmu-qcom.o',
    'drivers/iommu/arm/arm-smmu/arm-smmu-impl.o', 'drivers/net/ipa/ipa_main.o',
    'drivers/net/ethernet/qualcomm/rmnet/rmnet_config.o', 'drivers/net/wwan/wwan_core.o',
    'drivers/net/wwan/rpmsg_wwan_ctrl.o', 'drivers/power/supply/topaz_bq2589x.o',
    'net/qrtr/af_qrtr.o', 'net/qrtr/smd.o', 'drivers/rtc/rtc-pm8xxx.o',
    'drivers/gpu/drm/msm/msm_gpu.o', 'drivers/gpu/drm/msm/adreno/a6xx_gpu.o',
    'drivers/gpu/drm/msm/adreno/a6xx_gmu.o', 'drivers/gpu/drm/msm/adreno/a6xx_catalog.o',
    'drivers/nvmem/qfprom.o', 'drivers/soc/qcom/mdt_loader.o', 'drivers/firmware/qcom/qcom_pas.o',
    'drivers/firmware/qcom/topaz-gpu.o', 'drivers/firmware/qcom/topaz-adreno.dtbo.o',
    'drivers/firmware/qcom/topaz-radio.o', 'drivers/firmware/qcom/topaz-radio.dtbo.o',
    'drivers/firmware/qcom/topaz-audio.o', 'drivers/firmware/qcom/topaz-audio.dtbo.o',
    'drivers/firmware/qcom/topaz-bootfb.o', 'drivers/firmware/qcom/topaz-input.o',
)


def requested():
    values = kernel.parse_config(CONFIG.read_text())
    values.update(PREREQUISITES)
    command_line = values['CMDLINE'].strip('"')
    require('orca.native_topaz_lab' not in command_line, 'duplicate native Topaz opt-in')
    values['CMDLINE'] = '"' + command_line + ' orca.native_topaz_lab=1"'
    return values


def fragment():
    return ''.join((f'# CONFIG_{name} is not set\n' if value == 'n' else f'CONFIG_{name}={value}\n')
                   for name, value in sorted(requested().items()))


def check_config(path):
    values = kernel.parse_config(path.read_text())
    missing = {name: values.get(name, 'UNKNOWN') for name, value in requested().items()
               if values.get(name) != value}
    require(not missing, f'native Topaz Kconfig rejected settings {missing}')
    require(values.get('ARM64') == 'y' and values.get('BLK_DEV_INITRD') == 'n'
            and values.get('CMDLINE_FORCE') == 'y', 'wrong native Topaz boot contract')
    return kernel.report(path.read_bytes())


def object_targets():
    return sorted({*(kernel.objects_for('topaz')[name] for name in DRIVERS), *EXTRA_OBJECTS})


def authorized_revision():
    revision = os.environ.get('GITHUB_SHA', '')
    require(os.environ.get('GITHUB_ACTIONS') == 'true' and os.environ.get('GITHUB_REF') == 'refs/heads/main'
            and os.environ.get('GITHUB_WORKFLOW') == 'ORCA native platform'
            and re.fullmatch('[0-9a-f]{40}', revision), 'use the native GitHub Actions workflow')
    if os.environ.get('GITHUB_EVENT_NAME') != 'workflow_dispatch':
        require(os.environ.get('GITHUB_EVENT_NAME') == 'push', 'unexpected native build event')
        event = Path(os.environ['GITHUB_EVENT_PATH'])
        require(event.is_file() and event.stat().st_size <= 1024 ** 2, 'missing native build request')
        data = json.loads(event.read_text())
        require(data.get('ref') == 'refs/heads/main' and data.get('after') == revision
                and '[build-native]' in str((data.get('head_commit') or {}).get('message', '')),
                'push requires an explicit native build request')
    return revision


def verify(folder):
    names = {'Image', 'kernel.config', 'manifest.json', 'build.log', 'SHA256SUMS', 'topaz-probe.dtb'}
    require({path.name for path in folder.iterdir()} == names and all(
        path.is_file() and not path.is_symlink() and 0 < path.stat().st_size <= topaz_kernel.BOOT_LIMIT
        for path in folder.iterdir()), 'different native Topaz kernel files')
    require(kernel.checksums(folder) == (folder / 'SHA256SUMS').read_text(), 'native kernel checksum mismatch')
    result = json.loads((folder / 'manifest.json').read_text())
    revision = result['revision']
    require(re.fullmatch('[0-9a-f]{40}', revision)
            and re.fullmatch(f'native-topaz-{revision[:12]}-[0-9]+-[0-9]+', result['build_id']),
            'wrong native Topaz kernel identity')
    if os.environ.get('GITHUB_ACTIONS') == 'true':
        require(revision == os.environ['GITHUB_SHA'] and result['build_id'] ==
                f"native-topaz-{revision[:12]}-{os.environ['GITHUB_RUN_ID']}-{os.environ['GITHUB_RUN_ATTEMPT']}",
                'different native Topaz CI run')
    require(result['project'] == 'ORCA' and result['profile'] == PROFILE and result['target'] == 'aarch64'
            and result['kernel'] == kernel.SPEC['linux'] and result['release'] == RELEASE
            and result['source_sha256'] == digest_files(ROOT, SOURCES)
            and result['verification'] == 'COMPILED' and result['boot'] == result['device'] == 'NOT_TESTED',
            'different native Topaz kernel sources or status')
    require(result['config'] == check_config(folder / 'kernel.config')
            and result['image'] == kernel.image_info(folder / 'Image', (folder / 'kernel.config').read_bytes())
            and result['load_window'] == topaz_kernel.load_window(folder / 'Image')
            and kernel.digest(folder / 'topaz-probe.dtb') == kernel.BOARDS['topaz']['dtb_sha256'],
            'different native Topaz kernel payload')
    require(set(result['objects']) == set(object_targets()) and all(re.fullmatch('[0-9a-f]{64}', value)
            for value in result['objects'].values()), 'missing native Topaz driver evidence')
    pins = json.loads(kernel.LOCK.read_text())['profiles']['ubuntu-24.04']
    require(all(result['tools'][name]['sha256'] == pins[name + '_sha256'] for name in ('clang', 'lld')),
            'different native Topaz compiler')
    return result


def build(folder):
    revision = authorized_revision()
    require(os.geteuid() != 0 and not folder.exists(), 'use a new output directory as a regular user')
    folder.mkdir(parents=True)
    source = digest_files(ROOT, SOURCES)
    with tempfile.TemporaryDirectory(prefix='orca-native-topaz-kernel-') as temporary:
        work = Path(temporary)
        require(shutil.disk_usage(work).free >= 8 * 1024 ** 3, 'insufficient native kernel build space')
        environment, tools = kernel.toolchain(work)
        tree = kernel.prepare(work, 'topaz')
        output = work / 'output'
        output.mkdir()
        config = work / 'requested.config'
        config.write_text(fragment())
        make = ['make', '-j2', f'O={output}', 'ARCH=arm64', 'LLVM=1', 'LLVM_IAS=1', 'HOSTCC=gcc']
        with (folder / 'build.log').open('x') as log:
            for targets in ([f'KCONFIG_ALLCONFIG={config}', 'alldefconfig'], ['scripts_dtc']):
                topaz_kernel.run_make([*make, *targets], tree, environment, log)
            config_report = check_config(output / '.config')
            topaz_kernel.run_make([*make, *(f'drivers/firmware/qcom/topaz-{name}.dtbo.o'
                                          for name in ('adreno', 'radio', 'audio'))], tree, environment, log)
            kernel.check_board(tree, output, environment, log, 'topaz')
            topaz_kernel.check_bootfb(tree, output, environment, log)
            topaz_kernel.run_make([*make, 'Image'], tree, environment, log)
            check_config(output / '.config')
            require(kernel.digest(output / '.config') == config_report['sha256'], 'kernel configuration changed')
            objects = {name: kernel.check_object(output / name, environment) for name in object_targets()}
            require((output / 'include/config/kernel.release').read_text().strip() == RELEASE,
                    'different kernel release')
            image = kernel.check_image(output)
            shutil.copyfile(output / '.config', folder / 'kernel.config')
            shutil.copyfile(output / 'arch/arm64/boot/Image', folder / 'Image')
            shutil.copyfile(output / 'topaz-probe.dtb', folder / 'topaz-probe.dtb')
    require(source == digest_files(ROOT, SOURCES), 'native kernel sources changed during build')
    result = dict(project='ORCA', profile=PROFILE, target='aarch64', release=RELEASE,
                  kernel=kernel.SPEC['linux'], revision=revision, source_sha256=source,
                  build_id=f"native-topaz-{revision[:12]}-{os.environ['GITHUB_RUN_ID']}-{os.environ['GITHUB_RUN_ATTEMPT']}",
                  config=config_report, image=image, objects=objects, tools=tools,
                  load_window=topaz_kernel.load_window(folder / 'Image'), verification='COMPILED',
                  device='NOT_TESTED', boot='NOT_TESTED')
    (folder / 'manifest.json').write_text(json.dumps(result, sort_keys=True, indent=2) + '\n')
    (folder / 'SHA256SUMS').write_text(kernel.checksums(folder))
    verify(folder)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    parser.add_argument('--verify', action='store_true')
    args = parser.parse_args()
    if not args.verify:
        build(args.output)
    print(verify(args.output)['build_id'], 'compiled kernel verified, physical boot NOT_TESTED')
