#!/usr/bin/env python3
"""Prueba de integración del socket local del menú.

Arranca ``gravity-classic-menu --daemon --windowed`` con un HOME, un
XDG_CONFIG_HOME y un TMPDIR privados, habla el protocolo real por el socket
``gravity-classic-menu-<uid>`` y comprueba visibilidad, ocultación y salida.
No necesita un compositor Wayland: usa QT_QPA_PLATFORM=offscreen.
"""
import argparse
import os
import pathlib
import shutil
import socket
import subprocess
import sys
import tempfile
import time


def connect(path, timeout=2.0):
    client = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    client.settimeout(timeout)
    client.connect(str(path))
    return client


def command(path, text, timeout=2.0):
    client = connect(path, timeout)
    try:
        client.sendall(text.encode("utf-8") + b"\n")
        data = b""
        while True:
            try:
                chunk = client.recv(4096)
            except socket.timeout:
                break
            if not chunk:
                break
            data += chunk
    finally:
        client.close()
    return data.decode("utf-8", "replace").strip()


def wait_for(predicate, timeout=3.0, interval=0.05):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if predicate():
            return True
        time.sleep(interval)
    return False


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--menu", required=True, help="ruta a gravity-classic-menu")
    args = parser.parse_args()

    if not os.access(args.menu, os.X_OK):
        print(f"FAIL: no se puede ejecutar {args.menu}", file=sys.stderr)
        return 1

    # Los sockets Unix limitan la ruta completa a ~108 bytes. Si la caché del
    # usuario está en una ruta larga (por ejemplo, un directorio de proyecto
    # con espacios), el socket no cabe y QLocalServer falla con "Name error".
    # En ese caso se usa una base corta solo para los temporales de la prueba.
    cache_root = os.environ.get("XDG_CACHE_HOME") or tempfile.gettempdir()
    base = tempfile.mkdtemp(prefix="gravity-classic-menu-", dir=cache_root)
    socket_name = f"gravity-classic-menu-{os.getuid()}"
    if len(os.path.join(base, "tmp", socket_name)) > 100:
        shutil.rmtree(base, ignore_errors=True)
        short_root = "/tmp" if os.access("/tmp", os.W_OK) else "/run"
        base = tempfile.mkdtemp(prefix="gc-menu-", dir=short_root)
    home = os.path.join(base, "home")
    config = os.path.join(base, "config")
    runtime = os.path.join(base, "runtime")
    tmp = os.path.join(base, "tmp")
    for directory in (home, config, runtime, tmp):
        os.makedirs(directory, exist_ok=True)
    os.chmod(runtime, 0o700)

    env = os.environ.copy()
    env.update({
        "HOME": home,
        "XDG_CONFIG_HOME": config,
        "XDG_RUNTIME_DIR": runtime,
        "TMPDIR": tmp,
        "QT_QPA_PLATFORM": "offscreen",
    })
    env.pop("WAYLAND_DISPLAY", None)
    env.pop("DISPLAY", None)

    process = subprocess.Popen(
        [args.menu, "--daemon", "--windowed"],
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    socket_path = pathlib.Path(tmp) / f"gravity-classic-menu-{os.getuid()}"
    failures = []

    try:
        if not wait_for(socket_path.exists, timeout=8.0):
            failures.append("el menú no creó el socket local")
        else:
            version = command(socket_path, "version")
            if not version:
                failures.append("el comando version no respondió")

            if command(socket_path, "visible") != "hidden":
                failures.append("el demonio no arrancó oculto")

            if command(socket_path, "show") != "ok":
                failures.append("show no respondió ok")
            if not wait_for(lambda: command(socket_path, "visible") == "visible"):
                failures.append("show no dejó el menú visible")

            if command(socket_path, "hide") != "ok":
                failures.append("hide no respondió ok")
            if not wait_for(lambda: command(socket_path, "visible") == "hidden"):
                failures.append("hide no ocultó el menú")

            if command(socket_path, "toggle") != "ok":
                failures.append("toggle no respondió ok")
            if not wait_for(lambda: command(socket_path, "visible") == "visible"):
                failures.append("toggle no abrió el menú")
            if command(socket_path, "toggle") != "ok":
                failures.append("el segundo toggle no respondió ok")
            if not wait_for(lambda: command(socket_path, "visible") == "hidden"):
                failures.append("el segundo toggle no cerró el menú")

            command(socket_path, "quit")
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                failures.append("quit no terminó el demonio")
        if process.poll() is not None and process.returncode not in (0, None):
            failures.append(f"el menú terminó con código {process.returncode}")
    finally:
        if process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=3)
        output = process.stdout.read() if process.stdout else ""
        if output and failures:
            print("--- salida del menú ---")
            print(output.rstrip())
        shutil.rmtree(base, ignore_errors=True)

    if failures:
        for failure in failures:
            print(f"FAIL: {failure}", file=sys.stderr)
        return 1
    print("PASS: socket del menú, show/hide/toggle/visible y quit.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
