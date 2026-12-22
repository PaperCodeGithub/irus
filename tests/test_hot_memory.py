import json
import socket
import time


HOST = "127.0.0.1"
PORT = 65433


while True:
    try:
        with socket.create_connection((HOST, PORT), timeout=2) as conn:

            chunks = []

            while True:
                data = conn.recv(4096)

                if not data:
                    break

                chunks.append(data)

            messages = json.loads(b"".join(chunks).decode("utf-8"))

        print("\033[2J\033[H", end="")

        print("========== IRUS HOT MEMORY ==========\n")

        for message in messages:
            print(f"[{message['role']}] {message['content']}")
            print("-" * 40)

        print(f"\nTotal messages: {len(messages)}")

    except (ConnectionError, OSError, json.JSONDecodeError) as error:
        print(f"Waiting for IRUS server... ({error})")

    time.sleep(0.5)