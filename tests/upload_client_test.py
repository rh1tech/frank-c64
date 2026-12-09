"""Serial upload client protocol failures, without a physical board."""
import importlib.util
import io
from pathlib import Path
import tempfile
import unittest
from contextlib import redirect_stdout

spec = importlib.util.spec_from_file_location("upload", Path(__file__).parents[1] / "tools/upload.py")
client = importlib.util.module_from_spec(spec)
spec.loader.exec_module(client)


class Port:
    def __init__(self, replies):
        self.replies = iter(replies)
        self.writes = []

    def reset_input_buffer(self):
        pass

    def write(self, data):
        self.writes.append(data)
        return len(data)

    def readline(self):
        return next(self.replies).encode() + b"\n"


class UploadTest(unittest.TestCase):
    def setUp(self):
        self.file = tempfile.NamedTemporaryFile()
        self.file.write(bytes(513))
        self.file.flush()
        self.addCleanup(self.file.close)

    def test_complete(self):
        port = Port(["[prof] unrelated", "UPLOAD READY 512", "UPLOAD ACK 512",
                     "UPLOAD ACK 513", "UPLOAD DONE 513 8c6ebcf6"])
        with redirect_stdout(io.StringIO()):
            client.upload(port, self.file.name, "/c64/test file.d64")
        self.assertEqual(port.writes[0], b"~C upload 513 8c6ebcf6 /c64/test file.d64~")
        self.assertEqual(port.writes[1:], [bytes(512), bytes(1)])

    def test_device_failure(self):
        port = Port(["UPLOAD ERROR destination exists"])
        with self.assertRaisesRegex(RuntimeError, "destination exists"):
            client.upload(port, self.file.name, "/c64/test")
        self.assertEqual(len(port.writes), 1)

    def test_bad_ack(self):
        port = Port(["UPLOAD READY 512", "UPLOAD ACK 511"])
        with self.assertRaisesRegex(ValueError, "acknowledgement"):
            client.upload(port, self.file.name, "/c64/test")
        self.assertEqual(len(port.writes), 2)

    def test_bad_verification(self):
        port = Port(["UPLOAD READY 512", "UPLOAD ACK 512", "UPLOAD ACK 513",
                     "UPLOAD DONE 513 00000000"])
        with self.assertRaisesRegex(ValueError, "verification"):
            client.upload(port, self.file.name, "/c64/test")

    def test_reject_command_injection(self):
        for path in ["relative", "/c64/test~C reset~", "/c64/test\n", "/c64/tést"]:
            port = Port([])
            with self.assertRaises(ValueError):
                client.upload(port, self.file.name, path)
            self.assertEqual(port.writes, [])


if __name__ == "__main__":
    unittest.main()
