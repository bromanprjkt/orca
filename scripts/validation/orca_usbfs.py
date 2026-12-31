"""Access ORCA's CDC ACM function through Linux usbfs without a host driver."""

import ctypes
from dataclasses import dataclass, field
import errno
import fcntl
import math
import os
from pathlib import Path
import stat
import struct
import time

from topaz_usb_log import USB_ID

DESCRIPTOR_LIMIT = 128 * 1024


class ControlTransfer(ctypes.Structure):
    _fields_ = [("request_type", ctypes.c_uint8), ("request", ctypes.c_uint8),
                ("value", ctypes.c_uint16), ("index", ctypes.c_uint16),
                ("length", ctypes.c_uint16), ("timeout", ctypes.c_uint32),
                ("data", ctypes.c_void_p)]


class BulkTransfer(ctypes.Structure):
    _fields_ = [("endpoint", ctypes.c_uint), ("length", ctypes.c_uint),
                ("timeout", ctypes.c_uint), ("data", ctypes.c_void_p)]


def _request(direction, number, size):
    # These are the Linux asm-generic ioctl layouts used by the supported hosts.
    return direction << 30 | size << 16 | ord("U") << 8 | number


CONTROL = _request(3, 0, ctypes.sizeof(ControlTransfer))
BULK = _request(3, 2, ctypes.sizeof(BulkTransfer))
CLAIM = _request(2, 15, ctypes.sizeof(ctypes.c_uint))
RELEASE = _request(2, 16, ctypes.sizeof(ctypes.c_uint))


@dataclass(frozen=True)
class CdcLayout:
    configuration: int
    control: int
    data: int
    input_endpoint: int
    output_endpoint: int


@dataclass(frozen=True)
class UsbfsDevice:
    node: Path = field(repr=False)
    layout: CdcLayout


def _descriptors(data):
    offset = 0
    while offset < len(data):
        if len(data) - offset < 2 or data[offset] < 2:
            raise ValueError("invalid ORCA USB descriptor length")
        size = data[offset]
        if offset + size > len(data):
            raise ValueError("truncated ORCA USB descriptor")
        yield data[offset:offset + size]
        offset += size


