"""Eksempel: start én eller flere E-Link-enheter.

PC 1: python -m elink Noah Lars
PC 2: python -m elink Lars
Samme PC: bruk forskjellige --connect-port.
"""
import argparse
import logging
from time import monotonic

from ._core import ELink


def main():
    parser = argparse.ArgumentParser(description="Test E-Link")
    parser.add_argument("id", help="Egen E-Link-ID")
    parser.add_argument("wanted", nargs="*", help="ID-er å koble til")
    parser.add_argument("--connect-port", type=int, default=15000)
    parser.add_argument("--search-port", type=int, default=15001)
    parser.add_argument("--broadcast-ip", default="255.255.255.255")
    args = parser.parse_args()

    logging.basicConfig(
        level=logging.INFO,
        format="%(asctime)s; [%(threadName)s] %(message)s",
        datefmt="%H:%M:%S",
    )

    elink = ELink(
        args.id,
        network_broadcast_ip=args.broadcast_ip,
        connect_port=args.connect_port,
        search_port=args.search_port,
    )

    for elinkID in args.wanted:
        elink.add_connection(elinkID)

    try:
        with elink:
            next_message = monotonic()
            while True:
                received = elink.receive(timeout=0.5)
                if received is not None:
                    sender, message = received
                    print(f"Fra {sender}: {message}")

                if monotonic() >= next_message:
                    for peer in elink.get_connections():
                        elink.send(peer, {"text": f"Hei fra {elink.elinkID}!"})
                    next_message = monotonic() + 5
    except KeyboardInterrupt:
        print("E-Link avsluttet.")


if __name__ == "__main__":
    main()
