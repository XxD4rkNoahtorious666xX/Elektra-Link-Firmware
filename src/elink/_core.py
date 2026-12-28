"""ELink: desentralisert enhetsoppdagelse og toveis TCP-kommunikasjon.

UDP brukes kun til discovery. TCP bruker JSON med linjeskift som skilletegn,
og egne ping/pong-meldinger til heartbeat. Ingen eksterne biblioteker.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from queue import Empty, Full, Queue
from threading import Event, Lock, Thread
from time import monotonic
import json
import logging
import socket


_LOG = logging.getLogger(__name__)
_PROTOCOL = "ELink"
_VERSION = 1
_MAX_FRAME = 65_536  # Maksimal TCP-melding i bytes, ekskl. linjeskift.


class _ProtocolError(Exception):
    """Ugyldig E-Link-melding eller handshake."""


@dataclass
class _Connection:
    elinkID: str
    ip: str
    sock: socket.socket
    outgoing: bool
    send_lock: Lock = field(default_factory=Lock)


class _JSONReader:
    """Les hele JSON-meldinger, også når TCP deler eller slår sammen pakker."""

    def __init__(self, sock: socket.socket):
        self.sock = sock
        self.buffer = bytearray()

    def read(self) -> dict | None:
        # None betyr at det ikke er kommet en hel melding ennå.
        # EOFError betyr at motparten har avsluttet forbindelsen.
        while True:
            index = self.buffer.find(b"\n")
            if index >= 0:
                if index > _MAX_FRAME:
                    raise _ProtocolError("TCP message too large")
                line = bytes(self.buffer[:index])
                del self.buffer[:index + 1]
                return _decode(line)

            if len(self.buffer) > _MAX_FRAME:
                raise _ProtocolError("TCP message too large")

            try:
                chunk = self.sock.recv(4096)
            except socket.timeout:
                return None

            if not chunk:
                raise EOFError("Peer closed connection")

            self.buffer.extend(chunk)
            # Gi heartbeat-løkken kontroll tilbake også ved ufullstendige
            # meldinger. Bufferinnholdet beholdes til neste read().
            if b"\n" not in self.buffer:
                if len(self.buffer) > _MAX_FRAME:
                    raise _ProtocolError("TCP message too large")
                return None


def _decode(data: bytes) -> dict:
    try:
        message = json.loads(data.decode("utf-8"))
    except (ValueError, RecursionError) as exc:
        raise _ProtocolError("Invalid JSON") from exc

    if not isinstance(message, dict):
        raise _ProtocolError("Expected JSON object")
    return message


def _packet(message_type: str, **fields) -> dict:
    return {
        "protocol": _PROTOCOL,
        "version": _VERSION,
        "type": message_type,
        **fields,
    }


def _valid_packet(message: dict) -> bool:
    return (
        message.get("protocol") == _PROTOCOL
        and type(message.get("version")) is int
        and message["version"] == _VERSION
    )


def _encode(message: dict) -> bytes:
    data = json.dumps(
        message, ensure_ascii=False, separators=(",", ":"), allow_nan=False
    ).encode("utf-8")

    if len(data) > _MAX_FRAME:
        raise ValueError("E-Link message exceeds 65536 bytes")
    return data + b"\n"


def _valid_id(value) -> bool:
    return isinstance(value, str) and bool(value.strip()) and len(value) <= 128


def _valid_port(value) -> bool:
    return type(value) is int and 1 <= value <= 65535


@dataclass(frozen=True)
class DiscoveredPeer:
    elink_id: str
    ip: str
    connect_port: int


def _discovery_peer(data: bytes, ip: str) -> DiscoveredPeer | None:
    """Shared validation for the active ELink receiver and passive discovery."""
    try:
        message = _decode(data)
    except _ProtocolError:
        return None
    if not _valid_packet(message) or message.get("type") != "discovery":
        return None
    elink_id, port = message.get("id"), message.get("port")
    if not _valid_id(elink_id) or not _valid_port(port):
        return None
    return DiscoveredPeer(elink_id, ip, port)


def discover_peers(search_port: int = 15001, duration: float = 6.0) -> list[DiscoveredPeer]:
    """Observe E-Link broadcasts without announcing an ID or opening TCP.
    
    Blocks for duration seconds. The caller should run this in a worker.
    IDs are not assumed unique: distinct source IP/TCP-port pairs are kept.
    The search port must match the announcing devices.
    """
    if not _valid_port(search_port):
        raise ValueError("Invalid E-Link search port")
    if not isinstance(duration, (int, float)) or not 0 < duration < float("inf"):
        raise ValueError("Invalid E-Link discovery duration")
    found = set()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as receiver:
        receiver.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        receiver.bind(("0.0.0.0", search_port))
        deadline = monotonic() + duration
        while True:
            remaining = deadline - monotonic()
            if remaining <= 0:
                break
            receiver.settimeout(remaining)
            try:
                data, (ip, _) = receiver.recvfrom(4096)
            except socket.timeout:
                break
            peer = _discovery_peer(data, ip)
            if peer:
                found.add(peer)
    return sorted(found, key=lambda p: (p.elink_id.casefold(), p.ip, p.connect_port))


def _close_socket(sock: socket.socket) -> None:
    # shutdown() vekker mottakstråden selv om den venter i recv().
    try:
        sock.shutdown(socket.SHUT_RDWR)
    except OSError:
        pass
    try:
        sock.close()
    except OSError:
        pass


class ELink:
    def __init__(
        self,
        elinkID: str,
        network_broadcast_ip: str = "255.255.255.255",
        connect_port: int = 15000,
        search_port: int = 15001,
        *,
        broadcast_interval: float = 5.0,
        heartbeat_interval: float = 5.0,
        heartbeat_timeout: float = 15.0,
        connect_timeout: float = 2.0,
        handshake_timeout: float = 5.0,
    ):
        if not _valid_id(elinkID):
            raise ValueError("elinkID must be a non-empty string (max 128 characters)")
        if not _valid_port(connect_port) or not _valid_port(search_port):
            raise ValueError("Ports must be integers between 1 and 65535")

        # Valider hele IPv4-adressen før trådene startes.
        socket.inet_pton(socket.AF_INET, network_broadcast_ip)
        for value in (
            broadcast_interval, heartbeat_interval, heartbeat_timeout,
            connect_timeout, handshake_timeout,
        ):
            if not isinstance(value, (int, float)) or not 0 < value < float("inf"):
                raise ValueError("Intervals and timeouts must be positive and finite")

        self.__m_elinkID = elinkID
        self.__m_network_broadcast_ip = network_broadcast_ip
        self.__m_connect_port = connect_port
        self.__m_search_port = search_port
        self.__m_broadcast_interval = broadcast_interval
        self.__m_heartbeat_interval = heartbeat_interval
        self.__m_heartbeat_timeout = heartbeat_timeout
        self.__m_connect_timeout = connect_timeout
        self.__m_handshake_timeout = handshake_timeout

        self.__m_connections: dict[str, _Connection] = {}
        self.__m_wanted_connections: set[str] = set()
        self.__m_pending_connections: set[str] = set()

        # Alle sockets, også de som fremdeles utveksler handshake.
        self.__m_connection_sockets: set[socket.socket] = set()
        self.__m_workers: set[Thread] = set()

        self.__m_broadcast_thread: Thread | None = None
        self.__m_register_thread: Thread | None = None
        self.__m_listen_thread: Thread | None = None

        self.__m_listener: socket.socket | None = None
        self.__m_receiver: socket.socket | None = None
        self.__m_sender: socket.socket | None = None

        self.__m_lock = Lock()
        self.__m_lifecycle_lock = Lock()
        self.__m_stop_event = Event()
        self.__m_stop_event.set()

        # Mottatte programmeldinger. Hold den adskilt fra handshake/ping/pong.
        self.__m_messages = Queue(maxsize=1000)

    @property
    def elinkID(self) -> str:
        return self.__m_elinkID

    @property
    def running(self) -> bool:
        return not self.__m_stop_event.is_set()

    def start(self) -> bool:
        """Start E-Link. False hvis den allerede kjører. Bind-feil kastes."""
        with self.__m_lifecycle_lock:
            if self.running:
                return False

            listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            receiver = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            sender = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

            try:
                # Unngå å overta en annen TCP-lytter på Windows.
                if hasattr(socket, "SO_EXCLUSIVEADDRUSE"):
                    listener.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
                else:
                    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                listener.bind(("0.0.0.0", self.__m_connect_port))
                listener.listen()
                listener.settimeout(0.5)

                # Flere lokale E-Link-instanser kan motta samme UDP-broadcast
                # på plattformer som støtter deling av UDP-porten.
                receiver.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                receiver.bind(("0.0.0.0", self.__m_search_port))
                receiver.settimeout(0.5)

                sender.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
                sender.settimeout(0.5)
            except OSError:
                for sock in (listener, receiver, sender):
                    _close_socket(sock)
                raise

            self.__m_listener = listener
            self.__m_receiver = receiver
            self.__m_sender = sender
            self.__m_broadcast_thread = Thread(
                target=self.__broadcast, args=(sender,),
                name=f"ELink-{self.elinkID}-broadcast", daemon=True,
            )
            self.__m_register_thread = Thread(
                target=self.__register, args=(receiver,),
                name=f"ELink-{self.elinkID}-register", daemon=True,
            )
            self.__m_listen_thread = Thread(
                target=self.__listen, args=(listener,),
                name=f"ELink-{self.elinkID}-listen", daemon=True,
            )

            # Lytteport og UDP-mottaker er klare før vi annonserer dem.
            self.__m_stop_event.clear()
            try:
                self.__m_listen_thread.start()
                self.__m_register_thread.start()
                self.__m_broadcast_thread.start()
            except Exception:
                self.__stop_locked()
                raise
            _LOG.info("E-Link started: %s (TCP %s, UDP %s)",
                      self.elinkID, self.__m_connect_port, self.__m_search_port)
            return True

    def stop(self) -> None:
        """Avslutt alle sockets og tråder. Ønskede forbindelser beholdes."""
        with self.__m_lifecycle_lock:
            self.__stop_locked()

    def __stop_locked(self) -> None:
        self.__m_stop_event.set()
        with self.__m_lock:
            sockets = list(self.__m_connection_sockets)
            workers = list(self.__m_workers)

        for sock in (self.__m_sender, self.__m_receiver, self.__m_listener):
            if sock is not None:
                _close_socket(sock)
        for sock in sockets:
            _close_socket(sock)

        for thread in (
            self.__m_broadcast_thread, self.__m_register_thread,
            self.__m_listen_thread, *workers,
        ):
            if thread is not None and thread.ident is not None:
                thread.join()

        with self.__m_lock:
            self.__m_connections.clear()
            self.__m_pending_connections.clear()
            self.__m_connection_sockets.clear()
            self.__m_workers.clear()

        # Gamle mottatte meldinger skal ikke dukke opp ved ny oppstart.
        while True:
            try:
                self.__m_messages.get_nowait()
            except Empty:
                break

        self.__m_listener = self.__m_receiver = self.__m_sender = None
        self.__m_broadcast_thread = None
        self.__m_register_thread = None
        self.__m_listen_thread = None

    def add_connection(self, elinkID: str) -> None:
        """Koble automatisk til ID-en ved neste discovery."""
        if not _valid_id(elinkID) or elinkID == self.elinkID:
            raise ValueError("Invalid remote E-Link ID")
        with self.__m_lock:
            self.__m_wanted_connections.add(elinkID)

    def disconnect(self, elinkID: str) -> bool:
        """Fjern eget tilkoblingsønske og lukk en eventuell TCP-forbindelse.

        En annen enhet kan fremdeles koble til oss på eget initiativ.
        """
        with self.__m_lock:
            wanted = elinkID in self.__m_wanted_connections
            self.__m_wanted_connections.discard(elinkID)
            connection = self.__m_connections.pop(elinkID, None)
        if connection is not None:
            _close_socket(connection.sock)
        return wanted or connection is not None

    def is_connected(self, elinkID: str) -> bool:
        with self.__m_lock:
            return elinkID in self.__m_connections

    def get_connections(self) -> list[str]:
        """Returner en kopi av ID-ene som har fullført handshake."""
        with self.__m_lock:
            return sorted(self.__m_connections)

    def get_wanted_connections(self) -> list[str]:
        with self.__m_lock:
            return sorted(self.__m_wanted_connections)

    def send(self, elinkID: str, message: dict) -> bool:
        """Send en JSON-dictionary. Returnerer False uten fungerende socket.

        True betyr at sendall() lyktes, ikke at mottakeren har behandlet meldingen.
        """
        if not isinstance(message, dict):
            raise TypeError("message must be a dict")
        data = _encode(_packet("message", data=message))

        with self.__m_lock:
            connection = self.__m_connections.get(elinkID)
        if connection is None:
            return False

        try:
            self.__send_raw(connection, data)
            return True
        except OSError:
            _close_socket(connection.sock)
            return False

    def receive(self, timeout: float | None = None) -> tuple[str, dict] | None:
        """Hent (avsender-ID, melding) fra mottakskøen.

        timeout=0: ikke blokkér. timeout=None: vent til melding eller stop().
        """
        if timeout is not None:
            if not 0 <= timeout < float("inf"):
                raise ValueError("timeout must be non-negative and finite")
            deadline = monotonic() + timeout
        else:
            deadline = None

        while True:
            try:
                return self.__m_messages.get_nowait()
            except Empty:
                pass

            if not self.running:
                return None

            wait = 0.2
            if deadline is not None:
                remaining = deadline - monotonic()
                if remaining <= 0:
                    return None
                wait = min(wait, remaining)

            try:
                return self.__m_messages.get(timeout=wait)
            except Empty:
                pass

    def __broadcast(self, sock: socket.socket) -> None:
        # UDP brukes bare til å annonsere enhetens ID og TCP-lytteport.
        message = _packet("discovery", id=self.elinkID, port=self.__m_connect_port)
        data = json.dumps(message, separators=(",", ":")).encode("utf-8")
        while self.running:
            try:
                sock.sendto(data, (self.__m_network_broadcast_ip, self.__m_search_port))
            except OSError as exc:
                if self.running:
                    _LOG.warning("Discovery send failed: %s", exc)

            self.__m_stop_event.wait(self.__m_broadcast_interval)

    def __register(self, sock: socket.socket) -> None:
        while self.running:
            try:
                data, (ip, _udp_port) = sock.recvfrom(4096)
            except socket.timeout:
                continue
            except OSError as exc:
                if self.running:
                    _LOG.warning("Discovery receiver error: %s", exc)
                break

            peer = _discovery_peer(data, ip)
            if peer is None:
                continue
            elinkID, tcp_port = peer.elink_id, peer.connect_port
            if elinkID == self.elinkID:
                continue

            with self.__m_lock:
                if (
                    not self.running
                    or elinkID not in self.__m_wanted_connections
                    or elinkID in self.__m_connections
                    or elinkID in self.__m_pending_connections
                ):
                    continue

                self.__m_pending_connections.add(elinkID)
                # En treg TCP-oppkobling skal ikke blokkere UDP-mottaket.
                self.__start_worker_locked(self.__connect, elinkID, ip, tcp_port)

    def __start_worker_locked(self, target, *args) -> None:
        # Kalles kun med __m_lock tatt, slik at stop() kan finne alle tråder.
        thread = Thread(
            target=self.__worker, args=(target, args),
            name=f"ELink-{self.elinkID}-connection", daemon=True,
        )
        self.__m_workers.add(thread)
        try:
            thread.start()
        except Exception:
            self.__m_workers.discard(thread)
            raise

    def __worker(self, target, args) -> None:
        from threading import current_thread
        try:
            target(*args)
        finally:
            with self.__m_lock:
                self.__m_workers.discard(current_thread())

    def __connect(self, elinkID: str, ip: str, port: int) -> None:
        sock = None
        try:
            sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            with self.__m_lock:
                if not self.running or elinkID not in self.__m_wanted_connections:
                    return
                self.__m_connection_sockets.add(sock)

            sock.settimeout(self.__m_connect_timeout)
            sock.connect((ip, port))
            # Samme handshake og mottaksløkke for begge TCP-retninger.
            self.__handle_connection(sock, ip, outgoing=True, expected_id=elinkID)

        except OSError as exc:
            if self.running:
                _LOG.debug("Connection to %s failed: %s", elinkID, exc)
        finally:
            with self.__m_lock:
                self.__m_pending_connections.discard(elinkID)
                if sock is not None:
                    self.__m_connection_sockets.discard(sock)
            if sock is not None:
                _close_socket(sock)

    def __listen(self, sock: socket.socket) -> None:
        while self.running:
            try:
                connection, (ip, _port) = sock.accept()
            except socket.timeout:
                continue
            except OSError as exc:
                if self.running:
                    _LOG.warning("TCP listener error: %s", exc)
                break

            with self.__m_lock:
                if not self.running:
                    _close_socket(connection)
                    break
                self.__m_connection_sockets.add(connection)
                self.__start_worker_locked(self.__handle_connection, connection, ip)

    def __handshake(
        self, sock: socket.socket, reader: _JSONReader,
        expected_id: str | None,
    ) -> str:
        # Begge sider sender først sin egen ID og leser deretter motpartens ID.
        deadline = monotonic() + self.__m_handshake_timeout
        sock.sendall(_encode(_packet("handshake", id=self.elinkID)))

        while self.running and monotonic() < deadline:
            message = reader.read()
            if message is None:
                continue

            if not _valid_packet(message) or message.get("type") != "handshake":
                raise _ProtocolError("Expected E-Link handshake")

            elinkID = message.get("id")
            if not _valid_id(elinkID) or elinkID == self.elinkID:
                raise _ProtocolError("Invalid or duplicate E-Link ID")
            if expected_id is not None and elinkID != expected_id:
                raise _ProtocolError("Handshake ID differs from discovery ID")
            return elinkID

        raise _ProtocolError("Handshake timeout")

    def __register_connection(self, connection: _Connection) -> bool:
        old_connection = None
        with self.__m_lock:
            if not self.running:
                return False
            if (
                connection.outgoing
                and connection.elinkID not in self.__m_wanted_connections
            ):
                return False

            old_connection = self.__m_connections.get(connection.elinkID)
            if old_connection is not None:
                if old_connection.ip != connection.ip:
                    # Samme E-Link-ID, men en annen IP. Behold den aktive enheten.
                    _LOG.warning("Duplicate E-Link ID: %s", connection.elinkID)
                    return False

                # Hvis begge enheter kobler til hverandre samtidig, velger
                # begge samme socket: den initiert av den alfabetisk minste ID-en.
                prefer_outgoing = self.elinkID < connection.elinkID
                if (
                    old_connection.outgoing == prefer_outgoing
                    or connection.outgoing != prefer_outgoing
                ):
                    return False

            self.__m_connections[connection.elinkID] = connection

        if old_connection is not None:
            _close_socket(old_connection.sock)

        _LOG.info("Connected to %s (%s)", connection.elinkID, connection.ip)
        return True

    def __send_raw(self, connection: _Connection, data: bytes) -> None:
        # Ping/pong og vanlige meldinger bruker samme socket.
        # Låsen hindrer at bytes fra to sendall()-kall blandes sammen.
        with connection.send_lock:
            connection.sock.sendall(data)

    def __handle_connection(
        self, sock: socket.socket, ip: str,
        outgoing: bool = False, expected_id: str | None = None,
    ) -> None:
        connection = None
        try:
            sock.settimeout(0.5)
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_KEEPALIVE, 1)
            reader = _JSONReader(sock)

            elinkID = self.__handshake(sock, reader, expected_id)
            connection = _Connection(elinkID, ip, sock, outgoing)

            if not self.__register_connection(connection):
                return

            self.__receive_loop(connection, reader)

        except (OSError, EOFError, _ProtocolError) as exc:
            if self.running:
                _LOG.debug("Connection %s closed: %s", ip, exc)
        finally:
            with self.__m_lock:
                if (
                    connection is not None
                    and self.__m_connections.get(connection.elinkID) is connection
                ):
                    self.__m_connections.pop(connection.elinkID, None)
                    _LOG.info("Disconnected from %s", connection.elinkID)
                self.__m_connection_sockets.discard(sock)
            _close_socket(sock)

    def __receive_loop(self, connection: _Connection, reader: _JSONReader) -> None:
        # Heartbeat foregår KUN over TCP. UDP-discovery påvirker ikke timeout.
        next_ping = monotonic() + self.__m_heartbeat_interval
        pending_ping = None
        ping_deadline = 0.0
        sequence = 0

        while self.running:
            now = monotonic()

            if pending_ping is not None and now >= ping_deadline:
                _LOG.warning("TCP heartbeat timeout: %s", connection.elinkID)
                return

            if pending_ping is None and now >= next_ping:
                sequence += 1
                pending_ping = sequence
                self.__send_raw(connection, _encode(_packet("ping", nonce=sequence)))
                ping_deadline = monotonic() + self.__m_heartbeat_timeout
                next_ping = now + self.__m_heartbeat_interval

            message = reader.read()
            if message is None:
                continue
            if not _valid_packet(message):
                raise _ProtocolError("Invalid E-Link packet")

            message_type = message.get("type")
            if message_type == "ping":
                nonce = message.get("nonce")
                if type(nonce) is not int:
                    raise _ProtocolError("Invalid ping nonce")
                self.__send_raw(connection, _encode(_packet("pong", nonce=nonce)))

            elif message_type == "pong":
                nonce = message.get("nonce")
                if type(nonce) is int and nonce == pending_ping:
                    pending_ping = None
                    next_ping = monotonic() + self.__m_heartbeat_interval

            elif message_type == "message":
                payload = message.get("data")
                if not isinstance(payload, dict):
                    raise _ProtocolError("Expected application JSON object")
                try:
                    self.__m_messages.put_nowait((connection.elinkID, payload))
                except Full:
                    # Ikke blokkér mottakstråden, for da stopper også heartbeat.
                    _LOG.warning("Receive queue full; dropped message from %s",
                                 connection.elinkID)
            else:
                raise _ProtocolError("Unknown E-Link TCP message type")

    def __enter__(self):
        self.start()
        return self

    def __exit__(self, exc_type, exc_value, traceback):
        self.stop()
