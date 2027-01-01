use core::ffi::{c_char, c_int, c_uint, c_void};
use core::{mem, ptr};

#[cfg(not(all(
    target_os = "linux",
    target_pointer_width = "64",
    any(target_arch = "x86_64", target_arch = "aarch64")
)))]
compile_error!("ORCA Runtime supports Linux x86_64 and AArch64");

#[cfg(not(panic = "abort"))]
compile_error!("ORCA Runtime requires -C panic=abort for its C ABI");

const API_VERSION: u32 = 1;
const MAX_ARGUMENTS: usize = 16;
const MAX_ENVIRONMENT: usize = 8;
const MAX_STRING: usize = 256;
const RUNNING: u32 = 0;
const EXITED: u32 = 1;
const SIGNALED: u32 = 2;
const LAB_ALLOW_ROOT: u32 = 1;
const EPERM: c_int = 1;
const ESRCH: c_int = 3;
const EIO: c_int = 5;
const E2BIG: c_int = 7;
const ENOEXEC: c_int = 8;
const ENOMEM: c_int = 12;
const EACCES: c_int = 13;
const EBUSY: c_int = 16;
const EINVAL: c_int = 22;
const ETIMEDOUT: c_int = 110;

type RuntimeResult<T> = core::result::Result<T, c_int>;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Metadata {
    api_version: u32,
    id: [u8; 64],
    name: [u8; 64],
    executable: [u8; 64],
}

impl Metadata {
    fn empty() -> Self {
        Self {
            api_version: API_VERSION,
            id: [0; 64],
            name: [0; 64],
            executable: [0; 64],
        }
    }
}

#[repr(C)]
pub struct Options {
    api_version: u32,
    flags: u32,
    argument_count: usize,
    arguments: *const *const c_char,
    environment_count: usize,
    environment: *const *const c_char,
    stdin_fd: c_int,
    stdout_fd: c_int,
    stderr_fd: c_int,
    ipc_fd: c_int,
}

