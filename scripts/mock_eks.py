"""Test-EKS: logger kommandoer og svarer, uten å styre lyd eller lys."""
import argparse
import json
import socketserver

class Handler(socketserver.BaseRequestHandler):
    def handle(self):
        self.request.settimeout(3)
        buf = b""
        try:
            while len(buf) < 1024:
                chunk = self.request.recv(1024 - len(buf))
                if not chunk:
                    break
                buf += chunk
                try:
                    command, params = json.loads(buf.decode("utf-8"))
                except (UnicodeDecodeError, ValueError):
                    continue
                print(f"{self.client_address[0]} -> {command}: {params}", flush=True)
                if command == "spill_sang" and isinstance(params, list) and len(params) == 6:
                    response = 1 if params[1] else 3
                elif command == "spill_sang_fra_kort" and isinstance(params, list) and len(params) == 2:
                    response = [True, 1]
                elif command == "qlc_input" and isinstance(params, list) and len(params) == 2:
                    response = True
                else:
                    response = {"error": "Ukjent eller ugyldig testkommando"}
                self.request.sendall(json.dumps(response).encode("utf-8"))
                return
        except (OSError, TypeError, ValueError) as exc:
            print(f"Testfeil: {exc}", flush=True)

class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--host", default="127.0.0.1")
    p.add_argument("--port", type=int, default=12000)
    args = p.parse_args()
    with Server((args.host, args.port), Handler) as server:
        print(f"Test-EKS lytter på {args.host}:{args.port} (Ctrl+C for å stoppe)", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
