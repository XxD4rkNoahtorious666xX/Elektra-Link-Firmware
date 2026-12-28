"""Lokale integrasjonstester. Kjør: python -m unittest -v test_elink"""
import json
import socket
import threading
import time
import unittest

from elink import ELink


def free_port(kind):
    with socket.socket(socket.AF_INET, kind) as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def wait_for(condition, timeout=6):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if condition():
            return True
        time.sleep(0.025)
    return bool(condition())


def new_link(name, udp_port, **kwargs):
    defaults = dict(
        network_broadcast_ip="127.255.255.255",
        connect_port=free_port(socket.SOCK_STREAM),
        search_port=udp_port,
        broadcast_interval=0.15,
        heartbeat_interval=0.25,
        heartbeat_timeout=0.85,
        handshake_timeout=1.2,
    )
    defaults.update(kwargs)
    return ELink(name, **defaults)


class ELinkTest(unittest.TestCase):
    def test_discovery_send_and_reconnect(self):
        udp_port = free_port(socket.SOCK_DGRAM)
        a = new_link("Noah", udp_port)
        b = new_link("Lars", udp_port)
        a.add_connection("Lars")

        try:
            b.start()
            a.start()
            self.assertTrue(wait_for(lambda: a.is_connected("Lars") and b.is_connected("Noah")))
            self.assertTrue(a.send("Lars", {"command": "on", "pin": 23}))
            self.assertEqual(b.receive(timeout=2), ("Noah", {"command": "on", "pin": 23}))
            self.assertTrue(b.send("Noah", {"status": "på"}))
            self.assertEqual(a.receive(timeout=2), ("Lars", {"status": "på"}))

            # Gjensidig heartbeat holder en inaktiv forbindelse åpen.
            time.sleep(1.4)
            self.assertEqual(a.get_connections(), ["Lars"])
            self.assertEqual(b.get_connections(), ["Noah"])
            self.assertIsNone(a.receive(timeout=0.1))

            # Frakobling og ny discovery gir automatisk gjenoppkobling.
            b.stop()
            self.assertTrue(wait_for(lambda: not a.is_connected("Lars")))
            b.start()
            self.assertTrue(wait_for(lambda: a.is_connected("Lars") and b.is_connected("Noah")))
            self.assertTrue(a.send("Lars", {"after": "restart"}))
            self.assertEqual(b.receive(timeout=2), ("Noah", {"after": "restart"}))

            self.assertTrue(a.disconnect("Lars"))
            self.assertTrue(wait_for(lambda: not b.is_connected("Noah")))
            self.assertEqual(a.get_wanted_connections(), [])
            self.assertFalse(a.send("Lars", {"x": 1}))
        finally:
            a.stop()
            b.stop()
        self.assertFalse(a.running)

    def test_both_want_connection(self):
        udp_port = free_port(socket.SOCK_DGRAM)
        a = new_link("Alpha", udp_port)
        b = new_link("Beta", udp_port)
        a.add_connection("Beta")
        b.add_connection("Alpha")

        try:
            a.start()
            b.start()
            self.assertTrue(wait_for(lambda: a.is_connected("Beta") and b.is_connected("Alpha")))
            time.sleep(1.1)
            self.assertEqual(a.get_connections(), ["Beta"])
            self.assertEqual(b.get_connections(), ["Alpha"])
            self.assertTrue(a.send("Beta", {"test": 1}))
            self.assertEqual(b.receive(timeout=2), ("Alpha", {"test": 1}))
            self.assertTrue(b.send("Alpha", {"test": 2}))
            self.assertEqual(a.receive(timeout=2), ("Beta", {"test": 2}))
        finally:
            a.stop()
            b.stop()

    def test_tcp_heartbeat_ignores_broadcast(self):
        udp_port = free_port(socket.SOCK_DGRAM)
        tcp_port = free_port(socket.SOCK_STREAM)
        link = new_link("Server", udp_port, connect_port=tcp_port)
        raw = socket.socket()
        udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        advertising = threading.Event()
        advertising.set()
        packet = json.dumps({
            "protocol": "ELink", "version": 1, "type": "discovery",
            "id": "Fake", "port": 45454,
        }).encode()

        def broadcast_without_pong():
            while advertising.is_set():
                udp.sendto(packet, ("127.0.0.1", udp_port))
                time.sleep(0.08)

        thread = None
        try:
            link.start()
            raw.connect(("127.0.0.1", tcp_port))
            raw.sendall(b'{"protocol":"ELink","version":1,"type":"handshake","id":"Fake"}\n')
            self.assertTrue(wait_for(lambda: link.is_connected("Fake")))
            thread = threading.Thread(target=broadcast_without_pong)
            thread.start()

            # Fortsetter med UDP discovery, men svarer aldri på TCP-ping.
            self.assertTrue(wait_for(lambda: not link.is_connected("Fake"), timeout=4))
            self.assertTrue(advertising.is_set())
        finally:
            advertising.clear()
            if thread:
                thread.join()
            udp.close()
            raw.close()
            link.stop()

    def test_tcp_heartbeat_without_any_udp_broadcast(self):
        udp_port = free_port(socket.SOCK_DGRAM)
        tcp_port = free_port(socket.SOCK_STREAM)
        link = new_link("Server", udp_port, connect_port=tcp_port)
        raw = socket.socket()
        try:
            link.start()
            raw.connect(("127.0.0.1", tcp_port))
            raw.settimeout(2)
            raw.sendall(b'{"protocol":"ELink","version":1,"type":"handshake","id":"Raw"}\n')
            with raw.makefile("rb") as reader:
                handshake = json.loads(reader.readline())
                self.assertEqual(handshake["id"], "Server")
                for _ in range(6):
                    ping = json.loads(reader.readline())
                    self.assertEqual(ping["type"], "ping")
                    pong = {"protocol": "ELink", "version": 1, "type": "pong",
                            "nonce": ping["nonce"]}
                    raw.sendall((json.dumps(pong) + "\n").encode())
                self.assertTrue(link.is_connected("Raw"))
        finally:
            raw.close()
            link.stop()

    def test_fragmented_tcp_frames_and_bad_json_discovery(self):
        udp_port = free_port(socket.SOCK_DGRAM)
        tcp_port = free_port(socket.SOCK_STREAM)
        link = new_link("Server", udp_port, connect_port=tcp_port)
        raw = socket.socket()
        try:
            link.start()
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
                for packet in (b"garbage", b"[]", b'{"protocol":"ELink","version":1,"type":"discovery","id":[],"port":1}'):
                    udp.sendto(packet, ("127.0.0.1", udp_port))

            raw.connect(("127.0.0.1", tcp_port))
            raw.sendall(b'{"protocol":"ELink","version":1,"type":"hand')
            time.sleep(0.05)
            raw.sendall(
                b'shake","id":"Raw"}\n'
                b'{"protocol":"ELink","version":1,"type":"message","data":{"n":1}}\n'
                b'{"protocol":"ELink","version":1,"type":"message","data":{"n":2}}\n'
            )
            self.assertEqual(link.receive(timeout=2), ("Raw", {"n": 1}))
            self.assertEqual(link.receive(timeout=2), ("Raw", {"n": 2}))
        finally:
            raw.close()
            link.stop()

    def test_stop_wakes_incomplete_handshake(self):
        udp_port = free_port(socket.SOCK_DGRAM)
        tcp_port = free_port(socket.SOCK_STREAM)
        link = new_link("Server", udp_port, connect_port=tcp_port, handshake_timeout=30)
        raw = socket.socket()
        try:
            link.start()
            raw.connect(("127.0.0.1", tcp_port))
            time.sleep(0.1)
            start = time.monotonic()
            link.stop()
            self.assertLess(time.monotonic() - start, 2)
            link.start()
            self.assertTrue(link.running)
        finally:
            raw.close()
            link.stop()


if __name__ == "__main__":
    unittest.main()
