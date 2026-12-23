#!/usr/bin/env python3
"""UV Studio Wi-Fi <-> Serial Bridge pour Wii U GamePad (uv_studio.wup) & Quansheng UV-K1 / UV-K5 V3.

Relie le port serie du Quansheng (USB-C data ou cable Kenwood K1 USB) au GamePad Wii U en Wi-Fi :
  - Serveur TCP brut sur le port 38400 (configurable avec --tcp-port)
  - Repondeur UDP d'auto-decouverte LAN sur le port 38401 (bouton [Auto-Detecter] sur le GamePad)
  - Reconnexion serie A CHAUD sans couper le GamePad lors d'un reboot / flash firmware (USB-C CDC
    Bootloader -> F4HWN VCP VID 0x36B7 / PID 0xFFFF ou redemarrage radio).

Usage :
  python uv_bridge.py                      # Auto-detecte le port COM (38400 bauds)
  python uv_bridge.py --port COM5          # Force le port COM5
  python uv_bridge.py --baud 115200        # Change le debit serie
"""
import argparse
import socket
import sys
import threading
import time

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    print("Erreur : pyserial n'est pas installe. Installez-le avec : pip install pyserial")
    sys.exit(1)

DISCOVERY_PORT = 38401
DEFAULT_TCP_PORT = 38400
DEFAULT_BAUD = 38400
F4HWN_VCP_VID = 0x36B7
F4HWN_VCP_PID = 0xFFFF


def get_local_ip() -> str:
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except Exception:
        return "127.0.0.1"


def find_radio_port(preferred: str = "") -> str | None:
    ports = list(serial.tools.list_ports.comports())
    if not ports:
        return None
    if preferred:
        for p in ports:
            if p.device.upper() == preferred.upper():
                return p.device
    # 1. Prioritize F4HWN USB-C VCP (VID 0x36B7, PID 0xFFFF)
    for p in ports:
        if p.vid == F4HWN_VCP_VID and p.pid == F4HWN_VCP_PID:
            return p.device
    # 2. Common Quansheng USB-C / CH340 / CP210x / FTDI / Prolific adapters
    keywords = ("usb", "ch340", "cp210", "ftdi", "prolific", "serial", "cdc", "py32", "quansheng", "uart")
    for p in ports:
        desc = f"{p.description} {p.manufacturer or ''} {p.hwid or ''}".lower()
        if any(k in desc for k in keywords):
            return p.device
    return ports[0].device


def discovery_worker(tcp_port: int, label_fn, stop_evt: threading.Event):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        sock.bind(("", DISCOVERY_PORT))
    except OSError as e:
        print(f"[UDP] Impossible d'ecouter sur {DISCOVERY_PORT}: {e}")
        return
    sock.settimeout(0.5)
    while not stop_evt.is_set():
        try:
            data, addr = sock.recvfrom(128)
        except socket.timeout:
            continue
        except OSError:
            break
        if data.strip().startswith(b"UVSTUDIO_DISCOVER"):
            lbl = label_fn()
            reply = f"UVBRIDGE:{tcp_port}:{lbl}".encode("ascii", errors="ignore")
            try:
                sock.sendto(reply, addr)
                print(f"[UDP] GamePad detecte ({addr[0]}) -> reponse envoyee ({lbl})")
            except OSError:
                pass
    sock.close()


