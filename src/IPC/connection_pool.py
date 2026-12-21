
import socket
import struct

from model.llm_con import llm_response

HOST = "127.0.0.1"
PORT = 65432


def send_chunk(conn, data: str):
    payload = data.encode("utf-8")
    header = struct.pack("!I", len(payload))

    conn.sendall(header + payload)


def handle_client(conn, addr):
    print(f"[IRUS] Connected: {addr}")

    try:
        while True:
            data = conn.recv(1024)

            if not data:
                print(f"[IRUS] Disconnected: {addr}")
                break

            prompt = data.decode("utf-8", errors="replace")

            try:
                for token in llm_response(prompt):
                    send_chunk(conn, token)

                # Zero-length frame indicates completion.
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
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as server:
        server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        server.bind((HOST, PORT))
        server.listen()

        print(f"[IRUS] Listening on {HOST}:{PORT}")

        while True:
            conn, addr = server.accept()
            handle_client(conn, addr)


if __name__ == "__main__":
    main()
