import pathlib
import subprocess
import sys
import tempfile

exe = pathlib.Path(sys.argv[1]).resolve()
# Each round races eight writers to publish the same keys into an empty cache;
# every writer rereads each key while the others are still publishing it.
failures = []
for round_index in range(2):
    with tempfile.TemporaryDirectory(prefix="prism-generated-concurrent-") as cache:
        processes = []
        try:
            for _ in range(8):
                processes.append(subprocess.Popen([str(exe), "--writer", cache],
                                                  stdout=subprocess.PIPE,
                                                  stderr=subprocess.PIPE, text=True))
            for process in processes:
                try:
                    stdout, stderr = process.communicate(timeout=60)
                except subprocess.TimeoutExpired:
                    process.kill()
                    stdout, stderr = process.communicate()
                    failures.append(f"round {round_index}: timeout\n{stdout}{stderr}")
                    continue
                if process.returncode:
                    failures.append(f"round {round_index}: exit={process.returncode}\n"
                                    f"{stdout}{stderr}")
        finally:
            for process in processes:
                if process.poll() is None:
                    process.kill()
                    process.wait()
if failures:
    raise RuntimeError("concurrent process publication failed:\n" +
                       "\n".join(failures))
