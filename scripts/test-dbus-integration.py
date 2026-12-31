#!/usr/bin/env python3
"""Prueba de integración D-Bus de Gravity Classic.

No usa el bus de la sesión real: debe ejecutarse bajo dbus-run-session. Cubre
watcher SNI externo, watcher propio, desaparición de un item, protocolo 1 y
conflicto del nombre org.freedesktop.Notifications.
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time

SKIP = 77

try:
    import dbus
    import dbus.service
    from dbus.mainloop.glib import DBusGMainLoop
    from gi.repository import GLib
except Exception as exc:  # pragma: no cover - depende del sistema
    print(f"SKIP: faltan módulos D-Bus/GLib: {exc}")
    sys.exit(SKIP)

WATCHER_BUS = "org.kde.StatusNotifierWatcher"
WATCHER_PATH = "/StatusNotifierWatcher"
WATCHER_IFACE = "org.kde.StatusNotifierWatcher"
ITEM_IFACE = "org.kde.StatusNotifierItem"
ITEM_PATH = "/StatusNotifierItem"
PROPS_IFACE = "org.freedesktop.DBus.Properties"


class FakeWatcher(dbus.service.Object):
    def __init__(self, bus, item_name):
        super().__init__(bus, WATCHER_PATH)
        self.item_name = item_name
        self.hosts = []
        self.items = [item_name + ITEM_PATH]

    @dbus.service.method(WATCHER_IFACE, in_signature="s", out_signature="")
    def RegisterStatusNotifierHost(self, service):
        self.hosts.append(str(service))
        self.StatusNotifierHostRegistered()

    @dbus.service.method(WATCHER_IFACE, in_signature="s", out_signature="")
    def RegisterStatusNotifierItem(self, service):
        self.items.append(str(service))
        self.StatusNotifierItemRegistered(str(service))

    @dbus.service.signal(WATCHER_IFACE, signature="")
    def StatusNotifierHostRegistered(self):
        pass

    @dbus.service.signal(WATCHER_IFACE, signature="s")
    def StatusNotifierItemRegistered(self, service):
        pass

    @dbus.service.signal(WATCHER_IFACE, signature="s")
    def StatusNotifierItemUnregistered(self, service):
        pass

    def _property(self, name):
        values = {
            "RegisteredStatusNotifierItems": dbus.Array(self.items, signature="s"),
            "IsStatusNotifierHostRegistered": dbus.Boolean(True),
            "ProtocolVersion": dbus.Int32(1),
        }
        return values.get(name)

    @dbus.service.method(PROPS_IFACE, in_signature="ss", out_signature="v")
    def Get(self, interface, name):
        value = self._property(str(name))
        if value is None:
            raise dbus.exceptions.DBusException("Propiedad desconocida",
                                                name="org.freedesktop.DBus.Error.InvalidArgs")
        return value

    @dbus.service.method(PROPS_IFACE, in_signature="s", out_signature="a{sv}")
    def GetAll(self, interface):
        return dbus.Dictionary({
            "RegisteredStatusNotifierItems": dbus.Array(self.items, signature="s"),
            "IsStatusNotifierHostRegistered": dbus.Boolean(True),
            "ProtocolVersion": dbus.Int32(1),
        }, signature="sv")


class FakeItem(dbus.service.Object):
    def __init__(self, bus):
        super().__init__(bus, ITEM_PATH)
        self.getall_calls = 0
        self.activations = 0

    @dbus.service.method(ITEM_IFACE, in_signature="ii", out_signature="")
    def Activate(self, x, y):
        self.activations += 1

    @dbus.service.method(ITEM_IFACE, in_signature="ii", out_signature="")
    def ContextMenu(self, x, y):
        pass

    @dbus.service.method(ITEM_IFACE, in_signature="is", out_signature="")
    def Scroll(self, delta, orientation):
        pass

    @dbus.service.method(PROPS_IFACE, in_signature="ss", out_signature="v")
    def Get(self, interface, name):
        values = {
            "Title": dbus.String("Item de prueba", variant_level=1),
            "Status": dbus.String("Active", variant_level=1),
            "IconName": dbus.String("applications-system", variant_level=1),
            "Menu": dbus.ObjectPath("/MenuBar", variant_level=1),
            "ItemIsMenu": dbus.Boolean(False, variant_level=1),
        }
        if str(name) not in values:
            raise dbus.exceptions.DBusException("Propiedad desconocida",
                                                name="org.freedesktop.DBus.Error.InvalidArgs")
        return values[str(name)]

    @dbus.service.method(PROPS_IFACE, in_signature="s", out_signature="a{sv}")
    def GetAll(self, interface):
        self.getall_calls += 1
        return dbus.Dictionary({
            "Title": dbus.String("Item de prueba"),
            "Status": dbus.String("Active"),
            "IconName": dbus.String("applications-system"),
            "Menu": dbus.ObjectPath("/MenuBar"),
            "ItemIsMenu": dbus.Boolean(False),
        }, signature="sv")


def wait_until(predicate, timeout=4.0, interval=0.05):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        try:
            if predicate():
                return True
        except Exception:
            pass
        time.sleep(interval)
    return False


def child_env(base, runtime):
    env = os.environ.copy()
    env.update({
        "HOME": os.path.join(base, "home"),
        "XDG_CONFIG_HOME": os.path.join(base, "config"),
        "XDG_CACHE_HOME": os.path.join(base, "cache"),
        "XDG_RUNTIME_DIR": runtime,
        "QT_QPA_PLATFORM": "offscreen",
    })
    return env


def name_owner(bus, name):
    try:
        return str(bus.get_name_owner(name))
    except dbus.exceptions.DBusException:
        return ""


def property_value(bus, service, path, interface, name):
    proxy = dbus.Interface(bus.get_object(service, path), PROPS_IFACE)
    return proxy.Get(interface, name)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--panel", required=True)
    parser.add_argument("--notifications", required=True)
    args = parser.parse_args()

    DBusGMainLoop(set_as_default=True)
    loop = GLib.MainLoop()
    threading.Thread(target=loop.run, daemon=True).start()
    bus = dbus.SessionBus()
    cache_root = os.environ.get("XDG_CACHE_HOME") or os.path.join(
        os.path.expanduser("~"), ".cache")
    os.makedirs(cache_root, exist_ok=True)
    base = tempfile.mkdtemp(prefix="gravity-classic-dbus-", dir=cache_root)
    runtime = os.path.join(base, "runtime")
    os.makedirs(runtime, mode=0o700)
    for name in ("home", "config", "cache"):
        os.makedirs(os.path.join(base, name))
    env = child_env(base, runtime)
    failures = []
    processes = []

    try:
        # ------------------------------------------------------------------
        # 1. Watcher externo: el panel debe registrarse como host y leer un
        #    item real publicado por el watcher.
        # ------------------------------------------------------------------
        watcher_name = dbus.service.BusName(WATCHER_BUS, bus, do_not_queue=True)
        item_name = dbus.service.BusName("com.example.GravityFakeItem", bus,
                                         do_not_queue=True)
        watcher = FakeWatcher(bus, "com.example.GravityFakeItem")
        item = FakeItem(bus)

        panel = subprocess.Popen([args.panel], env=env,
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        processes.append(panel)
        if not wait_until(lambda: watcher.hosts, 6.0):
            failures.append("el panel no llamó a RegisterStatusNotifierHost")
        if not wait_until(lambda: item.getall_calls > 0, 6.0):
            failures.append("el panel no consultó GetAll del item externo")
        if not name_owner(bus, "org.gravityclassic.StatusNotifierHost"):
            failures.append("el panel no registró su nombre de host SNI")

        panel.terminate()
        panel.wait(timeout=5)
        processes.remove(panel)
        del item_name
        del watcher_name

        # ------------------------------------------------------------------
        # 2. Sin watcher externo el panel crea el watcher estándar, anuncia
        #    protocolo 1 y descubre items que solo publican una ruta.
        # ------------------------------------------------------------------
        panel = subprocess.Popen([args.panel], env=env,
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        processes.append(panel)
        if not wait_until(lambda: name_owner(bus, WATCHER_BUS), 6.0):
            failures.append("el panel no creó el watcher SNI propio")
        else:
            owner = name_owner(bus, WATCHER_BUS)
            if wait_until(lambda: property_value(bus, WATCHER_BUS, WATCHER_PATH,
                                                 WATCHER_IFACE, "ProtocolVersion"), 3.0):
                version = int(property_value(bus, WATCHER_BUS, WATCHER_PATH,
                                             WATCHER_IFACE, "ProtocolVersion"))
                if version != 1:
                    failures.append(f"ProtocolVersion={version}, se esperaba 1")
            else:
                failures.append("el watcher propio no expone ProtocolVersion")

            # Item con nombre de servicio y ruta explícita. Se reutiliza el
            # objeto ya exportado en /StatusNotifierItem.
            item.getall_calls = 0
            item2_name = dbus.service.BusName("com.example.GravityFakeItem2", bus,
                                              do_not_queue=True)
            watcher_proxy = dbus.Interface(
                bus.get_object(WATCHER_BUS, WATCHER_PATH), WATCHER_IFACE)
            watcher_proxy.RegisterStatusNotifierItem("com.example.GravityFakeItem2")
            if not wait_until(lambda: item.getall_calls > 0, 5.0):
                failures.append("el watcher propio no consultó el item registrado")
            registered = property_value(bus, WATCHER_BUS, WATCHER_PATH,
                                        WATCHER_IFACE, "RegisteredStatusNotifierItems")
            if not any(str(x).startswith("com.example.GravityFakeItem2")
                       for x in registered):
                failures.append("el item no aparece en RegisteredStatusNotifierItems")
            # Al desaparecer el servicio, el panel debe retirar el item.
            del item2_name
            if not wait_until(lambda: not any(
                    str(x).startswith("com.example.GravityFakeItem2")
                    for x in property_value(bus, WATCHER_BUS, WATCHER_PATH,
                                            WATCHER_IFACE,
                                            "RegisteredStatusNotifierItems")), 5.0):
                failures.append("el item desaparecido sigue registrado")

        # ------------------------------------------------------------------
        # 3. Conflicto de notificaciones: no se roba el nombre estándar.
        # ------------------------------------------------------------------
        standard = dbus.service.BusName("org.freedesktop.Notifications", bus,
                                        do_not_queue=True)
        notifier = subprocess.Popen([args.notifications], env=env,
                                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        processes.append(notifier)
        if not wait_until(lambda: name_owner(bus, "org.gravityclassic.Notifications"), 4.0):
            failures.append("el demonio no publicó org.gravityclassic.Notifications")
        standard_owner = name_owner(bus, "org.freedesktop.Notifications")
        if not standard_owner or not standard_owner.startswith(":"):
            failures.append("el nombre estándar no quedó en el servicio ajeno")
        # Un segundo demonio no debe apropiarse de la interfaz propia.
        second = subprocess.Popen([args.notifications], env=env,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            second.wait(timeout=4)
        except subprocess.TimeoutExpired:
            failures.append("el segundo demonio de notificaciones no terminó")
            second.terminate()
        if notifier.poll() is not None:
            failures.append("el primer demonio terminó al arrancar el segundo")
        del standard
    finally:
        loop.quit()
        for process in processes:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()
        shutil.rmtree(base, ignore_errors=True)

    if failures:
        for failure in failures:
            print("FAIL:", failure)
        return 1
    print("PASS: SNI externo/propio, desaparición de items y conflicto de notificaciones.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