def bridge_client(conn: socket.socket, addr, fixed_port: str, baud: int):
    conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    conn.settimeout(0.05)
    print(f"[TCP] GamePad connecte depuis {addr[0]}:{addr[1]}")

    stop_local = threading.Event()
    ser_lock = threading.Lock()
    state = {"ser": None, "port": None, "warned": False}

    def close_ser():
        with ser_lock:
            s = state["ser"]
            state["ser"] = None
            if s is not None:
                try:
                    s.close()
                except Exception:
                    pass

    def ensure_ser():
        with ser_lock:
            if state["ser"] is not None:
                return state["ser"]
        target = find_radio_port(fixed_port)
        if not target:
            if not state["warned"]:
                print("[SER] Radio deconnectee / en cours de redemarrage (attente port COM)...")
                state["warned"] = True
            return None
        try:
            s = serial.Serial(
                target,
                baudrate=baud,
                bytesize=8,
                parity="N",
                stopbits=1,
                timeout=0.005,
                write_timeout=0.5,
            )
            try:
                s.dtr = True
            except Exception:
                pass
            with ser_lock:
                state["ser"] = s
                state["port"] = target
                state["warned"] = False
            print(f"[SER] Pont actif : {target} ({baud} 8N1) <-> GamePad {addr[0]}")
            return s
        except Exception:
            if not state["warned"]:
                print(f"[SER] Port {target} occupe ou en re-enumeration — nouvelle tentative...")
                state["warned"] = True
            return None

    # Open serial immediately if available (otherwise hot-reconnect loop picks it up)
    ensure_ser()

    def ser_to_tcp():
        while not stop_local.is_set():
            s = ensure_ser()
            if s is None:
                time.sleep(0.25)
                continue
            try:
                n = s.in_waiting
                data = s.read(n if n > 0 else 1)
            except Exception:
                # Radio rebooted (e.g. bootloader -> F4HWN v8 VCP): keep TCP alive and reopen serial!
                print("[SER] Redemarrage radio detecte — maintien Wi-Fi GamePad et reconnexion COM...")
                close_ser()
                time.sleep(0.35)
                continue
            if data:
                try:
                    conn.sendall(data)
                except OSError:
                    stop_local.set()
                    break

    t = threading.Thread(target=ser_to_tcp, daemon=True)
    t.start()

    try:
        while not stop_local.is_set():
            try:
                data = conn.recv(4096)
                if not data:
                    break
            except socket.timeout:
                continue
            except OSError:
                break

            with ser_lock:
                s = state["ser"]
            if s is not None:
                try:
                    s.write(data)
                except Exception:
                    print("[SER] Port serie perdu en ecriture — reconnexion COM en cours...")
                    close_ser()
    finally:
        stop_local.set()
        close_ser()
        try:
            conn.close()
        except Exception:
            pass
        print(f"[TCP] GamePad deconnecte ({addr[0]})")


def main():
    ap = argparse.ArgumentParser(description="Pont Wi-Fi <-> Serie pour UV Studio (Wii U GamePad)")
    ap.add_argument("--port", default="", help="Port serie (ex: COM5 ou /dev/ttyUSB0). Auto si omis.")
    ap.add_argument("--baud", type=int, default=DEFAULT_BAUD, help="Debit serie (defaut: 38400)")
    ap.add_argument("--tcp-port", type=int, default=DEFAULT_TCP_PORT, help="Port TCP (defaut: 38400)")
    args = ap.parse_args()

    initial_port = find_radio_port(args.port)
    local_ip = get_local_ip()

    def current_label() -> str:
        p = find_radio_port(args.port) or "AUTO"
        return f"PC {p} ({args.baud})"

    print("============================================================")
    print("  UV Studio Bridge v1.2 — Wii U GamePad <-> Quansheng UV-K1")
    print("============================================================")
    print(f"  IP locale PC   : {local_ip}")
    print(f"  Port TCP       : {args.tcp_port}")
    print(f"  Auto-LAN UDP   : {DISCOVERY_PORT}")
    print(f"  Port Serie     : {initial_port or '(attente branchement UV-K1)'} @ {args.baud} 8N1")
    print("  Hot-Reconnect  : ACTIF (garde le GamePad connecte au reboot)")
    print("------------------------------------------------------------")
    print("  Sur le GamePad : UV Studio -> Onglet [Connexion]")
    print("  -> [Auto-Detecter] puis [Connecter Maintenant]")
    print("============================================================")

    stop_evt = threading.Event()
    disc = threading.Thread(target=discovery_worker, args=(args.tcp_port, current_label, stop_evt), daemon=True)
    disc.start()

    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("0.0.0.0", args.tcp_port))
    srv.listen(1)
    srv.settimeout(0.5)

    try:
        while True:
            try:
                conn, addr = srv.accept()
            except socket.timeout:
                continue
            bridge_client(conn, addr, args.port, args.baud)
    except KeyboardInterrupt:
        print("\nArret du pont UV Studio.")
    finally:
        stop_evt.set()
        srv.close()


if __name__ == "__main__":
    main()