impl Options {
    fn defaults() -> Self {
        Self {
            api_version: API_VERSION,
            flags: 0,
            argument_count: 0,
            arguments: ptr::null(),
            environment_count: 0,
            environment: ptr::null(),
            stdin_fd: -1,
            stdout_fd: -1,
            stderr_fd: -1,
            ipc_fd: -1,
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct ApplicationResult {
    api_version: u32,
    state: u32,
    exit_code: i32,
    term_signal: i32,
}

#[repr(C)]
struct FileInfo {
    owner: u32,
    mode: u32,
    size: i64,
}

#[repr(C)]
struct ChildData {
    directory: c_int,
    executable: c_int,
    error_write: c_int,
    descriptors: [c_int; 4],
    argv: *const *const c_char,
    envp: *const *const c_char,
}

const _: [(); 196] = [(); mem::size_of::<Metadata>()];
const _: [(); 56] = [(); mem::size_of::<Options>()];
const _: [(); 16] = [(); mem::size_of::<ApplicationResult>()];
const _: [(); 16] = [(); mem::size_of::<FileInfo>()];
const _: [(); 48] = [(); mem::size_of::<ChildData>()];

extern "C" {
    fn close(descriptor: c_int) -> c_int;
    fn getuid() -> c_uint;
    fn geteuid() -> c_uint;
    fn getgid() -> c_uint;
    fn getegid() -> c_uint;
    fn malloc(size: usize) -> *mut c_void;
    fn free(allocation: *mut c_void);
    fn orca_runtime_file_info(descriptor: c_int, out: *mut FileInfo) -> c_int;
    fn orca_runtime_open_file(directory: c_int, name: *const c_char) -> c_int;
    fn orca_runtime_open_null() -> c_int;
    fn orca_runtime_duplicate(descriptor: c_int) -> c_int;
    fn orca_runtime_check_source(descriptor: c_int, output: c_int, socket_only: c_int) -> c_int;
    fn orca_runtime_pipe(descriptors: *mut c_int) -> c_int;
    fn orca_runtime_check_sigchld() -> c_int;
    fn orca_runtime_read(descriptor: c_int, buffer: *mut c_void, size: usize) -> isize;
    fn orca_runtime_read_magic(descriptor: c_int, buffer: *mut c_void, size: usize) -> isize;
    fn orca_runtime_fork_exec(child: *const ChildData) -> c_int;
    fn orca_runtime_pidfd_open(pid: c_int) -> c_int;
    fn orca_runtime_valid_signal(number: c_int) -> c_int;
    fn orca_runtime_signal(pidfd: c_int, number: c_int) -> c_int;
    fn orca_runtime_reap(pid: c_int, exit_code: *mut c_int, term_signal: *mut c_int) -> c_int;
    fn orca_runtime_descriptor_ready(descriptor: c_int, timeout_ms: c_uint) -> c_int;
    fn orca_runtime_kill_and_reap(pid: c_int);
}

struct Descriptor(c_int);

impl Descriptor {
    fn from_result(value: c_int) -> RuntimeResult<Self> {
        if value < 0 {
            Err(value)
        } else {
            Ok(Self(value))
        }
    }

    fn duplicate(source: c_int) -> RuntimeResult<Self> {
        Self::from_result(unsafe { orca_runtime_duplicate(source) })
    }

    fn close(&mut self) {
        if self.0 >= 0 {
            unsafe {
                close(self.0);
            }
            self.0 = -1;
        }
    }
}

impl Drop for Descriptor {
    fn drop(&mut self) {
        self.close();
    }
}

// An unsuccessful launch must reap its child before releasing the local state.
struct PendingChild(c_int);

impl Drop for PendingChild {
    fn drop(&mut self) {
        unsafe {
            orca_runtime_kill_and_reap(self.0);
        }
    }
}

struct ProcessAllocation(*mut Process);

impl ProcessAllocation {
    fn new() -> RuntimeResult<Self> {
        let allocation = unsafe { malloc(mem::size_of::<Process>()) }.cast::<Process>();
        if allocation.is_null() {
            Err(-ENOMEM)
        } else {
            Ok(Self(allocation))
        }
    }

    fn initialize(self, process: Process) -> *mut Process {
        let allocation = self.0;
        unsafe {
            allocation.write(process);
        }
        mem::forget(self);
        allocation
    }
}

impl Drop for ProcessAllocation {
    fn drop(&mut self) {
        unsafe {
            free(self.0.cast());
        }
    }
}

pub struct Process {
    pid: c_int,
    pidfd: Descriptor,
    result: ApplicationResult,
}

fn check(result: c_int) -> RuntimeResult<()> {
    if result < 0 {
        Err(result)
    } else {
        Ok(())
    }
}

fn file_info(descriptor: c_int) -> RuntimeResult<FileInfo> {
    let mut info = FileInfo {
        owner: 0,
        mode: 0,
        size: 0,
    };
    check(unsafe { orca_runtime_file_info(descriptor, &mut info) })?;
    Ok(info)
}

fn trusted_file(info: &FileInfo, owner: u32) -> bool {
    info.owner == owner && info.mode & 0o6022 == 0
}

fn trusted_directory(descriptor: c_int) -> RuntimeResult<FileInfo> {
    let info = file_info(descriptor)?;
    if info.mode & 0o170000 != 0o040000
        || (info.owner != 0 && info.owner != unsafe { geteuid() })
        || !trusted_file(&info, info.owner)
    {
        return Err(-EACCES);
    }
    Ok(info)
}

fn valid_id(value: &[u8]) -> bool {
    let mut segment = true;
    let mut dots = 0;
    let mut previous = 0;
    for &byte in value {
        if segment && !byte.is_ascii_lowercase() {
            return false;
        }
        if byte == b'.' {
            if segment || previous == b'-' {
                return false;
            }
            segment = true;
            dots += 1;
        } else {
            if !byte.is_ascii_lowercase() && !byte.is_ascii_digit() && byte != b'-' {
                return false;
            }
            segment = false;
        }
        previous = byte;
    }
    !value.is_empty() && !segment && previous != b'-' && dots > 0
}

fn valid_filename(value: &[u8]) -> bool {
    !value.is_empty()
        && value[0] != b'.'
        && value
            .iter()
            .all(|byte| byte.is_ascii_alphanumeric() || b"_-.".contains(byte))
}

fn terminated(value: &[u8]) -> &[u8] {
    &value[..value
        .iter()
        .position(|&byte| byte == 0)
        .unwrap_or(value.len())]
}

fn parse_metadata(text: &[u8]) -> RuntimeResult<Metadata> {
    if text.is_empty() || text.len() > 1024 || text.contains(&0) {
        return Err(-EINVAL);
    }
    let mut metadata = Metadata::empty();
    let mut fields = 0;
    let lines = text.strip_suffix(b"\n").unwrap_or(text);
    for line in lines.split(|&byte| byte == b'\n') {
        let separator = line.iter().position(|&byte| byte == b'=').ok_or(-EINVAL)?;
        let value = &line[separator + 1..];
        let (destination, field) = match &line[..separator] {
            b"id" => (&mut metadata.id, 1),
            b"name" => (&mut metadata.name, 2),
            b"executable" => (&mut metadata.executable, 4),
            _ => return Err(-EINVAL),
        };
        if fields & field != 0
            || value.is_empty()
            || value.len() >= destination.len()
            || !value.iter().all(|&byte| (32..=126).contains(&byte))
        {
            return Err(-EINVAL);
        }
        destination[..value.len()].copy_from_slice(value);
        fields |= field;
    }
    if fields != 7
        || !valid_id(terminated(&metadata.id))
        || !valid_filename(terminated(&metadata.executable))
    {
        return Err(-EINVAL);
    }
    Ok(metadata)
}

fn read_metadata(directory_fd: c_int) -> RuntimeResult<Metadata> {
    let directory = trusted_directory(directory_fd)?;
    let file = Descriptor::from_result(unsafe {
        orca_runtime_open_file(directory_fd, b"application.conf\0".as_ptr().cast())
    })?;
    let info = file_info(file.0)?;
    if info.mode & 0o170000 != 0o100000
        || !trusted_file(&info, directory.owner)
        || info.size <= 0
        || info.size > 1024
    {
        return Err(-EINVAL);
    }
    let mut text = [0; 1025];
    let mut count = 0;
    while count < text.len() {
        let received = unsafe {
            orca_runtime_read(
                file.0,
                text[count..].as_mut_ptr().cast(),
                text.len() - count,
            )
        };
        if received < 0 {
            return Err(received as c_int);
        }
        if received == 0 {
            break;
        }
        count += received as usize;
    }
    parse_metadata(&text[..count])
}

struct LaunchData {
    metadata: Metadata,
    arguments: [[u8; MAX_STRING]; MAX_ARGUMENTS],
    environment: [[u8; MAX_STRING]; MAX_ENVIRONMENT + 4],
    argv: [*const c_char; MAX_ARGUMENTS + 2],
    envp: [*const c_char; MAX_ENVIRONMENT + 5],
}

// C callers provide readable, NUL-terminated strings and valid counted vectors.
unsafe fn copy_string(
    destination: &mut [u8; MAX_STRING],
    source: *const c_char,
) -> RuntimeResult<usize> {
    if source.is_null() {
        return Err(-EINVAL);
    }
    for (index, byte) in destination.iter_mut().enumerate() {
        *byte = source.add(index).read() as u8;
        if *byte == 0 {
            return Ok(index);
        }
    }
    Err(-E2BIG)
}

unsafe fn starts_with(source: *const c_char, prefix: &[u8]) -> bool {
    prefix
        .iter()
        .enumerate()
        .all(|(index, &byte)| source.add(index).read() as u8 == byte)
}

impl LaunchData {
    fn new(metadata: Metadata) -> Self {
        Self {
            metadata,
            arguments: [[0; MAX_STRING]; MAX_ARGUMENTS],
            environment: [[0; MAX_STRING]; MAX_ENVIRONMENT + 4],
            argv: [ptr::null(); MAX_ARGUMENTS + 2],
            envp: [ptr::null(); MAX_ENVIRONMENT + 5],
        }
    }

    // Construct pointers only after this structure is in its final stack location.
    unsafe fn prepare_vectors(&mut self, options: &Options) -> RuntimeResult<()> {
        const ALLOWED: [&[u8]; 5] = [b"LANG=", b"LC_ALL=", b"TZ=", b"TERM=", b"ORCA_DISPLAY="];
        if options.argument_count > MAX_ARGUMENTS || options.environment_count > MAX_ENVIRONMENT {
            return Err(-E2BIG);
        }
        if (options.argument_count > 0 && options.arguments.is_null())
            || (options.environment_count > 0 && options.environment.is_null())
        {
            return Err(-EINVAL);
        }
        self.argv[0] = self.metadata.executable.as_ptr().cast();
        for index in 0..options.argument_count {
            copy_string(
                &mut self.arguments[index],
                options.arguments.add(index).read(),
            )?;
            self.argv[index + 1] = self.arguments[index].as_ptr().cast();
        }
        let path = b"PATH=/usr/bin:/bin\0";
        let language = b"LANG=C\0";
        self.environment[0][..path.len()].copy_from_slice(path);
        self.environment[1][..language.len()].copy_from_slice(language);
        let prefix = b"ORCA_APPLICATION_ID=";
        let id = terminated(&self.metadata.id);
        self.environment[2][..prefix.len()].copy_from_slice(prefix);
        self.environment[2][prefix.len()..prefix.len() + id.len()].copy_from_slice(id);
        let mut environments = 3;
        let mut seen = 0u32;
        for index in 0..options.environment_count {
            let source = options.environment.add(index).read();
            if source.is_null() {
                return Err(-EINVAL);
            }
            let selected = ALLOWED
                .iter()
                .position(|prefix| starts_with(source, prefix))
                .ok_or(-EINVAL)?;
            if seen & (1 << selected) != 0 {
                return Err(-EINVAL);
            }
            seen |= 1 << selected;
            let destination = &mut self.environment[if selected == 0 { 1 } else { environments }];
            let length = copy_string(destination, source)?;
            if !destination[..length]
                .iter()
                .all(|&byte| (32..=126).contains(&byte))
            {
                return Err(-EINVAL);
            }
            if selected != 0 {
                environments += 1;
            }
        }
        if options.ipc_fd >= 0 {
            let ipc = b"ORCA_UI_FD=3\0";
            self.environment[environments][..ipc.len()].copy_from_slice(ipc);
            environments += 1;
        }
        for index in 0..environments {
            self.envp[index] = self.environment[index].as_ptr().cast();
        }
        Ok(())
    }
}

unsafe fn launch(directory_fd: c_int, options: &Options) -> RuntimeResult<*mut Process> {
    if options.api_version != API_VERSION || options.flags & !LAB_ALLOW_ROOT != 0 {
        return Err(-EINVAL);
    }
    if getuid() != geteuid()
        || getgid() != getegid()
        || (geteuid() == 0 && options.flags & LAB_ALLOW_ROOT == 0)
    {
        return Err(-EPERM);
    }
    check(orca_runtime_check_sigchld())?;
    let directory_info = trusted_directory(directory_fd)?;
    let mut data = LaunchData::new(read_metadata(directory_fd)?);
    data.prepare_vectors(options)?;
    let directory = Descriptor::duplicate(directory_fd)?;
    let original = Descriptor::from_result(orca_runtime_open_file(
        directory.0,
        data.metadata.executable.as_ptr().cast(),
    ))?;
    let executable = Descriptor::duplicate(original.0)?;
    drop(original);
    let info = file_info(executable.0)?;
    if info.mode & 0o170000 != 0o100000
        || !trusted_file(&info, directory_info.owner)
        || info.mode & 0o111 == 0
    {
        return Err(-EACCES);
    }
    let mut magic = [0; 4];
    let received = orca_runtime_read_magic(executable.0, magic.as_mut_ptr().cast(), magic.len());
    if received != magic.len() as isize || magic != *b"\x7fELF" {
        return Err(if received < 0 {
            received as c_int
        } else {
            -ENOEXEC
        });
    }
    let sources = [
        options.stdin_fd,
        options.stdout_fd,
        options.stderr_fd,
        options.ipc_fd,
    ];
    let mut descriptors = [
        Descriptor(-1),
        Descriptor(-1),
        Descriptor(-1),
        Descriptor(-1),
    ];
    let mut null_file = Descriptor(-1);
    for (index, &source) in sources.iter().enumerate() {
        if source < -1 {
            return Err(-EINVAL);
        }
        if source == -1 && index == 3 {
            continue;
        }
        let source = if source == -1 {
            if null_file.0 < 0 {
                null_file = Descriptor::from_result(orca_runtime_open_null())?;
            }
            null_file.0
        } else {
            source
        };
        check(orca_runtime_check_source(
            source,
            c_int::from(index != 0),
            c_int::from(index == 3),
        ))?;
        descriptors[index] = Descriptor::duplicate(source)?;
    }
    let mut pipe = [-1; 2];
    check(orca_runtime_pipe(pipe.as_mut_ptr()))?;
    let error_read = Descriptor(pipe[0]);
    let mut error_original = Descriptor(pipe[1]);
    let mut error_write = Descriptor::duplicate(error_original.0)?;
    let allocation = ProcessAllocation::new()?;
    let child_data = ChildData {
        directory: directory.0,
        executable: executable.0,
        error_write: error_write.0,
        descriptors: [
            descriptors[0].0,
            descriptors[1].0,
            descriptors[2].0,
            descriptors[3].0,
        ],
        argv: data.argv.as_ptr(),
        envp: data.envp.as_ptr(),
    };
    let pid = orca_runtime_fork_exec(&child_data);
    if pid < 0 {
        return Err(pid);
    }
    let child = PendingChild(pid);
    error_write.close();
    error_original.close();
    let pidfd = Descriptor::from_result(orca_runtime_pidfd_open(pid))?;
    check(orca_runtime_descriptor_ready(error_read.0, 5000))?;
    let mut exec_error: c_int = 0;
    let received = orca_runtime_read(
        error_read.0,
        ptr::addr_of_mut!(exec_error).cast(),
        mem::size_of::<c_int>(),
    );
    if received != 0 {
        return Err(
            if received == mem::size_of::<c_int>() as isize && exec_error > 0 {
                -exec_error
            } else {
                -EIO
            },
        );
    }
    let process = allocation.initialize(Process {
        pid,
        pidfd,
        result: ApplicationResult {
            api_version: API_VERSION,
            state: RUNNING,
            exit_code: -1,
            term_signal: 0,
        },
    });
    mem::forget(child);
    Ok(process)
}

impl Process {
    fn poll(&mut self) -> RuntimeResult<ApplicationResult> {
        if self.result.state == RUNNING {
            let state = unsafe {
                orca_runtime_reap(
                    self.pid,
                    &mut self.result.exit_code,
                    &mut self.result.term_signal,
                )
            };
            if state < 0 {
                return Err(state);
            }
            if state != 0 {
                self.result.state = match state {
                    1 => EXITED,
                    2 => SIGNALED,
                    _ => return Err(-EIO),
                };
                self.pidfd.close();
            }
        }
        Ok(self.result)
    }

    fn signal(&mut self, number: c_int) -> RuntimeResult<()> {
        if unsafe { orca_runtime_valid_signal(number) } == 0 {
            return Err(-EINVAL);
        }
        if self.result.state != RUNNING {
            return Err(-ESRCH);
        }
        check(unsafe { orca_runtime_signal(self.pidfd.0, number) })
    }

    unsafe fn wait(
        &mut self,
        timeout_ms: c_uint,
        out: *mut ApplicationResult,
    ) -> RuntimeResult<()> {
        let result = self.poll()?;
        out.write(result);
        if result.state != RUNNING {
            return Ok(());
        }
        check(orca_runtime_descriptor_ready(self.pidfd.0, timeout_ms))?;
        out.write(self.poll()?);
        Ok(())
    }

    unsafe fn terminate(
        &mut self,
        grace_ms: c_uint,
        out: *mut ApplicationResult,
    ) -> RuntimeResult<()> {
        let result = self.poll()?;
        out.write(result);
        if result.state != RUNNING {
            return Ok(());
        }
        if let Err(error) = self.signal(15) {
            if error != -ESRCH {
                return Err(error);
            }
        }
        match self.wait(grace_ms, out) {
            Err(error) if error == -ETIMEDOUT => {}
            result => return result,
        }
        if let Err(error) = self.signal(9) {
            if error != -ESRCH {
                return Err(error);
            }
        }
        self.wait(5000, out)
    }
}

fn status(result: RuntimeResult<()>) -> c_int {
    match result {
        Ok(()) => 0,
        Err(error) => error,
    }
}

#[no_mangle]
pub unsafe extern "C" fn orca_application_read_metadata(
    directory_fd: c_int,
    out: *mut Metadata,
) -> c_int {
    if out.is_null() {
        return -EINVAL;
    }
    match read_metadata(directory_fd) {
        Ok(metadata) => {
            out.write(metadata);
            0
        }
        Err(error) => error,
    }
}

#[no_mangle]
pub unsafe extern "C" fn orca_application_launch(
    directory_fd: c_int,
    options: *const Options,
    out: *mut *mut Process,
) -> c_int {
    if out.is_null() {
        return -EINVAL;
    }
    out.write(ptr::null_mut());
    let defaults = Options::defaults();
    match launch(directory_fd, options.as_ref().unwrap_or(&defaults)) {
        Ok(process) => {
            out.write(process);
            0
        }
        Err(error) => error,
    }
}

#[no_mangle]
pub unsafe extern "C" fn orca_application_poll(
    process: *mut Process,
    out: *mut ApplicationResult,
) -> c_int {
    if out.is_null() {
        return -EINVAL;
    }
    let Some(process) = process.as_mut() else {
        return -EINVAL;
    };
    match process.poll() {
        Ok(result) => {
            out.write(result);
            0
        }
        Err(error) => error,
    }
}

#[no_mangle]
pub unsafe extern "C" fn orca_application_wait(
    process: *mut Process,
    timeout_ms: c_uint,
    out: *mut ApplicationResult,
) -> c_int {
    if timeout_ms > 5000 || out.is_null() {
        return -EINVAL;
    }
    let Some(process) = process.as_mut() else {
        return -EINVAL;
    };
    status(process.wait(timeout_ms, out))
}

#[no_mangle]
pub unsafe extern "C" fn orca_application_signal(process: *mut Process, number: c_int) -> c_int {
    let Some(process) = process.as_mut() else {
        return -EINVAL;
    };
    status(process.signal(number))
}

#[no_mangle]
pub unsafe extern "C" fn orca_application_terminate(
    process: *mut Process,
    grace_ms: c_uint,
    out: *mut ApplicationResult,
) -> c_int {
    if grace_ms > 5000 || out.is_null() {
        return -EINVAL;
    }
    let Some(process) = process.as_mut() else {
        return -EINVAL;
    };
    status(process.terminate(grace_ms, out))
}

#[no_mangle]
pub unsafe extern "C" fn orca_application_destroy(process: *mut Process) -> c_int {
    let Some(handle) = process.as_mut() else {
        return -EINVAL;
    };
    match handle.poll() {
        Ok(result) if result.state == RUNNING => -EBUSY,
        Ok(_) => {
            ptr::drop_in_place(process);
            free(process.cast());
            0
        }
        Err(error) => error,
    }
}
