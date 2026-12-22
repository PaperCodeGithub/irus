import threading
import sqlite3
import time

from memory.utils.conv_manager import ConvManager


class PersistenceWorker:

    def __init__(self, hot_memory, database_path, table_name):
        self.hot_memory = hot_memory
        self.database_path = database_path
        self.table_name = table_name

        self.worker_thread = None
        self.running = False

    def _worker(self):
        conv = ConvManager(self.database_path)
        conv.initialize()

        if not conv.table_exists(self.table_name):
            conv.create_table(self.table_name)

        try:
            while True:
                with self.hot_memory.condition:

                    while not self.hot_memory.messages and self.running:
                        self.hot_memory.condition.wait()

                    if not self.hot_memory.messages and not self.running:
                        break

                    message = self.hot_memory.messages[0]

                    try:
                        conv.store_message(
                            self.table_name,
                            message["session_id"],
                            message["role"],
                            message["content"]
                        )

                        self.hot_memory.messages.popleft()

                    except sqlite3.Error as error:
                        print(
                            f"[IRUS] Persistence error: {error}",
                            flush=True
                        )

                if self.hot_memory.messages:
                    time.sleep(1)

        finally:
            conv.close()

    def start(self):
        self.running = True

        self.worker_thread = threading.Thread(
            target=self._worker,
            daemon=True
        )

        self.worker_thread.start()

    def stop(self):
        if self.worker_thread is None:
            return

        with self.hot_memory.condition:
            self.running = False
            self.hot_memory.condition.notify_all()

        self.worker_thread.join()