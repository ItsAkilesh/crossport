// File: tools/difftest/src/runner.rs
// Purpose: Run a command under controlled conditions (stdin, environment, directory, timeout) and record what it did
// Author: Akilesh
// Date: 2026-12-05

use std::fs::File;
use std::io::Read;
use std::path::PathBuf;
use std::process::{Child, Command, ExitStatus, Stdio};
use std::sync::mpsc::{self, Receiver};
use std::sync::{Arc, Mutex, PoisonError};
use std::thread;
use std::time::{Duration, Instant};

use crate::error::DifftestError;
use crate::result::RunResult;
use crate::snapshot::snapshot;

pub const DEFAULT_TIMEOUT_SECS: u64 = 60;
pub const DEFAULT_MAX_OUTPUT_BYTES: usize = 64 * 1024 * 1024;
const POLL_INTERVAL: Duration = Duration::from_millis(10);
const READ_CHUNK_BYTES: usize = 8 * 1024;
/// How long the output readers get to see the end of the pipes once the program is gone. A descendant that
/// outlives it and keeps the pipes open would otherwise hold the run forever.
const DRAIN_GRACE: Duration = Duration::from_secs(5);
/// Applied unless the caller overrides them, so locale and time zone never explain a difference.
const DETERMINISTIC_ENV: [(&str, &str); 3] = [("LANG", "C"), ("LC_ALL", "C"), ("TZ", "UTC")];

/// Everything that defines one run.
#[derive(Debug, Clone)]
pub struct RunSpec {
    pub command: Vec<String>,
    pub stdin: Option<PathBuf>,
    pub cwd: Option<PathBuf>,
    pub env: Vec<(String, String)>,
    pub timeout: Duration,
    /// Directory whose files are recorded after the run.
    pub capture_dir: Option<PathBuf>,
    /// Stdout and stderr are each capped at this many bytes; exceeding it is an error.
    pub max_output_bytes: usize,
}

impl RunSpec {
    pub fn new(command: Vec<String>) -> Self {
        Self {
            command,
            stdin: None,
            cwd: None,
            env: Vec::new(),
            timeout: Duration::from_secs(DEFAULT_TIMEOUT_SECS),
            capture_dir: None,
            max_output_bytes: DEFAULT_MAX_OUTPUT_BYTES,
        }
    }
}

#[derive(Default)]
struct Captured {
    bytes: Vec<u8>,
    was_truncated: bool,
}

/// A pipe being drained on its own thread. The bytes read so far stay readable even if the end never comes.
struct Reader {
    captured: Arc<Mutex<Captured>>,
    finished: Receiver<()>,
}

fn io_error(context: String, source: std::io::Error) -> DifftestError {
    DifftestError::Io { context, source }
}

pub fn run(spec: &RunSpec) -> Result<RunResult, DifftestError> {
    let mut child = spawn(spec)?;
    let stdout = reader(child.stdout.take(), spec.max_output_bytes);
    let stderr = reader(child.stderr.take(), spec.max_output_bytes);
    let (status, mut timed_out) = wait(&mut child, spec.timeout)?;
    if !drained(&[&stdout, &stderr]) {
        // A descendant outlived the program and still holds the pipes: end it, and count the run as timed out.
        timed_out = true;
        kill_group(child.id());
        drained(&[&stdout, &stderr]);
    }
    let (stdout, stderr) = (collect(&stdout), collect(&stderr));
    if stdout.was_truncated || stderr.was_truncated {
        return Err(DifftestError::Limit(format!(
            "output exceeded {} bytes",
            spec.max_output_bytes
        )));
    }
    let files = match &spec.capture_dir {
        Some(directory) => snapshot(directory)?,
        None => Default::default(),
    };
    Ok(RunResult {
        command: spec.command.clone(),
        exit_code: status.and_then(|s| s.code()),
        stdout: String::from_utf8_lossy(&stdout.bytes).into_owned(),
        stderr: String::from_utf8_lossy(&stderr.bytes).into_owned(),
        files,
        timed_out,
    })
}

fn spawn(spec: &RunSpec) -> Result<Child, DifftestError> {
    let (program, args) = spec
        .command
        .split_first()
        .ok_or_else(|| DifftestError::Usage("no command given to run".to_string()))?;
    let mut command = Command::new(program);
    command.args(args);
    for (key, value) in DETERMINISTIC_ENV {
        command.env(key, value);
    }
    command.envs(spec.env.iter().map(|(k, v)| (k, v)));
    if let Some(directory) = &spec.cwd {
        command.current_dir(directory);
    }
    command.stdin(match &spec.stdin {
        Some(path) => Stdio::from(
            File::open(path)
                .map_err(|e| io_error(format!("opening stdin file {}", path.display()), e))?,
        ),
        None => Stdio::null(),
    });
    command.stdout(Stdio::piped()).stderr(Stdio::piped());
    // Its own process group, so a timeout can end the program and everything it started.
    #[cfg(unix)]
    std::os::unix::process::CommandExt::process_group(&mut command, 0);
    command
        .spawn()
        .map_err(|source| io_error(format!("running {program}"), source))
}

