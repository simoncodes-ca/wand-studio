# Wand Studio and USB recovery

Wand Studio uses the computer's USB connection to receive live telemetry from the C6. The dashboard shows the projected motion trace, four grip inputs, and recent results. The searchable spellbook has 74 entries and 65 gesture illustrations. [Spellbook sources](../spell-guide-sources.md)

## Start Studio

Run these commands from the project root. The browser dashboard listens on [port 8765](http://127.0.0.1:8765/) on the same computer.

**Linux / macOS:**

```sh
python3 -m venv .venv
.venv/bin/pip install -r web/requirements.txt
./start.sh
```

**Windows 11:**

```powershell
py -m venv .venv
.venv\Scripts\pip install -r web\requirements.txt
.\start.bat
```

The launcher uses the private Home Assistant URL file when it exists and you provide no arguments. For a practice session without TV control, use the command in the [Protego guide](home-assistant-protego.md#practice-without-tv-control).

## Diagnose a stopped trace

| What Studio shows | What to check |
| --- | --- |
| C6 USB disconnected | Check the cable, serial device path (`/dev/ttyACM*` or `COM*`), and serial permissions. Close any other program using the port. |
| Waiting for C6 telemetry | Studio can open the port but has received no usable telemetry recently. Check the serial connection and firmware. |
| C6 scanning for wand | Wake the charged wand by lifting it out of its powered box. Keep it near the C6. |
| C6 and wand connected | Check that all four grip indicators light during the hold and clear when you release. |

In the observed stall, Linux still detected the board and the browser still reached Studio. Reopening USB serial restored telemetry, and new casts reached the dashboard. Studio now reopens the port after 40 seconds without telemetry. Recent casts are kept in memory for the current server session. [Studio server](../web/server.py)
