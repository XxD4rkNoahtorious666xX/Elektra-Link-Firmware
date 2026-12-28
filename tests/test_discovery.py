import json
import socket
import threading
import time
import unittest
from elink import discover_peers
from elink._core import _discovery_peer

class DiscoveryTests(unittest.TestCase):
    def test_validation(self):
        packet={"protocol":"ELink","version":1,"type":"discovery","id":"ESP","port":15000}
        self.assertEqual(_discovery_peer(json.dumps(packet).encode(),"192.168.1.3").elink_id,"ESP")
        for change in [{"version":True},{"type":"message"},{"port":False},{"id":""}]:
            self.assertIsNone(_discovery_peer(json.dumps(dict(packet,**change)).encode(),"192.168.1.3"))
        self.assertIsNone(_discovery_peer(b"not JSON","192.168.1.3"))

    def test_udp_passive(self):
        with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as tmp:
            tmp.bind(("127.0.0.1",0))
            port=tmp.getsockname()[1]
        result=[]
        t=threading.Thread(target=lambda:result.extend(discover_peers(port,.45)))
        t.start()
        with socket.socket(socket.AF_INET,socket.SOCK_DGRAM) as sock:
            sock.setsockopt(socket.SOL_SOCKET,socket.SO_BROADCAST,1)
            for repeat in range(4):
                time.sleep(.05)
                for tcp in (15000,15002):
                    msg={"protocol":"ELink","version":1,"type":"discovery","id":"ESP","port":tcp}
                    sock.sendto(json.dumps(msg).encode(),("127.255.255.255",port))
        t.join(2)
        self.assertFalse(t.is_alive())
        self.assertEqual({p.connect_port for p in result},{15000,15002})
        self.assertEqual(len(result),2)
