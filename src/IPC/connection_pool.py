import sys
import json
import socket
import struct
import traceback
from datetime import datetime
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from workers.server_handler import ServerHandler

HOST = "127.0.0.1"
PORT = 65432

IGNORED_TYPES = {"text_delta"}


def _ts():
    return datetime.now().strftime("%H:%M:%S")


def log_packet(direction: str, raw_text: str):
    """Formats raw incoming/outgoing payloads for easy reading, skipping text_delta events."""
    arrow = "◀── IN " if direction == "IN" else "──▶ OUT"
    byte_len = len(raw_text.encode("utf-8"))

    try:
        parsed = json.loads(raw_text)
        msg_type = parsed.get("type", "json") if isinstance(parsed, dict) else "json"

        # Skip printing text_delta chunks
        if isinstance(parsed, dict) and msg_type in IGNORED_TYPES:
            return

        pretty = json.dumps(parsed, indent=2)
        print(f"\n[{_ts()}] {arrow} ({byte_len} bytes | type: {msg_type})\n{pretty}", flush=True)

    except json.JSONDecodeError:
        # Plain text prompt (not JSON)
        print(f"\n[{_ts()}] {arrow} ({byte_len} bytes | plain text)\n  {raw_text}", flush=True)


def send_chunk(conn, data: dict):
    raw_str = json.dumps(data)
    payload = raw_str.encode("utf-8")
    header = struct.pack("!I", len(payload))

    log_packet("OUT", raw_str)

    conn.sendall(header + payload)


def recv_exact(conn, length):
    data = b""

    while len(data) < length:
        chunk = conn.recv(length - len(data))

        if not chunk:
            return None

        data += chunk

    return data


def handle_client(conn, server):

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
            log_packet("IN", prompt)

            result = server.handle(prompt)

            if result is True:
                continue

            if result is False:
                send_chunk(conn, {
                    "type": "error",
                    "content": "Unsupported event received"
                })
                continue

            try:
                event = next(result)

                while True:
                    send_chunk(conn, event)

                    if event["type"] in ("done", "error"):
                        break

                    if event["type"] == "tool_call":
                        header = recv_exact(conn, 4)

                        if header is None:
                            raise ConnectionError(
                                "Connection closed while waiting for tool result"
                            )

                        length = struct.unpack("!I", header)[0]
                        data = recv_exact(conn, length)

                        if data is None:
                            raise ConnectionError(
                                "Incomplete tool result received"
                            )

                        raw_tool_data = data.decode("utf-8", errors="replace")
                        log_packet("IN", raw_tool_data)

                        tool_result = json.loads(raw_tool_data)

                        if not isinstance(tool_result, dict):
                            raise ValueError("Invalid tool result format")

                        if tool_result.get("type") == "tool_result_set":
                            error = tool_result.get("error")

                            if isinstance(error, str):
                                error = json.loads(error)

                            if error:
                                tool_result["type"] = "tool_result"
                                event = result.send(tool_result)

                                if event is None:
                                    raise RuntimeError(
                                        "ServerHandler returned None after tool result"
                                    )

                            else:
                                event = result.send(tool_result)

                            continue
                        if tool_result.get("type") != "tool_result":
                            raise ValueError("Invalid tool result")

                        event = result.send(tool_result)
                        if event is None:
                            raise RuntimeError("ServerHandler returned None after tool result")

                    else:
                        event = result.send(None)

            except StopIteration:
                pass

    except Exception as error:
        details = traceback.format_exc()

        print(
            f"\n[{_ts()}] [IRUS] client exception: {error!r}\n{details}",
            file=sys.stdout,
            flush=True
        )

    finally:
        conn.close()


def main():
    server_handler = ServerHandler()

    if not server_handler.initialize():
        return

    try:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as server_socket:
            server_socket.setsockopt(
                socket.SOL_SOCKET,
                socket.SO_REUSEADDR,
                1
            )

            server_socket.bind((HOST, PORT))
            server_socket.listen()

            print(f"\n[{_ts()}] [IRUS] listening on {HOST}:{PORT}", flush=True)

            while True:
                conn, addr = server_socket.accept()
                print(f"\n[{_ts()}] [IRUS] client connected: {addr[0]}:{addr[1]}", flush=True)
                handle_client(conn, server_handler)
                print(f"[{_ts()}] [IRUS] client disconnected: {addr[0]}:{addr[1]}", flush=True)

    except OSError as error:
        print(f"[{_ts()}] [IRUS] server error: {error}", flush=True)

    except KeyboardInterrupt:
        print(f"\n[{_ts()}] [IRUS] shutdown requested.", flush=True)

    finally:
        server_handler.shutdown()


if __name__ == "__main__":
    main()
