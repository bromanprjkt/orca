#![deny(unsafe_op_in_unsafe_fn)]

use std::ffi::{c_char, c_int, c_void, CStr};
use std::fs::File;
use std::io::{self, Read};
use std::os::fd::{AsRawFd, FromRawFd, RawFd};
use std::ptr::{self, NonNull};
use std::slice;

#[cfg(not(all(
    target_os = "linux",
    target_pointer_width = "64",
    any(target_arch = "x86_64", target_arch = "aarch64")
)))]
compile_error!("ORCA Core supports Linux x86_64 and AArch64");

#[cfg(not(panic = "abort"))]
compile_error!("ORCA Core requires -C panic=abort for its C ABI");

const ENOENT: c_int = 2;
const EIO: c_int = 5;
const EINVAL: c_int = 22;
const EOVERFLOW: c_int = 75;
const O_NONBLOCK: c_int = 0x800;
#[cfg(target_arch = "x86_64")]
const O_DIRECTORY: c_int = 0x10000;
#[cfg(target_arch = "x86_64")]
const O_NOFOLLOW: c_int = 0x20000;
#[cfg(target_arch = "aarch64")]
const O_DIRECTORY: c_int = 0x4000;
#[cfg(target_arch = "aarch64")]
const O_NOFOLLOW: c_int = 0x8000;
const O_CLOEXEC: c_int = 0x80000;

const API_VERSION: u32 = 1;
const SINGLE_BATTERY: u32 = 1;
const AMBIGUOUS: u32 = 2;
const CHARGE_UNKNOWN: u32 = 0;
const CHARGE_CHARGING: u32 = 1;
const CHARGE_FULL: u32 = 2;
const CHARGE_DISCHARGING: u32 = 3;
const CHARGE_NOT_CHARGING: u32 = 4;

#[repr(C)]
pub struct PowerSnapshot {
    api_version: u32,
    state: u32,
    valid: u32,
    status: u32,
    capacity_percent: i32,
    voltage_mv: i32,
    cycle_count: i32,
}

impl PowerSnapshot {
    fn empty() -> Self {
        Self {
            api_version: API_VERSION,
            state: 0,
            valid: 0,
            status: CHARGE_UNKNOWN,
            capacity_percent: -1,
            voltage_mv: -1,
            cycle_count: -1,
        }
    }
}

// Linux LP64 glibc and musl share this dirent prefix. A record can be shorter
// than the full C struct, so only its bounded name bytes are borrowed.
#[repr(C)]
struct DirectoryEntry {
    inode: u64,
    offset: i64,
    record_length: u16,
    file_type: u8,
    name: [u8; 0],
}

const _: [(); 28] = [(); std::mem::size_of::<PowerSnapshot>()];
const _: [(); 19] = [(); std::mem::offset_of!(DirectoryEntry, name)];

extern "C" {
    fn opendir(name: *const c_char) -> *mut c_void;
    fn readdir(directory: *mut c_void) -> *mut DirectoryEntry;
    fn dirfd(directory: *mut c_void) -> c_int;
    fn closedir(directory: *mut c_void) -> c_int;
    fn openat(directory: c_int, name: *const c_char, flags: c_int, ...) -> c_int;
    fn __errno_location() -> *mut c_int;
}

fn last_errno() -> c_int {
    io::Error::last_os_error().raw_os_error().unwrap_or(EIO)
}

struct Directory(NonNull<c_void>);

impl Directory {
    fn open(name: &CStr) -> Result<Self, c_int> {
        // name remains NUL-terminated for the duration of this libc call.
        NonNull::new(unsafe { opendir(name.as_ptr()) })
            .map(Self)
            .ok_or_else(last_errno)
    }

    fn descriptor(&self) -> Result<RawFd, c_int> {
        // The DIR is exclusively owned until Directory is dropped.
        let descriptor = unsafe { dirfd(self.0.as_ptr()) };
        if descriptor < 0 {
            Err(last_errno())
        } else {
            Ok(descriptor)
        }
    }