def parse_descriptors(data, configuration):
    """Accept one active CDC ACM function with a union and two bulk endpoints."""
    if not 18 <= len(data) <= DESCRIPTOR_LIMIT:
        raise ValueError("invalid ORCA USB descriptor size")
    device = data[:18]
    if (device[:2] != bytes((18, 1))
            or struct.unpack_from("<HH", device, 8) != tuple(int(value, 16) for value in USB_ID)):
        raise ValueError("USB device does not match the ORCA development identifiers")
    configurations = []
    offset = 18
    while offset < len(data):
        header = data[offset:offset + 9]
        if len(header) != 9 or header[:2] != bytes((9, 2)):
            raise ValueError("invalid ORCA USB configuration descriptor")
        total = struct.unpack_from("<H", header, 2)[0]
        if total < 9 or offset + total > len(data):
            raise ValueError("truncated ORCA USB configuration")
        configurations.append((header, list(_descriptors(data[offset + 9:offset + total]))))
        offset += total
    if len(configurations) != device[17] or len({header[5] for header, _ in configurations}) != len(configurations):
        raise ValueError("invalid ORCA USB configuration count")
    selected = [(header, values) for header, values in configurations if header[5] == configuration]
    if configuration == 0 or len(selected) != 1:
        raise ValueError("ORCA USB active configuration unavailable")
    header, values = selected[0]
    interfaces = {}
    current = None
    associations = []
    for descriptor in values:
        kind = descriptor[1]
        if kind == 4:
            if len(descriptor) != 9:
                raise ValueError("invalid ORCA USB interface descriptor")
            key = tuple(descriptor[2:4])
            if key in interfaces:
                raise ValueError("duplicate ORCA USB interface")
            current = {"descriptor": descriptor, "endpoints": [], "functional": []}
            interfaces[key] = current
        elif kind == 5:
            if current is None or len(descriptor) != 7:
                raise ValueError("invalid ORCA USB endpoint descriptor")
            address = descriptor[2]
            packet = struct.unpack_from("<H", descriptor, 4)[0]
            if address & 0x70 or address & 0x0f == 0 or not 0 < packet <= 1024:
                raise ValueError("invalid ORCA USB endpoint address or packet size")
            current["endpoints"].append(descriptor)
        elif kind == 0x24:
            if current is None or len(descriptor) < 3:
                raise ValueError("invalid CDC functional descriptor")
            current["functional"].append(descriptor)
        elif kind == 11:
            if len(descriptor) != 8:
                raise ValueError("invalid CDC interface association")
            associations.append(descriptor)
    if len({number for number, _ in interfaces}) != header[4]:
        raise ValueError("ORCA USB interface count mismatch")
    controls = [(number, info) for (number, alternate), info in interfaces.items()
                if alternate == 0 and info["descriptor"][5:8] == bytes((2, 2, 1))]
    if len(controls) != 1:
        raise ValueError("expected one CDC ACM control interface")
    number, control = controls[0]
    functional = {}
    for descriptor in control["functional"]:
        subtype = descriptor[2]
        if subtype in functional:
            raise ValueError("duplicate CDC functional descriptor")
        functional[subtype] = descriptor
    if (0 not in functional or len(functional[0]) != 5
            or not 0x0110 <= struct.unpack_from("<H", functional[0], 3)[0] <= 0x0200
            or 2 not in functional or len(functional[2]) != 4 or not functional[2][3] & 2
            or 6 not in functional or len(functional[6]) != 5 or functional[6][3] != number):
        raise ValueError("CDC ACM header, capabilities or union mismatch")
    data_number = functional[6][4]
    data_interface = interfaces.get((data_number, 0))
    if (data_number == number or data_interface is None
            or data_interface["descriptor"][5:8] != bytes((10, 0, 0))):
        raise ValueError("CDC data interface does not match its union")
    if 1 in functional and (len(functional[1]) != 5 or functional[1][4] != data_number):
        raise ValueError("CDC call management interface mismatch")
    notifications = control["endpoints"]
    endpoints = data_interface["endpoints"]
    if (control["descriptor"][4] != 1 or len(notifications) != 1
            or notifications[0][2] & 0x80 == 0 or notifications[0][3] != 3
            or data_interface["descriptor"][4] != 2 or len(endpoints) != 2
            or any(endpoint[3] != 2 for endpoint in endpoints)
            or notifications[0][2] in {endpoint[2] for endpoint in endpoints}
            or len({endpoint[2] for endpoint in endpoints}) != 2
            or {endpoint[2] & 0x80 for endpoint in endpoints} != {0, 0x80}):
        raise ValueError("CDC notification or bulk endpoint mismatch")
    related = [association for association in associations
               if {number, data_number} & set(range(association[2], association[2] + association[3]))]
    if len(related) > 1:
        raise ValueError("duplicate CDC interface association")
    for association in related:
        if (association[2] != number or association[3] != 2
                or association[4:7] != bytes((2, 2, 1)) or data_number != number + 1):
            raise ValueError("CDC interface association mismatch")
    return CdcLayout(configuration, number, data_number,
                     next(endpoint[2] for endpoint in endpoints if endpoint[2] & 0x80),
                     next(endpoint[2] for endpoint in endpoints if endpoint[2] & 0x80 == 0))


def devices(sysfs=Path("/sys/bus/usb/devices"), dev=Path("/dev/bus/usb")):
    found = []
    for candidate in sorted(sysfs.iterdir()):
        try:
            identity = tuple((candidate / key).read_text().strip().lower()
                             for key in ("idVendor", "idProduct"))
            if identity != USB_ID:
                continue
            with (candidate / "descriptors").open("rb") as source:
                data = source.read(DESCRIPTOR_LIMIT + 1)
            value = (candidate / "bConfigurationValue").read_text().strip()
            if not value or value == "0":
                continue
            configuration = int(value)
            layout = parse_descriptors(data, configuration)
            for interface in (layout.control, layout.data):
                alternate = candidate / f"{candidate.name}:{configuration}.{interface}/bAlternateSetting"
                if int(alternate.read_text().strip()) != 0:
                    raise ValueError("CDC ACM alternate setting is unsupported")
            bus = int((candidate / "busnum").read_text().strip())
            device = int((candidate / "devnum").read_text().strip())
            if not 1 <= bus <= 999 or not 1 <= device <= 127:
                raise ValueError("invalid ORCA USB bus address")
            found.append(UsbfsDevice(dev / f"{bus:03}/{device:03}", layout))
        except FileNotFoundError:
            continue
        except OSError as error:
            if error.errno in (errno.ENODEV, errno.ESHUTDOWN):
                continue
            if error.errno in (errno.EACCES, errno.EPERM):
                raise PermissionError("permission denied while inspecting ORCA USB interface") from None
            raise OSError(error.errno, "cannot inspect ORCA USB interface") from None
    return found


