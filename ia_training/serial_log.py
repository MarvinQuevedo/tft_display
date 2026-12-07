"""Captura el Serial del ESP32 a runs/esp32_<fecha>.log (y lo muestra)."""
import argparse, os, time, datetime
import serial
import config as C

ap = argparse.ArgumentParser()
ap.add_argument("--port", default="/dev/cu.usbserial-0001")
ap.add_argument("--baud", type=int, default=115200)
ap.add_argument("--seconds", type=int, default=60)
ap.add_argument("--reset", action="store_true", help="resetea con DTR/RTS al abrir")
a = ap.parse_args()
os.makedirs(C.RUNS_DIR, exist_ok=True)
path = os.path.join(C.RUNS_DIR, "esp32_%s.log" % datetime.datetime.now().strftime("%Y%m%d_%H%M%S"))
s = serial.Serial(a.port, a.baud, timeout=0.5)
if a.reset:
    s.dtr = False; s.rts = True; time.sleep(0.1); s.rts = False
t_end = time.time() + a.seconds
with open(path, "wb") as f:
    while time.time() < t_end:
        d = s.read(4096)
        if d:
            f.write(d); f.flush()
            os.write(1, d)
print("\n--> %s" % path)