    fn next(&mut self) -> Result<Option<&CStr>, c_int> {
        // readdir distinguishes EOF from failure through thread-local errno.
        let entry = unsafe {
            *__errno_location() = 0;
            readdir(self.0.as_ptr())
        };
        if entry.is_null() {
            let error = unsafe { *__errno_location() };
            return if error == 0 { Ok(None) } else { Err(error) };
        }
        let offset = std::mem::offset_of!(DirectoryEntry, name);
        // libc owns this record until the next call on the same DIR. The
        // mutable borrow prevents another call while the name is borrowed.
        let length = unsafe { (*entry).record_length } as usize;
        let length = length.checked_sub(offset).ok_or(EIO)?.min(256);
        let bytes = unsafe { slice::from_raw_parts(ptr::addr_of!((*entry).name).cast(), length) };
        CStr::from_bytes_until_nul(bytes).map(Some).map_err(|_| EIO)
    }
}

impl Drop for Directory {
    fn drop(&mut self) {
        unsafe { closedir(self.0.as_ptr()) };
    }
}

fn open_file(directory: RawFd, name: &CStr, flags: c_int) -> Result<File, c_int> {
    // O_CREAT is never used, so openat does not consume a mode argument.
    let descriptor = unsafe { openat(directory, name.as_ptr(), flags) };
    if descriptor < 0 {
        Err(last_errno())
    } else {
        // A successful openat transfers one owned descriptor to File.
        Ok(unsafe { File::from_raw_fd(descriptor) })
    }
}

struct Attribute {
    bytes: [u8; 32],
    begin: usize,
    end: usize,
}

impl Attribute {
    fn value(&self) -> &[u8] {
        &self.bytes[self.begin..self.end]
    }
}

fn whitespace(byte: u8) -> bool {
    matches!(byte, b' ' | b'\t' | b'\n' | b'\r' | 0x0b | 0x0c)
}

fn attribute(directory: RawFd, name: &CStr) -> Result<Attribute, c_int> {
    let mut file = open_file(directory, name, O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK)?;
    let metadata = file
        .metadata()
        .map_err(|error| error.raw_os_error().unwrap_or(EIO))?;
    if !metadata.is_file() {
        return Err(EINVAL);
    }
    let mut bytes = [0; 32];
    let count = loop {
        match file.read(&mut bytes) {
            Err(error) if error.kind() == io::ErrorKind::Interrupted => continue,
            Err(error) => return Err(error.raw_os_error().unwrap_or(EIO)),
            Ok(count) => break count,
        }
    };
    if count == 0 || count == bytes.len() || bytes[..count].contains(&0) {
        return Err(EINVAL);
    }
    let begin = bytes[..count]
        .iter()
        .position(|byte| !whitespace(*byte))
        .unwrap_or(count);
    let end = bytes[..count]
        .iter()
        .rposition(|byte| !whitespace(*byte))
        .map_or(begin, |index| index + 1);
    Ok(Attribute { bytes, begin, end })
}

fn equals(directory: RawFd, name: &CStr, expected: &[u8]) -> bool {
    attribute(directory, name).is_ok_and(|attribute| attribute.value() == expected)
}

fn number(directory: RawFd, name: &CStr, maximum: i32) -> i32 {
    let Ok(attribute) = attribute(directory, name) else {
        return -1;
    };
    let value = attribute.value();
    if value.is_empty() || (value[0] == b'0' && value.len() > 1) {
        return -1;
    }
    let mut result: i32 = 0;
    for byte in value {
        if !byte.is_ascii_digit() {
            return -1;
        }
        let Some(next) = result
            .checked_mul(10)
            .and_then(|value| value.checked_add((byte - b'0').into()))
        else {
            return -1;
        };
        if next > maximum {
            return -1;
        }
        result = next;
    }
    result
}

fn status(directory: RawFd) -> u32 {
    let Ok(attribute) = attribute(directory, c"status") else {
        return CHARGE_UNKNOWN;
    };
    match attribute.value() {
        b"Charging" => CHARGE_CHARGING,
        b"Full" => CHARGE_FULL,
        b"Discharging" => CHARGE_DISCHARGING,
        b"Not charging" => CHARGE_NOT_CHARGING,
        _ => CHARGE_UNKNOWN,
    }
}