def _ioctl(fd, request, argument):
    try:
        return fcntl.ioctl(fd, request, argument, True)
    except OSError as error:
        if error.errno in (errno.EACCES, errno.EPERM):
            raise PermissionError("permission denied for ORCA USBFS access") from None
        if error.errno in (errno.ENODEV, errno.ESHUTDOWN, errno.ENOENT):
            raise ConnectionError("ORCA USBFS device disconnected") from None
        if error.errno == errno.ETIMEDOUT:
            raise TimeoutError("ORCA USBFS transfer timed out") from None
        if error.errno == errno.EBUSY:
            raise RuntimeError("ORCA USB interfaces are already owned by a driver or client") from None
        raise OSError(error.errno, "ORCA USBFS transfer failed") from None


class UsbfsTransport:
    def __init__(self, device, timeout=4):
        if not 0 < timeout <= 30:
            raise ValueError("timeout must be between zero and 30 seconds")
        self.fd = -1
        self.claimed = []
        self.connected = False
        self.layout = device.layout
        try:
            try:
                self.fd = os.open(device.node, os.O_RDWR | os.O_CLOEXEC | os.O_NOFOLLOW)
            except PermissionError:
                raise PermissionError("permission denied for ORCA USBFS access. Allow read/write USB device access") from None
            except OSError as error:
                raise OSError(error.errno, "cannot open ORCA USBFS device") from None
            info = os.fstat(self.fd)
            if not stat.S_ISCHR(info.st_mode) or os.major(info.st_rdev) != 189:
                raise ValueError("expected a Linux usbfs character device")
            fcntl.flock(self.fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            data = os.read(self.fd, DESCRIPTOR_LIMIT + 1)
            deadline = time.monotonic() + timeout
            active = self._control(0x80, 8, 0, 0, 1, deadline)
            if parse_descriptors(data, active[0]) != self.layout:
                raise ValueError("ORCA USB descriptors changed before connection")
            for interface in (self.layout.control, self.layout.data):
                _ioctl(self.fd, CLAIM, bytearray(struct.pack("@I", interface)))
                self.claimed.append(interface)
                if self._control(0x81, 10, 0, interface, 1, deadline) != b"\0":
                    raise ValueError("CDC ACM alternate setting changed before connection")
            self._control(0x21, 0x22, 3, self.layout.control, 0, deadline)
            self.connected = True
        except BaseException:
            self.close()
            raise

    def _milliseconds(self, deadline):
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError("ORCA USBFS transfer timed out")
        return min(30000, max(1, math.ceil(remaining * 1000)))

    def _control(self, kind, request, value, index, length, deadline):
        buffer = ctypes.create_string_buffer(max(length, 1))
        transfer = ControlTransfer(kind, request, value, index, length, 0, ctypes.addressof(buffer))
        result = self._transfer(CONTROL, transfer, deadline)
        if result != length:
            raise ConnectionError("short ORCA USB control transfer")
        return buffer.raw[:length]

    def _bulk(self, endpoint, buffer, length, deadline):
        transfer = BulkTransfer(endpoint, length, 0, ctypes.addressof(buffer))
        result = self._transfer(BULK, transfer, deadline)
        if not 0 <= result <= length:
            raise ConnectionError("invalid ORCA USB bulk transfer length")
        return result

    def _transfer(self, request, transfer, deadline):
        while True:
            transfer.timeout = self._milliseconds(deadline)
            try:
                return _ioctl(self.fd, request, bytearray(transfer))
            except OSError as error:
                if error.errno not in (errno.EAGAIN, errno.EWOULDBLOCK):
                    raise
            time.sleep(min(0.01, max(0, deadline - time.monotonic())))

    def read(self, size, deadline):
        if not 0 < size <= 4096:
            raise ValueError("invalid ORCA USB bulk read size")
        buffer = ctypes.create_string_buffer(size)
        result = self._bulk(self.layout.input_endpoint, buffer, size, deadline)
        return buffer.raw[:result]

    def write(self, data, deadline):
        if not 0 < len(data) <= 4096:
            raise ValueError("invalid ORCA USB bulk write size")
        buffer = ctypes.create_string_buffer(data, len(data))
        return self._bulk(self.layout.output_endpoint, buffer, len(data), deadline)

    def close(self):
        if self.fd < 0:
            return
        if self.connected:
            try:
                self._control(0x21, 0x22, 0, self.layout.control, 0, time.monotonic() + 0.5)
            except (OSError, RuntimeError):
                pass
            self.connected = False
        for interface in reversed(self.claimed):
            try:
                _ioctl(self.fd, RELEASE, bytearray(struct.pack("@I", interface)))
            except (OSError, RuntimeError):
                pass
        self.claimed.clear()
        os.close(self.fd)
        self.fd = -1
