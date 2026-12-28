"""Optional integration test with your actual ECS ELink_Manager.py + native wheel.
Run: python tests/test_ecs_roundtrip.py <host-executable> <path-to-ECS-source>
Uses loopback only, with simulated command dispatch (no real devices).
"""
import socket
import subprocess
import sys
from pathlib import Path

def free_port(kind):
    with socket.socket(socket.AF_INET, kind) as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]

def main():
    if len(sys.argv)!=3:
        raise SystemExit(__doc__)
    sys.path.insert(0,str(Path(sys.argv[2]).resolve()))
    from ELink_Manager import ELinkManager
    calls=[]
    def dispatch(command,args):
        calls.append((command,args))
        return True
    search=free_port(socket.SOCK_DGRAM)
    server=free_port(socket.SOCK_STREAM)
    client=free_port(socket.SOCK_STREAM)
    while client==server:
        client=free_port(socket.SOCK_STREAM)
    manager=ELinkManager(device_id="EKS-Server",tcp_port=server,udp_port=search,
        broadcast_ip="127.255.255.255",dispatch=dispatch,log=print,token="test-token-123456")
    try:
        manager.start()
        subprocess.run([str(Path(sys.argv[1]).resolve()),str(search),str(client)],check=True,timeout=20)
        assert calls==[("qlc_input",["/button1",255])],calls
    finally:
        manager.stop()

if __name__=="__main__":
    main()
