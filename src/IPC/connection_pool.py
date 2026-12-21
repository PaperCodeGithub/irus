import socket
from model.llm_con import llm_response
import struct

HOST = "127.0.0.1"
PORT = 65432




with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
    # Allow immediate port reuse after restarting the script
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((HOST, PORT))
    s.listen()
    print(f"Listening on {HOST}:{PORT}...")

    while True:  # Keep server running for multiple connections
        conn, addr = s.accept()
        with conn:
            print(f"Connected by {addr}")
            while True:
                data = conn.recv(1024)
                if not data:
                    print(f"Client {addr} disconnected.")
                    break

                prompt = data.decode("utf-8", errors="replace")
                
                reply = llm_response(prompt)
                reply_bytes = reply.encode("utf-8")
                
                header = struct.pack("!I", len(reply_bytes))
                
                conn.sendall(header + reply_bytes)
