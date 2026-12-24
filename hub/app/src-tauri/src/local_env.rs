use std::{
    io::{self, Read},
    os::fd::OwnedFd,
    os::unix::{net::UnixStream, process::CommandExt},
    path::PathBuf,
    process::{Command, Stdio},
    time::{Duration, Instant},
};

pub fn home() -> PathBuf {
    std::env::var_os("HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from("/var/empty"))
}

// A child may leave stdout open in a descendant. Never wait for EOF.
pub fn run(cmd: &mut Command, seconds: u64, capture: bool) -> io::Result<(i32, Vec<u8>)> {
    let (mut reader, writer) = UnixStream::pair()?;
    reader.set_nonblocking(true)?;
    let stdout = if capture {
        Stdio::from(OwnedFd::from(writer))
    } else {
        Stdio::null()
    };
    let mut child = cmd
        .stdin(Stdio::null())
        .stdout(stdout)
        .stderr(Stdio::null())
        .process_group(0)
        .spawn()?;
    let deadline = Instant::now() + Duration::from_secs(seconds);
    let mut data = Vec::new();
    let mut buf = [0; 16384];
    loop {
        let status = child.try_wait()?;
        let mut drained = false;
        for _ in 0..32 {
            match reader.read(&mut buf) {
                Ok(0) => {
                    drained = true;
                    break;
                }
                Ok(n) => {
                    if data.len() < 8 * 1024 * 1024 {
                        data.extend_from_slice(&buf[..n])
                    }
                }
                Err(_) => {
                    drained = true;
                    break;
                }
            }
        }
        if let Some(status) = status {
            if drained {
                return Ok((status.code().unwrap_or(-1), data));
            }
        }
        if Instant::now() >= deadline {
            if status.is_none() {
                // The child owns a new process group, including any shell helpers.
                unsafe {
                    libc::kill(-(child.id() as i32), libc::SIGKILL);
                }
                let _ = child.wait();
            }
            return Err(io::ErrorKind::TimedOut.into());
        }
        if drained {
            std::thread::sleep(Duration::from_millis(15))
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn timeout_stops_a_stalled_command() {
        let result = run(Command::new("/bin/sleep").arg("10"), 1, true);
        assert_eq!(result.unwrap_err().kind(), io::ErrorKind::TimedOut);
    }
    #[test]
    fn capture_is_opt_in() {
        for capture in [true, false] {
            let (code, output) = run(Command::new("/bin/echo").arg("example"), 2, capture).unwrap();
            assert_eq!(code, 0);
            assert_eq!(output, if capture { &b"example\n"[..] } else { &[] });
        }
    }
}
