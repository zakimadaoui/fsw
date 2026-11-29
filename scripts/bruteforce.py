import socket
import time

HOST = "0.0.0.0"
PORT = 4000

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

try:
    for b2 in range(0x01, 0x100):
        for b3 in range(0x01, 0x100):
            payload = bytes([0x00, 0x01, 0x00, b2, 0x00, b3])
            sock.sendto(payload, (HOST, PORT))
finally:
    sock.close()