/// Drains a pipe on its own thread so a chatty child can never block on a full pipe.
fn reader<R: Read + Send + 'static>(pipe: Option<R>, cap: usize) -> Reader {
    let captured = Arc::new(Mutex::new(Captured::default()));
    let (done, finished) = mpsc::channel();
    if let Some(mut pipe) = pipe {
        let shared = Arc::clone(&captured);
        thread::spawn(move || {
            read_capped(&mut pipe, cap, &shared);
            let _ = done.send(());
        });
    } else {
        let _ = done.send(());
    }
    Reader { captured, finished }
}

fn read_capped(pipe: &mut impl Read, cap: usize, shared: &Mutex<Captured>) {
    let mut chunk = vec![0u8; READ_CHUNK_BYTES];
    while let Ok(count) = pipe.read(&mut chunk) {
        if count == 0 {
            break;
        }
        let mut captured = shared.lock().unwrap_or_else(PoisonError::into_inner);
        let room = cap.saturating_sub(captured.bytes.len());
        captured.bytes.extend_from_slice(&chunk[..count.min(room)]);
        captured.was_truncated |= count > room;
    }
}

/// True when every reader saw the end of its pipe within the grace period.
fn drained(readers: &[&Reader]) -> bool {
    let deadline = Instant::now() + DRAIN_GRACE;
    readers.iter().all(|reader| {
        let left = deadline.saturating_duration_since(Instant::now());
        !matches!(
            reader.finished.recv_timeout(left),
            Err(mpsc::RecvTimeoutError::Timeout)
        )
    })
}

fn collect(reader: &Reader) -> Captured {
    let mut captured = reader
        .captured
        .lock()
        .unwrap_or_else(PoisonError::into_inner);
    std::mem::take(&mut *captured)
}

/// Ends every process of the child's group. A launcher that starts the real program as a child (JuNest does)
/// would otherwise leave it running with the output pipes open, and the readers would never see the end.
#[cfg(unix)]
fn kill_group(pid: u32) {
    let _ = Command::new("kill")
        .args(["-KILL", "--", &format!("-{pid}")])
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .status();
}

#[cfg(windows)]
fn kill_group(pid: u32) {
    let _ = Command::new("taskkill")
        .args(["/PID", &pid.to_string(), "/T", "/F"])
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .status();
}

/// Waits for the child, killing it when `timeout` passes. Returns the status
/// (absent after a kill) and whether the time limit was hit.
fn wait(child: &mut Child, timeout: Duration) -> Result<(Option<ExitStatus>, bool), DifftestError> {
    let deadline = Instant::now() + timeout;
    loop {
        if let Some(status) = child
            .try_wait()
            .map_err(|e| io_error("waiting for the program".to_string(), e))?
        {
            return Ok((Some(status), false));
        }
        if Instant::now() >= deadline {
            kill_group(child.id());
            let _ = child.kill();
            let _ = child.wait();
            return Ok((None, true));
        }
        thread::sleep(POLL_INTERVAL);
    }
}

#[cfg(all(test, unix))]
mod tests {
    use super::*;

    #[test]
    fn a_timeout_ends_the_programs_children_too() {
        let mut spec = RunSpec::new(vec!["sh".into(), "-c".into(), "sleep 60 & sleep 60".into()]);
        spec.timeout = Duration::from_secs(1);
        let started = Instant::now();
        let result = run(&spec).expect("runs");
        assert!(result.timed_out);
        assert!(started.elapsed() < Duration::from_secs(20));
    }
}

#[cfg(all(test, windows))]
mod windows_tests {
    use super::*;

    const SLOW_PING: &str = "ping -n 60 127.0.0.1 > nul";
    const TEST_TIMEOUT_SLACK: Duration = Duration::from_secs(25);

    #[test]
    fn a_timeout_ends_the_programs_children_too() {
        let script = format!("start /b {SLOW_PING} & {SLOW_PING}");
        let mut spec = RunSpec::new(vec!["cmd".into(), "/c".into(), script]);
        spec.timeout = Duration::from_secs(1);
        let started = Instant::now();
        let result = run(&spec).expect("runs");
        assert!(result.timed_out);
        assert!(started.elapsed() < TEST_TIMEOUT_SLACK);
    }

    #[test]
    fn a_child_left_holding_the_pipes_is_ended_and_reported() {
        let script = format!("start /b {SLOW_PING} & echo done");
        let mut spec = RunSpec::new(vec!["cmd".into(), "/c".into(), script]);
        spec.timeout = Duration::from_secs(30);
        let started = Instant::now();
        let result = run(&spec).expect("runs");
        assert!(result.timed_out);
        assert!(result.stdout.contains("done"));
        assert!(started.elapsed() < TEST_TIMEOUT_SLACK);
    }
}
