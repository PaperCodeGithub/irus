import traceback
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import threading
import json
import socket
import struct

from memory.memory_engine import MemoryEngine
from model.llm_con import llm_response


HOST = "127.0.0.1"
PORT = 65432


def send_chunk(conn, data: str):
    payload = data.encode("utf-8")
    header = struct.pack("!I", len(payload))

    conn.sendall(header + payload)


def recv_exact(conn, length):
    data = b""

    while len(data) < length:
        chunk = conn.recv(length - len(data))

        if not chunk:
            return None

        data += chunk

    return data


def handle_client(conn, addr, memory):

    try:
        while True:
            header = recv_exact(conn, 4)

            if header is None:
                break

            length = struct.unpack("!I", header)[0]

            data = recv_exact(conn, length)

            if data is None:
                break

            if length == 0:
                continue

            prompt = data.decode("utf-8", errors="replace")

            try:
                history = memory.get_context()
                print("\n[DEBUG] Retrieved conversation history:")

                for message in history:
                    print(f"[{message['role']}] {message['content']}")

                print()
            except Exception as error:
                traceback.print_exc()
                print(f"[IRUS] Error: {error}", flush=True)
                return

            memory.save_conv("user", prompt)
            print("[DEBUG] Hot Memory:")

            with memory.hot_memory.condition:
                for message in memory.hot_memory.messages:
                    print(message)

            response = ""

            try:
                for token in llm_response(prompt, history=history):
                    response += token
                    send_chunk(conn, token)

                memory.save_conv("assistant", response)

                send_chunk(conn, "")

            except Exception as error:
                print(f"[IRUS] Generation error: {error}")

                send_chunk(conn, f"\n[ERROR] {error}")
                send_chunk(conn, "")

    except OSError as error:
        print(f"[IRUS] Connection error: {error}")

    finally:
        conn.close()

def main():

    try:
        memory = MemoryEngine()
        memory.initialize_conv(database_name="conversations.db", table_name="personal_conv")
    except Exception as error:
        traceback.print_exc()
        print(f"[IRUS] Error: {error}", flush=True)

    start_memory_monitor(memory)

    try:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as server:

            server.setsockopt(
                socket.SOL_SOCKET,
                socket.SO_REUSEADDR,
                1
            )

            server.bind((HOST, PORT))
            server.listen()

            print(f"\n[IRUS] Listening on {HOST}:{PORT}")

            while True:
                conn, addr = server.accept()

                handle_client(conn, addr, memory)

    finally:
        memory.close()

# You need this method only to test hot-memory storage

def start_memory_monitor(memory):

    def monitor():

        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as server:
            server.setsockopt(
                socket.SOL_SOCKET,
                socket.SO_REUSEADDR,
                1
            )

            server.bind(("127.0.0.1", 65433))
            server.listen()

            print("[IRUS] Memory monitor listening on 127.0.0.1:65433")

            while True:
                conn, addr = server.accept()

                with conn:
                    with memory.hot_memory.condition:
                        messages = list(memory.hot_memory.messages)

                    payload = json.dumps(messages).encode("utf-8")
                    conn.sendall(payload)

    thread = threading.Thread(target=monitor, daemon=True)
    thread.start()



if __name__ == "__main__":
    main()
