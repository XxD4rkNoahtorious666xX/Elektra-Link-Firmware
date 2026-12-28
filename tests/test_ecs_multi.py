"""Optional actual ECS + native-library multi-target integration test.
Run: python tests/test_ecs_multi.py <host-executable> <path-to-ECS-source>
No real hardware commands: dispatch is simulated; network is loopback.
"""
import socket
import subprocess
import sys
from pathlib import Path

def free_port(kind):
    with socket.socket(socket.AF_INET,kind) as s:
        s.bind(("127.0.0.1",0))
        return s.getsockname()[1]

def main():
    if len(sys.argv)!=3:raise SystemExit(__doc__)
    sys.path.insert(0,str(Path(sys.argv[2]).resolve()))
    from ELink_Manager import ELinkManager
    search=free_port(socket.SOCK_DGRAM)
    ports=set()
    while len(ports)<3:ports.add(free_port(socket.SOCK_STREAM))
    a,b,client=ports
    calls={"Sound":[],"Bar":[]}
    def record(name):
        def dispatch(command,args):
            calls[name].append((command,args))
            return True
        return dispatch
    managers=[ELinkManager(device_id=name,tcp_port=port,udp_port=search,
              broadcast_ip="127.255.255.255",dispatch=record(name),log=print,token=token)
              for name,port,token in (("Sound",a,"sound-token-12345"),("Bar",b,"bar-token-123456"))]
    try:
        for m in managers:m.start()
        subprocess.run([str(Path(sys.argv[1]).resolve()),str(search),str(client)],check=True,timeout=25)
        for name,entries in calls.items():
            assert len(entries)==2,(name,entries)
            assert entries[0][0]==entries[1][0]=="spill_sang"
            assert entries[0][1][1] is True and entries[1][1][1] is False
    finally:
        for m in managers:m.stop()
if __name__=="__main__":main()