fn inventory(path: &CStr) -> Result<PowerSnapshot, c_int> {
    let mut directory = Directory::open(path)?;
    let descriptor = directory.descriptor()?;
    let mut entries = 0;
    let mut packs = 0;
    let mut usb_status = CHARGE_UNKNOWN;
    let mut snapshot = PowerSnapshot::empty();
    while let Some(name) = directory.next()? {
        if matches!(name.to_bytes(), b"." | b"..") {
            continue;
        }
        entries += 1;
        if entries > 128 {
            return Err(EOVERFLOW);
        }
        // Linux sysfs class entries are symlinks to device directories.
        let Ok(supply) = open_file(descriptor, name, O_DIRECTORY | O_CLOEXEC) else {
            continue;
        };
        let supply_fd = supply.as_raw_fd();
        if name.to_bytes() == b"topaz-usb" && equals(supply_fd, c"type", b"USB") {
            let candidate = status(supply_fd);
            let online = number(supply_fd, c"online", 1);
            if (online == 1
                && matches!(
                    candidate,
                    CHARGE_CHARGING | CHARGE_FULL | CHARGE_NOT_CHARGING
                ))
                || (online == 0 && candidate == CHARGE_DISCHARGING)
            {
                usb_status = candidate;
            }
            continue;
        }
        let present = match attribute(supply_fd, c"present") {
            Ok(attribute) => attribute.value() == b"1",
            Err(ENOENT) => true,
            Err(_) => false,
        };
        if !equals(supply_fd, c"type", b"Battery")
            || equals(supply_fd, c"scope", b"Device")
            || !present
        {
            continue;
        }
        packs += 1;
        if packs > 1 {
            continue;
        }
        snapshot.state = SINGLE_BATTERY;
        snapshot.capacity_percent = number(supply_fd, c"capacity", 100);
        snapshot.cycle_count = number(supply_fd, c"cycle_count", 65535);
        let voltage = number(supply_fd, c"voltage_now", 6000000);
        if voltage >= 1000000 {
            snapshot.voltage_mv = voltage / 1000;
        }
        snapshot.status = status(supply_fd);
    }
    if packs > 1 {
        snapshot = PowerSnapshot::empty();
        snapshot.state = AMBIGUOUS;
        return Ok(snapshot);
    }
    if packs == 0 {
        return Ok(snapshot);
    }
    if snapshot.status == CHARGE_UNKNOWN {
        snapshot.status = usb_status;
    }
    if snapshot.capacity_percent >= 0 {
        snapshot.valid |= 1 << 0;
    }
    if snapshot.voltage_mv >= 0 {
        snapshot.valid |= 1 << 1;
    }
    if snapshot.cycle_count >= 0 {
        snapshot.valid |= 1 << 2;
    }
    if snapshot.status != CHARGE_UNKNOWN {
        snapshot.valid |= 1 << 3;
    }
    Ok(snapshot)
}

/// # Safety
/// supply_directory must be NULL or a readable NUL-terminated string. out must
/// be NULL or point to writable storage matching orca_power_snapshot in power.h.
#[no_mangle]
pub unsafe extern "C" fn orca_power_read(
    supply_directory: *const c_char,
    out: *mut PowerSnapshot,
) -> c_int {
    if out.is_null() {
        return -EINVAL;
    }
    // The caller provides aligned writable storage, checked for NULL above.
    unsafe { out.write(PowerSnapshot::empty()) };
    if supply_directory.is_null() {
        return -EINVAL;
    }
    // The caller keeps the NUL-terminated path readable for the entire call.
    let path = unsafe { CStr::from_ptr(supply_directory) };
    if path.is_empty() {
        return -EINVAL;
    }
    match inventory(path) {
        Ok(snapshot) => {
            unsafe { out.write(snapshot) };
            0
        }
        Err(error) => -error,
    }
}
