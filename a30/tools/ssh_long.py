#!/usr/bin/env python3
# Long-running SSH command for the test device (for tar extraction etc.).
# Requires A30_DEVICE (user@host) and A30_PASSWORD to be set in the environment.
import os
import pexpect
import sys

device = os.environ.get("A30_DEVICE")
password = os.environ.get("A30_PASSWORD")
if not device or not password:
    sys.exit("set A30_DEVICE (user@host) and A30_PASSWORD first")

cmd = sys.argv[1]
timeout = float(sys.argv[2]) if len(sys.argv) > 2 else 1800
c = pexpect.spawn(
    "ssh",
    ["-o", "StrictHostKeyChecking=no", "-o", "ConnectTimeout=15", device, cmd],
    timeout=timeout,
    encoding="utf-8",
    codec_errors="replace",
)
i = c.expect(["[Pp]assword:", pexpect.EOF])
if i == 0:
    c.sendline(password)
    c.expect(pexpect.EOF)
print(c.before, end="")
sys.exit(c.exitstatus if c.exitstatus is not None else 1)
