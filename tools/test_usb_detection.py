"""Test Studio USB selection and reconnect with simulated serial ports."""

from contextlib import redirect_stdout
from errno import EACCES
from io import StringIO
from threading import Event
from types import SimpleNamespace
import unittest
from unittest.mock import MagicMock, patch

from web import server


def usb_port(device, vid=0x303A, pid=0x1001):
    return SimpleNamespace(device=device, vid=vid, pid=pid)


class UsbDetectionTests(unittest.TestCase):
    def test_waits_for_board_and_rediscovers_changed_path(self):
        stop = Event()
        first = MagicMock()
        first.__enter__.return_value = first
        first.read_until.side_effect = [b"MCW\tstatus\tscanning\n", OSError("Disconnected")]
        second = MagicMock()
        second.__enter__.return_value = second

        def finish(**kwargs):
            stop.set()
            return b"MCW\tstatus\tconnected\n"

        second.read_until.side_effect = finish
        unrelated = usb_port("/dev/ttyUSB0", 0x10C4, 0xEA60)
        with (
            patch.object(server.list_ports, "comports", side_effect=[
                [unrelated], [unrelated, usb_port("/dev/ttyACM0")],
                [unrelated, usb_port("/dev/ttyACM1")],
            ]) as scan,
            patch.object(server.serial, "Serial", side_effect=[first, second]),
            patch.object(stop, "wait"),
            redirect_stdout(StringIO()) as log,
        ):
            server.read_serial(None, server.StudioState(), stop)

        self.assertEqual(scan.call_count, 3)
        self.assertEqual((first.port, second.port), ("/dev/ttyACM0", "/dev/ttyACM1"))
        self.assertIn("Waiting for an Espressif USB serial device.", log.getvalue())
        self.assertIn("Receiving C6 telemetry on /dev/ttyACM1.", log.getvalue())

    def test_multiple_matches_require_explicit_selection(self):
        stop = Event()
        candidates = [usb_port("/dev/ttyACM1"), usb_port("/dev/ttyACM0")]
        with (
            patch.object(server.list_ports, "comports", return_value=candidates),
            patch.object(server.serial, "Serial") as serial,
            patch.object(stop, "wait", side_effect=lambda _: stop.set()),
            redirect_stdout(StringIO()) as log,
        ):
            server.read_serial(None, server.StudioState(), stop)

        serial.assert_not_called()
        self.assertIn("/dev/ttyACM0, /dev/ttyACM1", log.getvalue())
        self.assertIn("--device", log.getvalue())

    def test_explicit_device_bypasses_detection_and_reports_permission_error(self):
        stop = Event()
        board = MagicMock()
        board.__enter__.side_effect = OSError(EACCES, "Permission denied")
        path = "/dev/serial/by-id/chosen"
        with (
            patch.object(server.list_ports, "comports") as scan,
            patch.object(server.serial, "Serial", return_value=board),
            patch.object(stop, "wait", side_effect=lambda _: stop.set()),
            redirect_stdout(StringIO()) as log,
        ):
            server.read_serial(path, server.StudioState(), stop)

        scan.assert_not_called()
        self.assertEqual(board.port, path)
        self.assertIn(f"Permission denied for {path}", log.getvalue())

    def test_detects_windows_com_port_by_vid_pid(self):
        candidates = [usb_port("COM1", 0x10C4, 0xEA60), usb_port("COM4")]
        with patch.object(server.list_ports, "comports", return_value=candidates):
            self.assertEqual(server.find_c6_ports(), ["COM4"])
