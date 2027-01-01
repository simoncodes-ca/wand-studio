"""Test Home Assistant webhook forwarding for matched C6 spells."""

from contextlib import redirect_stdout
from io import StringIO
import json
from threading import Event
import unittest
from unittest.mock import MagicMock, patch

from web import server


class HomeAssistantWebhookTests(unittest.TestCase):
    def test_validates_webhook_url(self):
        hook = server.HomeAssistantWebhook("http://127.0.0.1:8123/api/webhook/abc123")
        self.assertEqual(hook.url.hostname, "127.0.0.1")
        self.assertEqual(hook.port, 8123)

        for bad in [
            "ftp://127.0.0.1:8123/api/webhook/abc",
            "http://127.0.0.1:8123/api/states",
            "http://127.0.0.1:8123/api/webhook/",
            "http://127.0.0.1:8123/api/webhook/abc?foo=1",
            "http://user:pass@127.0.0.1:8123/api/webhook/abc",
        ]:
            with self.assertRaises(ValueError):
                server.HomeAssistantWebhook(bad)

    def test_sends_spell_payload_for_any_matched_spell(self):
        hook = server.HomeAssistantWebhook("http://127.0.0.1:8123/api/webhook/test-id")
        response = MagicMock(status=200)
        response.__enter__.return_value = response
        connection = MagicMock()
        connection.getresponse.return_value = response

        for spell in ("Lumos", "Protego", "Bombarda"):
            connection.reset_mock()
            with (
                patch.object(server, "HTTPConnection", return_value=connection),
                redirect_stdout(StringIO()) as log,
            ):
                hook.send(spell)

            connection.request.assert_called_once_with(
                "POST",
                "/api/webhook/test-id",
                json.dumps({"spell": spell, "source": "c6"}, separators=(",", ":")).encode("utf-8"),
                {"Content-Type": "application/json"},
            )
            self.assertIn(f"Home Assistant webhook ({spell}) returned HTTP 200.", log.getvalue())

    def test_enqueue_ignores_empty_and_drops_when_queue_full(self):
        hook = server.HomeAssistantWebhook("http://127.0.0.1:8123/api/webhook/test-id")
        hook.enqueue(None)
        hook.enqueue("")
        self.assertTrue(hook.pending.empty())

        for spell in ("Lumos", "Protego", "Bombarda", "Lumos"):
            hook.enqueue(spell)
        with redirect_stdout(StringIO()) as log:
            hook.enqueue("Alohomora")

        self.assertIn("Cast Alohomora skipped.", log.getvalue())

    def test_read_serial_enqueues_multiple_baseline_spells(self):
        stop = Event()
        lines = iter([
            b"MCW\tstart\n",
            b"MCW\tmatch\tLumos\t1900\n",
            b"MCW\tend\t24\n",
            b"MCW\tstart\n",
            b"MCW\tmatch\tBombarda\t1850\n",
            b"MCW\tend\t32\n",
            b"MCW\tstart\n",
            b"MCW\tmatch\tProtego\t1950\n",
            b"MCW\tend\t18\n",
        ])
        board = MagicMock()
        board.__enter__.return_value = board

        def next_line(**kwargs):
            try:
                return next(lines)
            except StopIteration:
                stop.set()
                return b""

        board.read_until.side_effect = next_line
        webhook = MagicMock()

        with (
            patch.object(server.serial, "Serial", return_value=board),
            patch.object(stop, "wait"),
            redirect_stdout(StringIO()),
        ):
            server.read_serial("/dev/ttyACM0", server.StudioState(), stop, webhook=webhook)

        self.assertEqual(
            [call.args[0] for call in webhook.enqueue.call_args_list],
            ["Lumos", "Bombarda", "Protego"],
        )


if __name__ == "__main__":
    unittest.main()
